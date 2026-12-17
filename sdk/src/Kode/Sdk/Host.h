#pragma once

#include <Kode/Sdk/Types.h>
#include <Kode/Sdk/kodesdk_export.h>

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QUrl>
#include <QVariant>

#include <expected>
#include <functional>
#include <memory>

namespace kode::sdk
{

class Command;
class Notification;
class Process;
class ProcessRun;
class ViewRef;
class Workspace;

// What plugins may ask of Kode, implemented by Kode itself (one per
// process) and reached only through the SDK's types: plugins never use it.
// Not part of the SDK's compatibility: Kode and the SDK ship together.
// Documents are named by ids, never by Kode's objects; a closed document's
// id answers nothing.
class KODE_SDK_EXPORT Host : public QObject
{
    Q_OBJECT
public:
    struct DocumentState {
        static constexpr quint64 Modified{1U};
        static constexpr quint64 Loading{2U};

        QUrl url;
        QString name;
        QString syntax;
        quint64 flags{0};
    };

    // A plugin as its own code sees it; an empty id: none.
    struct PluginInfo {
        QString id;
        QString name;
        QString version;
        QUrl folder;
    };

    using BytesRead = std::function<void(std::expected<QByteArray, QString>)>;
    using Written = std::function<void(std::expected<void, QString>)>;
    using Stated = std::function<void(std::expected<FileEntry, QString>)>;
    using Listed = std::function<void(std::expected<QList<FileEntry>, QString>)>;

    explicit Host(QObject *parent = nullptr);
    ~Host() override;
    Host(const Host &) = delete;
    Host &operator=(const Host &) = delete;
    Host(Host &&) = delete;
    Host &operator=(Host &&) = delete;

    // The host Kode made, or null (a plugin's own test).
    [[nodiscard]] static Host *instance() noexcept;
    [[nodiscard]] Workspace &workspace() const noexcept { return *m_workspace; }
    // The notification the status bars show: the last one posted that is active; null: none.
    [[nodiscard]] Notification *notification() const;
    // A Notification's: changed (shown on top while active), or gone.
    void post(Notification &notification);
    void withdraw(Notification &notification);

