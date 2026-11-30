#pragma once

#include "Connection.h"
#include "Host.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

namespace kode::remote
{

// A program running on a host (the agent's process/spawn): what is written
// goes to its stdin, its stdout arrives in output(); finished() once it
// exited (exitCode(), and errors() when kept) and its stdout ended, or the
// connection goes. Writes
// before it started wait. Stopped (SIGTERM) when this goes.
class RemoteProcess : public QObject
{
    Q_OBJECT
public:
    // `program` (a path on the host, or a name on its PATH) in `folder` there;
    // `keepErrors`: the end of its stderr comes back with its exit.
    RemoteProcess(
        Host &host,
        const QString &program,
        const QStringList &arguments,
        const QString &folder,
        bool keepErrors = false
    );
    ~RemoteProcess() override;
    Q_DISABLE_COPY_MOVE(RemoteProcess)

    [[nodiscard]] QString destination() const { return m_destination; }
    // How it exited; -1 when it did not (it could not start, the connection went).
    [[nodiscard]] qint64 exitCode() const noexcept { return m_exitCode; }
    // The end of its stderr (keepErrors), or why it could not start.
    [[nodiscard]] QString errors() const { return m_errors; }
    void write(QByteArrayView bytes);
    // Its stdin ends.
    void closeInput();

signals:
    void output(const QByteArray &bytes);
    void finished();

private:
    void started(Connection &connection, const Connection::Result &result);
    void stop();
    // Exited, or its stdout ended: finished once both did.
    void ended(quint64 part);

    QPointer<Connection> m_connection;
    QString m_destination;
    QString m_errors;
    // Written before it started.
    QByteArray m_queued;
    qint64 m_id{0};
    qint64 m_exitCode{-1};
    quint64 m_stdin{0U};
    // Its stdin ended, or it is done (a whole word: no padding).
    quint64 m_flags{0U};
};

} // namespace kode::remote
