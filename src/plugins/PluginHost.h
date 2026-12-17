#pragma once

#include "Document.h"

#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/Host.h>
#include <Kode/Sdk/Notification.h>
#include <Kode/Sdk/ViewRef.h>

#include <QFileSystemWatcher>
#include <QHash>
#include <QMap>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>

class QQmlEngine;
class QJSEngine;

namespace kode
{

class OpenDocuments;
class TextDocument;
class Plugins;
class FileSearch;

// What plugins reach of Kode (docs/PLUGINS.md, section 4): the SDK's host,
// over OpenDocuments and the files here and on hosts. Main.qml tells it the
// active window's document and folder, and opens what a plugin asks.
class PluginHost : public sdk::Host
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(kode::Document *activeDocument READ activeDocumentObject WRITE setActiveDocument NOTIFY
                   activeDocumentChanged)
    Q_PROPERTY(QUrl activeFolder READ activeFolder WRITE setActiveFolder NOTIFY activeFolderChanged)
    Q_PROPERTY(kode::sdk::ViewRef *activeView READ activeView WRITE setActiveView NOTIFY activeViewChanged)
    // The editor's font, for plugins (Main.qml binds Preferences').
    Q_PROPERTY(QString editorFontFamily READ editorFontFamily WRITE setEditorFontFamily NOTIFY editorFontChanged)
    Q_PROPERTY(qint32 editorFontSize READ editorFontSize WRITE setEditorFontSize NOTIFY editorFontChanged)
    // What the status bars show of the plugins' notifications; null: none.
    Q_PROPERTY(kode::sdk::Notification *notification READ notification NOTIFY notificationChanged)
    // What the plugins are doing that quitting would end (setActivity()), for Main.qml to ask about.
    Q_PROPERTY(QStringList activities READ activities NOTIFY activitiesChanged)
public:
    // `engine`: where plugins load; none, none can (a test).
    explicit PluginHost(OpenDocuments &documents, QQmlEngine *engine = nullptr, QObject *parent = nullptr);
    ~PluginHost() override;
    PluginHost(const PluginHost &) = delete;
    PluginHost &operator=(const PluginHost &) = delete;
    PluginHost(PluginHost &&) = delete;
    PluginHost &operator=(PluginHost &&) = delete;

    [[nodiscard]] static PluginHost *create(QQmlEngine *engine, QJSEngine *scriptEngine);

    [[nodiscard]] Plugins &plugins() const noexcept { return *m_plugins; }
    // Edits reach the SDK's documents from here on (a plugin is active): none before, at no cost per keystroke.
    void followEdits();
    [[nodiscard]] Document *activeDocumentObject() const { return m_active.data(); }
    void setActiveDocument(Document *document);
    void setActiveFolder(const QUrl &folder);
    // The id plugins know `document` by; 0: not open.
    [[nodiscard]] quint64 idOf(const Document *document) const { return m_ids.value(document); }
    // `document` as plugins see it (followed first if it just opened); null: not open.
    [[nodiscard]] sdk::DocumentRef *refFor(const Document *document);

