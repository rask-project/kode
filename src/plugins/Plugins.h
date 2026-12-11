#pragma once

#include "InlineSuggester.h"
#include "LinePresenter.h"
#include "Manifest.h"
#include "PluginIndex.h"

#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>
#include <vector>

class QQmlComponent;
class QQmlEngine;
class QJSEngine;

namespace kode::sdk
{
class Command;
class HttpReply;
class Suggester;
} // namespace kode::sdk

namespace kode
{

class Document;
class PluginArchive;
class PluginHost;
class PluginPresenter;
class PluginSuggester;

// A menu's commands from the plugins (docs/PLUGINS.md, section 6), from
// their manifests: shown before any plugin loads. Its rows are those whose
// `when` holds for the active document, as VS Code's menus (a native menu
// drops an item added disabled, and does not follow a hidden one).
class PluginCommands : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("From Plugins.commandsIn().")
    Q_PROPERTY(qint32 count READ count NOTIFY countChanged)
public:
    enum Role : quint16 {
        CommandRole = Qt::UserRole + 1,
        TitleRole,
        IconRole,
        ShortcutRole,
    };
    Q_ENUM(Role)

    struct Entry {
        plugins::Command command;
        // The manifest's, unless Kode uses it: then none.
        QString shortcut;
    };

    explicit PluginCommands(QObject *parent = nullptr);

    [[nodiscard]] qint32 count() const noexcept { return static_cast<qint32>(m_shown.size()); }
    [[nodiscard]] qint32 rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, qint32 role) const override;
    [[nodiscard]] QHash<qint32, QByteArray> roleNames() const override;

    // Every command of the menu; none shown until evaluate().
    void reset(QList<Entry> entries);
    // Shows those whose `when` holds for a document of `syntax` and `scheme`, with the plugins' `context`.
    void evaluate(const QString &syntax, const QString &scheme, const QHash<QString, QString> &context);

signals:
    void countChanged();

private:
    QList<Entry> m_entries;
    // The rows: indexes in m_entries.
    QList<qsizetype> m_shown;
};

