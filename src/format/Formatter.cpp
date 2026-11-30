#include "Formatter.h"

#include "Document.h"
#include "TextDiff.h"
#include "remote/Files.h"
#include "remote/Hosts.h"

#include <QFile>
#include <QFuture>
#include <QProcessEnvironment>
#include <QPromise>
#include <QRegularExpression>
#include <QThreadPool>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace kode::format
{

namespace
{

using namespace Qt::StringLiterals;

constexpr qint32 timeoutMs{5000};
// The lines of stderr an error shows.
constexpr qsizetype errorLines{8};

// Its first lines, without the colors some print.
QString firstLines(const QByteArray &bytes)
{
    QString text{QString::fromUtf8(bytes)};
    static const QRegularExpression escapes{u"\x1b\\[[0-9;]*m"_s};
    text.remove(escapes);
    QStringList lines{text.split(u'\n', Qt::SkipEmptyParts)};
    if (lines.size() > errorLines) {
        lines.resize(errorLines);
        lines.append(u"…"_s);
    }
    return lines.join(u'\n').trimmed();
}

// The command's output as the document's text: lines end with '\n' only.
QString outputText(const QByteArray &bytes)
{
    QString text{QString::fromUtf8(bytes)};
    text.replace(u"\r\n"_s, u"\n"_s);
    return text;
}

} // namespace

Formatter::Formatter(Document &document, Command command, QObject *parent)
    : QObject(parent)
    , m_document{&document}
    , m_command{std::move(command)}
{
    connect(document.textDocument(), &TextDocument::textChanged, this, [this]() { m_flags |= Stale; });
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this]() {
        m_process.disconnect(this);
        m_process.kill();
        // Stopped by going (SIGTERM on the host).
        m_remote.reset();
        removeHostTemp();
        fail(tr("It did not finish in %1 seconds.").arg(timeoutMs / 1000));
    });
    QString tempFile;
    // A host's is written there (runOnHost()).
    if (!m_command.tempName.isEmpty() && m_command.destination.isEmpty()) {
        m_temp = std::make_unique<QTemporaryDir>();
        tempFile = m_temp->filePath(m_command.tempName);
    }
    // Reading the whole text is the worker's: the buffer's copy shares its pieces.
    QPromise<Input> promise;
    QFuture<Input> future{promise.future()};
    QThreadPool::globalInstance()->start(
        [promise = std::move(promise), buffer = document.textDocument()->buffer(), tempFile]() mutable {
            promise.start();
            Input input{.text = buffer.toString(), .bytes = {}, .writeError = {}};
            input.bytes = input.text.toUtf8();
            if (!tempFile.isEmpty()) {
                QFile file{tempFile};
                if (!file.open(QIODevice::WriteOnly) || file.write(input.bytes) != input.bytes.size()) {
                    input.writeError = file.errorString();
                }
            }
            promise.addResult(std::move(input));
            promise.finish();
        }
    );
    future.then(this, [this](Input input) { run(std::move(input)); });
}

Formatter::~Formatter()
{
    removeHostTemp();
    m_process.disconnect(this);
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished();
    }
}

void Formatter::run(Input input)
{
    if (stale() || m_document == nullptr) {
        emit finished({});
        return;
    }
    if (!input.writeError.isEmpty()) {
        fail(input.writeError);
        return;
    }
    m_before = std::move(input.text);
    if (!m_command.destination.isEmpty()) {
        runOnHost(input.bytes);
        return;
    }
    QStringList arguments{m_command.arguments};
    if (m_temp != nullptr) {
        const QString file{m_temp->filePath(m_command.tempName)};
        std::ranges::for_each(arguments, [&file](QString &argument) { argument.replace(u"{temp}"_s, file); });
    }
    QProcessEnvironment environment{QProcessEnvironment::systemEnvironment()};
    environment.insert(u"PATH"_s, m_command.path);
    m_process.setProcessEnvironment(environment);
    m_process.setWorkingDirectory(m_command.workingDirectory);
    connect(&m_process, &QProcess::finished, this, &Formatter::processFinished);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeout.stop();
            fail(m_process.errorString());
        }
    });
    m_process.start(m_command.program, arguments);
    m_timeout.start(timeoutMs);
    if (m_temp == nullptr) {
        m_process.write(input.bytes);
    }
    m_process.closeWriteChannel();
}

