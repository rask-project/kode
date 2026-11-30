#pragma once

#include "TextDocument.h"
#include "remote/RemoteProcess.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>

#include <memory>

namespace kode
{

class Document;

namespace format
{

// A formatter's command for one document, its placeholders resolved but
// `{temp}`.
struct Command {
    QString program;
    QStringList arguments;
    QString workingDirectory;
    // The PATH it gets (a script's interpreter is looked for there).
    QString path;
    // Not empty: the text goes to a temporary file of this name, `{temp}`
    // in the arguments, instead of stdin.
    QString tempName;
    // Not empty: run on this host (its agent), `program` and the folder there.
    QString destination;
};

// Formats a document once: its text to the command, the command's output
// back as the edits that make it (one undo step). Dropped when the text
// changes meanwhile.
class Formatter : public QObject
{
    Q_OBJECT
public:
    Formatter(Document &document, Command command, QObject *parent = nullptr);
    ~Formatter() override;
    Q_DISABLE_COPY_MOVE(Formatter)

    [[nodiscard]] const Document *document() const { return m_document.data(); }

signals:
    // `error` empty when it formatted, or when the result was dropped.
    void finished(const QString &error);

private:
    static constexpr quint64 Stale{1U << 0U};

    // The text as it was asked, and its bytes for the command.
    struct Input {
        QString text;
        QByteArray bytes;
        QString writeError;
    };

    void run(Input input);
    void runOnHost(const QByteArray &bytes);
    void startOnHost(remote::Host &host, const QStringList &arguments, const QByteArray &bytes);
    // The host's temporary folder (`{temp}`'s), gone.
    void removeHostTemp();
    void processFinished(qint32 exitCode, QProcess::ExitStatus status);
    void finishWith(qint32 exitCode, bool normal, QByteArray output, const QByteArray &errors);
    void apply(const QList<TextDocument::Change> &changes);
    void fail(const QString &error);
    [[nodiscard]] bool stale() const noexcept { return (m_flags & Stale) != 0U; }

    QProcess m_process;
    QTimer m_timeout;
    QPointer<Document> m_document;
    std::unique_ptr<QTemporaryDir> m_temp;
    std::unique_ptr<remote::RemoteProcess> m_remote;
    Command m_command;
    QString m_before;
    // `{temp}`'s folder on the host.
    QString m_hostTemp;
    // What the host's process wrote so far.
    QByteArray m_output;
    quint64 m_flags{0U};
};

} // namespace format
} // namespace kode
