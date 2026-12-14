#pragma once

#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/ViewRef.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QList>
#include <QObject>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

class QQmlEngine;
class QJSEngine;

namespace kode::sdk
{

class Host;
class WorkspacePrivate;

// Kode's open documents and the active window's, for plugins (QML: the
// Workspace singleton; C++: Workspace::shared()).
class KODE_SDK_EXPORT Workspace : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Most recently shown first.
    Q_PROPERTY(QList<kode::sdk::DocumentRef *> documents READ documents NOTIFY documentsChanged)
    // The document in view in the active window; null: none.
    Q_PROPERTY(kode::sdk::DocumentRef *activeDocument READ activeDocument NOTIFY activeDocumentChanged)
    // SDK 1.6: the active split's editor (its selection, edits); null: none, or not a text editor.
    Q_PROPERTY(kode::sdk::ViewRef *activeView READ activeView NOTIFY activeViewChanged)
    // The active window's folder (file:// or ssh://), empty without one.
    Q_PROPERTY(QUrl folder READ folder NOTIFY folderChanged)
    // SDK 1.17: the editor's font (Settings > Editor), for a plugin's text that should look as the editor's.
    Q_PROPERTY(QString editorFontFamily READ editorFontFamily NOTIFY editorFontChanged)
    Q_PROPERTY(qint32 editorFontSize READ editorFontSize NOTIFY editorFontChanged)
public:
    explicit Workspace(Host &host);
    ~Workspace() override;
    Workspace(const Workspace &) = delete;
    Workspace &operator=(const Workspace &) = delete;
    Workspace(Workspace &&) = delete;
    Workspace &operator=(Workspace &&) = delete;

    // The one of Kode's host; null without one.
    [[nodiscard]] static Workspace *shared() noexcept;
    [[nodiscard]] static Workspace *create(QQmlEngine *engine, QJSEngine *scriptEngine);

