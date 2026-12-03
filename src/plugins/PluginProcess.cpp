#include "PluginProcess.h"

#include "lsp/LanguageServers.h"
#include "remote/Hosts.h"
#include "remote/RemoteProcess.h"

#include <QCoreApplication>
#include <QDir>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace kode
{

namespace
{

QString tr(const char *text)
{
    return QCoreApplication::translate("PluginProcess", text);
}

struct DeleteLater {
    void operator()(QObject *object) const { object->deleteLater(); }
};

// A QProcess no longer wanted: deleted once its program ended (SIGTERM, then
// SIGKILL after 3 s), its signals no longer heard.
struct Retire {
    void operator()(QProcess *process) const
    {
        process->disconnect();
        if (process->state() == QProcess::NotRunning) {
            process->deleteLater();
            return;
        }
        QObject::connect(process, &QProcess::finished, process, &QObject::deleteLater);
        QTimer::singleShot(std::chrono::seconds{3}, process, &QProcess::kill);
        process->terminate();
    }
};

// `error` told to `process` after start() returns.
void failLater(sdk::Process &process, const QString &error)
{
    QMetaObject::invokeMethod(&process, [&process, error] { process.runFinished(-1, error); }, Qt::QueuedConnection);
}

class LocalRun final : public sdk::ProcessRun
{
public:
    LocalRun(sdk::Process &process, const QString &program, const QStringList &searchPath)
        : m_qprocess{std::make_unique<QProcess>().release()}
    {
        QProcessEnvironment environment{QProcessEnvironment::systemEnvironment()};
        environment.insert(u"PATH"_s, searchPath.join(u':'));
        // Its prompts (git's push, ssh's passphrase) as Kode's sheets.
        remote::Hosts::shared().addAskpass(environment, {});
        const QVariantMap added{process.environment()};
        for (auto entry{added.cbegin()}; entry != added.cend(); ++entry) {
            environment.insert(entry.key(), entry.value().toString());
        }
        m_qprocess->setProcessEnvironment(environment);
        const QUrl folder{process.folder()};
        m_qprocess->setWorkingDirectory(folder.isLocalFile() ? folder.toLocalFile() : QDir::homePath());
        const QPointer<sdk::Process> target{&process};
        QProcess *const qprocess{m_qprocess.get()};
        QObject::connect(qprocess, &QProcess::started, &process, [target] { target->runStarted(); });
        QObject::connect(qprocess, &QProcess::readyReadStandardOutput, &process, [target, qprocess] {
            target->runOutput(qprocess->readAllStandardOutput());
        });
        QObject::connect(qprocess, &QProcess::readyReadStandardError, &process, [target, qprocess] {
            target->runErrors(qprocess->readAllStandardError());
        });
        QObject::connect(
            qprocess,
            &QProcess::finished,
            &process,
            [target, qprocess](qint32 code, QProcess::ExitStatus status) {
                target->runErrors(qprocess->readAllStandardError());
                target->runOutput(qprocess->readAllStandardOutput());
                const bool normal{status == QProcess::NormalExit};
                // Last: a handler may start it again, destroying this.
                target->runFinished(normal ? code : -1, normal ? QString{} : tr("It crashed or was stopped."));
            }
        );
        QObject::connect(
            qprocess,
            &QProcess::errorOccurred,
            &process,
            [target, qprocess](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart) {
                    target->runFinished(
                        -1,
                        tr("%1 could not start: %2").arg(qprocess->program(), qprocess->errorString())
                    );
                }
            }
        );
        m_qprocess->start(program, process.arguments());
    }

    ~LocalRun() override = default;
    LocalRun(const LocalRun &) = delete;
    LocalRun &operator=(const LocalRun &) = delete;
    LocalRun(LocalRun &&) = delete;
    LocalRun &operator=(LocalRun &&) = delete;

    void write(QByteArrayView bytes) override { m_qprocess->write(bytes.data(), bytes.size()); }
    void closeWrite() override { m_qprocess->closeWriteChannel(); }
    void terminate() override { m_qprocess->terminate(); }

private:
    std::unique_ptr<QProcess, Retire> m_qprocess;
};

class HostRun final : public sdk::ProcessRun
{
public:
    HostRun(sdk::Process &process, remote::Host &host)
        : m_target{&process}
        , m_remote{std::make_unique<remote::RemoteProcess>(
                       host,
                       process.program(),
                       process.arguments(),
                       process.folder().path(),
                       true
          )
                       .release()}
    {
        const QPointer<sdk::Process> target{m_target};
        remote::RemoteProcess const *const remote{m_remote.get()};
        QObject::connect(remote, &remote::RemoteProcess::output, &process, [target](const QByteArray &bytes) {
            target->runOutput(bytes);
        });
        QObject::connect(remote, &remote::RemoteProcess::finished, &process, [target, remote] {
            const qint64 code{remote->exitCode()};
            target->runErrors(remote->errors().toUtf8());
            target->runFinished(static_cast<qint32>(code), code < 0 ? remote->errors() : QString{});
        });
        // The agent starts it once the host is online: running from now on.
        QMetaObject::invokeMethod(
            &process,
            [target] {
                if (target != nullptr && target->isRunning()) {
                    target->runStarted();
                }
            },
            Qt::QueuedConnection
        );
    }

    ~HostRun() override
    {
        // Stopped (SIGTERM) as it goes.
        if (m_remote != nullptr) {
            m_remote->disconnect();
        }
    }
    HostRun(const HostRun &) = delete;
    HostRun &operator=(const HostRun &) = delete;
    HostRun(HostRun &&) = delete;
    HostRun &operator=(HostRun &&) = delete;

    void write(QByteArrayView bytes) override { m_remote->write(bytes); }
    void closeWrite() override { m_remote->closeInput(); }
    void terminate() override
    {
        m_remote->disconnect();
        m_remote.reset();
        if (m_target != nullptr) {
            m_target->runFinished(-1, tr("It was stopped."));
        }
    }

private:
    QPointer<sdk::Process> m_target;
    std::unique_ptr<remote::RemoteProcess, DeleteLater> m_remote;
};

// A local program waiting for the login shell's PATH: what it is given meanwhile kept for it.
class WaitingRun final : public sdk::ProcessRun
{
public:
    WaitingRun(sdk::Process &process, const lsp::LanguageServers &servers) : m_target{&process}
    {
        m_read = QObject::connect(
            &servers,
            &lsp::LanguageServers::shellPathRead,
            &process,
            [this, &servers] { start(servers.searchPath()); },
            Qt::SingleShotConnection
        );
    }

    ~WaitingRun() override { QObject::disconnect(m_read); }
    WaitingRun(const WaitingRun &) = delete;
    WaitingRun &operator=(const WaitingRun &) = delete;
    WaitingRun(WaitingRun &&) = delete;
    WaitingRun &operator=(WaitingRun &&) = delete;

    void write(QByteArrayView bytes) override
    {
        if (m_run != nullptr) {
            m_run->write(bytes);
            return;
        }
        m_input.append(bytes);
    }
    void closeWrite() override
    {
        if (m_run != nullptr) {
            m_run->closeWrite();
            return;
        }
        m_flags |= Closed;
    }
    void terminate() override
    {
        QObject::disconnect(m_read);
        if (m_run != nullptr) {
            m_run->terminate();
            return;
        }
        if (m_target != nullptr) {
            m_target->runFinished(-1, tr("It was stopped."));
        }
    }

private:
    void start(const QStringList &searchPath)
    {
        if (m_target == nullptr) {
            return;
        }
        m_run = startPluginProcess(*m_target, searchPath);
        if (m_run == nullptr) {
            return;
        }
        if (!m_input.isEmpty()) {
            m_run->write(std::exchange(m_input, {}));
        }
        if ((m_flags & Closed) != 0U) {
            m_run->closeWrite();
        }
    }

    QPointer<sdk::Process> m_target;
    std::unique_ptr<sdk::ProcessRun> m_run;
    QMetaObject::Connection m_read;
    QByteArray m_input;
    static constexpr quint64 Closed{1U};
    quint64 m_flags{0U};
};

} // namespace