    // Open documents, most recently shown first.
    [[nodiscard]] virtual QList<quint64> documents() const = 0;
    // The active window's document in view; 0: none.
    [[nodiscard]] virtual quint64 activeDocument() const = 0;
    // The active window's active split's editor; null: none (SDK 1.6).
    [[nodiscard]] virtual ViewRef *activeView() const = 0;
    // The active window's folder (file:// or ssh://), empty without one.
    [[nodiscard]] virtual QUrl activeFolder() const = 0;
    [[nodiscard]] virtual DocumentState documentState(quint64 id) const = 0;
    [[nodiscard]] virtual qint64 length(quint64 id) const = 0;
    [[nodiscard]] virtual qint64 lineCount(quint64 id) const = 0;
    [[nodiscard]] virtual QString text(quint64 id, qint64 position, qint64 count) const = 0;
    [[nodiscard]] virtual QString line(quint64 id, qint64 line) const = 0;
    [[nodiscard]] virtual qint64 lineAt(quint64 id, qint64 position) const = 0;
    [[nodiscard]] virtual qint64 lineStart(quint64 id, qint64 line) const = 0;
    // `edits` by position, apart: one undo step; false (nothing made) otherwise.
    virtual bool applyEdits(quint64 id, const QList<Edit> &edits) = 0;
    virtual bool save(quint64 id) = 0;
    // A document's decorations (DocumentRef's, SDK 1.6).
    virtual void setMarks(quint64 id, const QList<LineMark> &marks, QObject *tip) = 0;
    virtual void setLabels(
        quint64 id,
        const QList<LineLabel> &labels,
        const QList<LabelRun> &runs,
        qint64 editedLabel,
        QObject *tip
    ) = 0;
    virtual void setBands(quint64 id, const QList<LineBand> &bands) = 0;
    virtual void setActions(quint64 id, const QList<LineAction> &actions) = 0;
    [[nodiscard]] virtual bool labelColumn(quint64 id) const = 0;
    virtual void setLabelColumn(quint64 id, bool shown) = 0;
    // In the active window (a new one without); line and column 0-based, -1: the file only.
    virtual void open(const QUrl &file, qint32 line, qint32 column) = 0;
    // Workspace's preview() (SDK 1.12); a host without previews opens it.
    virtual void preview(const QUrl &file, qint32 line) { open(file, line, -1); }
    // `before` and `after` of `file` side by side in the active window (`titles`: each side's).
    virtual void compare(const QUrl &file, const QString &before, const QString &after, const QStringList &titles) = 0;
    // The same to review, change by change; reviewCompleted() then (Workspace's, SDK 1.14). A host
    // without reviews compares.
    virtual void review(const QUrl &file, const QString &before, const QString &after, const QStringList &titles)
    {
        compare(file, before, after, titles);
    }
    virtual void openText(const QUrl &file, const QString &text, const QString &title) = 0;
    // A new untitled document with `text` (Workspace's openNew(), SDK 1.16). A host without them
    // opens none.
    virtual void openNew(const QString &text, const QString &syntax)
    {
        (void) text;
        (void) syntax;
    }
    // The system's notification; notificationActivated(tag) on a click (Workspace's, SDK 1.15). A host
    // without them shows none.
    virtual void notify(const QString &title, const QString &body, const QString &tag)
    {
        (void) title;
        (void) body;
        (void) tag;
    }
    // `file`'s `text`, with conflict markers, in the merge editor of the active window; mergeCompleted() then.
    virtual void merge(const QUrl &file, const QString &text) = 0;
    // `folder` in its window, or a new one; `here`: in the active window (Workspace's, SDK 1.6).
    virtual void openFolder(const QUrl &folder, bool here) = 0;
    // The windows on `folder` and its documents closed, unsaved ones asked about; folderClosed() then.
    virtual void closeFolder(const QUrl &folder) = 0;
    // `from` was moved to `to`: open documents and windows follow (Workspace's, SDK 1.6).
    virtual void followMove(const QUrl &from, const QUrl &to) = 0;
    // The build folder of `folder`'s project; empty: Kode's choice (Workspace's, SDK 1.10).
    virtual void setBuildFolder(const QUrl &folder, const QUrl &build) = 0;
    [[nodiscard]] virtual QUrl buildFolder(const QUrl &folder) const = 0;
    // A plugin's command run on `target`; false: no plugin has it (Workspace's runCommand(), SDK 1.18).
    virtual bool runCommand(const QString &command, const QUrl &target)
    {
        (void) command;
        (void) target;
        return false;
    }
    // What `folder`'s tools run through (Workspace's setToolCommand(), SDK 1.19).
    virtual void setToolCommand(const QUrl &folder, const QStringList &prefix)
    {
        (void) folder;
        (void) prefix;
    }
    // A login shell in `folder` on its host, for sh (Workspace's shellCommand(), SDK 1.17); empty: none.
    [[nodiscard]] virtual QString shellCommand(const QUrl &folder) const
    {
        (void) folder;
        return {};
    }
    // The editor's font (Workspace's, SDK 1.17): editorFontChanged() when it changes.
    [[nodiscard]] virtual QString editorFontFamily() const { return QStringLiteral("Menlo"); }
    [[nodiscard]] virtual qint32 editorFontSize() const { return 13; }

    // Files here or on a host; `done` runs on the GUI thread, unless `context` went first.
    virtual void readFile(const QUrl &file, const QObject *context, BytesRead done) = 0;
    // The file replaced at once (its folders made).
    virtual void writeFile(const QUrl &file, const QByteArray &bytes, const QObject *context, Written done) = 0;
    virtual void stat(const QUrl &url, const QObject *context, Stated done) = 0;
    virtual void list(const QUrl &folder, const QObject *context, Listed done) = 0;
    // Files' find() (SDK 1.13); a host without it finds none.
    virtual void findFiles(
        const QUrl &folder,
        const QString &query,
        qint32 limit,
        const QObject *context,
        const std::function<void(QList<QUrl>)> &done
    );
    // To the Trash (a host's: its agent's), SDK 1.6.
    virtual void trash(const QUrl &url, const QObject *context, Written done) = 0;
    // Changes to `url` reach fileChanged() until as many unwatch() (FileWatch's, SDK 1.6).
    virtual void watch(const QUrl &url) = 0;
    virtual void unwatch(const QUrl &url) = 0;
    // The sidebar's decorations under `folder`, replacing its last (Files', SDK 1.6).
    virtual void decorateFiles(const QUrl &folder, const QList<FileDecoration> &files) = 0;
    // `source`'s problems in `file`, replacing its last there; empty: none (Diagnostics', SDK 1.8).
    virtual void setProblems(const QString &source, const QUrl &file, const QList<Problem> &problems) = 0;
    // Every file's problems of `source` gone.
    virtual void clearProblems(const QString &source) = 0;
    // A document's problems as it shows them (its server's, linter's, plugins'), SDK 1.11.
    [[nodiscard]] virtual QList<Problem> problems(quint64 id) const;
    // `before`'s lines that differ from `after`'s, worked out off the GUI thread (Diff's, SDK 1.6).
    virtual void diffLines(
        const QString &before,
        const QString &after,
        const QObject *context,
        std::function<void(QList<LineChange>)> done
    ) = 0;