    [[nodiscard]] QList<DocumentRef *> documents() const;
    [[nodiscard]] DocumentRef *activeDocument() const;
    [[nodiscard]] ViewRef *activeView() const;
    [[nodiscard]] QUrl folder() const;
    [[nodiscard]] QString editorFontFamily() const;
    [[nodiscard]] qint32 editorFontSize() const;
    // The open document of `file`, or null.
    Q_INVOKABLE [[nodiscard]] kode::sdk::DocumentRef *document(const QUrl &file) const;
    // The open document Kode knows by `id`, or null (Kode's, for the views it gives).
    [[nodiscard]] DocumentRef *documentWithId(quint64 id) const;
    // Opens `file` in the active window, at line and column (0-based) when given.
    Q_INVOKABLE void open(const QUrl &file, qint32 line = -1, qint32 column = -1);
    // SDK 1.12: `file` at `line` (0-based; -1: the file only) in the active
    // split of the active window, the focus left where it is, as an editor's
    // preview tab: the document a preview opened, unedited, is closed when the
    // next one shows another (one it did not open is left alone). For
    // following what another program does (an agent's reads and edits). A
    // folder is not shown.
    Q_INVOKABLE void preview(const QUrl &file, qint32 line = -1);
    // SDK 1.6: `before` and `after`, two texts of `file`, side by side in a
    // split of the active window, read-only (Kode's DiffView): removed lines
    // on the left, added ones on the right; `titles` names each side ("Index",
    // "Working Tree"). Asked again with the same file and titles, the texts
    // are replaced.
    Q_INVOKABLE void compare(const QUrl &file, const QString &before, const QString &after, const QStringList &titles);
    // SDK 1.14: the same to review, change by change: Accept and Reject above
    // each change, Done gives back `before` with the changes accepted
    // (reviewCompleted()): writing it is the plugin's. Asked again with the
    // same file and titles, the texts are replaced and the choices start over.
    Q_INVOKABLE void review(const QUrl &file, const QString &before, const QString &after, const QStringList &titles);
    // SDK 1.16: a new untitled document holding `text`, unsaved (saving asks where), in the
    // active split; `syntax` a highlighting's name ("Markdown"), empty: none.
    Q_INVOKABLE void openNew(const QString &text, const QString &syntax = {});
    // SDK 1.6: `file`'s `text` as it was (`title`: the revision, as "a1b2c3d"), read-only in a
    // split, highlighted by the file's name; again for the same file and title: the same document.
    Q_INVOKABLE void openText(const QUrl &file, const QString &text, const QString &title);
    // SDK 1.6: `file`'s `text` with conflict markers (`<<<<<<<`, `|||||||`,
    // `=======`, `>>>>>>>`) in Kode's merge editor, in a split of the active
    // window: incoming and current side by side, each change accepted or not,
    // the result under them, editable. Complete Merge gives the result back
    // (mergeCompleted()): writing it and marking it resolved is the plugin's.
    Q_INVOKABLE void merge(const QUrl &file, const QString &text);
    // SDK 1.15: the system's notification (Notification Center), `title` over
    // `body`, even while Kode is active (whether to post is the plugin's: when
    // the user is elsewhere); `tag` names what it is about, a plugin's own
    // (its id first): a click brings Kode forward and emits
    // notificationActivated(tag). macOS asks the user the first time.
    Q_INVOKABLE void notify(const QString &title, const QString &body, const QString &tag = {});
    // SDK 1.6: `folder` in a window's sidebar, with its session: the window
    // already on it brought forward, else a new one; `here`: the active
    // window takes it instead.
    Q_INVOKABLE void openFolder(const QUrl &folder, bool here = false);
    // SDK 1.6: the windows on `folder` closed and the documents in it, the
    // unsaved ones asked about as when a window closes (the last window
    // stays, on the start page); folderClosed() tells how it ended. Before
    // the folder goes (a worktree removed).
    Q_INVOKABLE void closeFolder(const QUrl &folder);
    // SDK 1.6: the plugin moved the file or folder `from` to `to` (a
    // worktree moved): the documents open in it follow, and the windows on
    // that folder take the new one.
    Q_INVOKABLE void followMove(const QUrl &from, const QUrl &to);
    // SDK 1.10: the build folder of the project in `folder` (here or on a
    // host): its compile_commands.json for clangd and clang-tidy, its
    // CMakeCache.txt for qmlls and qmllint, their servers started again on
    // it. Empty: Kode's own choice again (the newest under the folder or its
    // build/). Kept while Kode runs.
    Q_INVOKABLE void setBuildFolder(const QUrl &folder, const QUrl &build);
    // SDK 1.10: what setBuildFolder() set for `folder`; empty: none.
    Q_INVOKABLE [[nodiscard]] QUrl buildFolder(const QUrl &folder) const;
    // SDK 1.17: the command line (for sh) of a login shell in `folder` on its
    // host, through Kode's connection to it (no second sign-in): a
    // terminal's for an ssh:// folder. Empty for a folder of this Mac (the
    // shell starts there) or a host Kode does not know.
    Q_INVOKABLE [[nodiscard]] QString shellCommand(const QUrl &folder) const;
    // SDK 1.18: another plugin's command (a manifest's, its activation's
    // too) run on `target`, the plugin activated first; false when no plugin
    // installed and on has it (the Agents' sign-in in Konsoll's terminal,
    // else in Terminal).
    Q_INVOKABLE bool runCommand(const QString &command, const QUrl &target = {});
    // SDK 1.19: what the editor's tools (language servers) for the project in
    // `folder` run through: `prefix`, a program and its arguments, the tool's
    // own appended (a build environment's wrap(): a container). A tool found
    // there (`command -v`) runs through it, else as before. Empty: none.
    // Kept while Kode runs.
    Q_INVOKABLE void setToolCommand(const QUrl &folder, const QStringList &prefix);

signals:
    void documentsChanged();
    void activeDocumentChanged();
    void activeViewChanged();
    void folderChanged();
    void documentOpened(kode::sdk::DocumentRef *document);
    // Before it goes.
    void documentClosed(kode::sdk::DocumentRef *document);
    void documentSaved(kode::sdk::DocumentRef *document);
    // closeFolder()'s end: `closed` false when the user cancelled.
    void folderClosed(const QUrl &folder, bool closed);
    // SDK 1.6: the merge editor's Complete Merge for `file`: `text` is the result.
    void mergeCompleted(const QUrl &file, const QString &text);
    // SDK 1.14: review()'s Done for `file`: `text` is `before` with the
    // changes accepted; `rejected`, the changes left out, by line.
    void reviewCompleted(const QUrl &file, const QString &text, const QList<kode::sdk::LineChange> &rejected);
    // SDK 1.15: a notify() of `tag` clicked.
    void notificationActivated(const QString &tag);
    // SDK 1.10: setBuildFolder() changed `folder`'s.
    void buildFolderChanged(const QUrl &folder);
    // SDK 1.17.
    void editorFontChanged();

private:
    std::unique_ptr<WorkspacePrivate> d;
};

} // namespace kode::sdk
