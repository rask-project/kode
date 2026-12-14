#pragma once

#include "remote/Files.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace kode
{

class Document;

namespace remote
{
class Connection;
class Host;
} // namespace remote

namespace lsp
{

class LanguageServer;

// The language servers the open documents talk to: for each document whose
// syntax has one (clangd for C and C++, pyright for Python…), the server
// found on the user's PATH (the login shell's: an app opened from the
// Finder gets a short one), one per program and root folder (the nearest
// with a .git, else the file's), started for the first document that needs
// it. Tells it about the document's text (opened, each edit, closed) and
// gives the document the diagnostics it publishes.
class LanguageServers : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by OpenDocuments")
    // Settings (Preferences' copy, bound by the app): off, folders searched
    // before the shell's PATH, clangd's threads (-j).
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QStringList searchFolders READ searchFolders WRITE setSearchFolders NOTIFY settingsChanged)
    Q_PROPERTY(qint32 clangdThreads READ clangdThreads WRITE setClangdThreads NOTIFY settingsChanged)
    // For each group of languages: {languages, servers (the names looked
    // for), path (the one found; empty: none), install (a command that
    // installs one)}.
    Q_PROPERTY(QVariantList servers READ servers NOTIFY serversChanged)
    // The user's own servers, before the built-in ones: each {syntax
    // (KSyntaxHighlighting's name), command, languageId (empty: the syntax
    // in lower case)}.
    Q_PROPERTY(QVariantList customServers READ customServers WRITE setCustomServers NOTIFY settingsChanged)
    // customServers with each one's `path` found (empty: none).
    Q_PROPERTY(QVariantList custom READ custom NOTIFY serversChanged)
    // The servers the plugins contribute (their manifests, docs/PLUGINS.md section 6),
    // taken after the user's: each {syntax, command, languageId} with `path` found.
    Q_PROPERTY(QVariantList pluginServers READ pluginServers NOTIFY serversChanged)
    // The login shell's PATH, searched after `searchFolders`.
    Q_PROPERTY(QStringList shellPath READ shellPath NOTIFY serversChanged)
    // Each host's folders searched before its login shell's PATH: {destination: [folder…]}.
    Q_PROPERTY(QVariantMap hostFolders READ hostFolders WRITE setHostFolders NOTIFY settingsChanged)
    // What detectOnHost() found last, on `hostServersDestination`: `servers`'
    // shape, `install` for that host (its distribution's package manager, by
    // its /etc/os-release: `hostDistro`); `hostPath`: its login shell's PATH.
    Q_PROPERTY(QString hostServersDestination READ hostServersDestination NOTIFY hostServersChanged)
    Q_PROPERTY(QVariantList hostServers READ hostServers NOTIFY hostServersChanged)
    Q_PROPERTY(QStringList hostPath READ hostPath NOTIFY hostServersChanged)
    // "Debian/Ubuntu (apt)"…, or "macOS (Homebrew)"; empty when not told.
    Q_PROPERTY(QString hostDistro READ hostDistro NOTIFY hostServersChanged)
    Q_PROPERTY(bool detectingOnHost READ detectingOnHost NOTIFY hostServersChanged)
public:
    explicit LanguageServers(QObject *parent = nullptr);
    ~LanguageServers() override;
    Q_DISABLE_COPY_MOVE(LanguageServers)

    // Follows `document` until remove().
    void add(Document *document);
    void remove(const Document *document);

    [[nodiscard]] bool enabled() const noexcept { return (m_flags & Enabled) != 0U; }
    void setEnabled(bool enabled);
    [[nodiscard]] QStringList searchFolders() const { return m_searchFolders; }
    void setSearchFolders(const QStringList &folders);
    [[nodiscard]] qint32 clangdThreads() const noexcept { return m_clangdThreads; }
    void setClangdThreads(qint32 threads);
    [[nodiscard]] QVariantList servers() const { return m_found; }
    [[nodiscard]] QStringList shellPath() const;
    // The login shell's PATH has been read (shellPathRead()): read as Kode opens.
    [[nodiscard]] bool shellPathKnown() const noexcept { return !m_shellPath.isEmpty(); }
    // Where servers (and formatters) are looked for, in order: searchFolders, then the shell's PATH.
    [[nodiscard]] QStringList searchPath() const;
    [[nodiscard]] QVariantList customServers() const { return m_customServers; }
    void setCustomServers(const QVariantList &servers);
    [[nodiscard]] QVariantList custom() const { return m_customFound; }
    // The plugins' contributed servers (PluginHost pushes them as the manifests change).
    void setPluginServers(const QVariantList &servers);
    [[nodiscard]] QVariantList pluginServers() const { return m_pluginFound; }
    [[nodiscard]] QVariantMap hostFolders() const { return m_hostFolders; }
    void setHostFolders(const QVariantMap &folders);
    [[nodiscard]] QString hostServersDestination() const { return m_hostServersDestination; }
    [[nodiscard]] QVariantList hostServers() const { return m_hostServers; }
    [[nodiscard]] QStringList hostPath() const { return m_hostPath; }
    [[nodiscard]] QString hostDistro() const { return m_hostDistro; }
    [[nodiscard]] bool detectingOnHost() const noexcept { return (m_flags & DetectingOnHost) != 0U; }
    // Reads the shell's PATH again (a server installed since), then looks for the servers.
    Q_INVOKABLE void detect();
    // Looks for each language's server on `destination` (connecting to it).
    Q_INVOKABLE void detectOnHost(const QString &destination);
    // Puts the `index`th group's install command on the clipboard.
    Q_INVOKABLE static void copyInstallCommand(qint32 index);
    // hostServers' `install` of row `index`, to paste in the host's terminal.
    Q_INVOKABLE void copyHostInstallCommand(qint32 index) const;

    // Where the symbol at `position` is defined; locationsFound() with the
    // ticket returned (0: no server to ask).
    qint32 findDefinition(const Document *document, qsizetype position);
    // Where the symbol at `position` is used, its declaration included;
    // referencesFound() with the ticket; 0: no server to ask.
    qint32 findReferences(const Document *document, qsizetype position);
    // A place in a local file, 0-based (columns in UTF-16 units).
    struct Place {
        QUrl file;
        qint64 line{0};
        qint64 column{0};
    };
    // Asks `method` (with `extra` in its params) at each of `places` of the
    // server for `syntax` at the first one's root, the files it does not
    // have open opened on it meanwhile: placesAnswered() with the ticket,
    // each place's locations in order (empty: none, or no answer in 10 s);
    // 0: no server.
    qint32
    requestAt(const QString &syntax, const QString &method, const QList<Place> &places, const QJsonObject &extra = {});
    // The header of a source or the other way round: beside it, else as
    // clangd knows it; locationsFound() with the ticket (an empty list: none).
    qint32 switchHeaderSource(const Document *document);
    // Completions at `position` (after typing `trigger`, if any):
    // completionsFound() with the ticket returned (0: no server offers them).
    qint32 requestCompletion(const Document *document, qsizetype position, const QString &trigger);
    // The code actions (quick fixes, refactorings) for characters
    // [start, end) of `document`: codeActionsFound() with the ticket
    // returned (0: no server to ask).
    qint32 requestCodeActions(const Document *document, qsizetype start, qsizetype end);
    // Makes the `index`th action of the last ones found (`ticket`'s).
    void applyCodeAction(qint32 ticket, qint32 index);
    // Every quick fix and "fix all" the server offers for `document`'s
    // problems (one request over all of it): `done` with the document's URI
    // as the server knows it and the actions, none when the text changed
    // meanwhile. false: no server to ask.
    bool requestFixes(const Document *document, std::function<void(const QUrl &, const QJsonArray &)> done);
    // A WorkspaceEdit from `document`'s server: each file opened if needed,
    // one undo step per file.
    void applyEditFor(const Document *document, const QJsonObject &edit);
    // A Command (`command`, `arguments`) run by `document`'s server; the edit it
    // asks for comes back as workspace/applyEdit.
    void executeCommandFor(const Document *document, const QJsonObject &command);
    // Formats `document` by its server: characters [start, end) where it
    // formats a range, else all of it; `done` with an error (empty: made, or
    // dropped: after an edit, or no longer `wanted`). false: no server that formats it.
    bool format(
        Document *document,
        qsizetype start,
        qsizetype end,
        std::function<bool()> wanted,
        std::function<void(QString error)> done
    );
    // How a document is opened for an edit to a file not open yet.
    void setOpener(std::function<Document *(const QUrl &)> opener) { m_opener = std::move(opener); }
    // What typed asks `document`'s server for completions besides a word.
    [[nodiscard]] QStringList completionTriggers(const Document *document) const;
    // The build folder of the project in `folder` (file:// or ssh://), a
    // plugin's choice (Workspace.setBuildFolder()): clangd's compilation
    // database and qmlls's -b, their servers on it started again (also when
    // set again: after configuring); empty: the newest found, as before.
    void setBuildFolder(const QUrl &folder, const QUrl &build);
    [[nodiscard]] QUrl buildFolder(const QUrl &folder) const;
    // The path, on its machine, of the build folder set for the project at
    // `root` (a folder set at it, above it or under it; the deepest); empty: none.
    [[nodiscard]] QString buildFolderFor(const QUrl &root) const;
    // What the servers of the project in `folder` (here) run through, a
    // plugin's (Workspace.setToolCommand(): its container); a server found
    // there (`command -v`, asked once) runs through it, else here. Their
    // servers started again; empty: none.
    void setToolCommand(const QUrl &folder, const QStringList &prefix);

signals:
    void settingsChanged();
    void shellPathRead();
    void serversChanged();
    void hostServersChanged();
    // Each {file, line, column (-1, 0: no place), label}.
    void locationsFound(qint32 ticket, const QVariantList &locations);
    void referencesFound(qint32 ticket, const QVariantList &locations);
    void placesAnswered(qint32 ticket, const QList<QVariantList> &answers);
    // The actions' titles, in order.
    void codeActionsFound(qint32 ticket, const QStringList &titles);
    // The protocol's CompletionItems; `incomplete`: typing more needs asking again.
    void completionsFound(qint32 ticket, const QJsonArray &items, bool incomplete);
    void buildFolderChanged(const QUrl &folder);

private:
    static constexpr quint64 Enabled{1U << 0U};
    static constexpr quint64 DetectingOnHost{1U << 1U};

    // A document followed, and the server that knows it (null: none).
    struct Entry {
        QPointer<Document> document;
        QUrl uri;
        // What the server is doing with it (clangd's file status).
        QString fileState;
        QString languageId;
        // Its last semantic tokens as the server sent them, and their id
        // (for asking only what changed since).
        QList<quint32> semanticData;
        QString semanticResultId;
        // The diagnostics as the server published them, for asking its fixes.
        QJsonArray diagnostics;
        const LanguageServer *server{nullptr};
        qint64 version{0};
    };

    // Opening a file changes its text, name and syntax in turn: it is opened
    // on a server once they settle.
    void scheduleBind(const Document *document);
    void bindScheduled();
    // Its semantic tokens, asked once edits pause.
    void scheduleSemantic(const Document *document);
    void semanticScheduled();
    void requestSemantic(Entry &entry);
    void semanticTokensFound(const Document *document, qint64 version, const QJsonValue &result);
    // Opens the document on the server for it, if any, after closing it where it was.
    void bind(Entry &entry);
    // A document on a host: its server found there (process/which) and its
    // root (the nearest folder with a .git), then started there.
    void bindRemote(Entry &entry);
    // The folders searched first on `destination`: the user's, then Qt's of the distributions.
    [[nodiscard]] QStringList foldersOn(const QString &destination) const;
    // After process/which on `destination`: its /etc/os-release, on Linux.
    void readOsRelease(const QString &destination, const QJsonObject &found);
    // `osRelease`: the host's /etc/os-release (none on macOS).
    void hostServersFound(const QString &destination, const QJsonObject &result, QByteArrayView osRelease);
    void startRemote(
        const Document *document,
        const QString &destination,
        const QJsonObject &found,
        const QStringList &gits
    );
    // A server to start on a host once its build folder is known (clangd's
    // compilation database, qmlls's -b): the newest under the root or
    // root/build holding `name`, as here.
    struct RemoteLaunch {
        QPointer<const Document> document;
        QString program;
        QStringList arguments;
        QUrl root;
        QString languageId;
        QString name;
        // qmlls (else clangd), as a whole word: no padding.
        qint64 qmlls{0};
    };
    void findRemoteBuild(remote::Connection &link, const RemoteLaunch &launch);
    void listedRemoteRoot(remote::Connection &link, const RemoteLaunch &launch, const QList<remote::files::Entry> &top);
    void remoteBuildFound(const RemoteLaunch &launch, const QList<remote::files::Entry> &entries);
    // `beside`: the database beside the root or in root/build, found by clangd itself.
    void launchWithBuild(const RemoteLaunch &launch, const QString &build, bool beside);
    void launchRemote(
        const Document *document,
        const QString &program,
        const QStringList &arguments,
        const QJsonObject &options,
        const QUrl &root,
        const QString &languageId
    );
    void unbind(Entry &entry);
    // Tells the document its server and what it is busy with.
    void showStatus(const Entry &entry);
    void fileStatusChanged(const LanguageServer *server, const QUrl &uri, const QString &state);
    void activityChanged(const LanguageServer *server);
    void documentEdited(const Document *document, qsizetype position, const QString &removed, const QString &inserted);
    void documentReset(const Document *document);
    void diagnosticsPublished(const LanguageServer *server, const QUrl &uri, qint64 version, const QJsonArray &list);
    void serverFinished(const LanguageServer *server);
    // Started when there is none yet for the program, its arguments and the
    // root (on `host`, when given).
    [[nodiscard]] LanguageServer *server(
        const QString &program,
        const QStringList &arguments,
        const QJsonObject &options,
        const QUrl &root,
        remote::Host *host = nullptr,
        const QStringList &launcher = {}
    );
    // A folder's tool command and the programs looked up through it.
    struct ToolCommand {
        QStringList prefix;
        // By name, the path there; empty: not there (run here).
        QHash<QString, QString> found;
        // Names to look up; those of the lookup running.
        QStringList wanted;
        QStringList asked;
        std::unique_ptr<QProcess> lookup;
    };
    // How a server of `program` for `root` runs: `launched` its path in the
    // tool command, the command returned (empty: here). None: being looked
    // up (the documents are bound again when it is known).
    [[nodiscard]] std::optional<QStringList> launcherFor(const QUrl &root, const QString &program, QString &launched);
    void lookUpTools(const QString &folder);
    void toolsLookedUp(const QString &folder);
    // The servers of projects related to `folder` stopped, their documents opened again (`all`: not
    // only those reading a build folder).
    void restartServers(const QUrl &folder, bool all);
    // The server `server` points to, to talk to it.
    [[nodiscard]] LanguageServer *find(const LanguageServer *server) const;
    void readShellPath();
    // The server to start for `syntax`: the program, its arguments and the protocol's language id.
    struct Choice {
        QString path;
        QStringList arguments;
        QString languageId;
    };
    [[nodiscard]] std::optional<Choice> serverFor(const QString &syntax) const;
    // Makes a WorkspaceEdit's text edits (files not open are opened), each
    // document's as one undo step.
    // `destination`: the host of the server that sent it (its file:// URIs are there).
    void applyEdit(const QJsonObject &edit, const QString &destination = {});
    // A file's TextEdits, as one undo step (overlapping ones dropped).
    static void applyTextEdits(Document &document, const QJsonArray &edits);
    // Stops the servers and opens the documents again with the settings.
    void restart();
    // requestAt()'s answers so far, and the files it opened.
    struct Asking {
        QList<QVariantList> answers;
        QList<QUrl> opened;
        const LanguageServer *server{nullptr};
        qsizetype left{0};
    };
    void answered(qint32 ticket, qsizetype index, QVariantList found);
    void finishAsking(qint32 ticket);

    std::vector<std::unique_ptr<LanguageServer>> m_servers;
    QHash<const Document *, Entry> m_entries;
    QHash<qint32, Asking> m_asking;
    // setBuildFolder()'s, by folder.
    QHash<QUrl, QUrl> m_buildFolders;
    // setToolCommand()'s, by folder (its URL's text).
    std::map<QString, ToolCommand> m_toolCommands;
    QSet<const Document *> m_toBind;
    QProcess m_shell;
    QTimer m_bindTimer;
    QTimer m_semanticTimer;
    QSet<const Document *> m_semanticPending;
    QTimer m_shellTimeout;
    QStringList m_searchFolders;
    QVariantList m_found;
    QVariantList m_customServers;
    QVariantList m_customFound;
    QVariantList m_pluginServers;
    QVariantList m_pluginFound;
    QVariantMap m_hostFolders;
    QVariantList m_hostServers;
    QStringList m_hostPath;
    QString m_hostServersDestination;
    QString m_hostDistro;
    // The login shell's PATH; empty until it is known.
    QString m_shellPath;
    std::function<Document *(const QUrl &)> m_opener;
    // The code actions found last, and the server that offered them.
    void actionsFound(qint64 ticket, const LanguageServer *server, QJsonArray actions);

    QJsonArray m_actions;
    // Where the actions are offered (the linter's fixes are made there).
    QPointer<Document> m_actionsDocument;
    const LanguageServer *m_actionsServer{nullptr};
    qint64 m_actionsTicket{0};
    quint64 m_flags{Enabled};
    qint32 m_clangdThreads{1};
    qint32 m_lastTicket{0};
};

} // namespace lsp
} // namespace kode