    [[nodiscard]] QList<quint64> documents() const override;
    [[nodiscard]] quint64 activeDocument() const override { return idOf(m_active.data()); }
    [[nodiscard]] sdk::ViewRef *activeView() const override { return m_activeView.data(); }
    void setActiveView(sdk::ViewRef *view);
    [[nodiscard]] QUrl activeFolder() const override { return m_folder; }
    [[nodiscard]] DocumentState documentState(quint64 id) const override;
    [[nodiscard]] qint64 length(quint64 id) const override;
    [[nodiscard]] qint64 lineCount(quint64 id) const override;
    [[nodiscard]] QString text(quint64 id, qint64 position, qint64 count) const override;
    [[nodiscard]] QString line(quint64 id, qint64 line) const override;
    [[nodiscard]] qint64 lineAt(quint64 id, qint64 position) const override;
    [[nodiscard]] qint64 lineStart(quint64 id, qint64 line) const override;
    [[nodiscard]] QList<sdk::Problem> problems(quint64 id) const override;
    bool applyEdits(quint64 id, const QList<sdk::Edit> &edits) override;
    bool save(quint64 id) override;
    void setMarks(quint64 id, const QList<sdk::LineMark> &marks, QObject *tip) override;
    void setLabels(
        quint64 id,
        const QList<sdk::LineLabel> &labels,
        const QList<sdk::LabelRun> &runs,
        qint64 editedLabel,
        QObject *tip
    ) override;
    void setBands(quint64 id, const QList<sdk::LineBand> &bands) override;
    void setActions(quint64 id, const QList<sdk::LineAction> &actions) override;
    [[nodiscard]] bool labelColumn(quint64 id) const override;
    void setLabelColumn(quint64 id, bool shown) override;
    void open(const QUrl &file, qint32 line, qint32 column) override;
    void preview(const QUrl &file, qint32 line) override;
    void openFolder(const QUrl &folder, bool here) override;
    void closeFolder(const QUrl &folder) override;
    void followMove(const QUrl &from, const QUrl &to) override;
    void setBuildFolder(const QUrl &folder, const QUrl &build) override;
    void setToolCommand(const QUrl &folder, const QStringList &prefix) override;
    [[nodiscard]] QUrl buildFolder(const QUrl &folder) const override;
    [[nodiscard]] QString shellCommand(const QUrl &folder) const override;
    bool runCommand(const QString &command, const QUrl &target) override;
    [[nodiscard]] QString editorFontFamily() const override { return m_fontFamily; }
    void setEditorFontFamily(const QString &family);
    [[nodiscard]] qint32 editorFontSize() const override { return static_cast<qint32>(m_fontSize); }
    void setEditorFontSize(qint32 size);
    // Main.qml's answer to folderCloseRequested().
    Q_INVOKABLE void finishFolderClose(const QUrl &folder, bool closed);
    void compare(const QUrl &file, const QString &before, const QString &after, const QStringList &titles) override;
    void review(const QUrl &file, const QString &before, const QString &after, const QStringList &titles) override;
    void notify(const QString &title, const QString &body, const QString &tag) override;
    // A notification of `tag` clicked (Main.qml, from Rask's Notifications): its plugin's notificationActivated().
    Q_INVOKABLE void activateNotification(const QString &tag);
    void openText(const QUrl &file, const QString &text, const QString &title) override;
    void openNew(const QString &text, const QString &syntax) override;
    void merge(const QUrl &file, const QString &text) override;
    void watch(const QUrl &url) override;
    void unwatch(const QUrl &url) override;

    void readFile(const QUrl &file, const QObject *context, BytesRead done) override;
    void writeFile(const QUrl &file, const QByteArray &bytes, const QObject *context, Written done) override;
    void stat(const QUrl &url, const QObject *context, Stated done) override;
    void trash(const QUrl &url, const QObject *context, Written done) override;
    void list(const QUrl &folder, const QObject *context, Listed done) override;
    void findFiles(
        const QUrl &folder,
        const QString &query,
        qint32 limit,
        const QObject *context,
        const std::function<void(QList<QUrl>)> &done
    ) override;
    void decorateFiles(const QUrl &folder, const QList<sdk::FileDecoration> &files) override;
    void setProblems(const QString &source, const QUrl &file, const QList<sdk::Problem> &problems) override;
    void clearProblems(const QString &source) override;
    void diffLines(
        const QString &before,
        const QString &after,
        const QObject *context,
        std::function<void(QList<sdk::LineChange>)> done
    ) override;

