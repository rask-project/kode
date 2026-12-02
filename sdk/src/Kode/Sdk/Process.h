#pragma once

#include <Kode/Sdk/kodesdk_export.h>

#include <QByteArray>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

namespace kode::sdk
{

// What runs a Process: Kode's (Host::startProcess()).
class KODE_SDK_EXPORT ProcessRun
{
public:
    ProcessRun() = default;
    virtual ~ProcessRun();
    ProcessRun(const ProcessRun &) = delete;
    ProcessRun &operator=(const ProcessRun &) = delete;
    ProcessRun(ProcessRun &&) = delete;
    ProcessRun &operator=(ProcessRun &&) = delete;

    virtual void write(QByteArrayView bytes) = 0;
    virtual void closeWrite() = 0;
    virtual void terminate() = 0;
};

// A program run where a folder is (docs/PLUGINS.md, `Process`; SDK 1.5): on
// this Mac for a file:// folder (none: the home folder), found in Kode's
// search path (Settings > Language Servers, then the login shell's PATH); on
// the folder's host for an ssh:// one, through its agent, found on its login
// shell's PATH. Its stdout read as bytes or lines (readyRead()); its stderr
// kept, its last 64 KB (on a host: its end, once it exited). Destroying it
// stops the program.
class KODE_SDK_EXPORT Process : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(QString program READ program WRITE setProgram NOTIFY programChanged)
    Q_PROPERTY(QStringList arguments READ arguments WRITE setArguments NOTIFY argumentsChanged)
    // Added to Kode's environment; this Mac's programs only.
    Q_PROPERTY(QVariantMap environment READ environment WRITE setEnvironment NOTIFY environmentChanged)
    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
    // Once finished: how it exited, -1 when it did not (it could not start, it crashed, it was stopped).
    Q_PROPERTY(qint32 exitCode READ exitCode NOTIFY finished)
    // Once finished: why it did not run or end by itself; empty: it did.
    Q_PROPERTY(QString error READ error NOTIFY finished)
public:
    explicit Process(QObject *parent = nullptr);
    ~Process() override;
    Process(const Process &) = delete;
    Process &operator=(const Process &) = delete;
    Process(Process &&) = delete;
    Process &operator=(Process &&) = delete;

    [[nodiscard]] QUrl folder() const { return m_folder; }
    void setFolder(const QUrl &folder);
    [[nodiscard]] QString program() const { return m_program; }
    void setProgram(const QString &program);
    [[nodiscard]] QStringList arguments() const { return m_arguments; }
    void setArguments(const QStringList &arguments);
    [[nodiscard]] QVariantMap environment() const { return m_environment; }
    void setEnvironment(const QVariantMap &environment);
    [[nodiscard]] bool isRunning() const noexcept { return (m_flags & Running) != 0U; }
    [[nodiscard]] qint32 exitCode() const noexcept { return m_exitCode; }
    [[nodiscard]] QString error() const { return m_error; }

    // Runs it (again: the one running stopped first); its output so far dropped.
    Q_INVOKABLE void start();
    void write(QByteArrayView bytes);
    // Its stdin ends.
    Q_INVOKABLE void closeWrite();
    // Stops it (SIGTERM): finished() follows.
    Q_INVOKABLE void terminate();

    // Its stdout that arrived and was not read yet.
    [[nodiscard]] QByteArray readAll();
    [[nodiscard]] bool canReadLine() const;
    // The next line, without its line break; empty when none is whole yet.
    [[nodiscard]] QByteArray readLine();
    // Its stderr kept.
    [[nodiscard]] QByteArray standardError() const { return m_errors; }

    // QML: as write(), readAll(), readLine() and standardError(), as UTF-8 text.
    Q_INVOKABLE void writeText(const QString &text);
    Q_INVOKABLE QString text();
    Q_INVOKABLE QString line();
    Q_INVOKABLE bool hasLine() const { return canReadLine(); }
    Q_INVOKABLE QString errorText() const;

    // Kode's (its ProcessRun's): what the program did.
    void runStarted();
    void runOutput(QByteArrayView bytes);
    void runErrors(QByteArrayView bytes);
    void runFinished(qint32 exitCode, const QString &error);

signals:
    void folderChanged();
    void programChanged();
    void argumentsChanged();
    void environmentChanged();
    void runningChanged();
    void started();
    void readyRead();
    void finished();

private:
    static constexpr quint32 Running{1U};

    void setRunning(bool running);

    std::unique_ptr<ProcessRun> m_run;
    QUrl m_folder;
    QString m_program;
    QStringList m_arguments;
    QVariantMap m_environment;
    QByteArray m_output;
    QByteArray m_errors;
    QString m_error;
    quint32 m_flags{0};
    qint32 m_exitCode{-1};
};

} // namespace kode::sdk
