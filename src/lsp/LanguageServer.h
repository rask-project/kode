#pragma once

#include "Protocol.h"
#include "remote/RemoteProcess.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonValue>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QUrl>

#include <functional>

namespace kode::lsp
{

// One language server: its process, talked to over stdin/stdout. Messages
// sent before it answered `initialize` wait; requests get their result
// through a handler. Requests from the server get an empty answer (Kode
// offers nothing it would ask for).
class LanguageServer : public QObject
{
    Q_OBJECT
public:
    using Handler = std::function<void(const QJsonValue &result)>;

    // `program` with `arguments` (and `path` as PATH) for the folder `root`;
    // `options` are its initializationOptions. Through `launcher` when given
    // (a folder's tool command: a container), its stderr dropped there.
    LanguageServer(
        const QString &program,
        const QStringList &arguments,
        const QJsonObject &options,
        const QString &path,
        const QUrl &root,
        const QStringList &launcher = {}
    );
    // The same, on a host (docs/REMOTE.md): `program` found there, `root`
    // its folder there as a file:// URL (what the server sees).
    LanguageServer(
        remote::Host &host,
        const QString &program,
        const QStringList &arguments,
        const QJsonObject &options,
        const QUrl &root
    );
    ~LanguageServer() override;
    Q_DISABLE_COPY_MOVE(LanguageServer)

    [[nodiscard]] QString program() const { return m_program; }
    [[nodiscard]] QStringList arguments() const { return m_arguments; }
    // What it runs through; empty: nothing.
    [[nodiscard]] QStringList launcher() const { return m_launcher; }
    // The host it runs on; empty on this Mac.
    [[nodiscard]] QString destination() const { return m_remote != nullptr ? m_remote->destination() : QString{}; }
    [[nodiscard]] QUrl root() const { return m_root; }
    // Edits go as ranges (else the whole text each time).
    [[nodiscard]] bool incrementalSync() const noexcept { return m_sync == IncrementalSync; }
    // It offers completion; what typed starts it besides a word (".", "->"…).
    [[nodiscard]] bool completes() const noexcept { return (m_flags & Completes) != 0U; }
    [[nodiscard]] QStringList completionTriggers() const { return m_completionTriggers; }
    // It formats a document, and a range of one.
    [[nodiscard]] bool formats() const noexcept { return (m_flags & Formats) != 0U; }
    [[nodiscard]] bool formatsRange() const noexcept { return (m_flags & FormatsRange) != 0U; }
    // It styles names (semantic tokens), sending only what changed when `delta`.
    [[nodiscard]] bool semanticTokens() const noexcept { return (m_flags & SemanticTokens) != 0U; }
    [[nodiscard]] bool semanticDelta() const noexcept { return (m_flags & SemanticDelta) != 0U; }
    // Its legend: the names of the token types and modifiers it numbers.
    [[nodiscard]] const QStringList &tokenTypes() const noexcept { return m_tokenTypes; }
    [[nodiscard]] const QStringList &tokenModifiers() const noexcept { return m_tokenModifiers; }
    // What it is busy with, the latest work it reported ("Indexing 12/120
    // (10%)"); empty when idle.
    [[nodiscard]] QString activity() const;

    void notify(const QString &method, const QJsonValue &params);
    void request(const QString &method, const QJsonValue &params, Handler handler);

signals:
    // textDocument/publishDiagnostics: for `version` of `uri` (-1: any).
    void diagnosticsPublished(const QUrl &uri, qint64 version, const QJsonArray &diagnostics);
    // clangd's textDocument/clangd.fileStatus: what it is doing with `uri` ("idle" when done).
    void fileStatusChanged(const QUrl &uri, const QString &state);
    void activityChanged();
    // workspace/applyEdit: the server's WorkspaceEdit to make (a command's).
    void editRequested(const QJsonObject &edit);
    // workspace/semanticTokens/refresh: every document's tokens are stale.
    void semanticTokensRefresh();
    // The process ended or could not start.
    void finished();

private:
    static constexpr qint64 FullSync{1};
    static constexpr qint64 IncrementalSync{2};
    static constexpr quint64 Initialized{1U << 0U};
    static constexpr quint64 Completes{1U << 1U};
    static constexpr quint64 SemanticTokens{1U << 2U};
    static constexpr quint64 SemanticDelta{1U << 3U};
    static constexpr quint64 Formats{1U << 4U};
    static constexpr quint64 FormatsRange{1U << 5U};

    // Work in progress ($/progress), by token.
    struct Progress {
        QString token;
        QString title;
        QString message;
        qint64 percentage{-1};
    };

    void initialize(const QJsonObject &options);
    void progress(const QJsonObject &params);
    void send(const QJsonObject &message);
    void write(const QJsonObject &message);
    void readOutput();
    void received(const QByteArray &bytes);
    void handle(const QJsonObject &message);
    void answer(const QJsonObject &request);

    QProcess m_process;
    std::unique_ptr<remote::RemoteProcess> m_remote;
    QString m_program;
    QStringList m_arguments;
    QStringList m_launcher;
    MessageReader m_reader;
    QHash<qint64, Handler> m_pending;
    // Held until the server is initialized.
    QList<QJsonObject> m_queued;
    QList<Progress> m_progress;
    QStringList m_completionTriggers;
    QStringList m_tokenTypes;
    QStringList m_tokenModifiers;
    QUrl m_root;
    qint64 m_nextId{1};
    qint64 m_sync{FullSync};
    quint64 m_flags{0U};
};

} // namespace kode::lsp