// The plugins Kode found (docs/PLUGINS.md, section 7): installed ones and
// those under development (`--plugin-folder`), each with its manifest or why it
// was refused; enabled or not; activated on their events, loaded into the
// engine then (its module, its service). Owned by PluginHost.
class Plugins : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(qint32 count READ count NOTIFY countChanged)
    // A plugin disabled because Kode ended while loading it; empty: none.
    Q_PROPERTY(QString crashed READ crashed NOTIFY crashedChanged)
    // Launched with --safe-mode (or ⌥ held): none loads.
    Q_PROPERTY(bool safeMode READ safeMode CONSTANT)
    // A zip being installed (install()).
    Q_PROPERTY(bool installing READ installing NOTIFY installingChanged)
    // The id of the plugin being installed from the index; empty: none, or a zip from disk.
    Q_PROPERTY(QString installingId READ installingId NOTIFY installingChanged)
    // The extensions plugins' viewers show: a folder with one is a package, shown as a file (an .icon).
    Q_PROPERTY(QStringList viewedExtensions READ viewedExtensions NOTIFY viewersChanged)
    // The places the plugins add to each window (docs/PLUGINS.md, section 6): each
    // {key: "plugin/Component", title, icon, at} — pages from the manifests, items of the active plugins only.
    Q_PROPERTY(QVariantList panelPages READ panelPages NOTIFY panelPagesChanged)
    Q_PROPERTY(QVariantList sidebarPages READ sidebarPages NOTIFY sidebarPagesChanged)
    // Bumped as a place's badge changes: badge() again.
    Q_PROPERTY(qint64 badgeRevision READ badgeRevision NOTIFY badgesChanged)
    Q_PROPERTY(QVariantList statusItems READ statusItems NOTIFY statusItemsChanged)
    // The index's plugins not installed, for this Kode: each {pluginId, name, version, description, symbol,
    // repository}.
    Q_PROPERTY(QVariantList available READ available NOTIFY indexChanged)
    // The index being read (readIndex()), and why the last read failed (empty: it did not).
    Q_PROPERTY(bool readingIndex READ readingIndex NOTIFY indexChanged)
    Q_PROPERTY(QString indexError READ indexError NOTIFY indexChanged)
    // The installed plugins the index has a newer version of, each "Name version", but those dismissUpdates() saw.
    Q_PROPERTY(QStringList updates READ updates NOTIFY updatesChanged)
    // A loaded plugin was updated or removed: what changed applies once Kode opens again.
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY restartNeededChanged)
public:
    enum Role : quint16 {
        IdRole = Qt::UserRole + 1,
        NameRole,
        VersionRole,
        DescriptionRole,
        RepositoryRole,
        IconRole,
        FolderRole,
        ErrorRole,
        EnabledRole,
        ActiveRole,
        DevelopmentRole,
        // Its commands' titles, and those whose shortcut Kode already uses.
        CommandsRole,
        ConflictsRole,
        // Its manifest's settings: each {key, title, type}.
        SettingsRole,
        // The index's newer version for this Kode; empty: none.
        UpdateRole,
        // Removed while loaded: gone the next time Kode opens.
        RemovedRole,
        // Why it stays off for now: a plugin it depends on is missing or off; empty: none.
        UnmetRole,
        // The version installed over it while loaded, applied the next time Kode opens; empty: none.
        PendingRole,
    };
    Q_ENUM(Role)

    Plugins(PluginHost &host, QQmlEngine *engine);
    ~Plugins() override;
    Plugins(const Plugins &) = delete;
    Plugins &operator=(const Plugins &) = delete;
    Plugins(Plugins &&) = delete;
    Plugins &operator=(Plugins &&) = delete;

    [[nodiscard]] static Plugins *create(QQmlEngine *engine, QJSEngine *scriptEngine);

    // Where installed plugins are (a folder each), and plugins being made (their build folders).
    void setFolders(const QString &installed, const QStringList &development);
    void setSafeMode(bool safe) noexcept { m_flags = safe ? (m_flags | SafeMode) : (m_flags & ~SafeMode); }
    // The index (docs/PLUGINS.md, "The registry") and the key it is signed with (base64); an empty URL: none.
    void setIndex(QUrl url, QByteArray publicKey);
    // Reads the manifests (again).
    void scan();

    [[nodiscard]] qint32 count() const noexcept { return static_cast<qint32>(m_plugins.size()); }
    [[nodiscard]] QString crashed() const { return m_crashed; }
    [[nodiscard]] bool safeMode() const noexcept { return (m_flags & SafeMode) != 0U; }
    [[nodiscard]] bool installing() const noexcept { return m_archive != nullptr; }
    [[nodiscard]] QString installingId() const { return m_installingId; }
    [[nodiscard]] QVariantList available() const;
    [[nodiscard]] QVariantList panelPages() const { return m_panelPages; }
    [[nodiscard]] QVariantList sidebarPages() const { return m_sidebarPages; }
    [[nodiscard]] qint64 badgeRevision() const noexcept { return m_badgeRevision; }
    // A place's badge ("plugin/Component") on `folder`'s windows; empty: none.
    Q_INVOKABLE [[nodiscard]] QString badge(const QString &place, const QUrl &folder) const;
    void setBadge(const QString &place, const QUrl &folder, const QString &text);
    // A plugin's context key (`<id>.<key>`) for its commands' `when`; empty: unset.
    void setContext(const QString &key, const QString &value);
    [[nodiscard]] QVariantList statusItems() const { return m_statusItems; }
    [[nodiscard]] bool readingIndex() const noexcept { return m_indexReply != nullptr || m_signatureReply != nullptr; }
    [[nodiscard]] QString indexError() const { return m_indexError; }
    [[nodiscard]] QStringList updates() const;
    [[nodiscard]] bool restartNeeded() const;
    // The updates there are now told: updates leaves them out until newer ones come.
    Q_INVOKABLE void dismissUpdates();
    [[nodiscard]] qint32 rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, qint32 role) const override;
    [[nodiscard]] QHash<qint32, QByteArray> roleNames() const override;

    // Installs a plugin's zip into the installed plugins' folder (PluginArchive),
    // replacing the one of its id; answered by installed() or installFailed().
    Q_INVOKABLE void install(const QUrl &zip);
    // Reads the index again (and its signature), unless it is being read.
    Q_INVOKABLE void readIndex();
    // Installs or updates `id` from the index: its newest release for this Kode.
    Q_INVOKABLE void installListed(const QString &id);
    // Removes an installed plugin: at once, or the next time Kode opens if it is loaded.
    Q_INVOKABLE bool remove(const QString &id);
    // On or off from the next launch on; its commands go or come at once.
    Q_INVOKABLE void setEnabled(const QString &id, bool enabled);
    // The commands for `menu` (File, Edit, View, Navigate, Tools).
    Q_INVOKABLE [[nodiscard]] kode::PluginCommands *commandsIn(const QString &menu) const;
    // Runs `command`, activating its plugin first; `target`: the sidebar's entry it runs on.
    // False: no plugin installed and on has it, or its handler is missing.
    Q_INVOKABLE bool run(const QString &command, const QUrl &target = {});
    // The shortcuts of `window`'s actions and shortcuts (the first window's): Kode's, which plugins' commands give way
    // to.
    Q_INVOKABLE void reserveShortcuts(QObject *window);
    // The viewer a plugin has for `file` ("plugin/Component", its type or extension); empty: none.
    [[nodiscard]] QString viewerFor(const QUrl &file) const;
    // The same for a text file a plugin previews (Document.preview).
    [[nodiscard]] QString previewFor(const QUrl &file) const;
    [[nodiscard]] QStringList viewedExtensions() const;
    // A viewer's component (Document.viewer), the plugin activated; null: it cannot load.
    Q_INVOKABLE [[nodiscard]] QQmlComponent *viewerComponent(const QString &viewer);
    // A place's component ("plugin/Component", from panelPages, sidebarPages,
    // statusItems or settingsPageOf()), the plugin activated; null: none, or it cannot load.
    Q_INVOKABLE [[nodiscard]] QQmlComponent *placeComponent(const QString &key);
    // The key of a plugin's component for its page in Settings; empty: none.
    Q_INVOKABLE [[nodiscard]] QString settingsPageOf(const QString &id) const;
    // What a plugin is, for its page in Settings: {repository, license, folder, folderUrl, usable, loaded, loads — what
    // loads its code —, contributes — each {title, detail} —}.
    Q_INVOKABLE [[nodiscard]] QVariantMap detailsOf(const QString &id) const;
    // The toolbar a plugin gives documents of `syntax` (the plugin activated); null: none.
    Q_INVOKABLE [[nodiscard]] QQmlComponent *toolbarFor(const QString &syntax);
    // How a plugin shows `document`'s lines, it being of `syntax` (a binding asks
    // again when it changes): one presenter per document; null: none.
    Q_INVOKABLE [[nodiscard]] kode::LinePresenter *presenterFor(kode::Document *document, const QString &syntax);
    // What a plugin suggests after the caret in `document`, of `syntax`: one per
    // document over the plugin's one suggester; null: none.
    Q_INVOKABLE [[nodiscard]] kode::InlineSuggester *suggesterFor(kode::Document *document, const QString &syntax);
    // Loads `id`'s module and makes its service; true when it is active.
    bool activate(const QString &id);
    [[nodiscard]] bool isActive(const QString &id) const;

    // The host's, for the SDK.
    [[nodiscard]] qsizetype indexOfModule(const QUrl &source) const;
    [[nodiscard]] const plugins::Manifest *manifest(qsizetype index) const;
    [[nodiscard]] QUrl folder(qsizetype index) const;
    [[nodiscard]] QObject *service(const QString &id) const;
    // A plugin's manifest's settings, each {key, title, type} (SettingsRole's).
    Q_INVOKABLE [[nodiscard]] QVariantList settingsOf(const QString &id) const;
    // The language servers, formatters and linters the usable plugins contribute
    // (docs/PLUGINS.md, section 6), each {syntax, command, languageId} (a
    // server's; empty: the syntax in lower case); none in safe mode.
    void contributedTools(QVariantList &servers, QVariantList &formatters, QVariantList &linters) const;
    // A plugin's setting (its default until set), for it and Settings.
    Q_INVOKABLE [[nodiscard]] QVariant setting(const QString &id, const QString &key) const;
    Q_INVOKABLE void setSetting(const QString &id, const QString &key, const QVariant &value);
    void registerCommand(sdk::Command &command);

