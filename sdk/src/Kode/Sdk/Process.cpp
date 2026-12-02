#include "Process.h"

#include "Host.h"

#include <QCoreApplication>
#include <QPointer>

namespace kode::sdk
{

namespace
{

// The stderr kept: its end.
constexpr qsizetype errorsKept{qsizetype{64} * 1024};

} // namespace

ProcessRun::~ProcessRun() = default;

Process::Process(QObject *parent) : QObject{parent} {}

Process::~Process() = default;

void Process::setFolder(const QUrl &folder)
{
    if (m_folder != folder) {
        m_folder = folder;
        emit folderChanged();
    }
}

void Process::setProgram(const QString &program)
{
    if (m_program != program) {
        m_program = program;
        emit programChanged();
    }
}

void Process::setArguments(const QStringList &arguments)
{
    if (m_arguments != arguments) {
        m_arguments = arguments;
        emit argumentsChanged();
    }
}

void Process::setEnvironment(const QVariantMap &environment)
{
    if (m_environment != environment) {
        m_environment = environment;
        emit environmentChanged();
    }
}

void Process::start()
{
    m_run.reset();
    m_output.clear();
    m_errors.clear();
    m_error.clear();
    m_exitCode = -1;
    setRunning(true);
    Host *const host{Host::instance()};
    if (host == nullptr || m_program.isEmpty()) {
        const QString error{
            host == nullptr ? QCoreApplication::translate("Process", "Kode is not running this plugin.")
                            : QCoreApplication::translate("Process", "It has no program.")
        };
        // As a run's failure: after start() returns.
        QMetaObject::invokeMethod(
            this,
            [this, error] {
                if (m_run == nullptr) {
                    runFinished(-1, error);
                }
            },
            Qt::QueuedConnection
        );
        return;
    }
    m_run = host->startProcess(*this);
}

void Process::write(QByteArrayView bytes)
{
    if (m_run != nullptr && isRunning()) {
        m_run->write(bytes);
    }
}

void Process::closeWrite()
{
    if (m_run != nullptr && isRunning()) {
        m_run->closeWrite();
    }
}

void Process::terminate()
{
    if (m_run != nullptr && isRunning()) {
        m_run->terminate();
    }
}

QByteArray Process::readAll()
{
    return std::exchange(m_output, {});
}

bool Process::canReadLine() const
{
    return m_output.contains('\n');
}

QByteArray Process::readLine()
{
    const qsizetype end{m_output.indexOf('\n')};
    if (end < 0) {
        return {};
    }
    QByteArray line{m_output.first(end)};
    m_output.remove(0, end + 1);
    if (line.endsWith('\r')) {
        line.chop(1);
    }
    return line;
}

void Process::writeText(const QString &text)
{
    write(text.toUtf8());
}

QString Process::text()
{
    return QString::fromUtf8(readAll());
}

QString Process::line()
{
    return QString::fromUtf8(readLine());
}

QString Process::errorText() const
{
    return QString::fromUtf8(m_errors);
}

void Process::runStarted()
{
    emit started();
}

void Process::runOutput(QByteArrayView bytes)
{
    if (bytes.isEmpty()) {
        return;
    }
    m_output.append(bytes);
    emit readyRead();
}

void Process::runErrors(QByteArrayView bytes)
{
    m_errors.append(bytes);
    if (m_errors.size() > errorsKept) {
        m_errors.remove(0, m_errors.size() - errorsKept);
    }
}

void Process::runFinished(qint32 exitCode, const QString &error)
{
    if (!isRunning()) {
        return;
    }
    m_exitCode = exitCode;
    m_error = error;
    setRunning(false);
    emit finished();
}

void Process::setRunning(bool running)
{
    if (isRunning() != running) {
        m_flags = running ? (m_flags | Running) : (m_flags & ~Running);
        emit runningChanged();
    }
}

} // namespace kode::sdk