    [[nodiscard]] PluginInfo pluginFor(const QUrl &source) const override;
    [[nodiscard]] QObject *service(const QString &plugin) const override;
    [[nodiscard]] QVariant setting(const QString &plugin, const QString &key) const override;
    void setSetting(const QString &plugin, const QString &key, const QVariant &value) override;
    void setBadge(const QString &place, const QUrl &folder, const QString &text) override;
    void setContext(const QString &key, const QString &value) override;
    void showPage(const QString &place) override;
    void hidePage(const QString &place, const QUrl &folder) override;
    void setActivity(const QString &key, const QString &text) override;
    [[nodiscard]] QStringList activities() const { return m_activities.values(); }
    void registerCommand(sdk::Command &command) override;
    [[nodiscard]] std::unique_ptr<sdk::ProcessRun> startProcess(sdk::Process &process) override;

signals:
    // A plugin asks for `file` (line and column 0-based, -1: the file only).
    void openRequested(const QUrl &file, qint32 line, qint32 column);
    // Workspace.preview(): `file` at `line` in the active split, the focus left alone.
    void previewRequested(const QUrl &file, qint32 line);
    void folderOpenRequested(const QUrl &folder, bool here);
    void folderCloseRequested(const QUrl &folder);
    // After followMove() moved the documents: the windows on `from` take `to`.
    void folderMoved(const QUrl &from, const QUrl &to);
    // A comparison to show in the active window.
    void showRequested(kode::Document *document);
    // A plugin's notify(): Main.qml posts it (Rask's Notifications).
    void notificationRequested(const QString &title, const QString &body, const QString &tag);
    // showPage(): the active window shows the place.
    void pageRequested(const QString &place);
    void pageHideRequested(const QString &place, const QUrl &folder);
    void activitiesChanged();

private:
    // A host's watched path changed: its URLs' fileChanged().
    void hostChanged(const QString &path);
    static constexpr quint64 FollowingEdits{1U};
    // Files::find()'s waiting answer has a context (gone: not answered).
    static constexpr quint64 FindGuarded{2U};

    void sync();
    // A review's Done (Comparison::reviewCompleted()): Workspace's reviewCompleted().
    void reviewed(const QUrl &file, const QString &text, const QList<format::LineChange> &rejected);
    // The usable plugins' contributed language servers, formatters and linters, pushed to the tables.
    void pushContributions();
    void follow(Document *document, quint64 id);
    void followEdits(Document *document, quint64 id);
    [[nodiscard]] Document *document(quint64 id) const { return m_documents.value(id).data(); }
    [[nodiscard]] TextDocument *textOf(quint64 id) const;
    // The plugins' problems in `document`'s file, every source's.
    void showProblems(Document &document) const;
    // Files::find()'s waiting answer, once the search has listed and filtered.
    void answerFind();

    QPointer<OpenDocuments> m_open;
    // Files::find(): made on the first, listing while finds come, dropped after a minute without.
    std::unique_ptr<FileSearch> m_fileSearch;
    std::function<void(QList<QUrl>)> m_findDone;
    QPointer<const QObject> m_findContext;
    std::unique_ptr<Plugins> m_plugins;
    QPointer<Document> m_active;
    QPointer<sdk::ViewRef> m_activeView;
    QUrl m_folder;
    QString m_fontFamily{QStringLiteral("Menlo")};
    QHash<quint64, QPointer<Document>> m_documents;
    QHash<const Document *, quint64> m_ids;
    // The plugins' watched URLs, counted (FileWatch); those here through m_watcher.
    QHash<QUrl, qint64> m_watched;
    // The plugins' problems by source, then file: shown in a document as it opens or loads.
    QHash<QString, QHash<QUrl, QList<sdk::Problem>>> m_problems;
    // The plugins' work in progress, by "plugin.key".
    QMap<QString, QString> m_activities;
    QFileSystemWatcher m_watcher;
    QTimer m_findIdle;
    quint64 m_next{1};
    quint64 m_flags{0};
    qint64 m_findLimit{0};
    qint64 m_fontSize{13};
};

} // namespace kode