signals:
    void countChanged();
    void crashedChanged();
    void settingChanged(const QString &plugin, const QString &key);
    // The usable plugins' contributed tools may have changed (PluginHost pushes them).
    void contributionsChanged();
    void installingChanged();
    void indexChanged();
    void updatesChanged();
    void restartNeededChanged();
    // Each only when it changed: making a page activates its plugin, which must not change the pages.
    void panelPagesChanged();
    void sidebarPagesChanged();
    void badgesChanged();
    void statusItemsChanged();
    void viewersChanged();
    // `name` installed; `restart`: it replaced one loaded (or being made), which stays until Kode opens again.
    void installed(const QString &name, bool restart);
    void installFailed(const QString &error);

private:
    static constexpr quint64 SafeMode{1U};

    struct DeleteLater {
        void operator()(QObject *object) const { object->deleteLater(); }
    };
    struct Entry {
        static constexpr quint64 Enabled{1U};
        static constexpr quint64 Active{2U};
        static constexpr quint64 Development{4U};
        // Its library is loaded: what loads more of its module needs no crash guard.
        static constexpr quint64 Loaded{8U};
        // Removed while loaded (remove()).
        static constexpr quint64 Removed{16U};

        plugins::Manifest manifest;
        QString folder;
        QString error;
        // A plugin of its manifest's depends is missing or off: why.
        QString unmet;
        // Installed over it while loaded (archiveFinished()).
        QString pending;
        std::unique_ptr<QObject, DeleteLater> service;
        quint64 flags{0};

        [[nodiscard]] bool has(quint64 flag) const noexcept { return (flags & flag) != 0U; }
        [[nodiscard]] bool usable() const noexcept { return error.isEmpty() && unmet.isEmpty() && has(Enabled); }
    };

    void read(const QString &folder, bool development);
    void readCrashGuard();
    void rebuildCommands();
    void evaluateCommands();
    // The active document changed: its commands, and the plugins for its syntax.
    void activeDocumentChanged();
    void activateFor(const QString &syntax);
    void activateForFolder(const QUrl &folder);
    void archiveFinished(const QString &id, const QString &error);
    void startArchive(std::unique_ptr<PluginArchive> archive, const QString &id);
    void indexRead();
    // The folders removed while their plugins were loaded (remove()), now.
    void removePending();
    [[nodiscard]] const plugins::Listed *listed(const QString &id) const;
    // The index's newer version of `entry`; empty: none.
    [[nodiscard]] QString updateOf(const Entry &entry) const;
    // The usable plugins' places of `list`; `active`: only those of active plugins.
    [[nodiscard]] QVariantList places(QList<plugins::Place> plugins::Manifest::*list, bool active) const;
    void updatePlaces();
    // Each plugin's unmet dependency again, until none changes; the ids whose changed.
    QStringList resolveDependencies();
    [[nodiscard]] QString unmetDependency(const Entry &entry) const;
    // The QML modules of `entry`'s dependencies, theirs too, for the engine.
    void addDependencyImports(const Entry &entry);
    [[nodiscard]] Entry *find(const QString &id);
    [[nodiscard]] const Entry *find(const QString &id) const;
    [[nodiscard]] QString owner(const QString &command) const;
    // `name` of `entry`'s module, made once (the plugin activated); null when it fails (its error kept).
    [[nodiscard]] QQmlComponent *component(Entry &entry, const QString &name);
    // The usable plugin with a component of `list` for `syntax`, and its name.
    [[nodiscard]] std::pair<Entry *, QString>
    componentFor(QList<plugins::ComponentFor> plugins::Manifest::*list, const QString &syntax);
    // The usable plugin's component of `list` for `file` ("plugin/Component"); empty: none.
    [[nodiscard]] QString shownBy(QList<plugins::Viewer> plugins::Manifest::*list, const QUrl &file) const;
    void changed(const QString &id);
    // A setting of type "secret": the Keychain's.
    [[nodiscard]] static QString secretSetting(const QString &id, const QString &key);
    // `load` with the crash guard on `entry` the first time its library may load.
    template <typename Load> void guarded(Entry &entry, Load load);
    // `entry`'s suggester `name`, made once; null when it fails (its error kept).
    [[nodiscard]] sdk::Suggester *suggester(Entry &entry, const QString &name);

    QPointer<PluginHost> m_host;
    QPointer<QQmlEngine> m_engine;
    std::unique_ptr<PluginArchive, DeleteLater> m_archive;
    std::unique_ptr<sdk::HttpReply, DeleteLater> m_indexReply;
    std::unique_ptr<sdk::HttpReply, DeleteLater> m_signatureReply;
    QList<plugins::Listed> m_index;
    QVariantList m_panelPages;
    QVariantList m_sidebarPages;
    // Each place's badges by folder (a plugin's count).
    QHash<QString, QHash<QUrl, QString>> m_badges;
    // The plugins' context keys (`<id>.<key>`) for their commands' `when`.
    QHash<QString, QString> m_context;
    qint64 m_badgeRevision{0};
    QVariantList m_statusItems;
    QUrl m_indexUrl;
    QByteArray m_indexKey;
    QByteArray m_indexJson;
    QByteArray m_indexSignature;
    QString m_indexError;
    QString m_installingId;
    QString m_installed;
    QStringList m_development;
    QString m_crashed;
    std::vector<Entry> m_plugins;
    // By menu; children of this.
    QHash<QString, QPointer<PluginCommands>> m_commands;
    QHash<QString, QPointer<sdk::Command>> m_handlers;
    // Children of this: components by "<id>/<name>", presenters by document.
    QHash<QString, QPointer<QQmlComponent>> m_components;
    QHash<const Document *, QPointer<PluginPresenter>> m_presenters;
    // Children of this: suggesters by "<id>/<name>", their adapters by document.
    QHash<QString, QPointer<sdk::Suggester>> m_suggesters;
    QHash<const Document *, QPointer<PluginSuggester>> m_suggesterViews;
    // Each adapter's, so their tickets differ.
    qint64 m_suggesterSerial{0};
    QStringList m_reserved;
    // The updates dismissed, each "id version".
    QStringList m_seenUpdates;
    quint64 m_flags{0};
};

} // namespace kode