std::unique_ptr<sdk::ProcessRun> startPluginProcess(sdk::Process &process, const QStringList &searchPath)
{
    const QUrl folder{process.folder()};
    if (folder.scheme() == u"ssh"_s) {
        remote::Host *const host{remote::Hosts::shared().forUrl(folder)};
        if (host == nullptr) {
            failLater(process, tr("%1 is not a host's folder.").arg(folder.toDisplayString()));
            return nullptr;
        }
        return std::make_unique<HostRun>(process, *host);
    }
    if (!folder.isEmpty() && !folder.isLocalFile()) {
        failLater(process, tr("%1 is not a folder on this Mac or a host.").arg(folder.toDisplayString()));
        return nullptr;
    }
    const QString name{process.program()};
    const QString program{name.contains(u'/') ? name : QStandardPaths::findExecutable(name, searchPath)};
    if (program.isEmpty()) {
        failLater(process, tr("%1 was not found.").arg(name));
        return nullptr;
    }
    return std::make_unique<LocalRun>(process, program, searchPath);
}

std::unique_ptr<sdk::ProcessRun> startPluginProcess(sdk::Process &process, const lsp::LanguageServers &servers)
{
    if (servers.shellPathKnown() || process.folder().scheme() == u"ssh"_s) {
        return startPluginProcess(process, servers.searchPath());
    }
    return std::make_unique<WaitingRun>(process, servers);
}

} // namespace kode