void Formatter::runOnHost(const QByteArray &bytes)
{
    remote::Host *const host{remote::Hosts::shared().host(m_command.destination)};
    if (host == nullptr) {
        fail(tr("This is not a host Kode can reach."));
        return;
    }
    if (m_command.tempName.isEmpty()) {
        startOnHost(*host, m_command.arguments, bytes);
        return;
    }
    // The text to a temporary file there, in a folder of its own.
    remote::Connection *const connection{host->connection()};
    if (connection == nullptr) {
        fail(tr("The host is not connected."));
        return;
    }
    m_hostTemp = u"/tmp/kode-format-%1"_s.arg(QUuid::createUuid().toString(QUuid::Id128));
    const QString file{m_hostTemp + u'/' + m_command.tempName};
    const QPointer<Formatter> self{this};
    remote::files::write(*connection, file, bytes, std::nullopt, true, [self, file](auto written) {
        if (self == nullptr) {
            return;
        }
        remote::Host *const host{remote::Hosts::shared().host(self->m_command.destination)};
        if (!written || host == nullptr) {
            self->fail(written ? tr("This is not a host Kode can reach.") : written.error().message);
            return;
        }
        QStringList arguments{self->m_command.arguments};
        std::ranges::for_each(arguments, [&file](QString &argument) { argument.replace(u"{temp}"_s, file); });
        self->startOnHost(*host, arguments, {});
    });
    m_timeout.start(timeoutMs);
}

void Formatter::startOnHost(remote::Host &host, const QStringList &arguments, const QByteArray &bytes)
{
    m_remote =
        std::make_unique<remote::RemoteProcess>(host, m_command.program, arguments, m_command.workingDirectory, true);
    connect(m_remote.get(), &remote::RemoteProcess::output, this, [this](const QByteArray &piece) {
        m_output.append(piece);
    });
    connect(m_remote.get(), &remote::RemoteProcess::finished, this, [this]() {
        const qint64 code{m_remote->exitCode()};
        const QString errors{m_remote->errors()};
        // Not deleted from its own signal.
        m_remote.release()->deleteLater();
        removeHostTemp();
        if (code < 0) {
            m_timeout.stop();
            fail(errors.isEmpty() ? tr("It could not run on the host.") : errors);
            return;
        }
        finishWith(static_cast<qint32>(code), true, std::exchange(m_output, {}), errors.toUtf8());
    });
    if (m_command.tempName.isEmpty()) {
        m_remote->write(bytes);
    }
    m_remote->closeInput();
    m_timeout.start(timeoutMs);
}

void Formatter::removeHostTemp()
{
    const remote::Host *const host{remote::Hosts::shared().host(m_command.destination)};
    remote::Connection *const connection{host != nullptr ? host->connection() : nullptr};
    if (m_hostTemp.isEmpty() || connection == nullptr) {
        return;
    }
    connection->request(u"fs/remove"_s, {{u"path"_s, std::exchange(m_hostTemp, {})}}, [](const auto &) {});
}

void Formatter::processFinished(qint32 exitCode, QProcess::ExitStatus status)
{
    finishWith(
        exitCode,
        status == QProcess::NormalExit,
        m_process.readAllStandardOutput(),
        m_process.readAllStandardError()
    );
}

void Formatter::finishWith(qint32 exitCode, bool normal, QByteArray output, const QByteArray &errors)
{
    m_timeout.stop();
    if (stale() || m_document == nullptr) {
        emit finished({});
        return;
    }
    // On a failure stdout may hold anything (black writes the input back).
    if (!normal || exitCode != 0) {
        const QString error{firstLines(errors)};
        fail(error.isEmpty() ? tr("It ended with code %1.").arg(exitCode) : error);
        return;
    }
    if (output.isEmpty() && !m_before.isEmpty()) {
        fail(tr("It wrote nothing."));
        return;
    }
    QPromise<QList<TextDocument::Change>> promise;
    QFuture<QList<TextDocument::Change>> future{promise.future()};
    QThreadPool::globalInstance()->start([promise = std::move(promise), before = m_before, output = std::move(output)](
                                         ) mutable {
        promise.start();
        promise.addResult(textDiff(before, outputText(output)));
        promise.finish();
    });
    future.then(this, [this](const QList<TextDocument::Change> &changes) { apply(changes); });
}

void Formatter::apply(const QList<TextDocument::Change> &changes)
{
    if (stale() || m_document == nullptr) {
        emit finished({});
        return;
    }
    if (!changes.isEmpty()) {
        TextDocument *const text{m_document->textDocument()};
        text->disconnect(this);
        text->replaceEach(changes, text->place().caret);
    }
    emit finished({});
}

void Formatter::fail(const QString &error)
{
    removeHostTemp();
    // The command's problem, unless the text changed and it no longer matters.
    emit finished(stale() ? QString{} : error);
}

} // namespace kode::format