    // Runs `process` (its folder, program, arguments, environment), telling it
    // what the program does (Process::runStarted()…); null: it failed, told so.
    [[nodiscard]] virtual std::unique_ptr<ProcessRun> startProcess(Process &process) = 0;

    // The plugin whose module holds `source` (a QML file's URL).
    [[nodiscard]] virtual PluginInfo pluginFor(const QUrl &source) const = 0;
    // Its service (the component its manifest names), once activated; else null.
    [[nodiscard]] virtual QObject *service(const QString &plugin) const = 0;
    // Its setting `key`, else the manifest's default.
    [[nodiscard]] virtual QVariant setting(const QString &plugin, const QString &key) const = 0;
    virtual void setSetting(const QString &plugin, const QString &key, const QVariant &value) = 0;
    // A place's badge ("plugin/Component") for `folder`'s windows (Plugin's, SDK 1.6).
    virtual void setBadge(const QString &place, const QUrl &folder, const QString &text) = 0;
    // A plugin's context key ("plugin.key") for its commands' `when`; empty: unset (Plugin's, SDK 1.7).
    virtual void setContext(const QString &key, const QString &value) = 0;
    // A place ("plugin/Component", a sidebar or panel page) shown in the active window (Plugin's, SDK 1.6).
    virtual void showPage(const QString &place) = 0;
    // That place hidden in the windows on `folder` that show it (Plugin's, SDK 1.17).
    virtual void hidePage(const QString &place, const QUrl &folder)
    {
        Q_UNUSED(place)
        Q_UNUSED(folder)
    }
    // A plugin's work in progress ("plugin.key"), asked about before Kode quits; empty: done (Plugin's, SDK 1.20).
    virtual void setActivity(const QString &key, const QString &text)
    {
        Q_UNUSED(key)
        Q_UNUSED(text)
    }
    // A command's handler, until it is destroyed.
    virtual void registerCommand(Command &command) = 0;

signals:
    void settingChanged(const QString &plugin, const QString &key);
    void documentOpened(quint64 id);
    void mergeCompleted(const QUrl &file, const QString &text);
    void reviewCompleted(const QUrl &file, const QString &text, const QList<kode::sdk::LineChange> &rejected);
    void notificationActivated(const QString &tag);
    void buildFolderChanged(const QUrl &folder);
    void editorFontChanged();
    void documentClosed(quint64 id);
    // Its text changed (an edit, a reload).
    void documentEdited(quint64 id);
    // Its url, name, syntax, modified or loading.
    void documentStateChanged(quint64 id);
    void documentSaved(quint64 id);
    // Its problems changed (SDK 1.11).
    void documentProblemsChanged(quint64 id);
    // One of its line actions was clicked (SDK 1.6).
    void documentActionTriggered(quint64 id, qint64 line, const QString &key);
    void activeDocumentChanged();
    void activeViewChanged();
    void activeFolderChanged();
    void notificationChanged();
    // closeFolder()'s end: `closed` false when the user kept a document.
    void folderClosed(const QUrl &folder, bool closed);
    // A watched URL (watch(): no trailing slash) changed.
    void fileChanged(const QUrl &url);

private:
    std::unique_ptr<Workspace> m_workspace;
    // Active ones, the last posted at the end.
    QList<Notification *> m_notifications;
};

} // namespace kode::sdk
