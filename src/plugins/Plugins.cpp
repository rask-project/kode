#include "Plugins.h"

#include "PluginArchive.h"
#include "PluginHost.h"
#include "PluginViews.h"

#include <Kode/Sdk/Http.h>
#include <Kode/Sdk/Plugin.h>
#include <Kode/Sdk/Presenter.h>
#include <Kode/Sdk/Secrets.h>
#include <Kode/Sdk/Suggester.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QKeySequence>
#include <QLocale>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSettings>

#include <algorithm>
#include <ranges>

#include <sys/xattr.h>

using namespace Qt::StringLiterals;

namespace kode
{

namespace
{

constexpr qint32 SdkMajor{KODE_SDK_VERSION_MAJOR};
constexpr qint32 SdkMinor{KODE_SDK_VERSION_MINOR};

const QString loadingKey{u"plugins/loading"_s};

// Unpacked by the Finder from a download: macOS would stop Kode on loading its
// library (Gatekeeper's prompt, on the type loader's thread).
bool quarantined(const QString &folder)
{
    QDirIterator files{folder, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories};
    while (files.hasNext()) {
        const QByteArray path{QFile::encodeName(files.next())};
        if (getxattr(path.constData(), "com.apple.quarantine", nullptr, 0, 0, XATTR_NOFOLLOW) >= 0) {
            return true;
        }
    }
    return false;
}
const QString disabledKey{u"plugins/disabled"_s};
// A manifest's setting kept in the Keychain (sdk::Secrets).
const QString secretType{u"secret"_s};
// Plugins removed while loaded: their folders go at the next scan().
const QString removedKey{u"plugins/removed"_s};
// Seconds without an answer before reading the index fails.
constexpr double indexTimeout{30};

QString settingKey(const QString &plugin, const QString &key)
{
    return u"plugins/"_s + plugin + u"/settings/"_s + key;
}

QString portable(const QVariant &shortcut)
{
    if (shortcut.typeId() == QMetaType::Int) {
        const QList<QKeySequence> bindings{
            QKeySequence::keyBindings(static_cast<QKeySequence::StandardKey>(shortcut.toInt()))
        };
        return bindings.isEmpty() ? QString{} : bindings.constFirst().toString(QKeySequence::PortableText);
    }
    return QKeySequence{shortcut.toString()}.toString(QKeySequence::PortableText);
}

// The module's name in a QML file's URL: ".../KodePlugins/Markdown/Preview.qml" → "KodePlugins.Markdown".
QString moduleOf(const QUrl &source)
{
    const QStringList parts{source.path().split(u'/', Qt::SkipEmptyParts)};
    const qsizetype at{parts.lastIndexOf(u"KodePlugins"_s)};
    if (at < 0 || at + 1 >= parts.size()) {
        return {};
    }
    return u"KodePlugins."_s + parts.at(at + 1);
}

QString inWords(const QStringList &items)
{
    return QLocale{}.createSeparatedList(items);
}

QString documentsOf(const QStringList &syntaxes)
{
    return syntaxes.contains(u"*"_s) ? Plugins::tr("any document") : Plugins::tr("%1 documents").arg(inWords(syntaxes));
}

QString documentsOf(const QList<plugins::ComponentFor> &components)
{
    QStringList syntaxes;
    for (const plugins::ComponentFor &component : components) {
        syntaxes.append(component.syntaxes);
    }
    syntaxes.removeDuplicates();
    return syntaxes.isEmpty() ? QString{} : documentsOf(syntaxes);
}

QString titlesOf(const QList<plugins::Place> &places)
{
    QStringList titles;
    std::ranges::transform(places, std::back_inserter(titles), &plugins::Place::title);
    return inWords(titles);
}

// Extensions as ".png", types as macOS names them.
QString filesOf(const QList<plugins::Viewer> &viewers)
{
    QStringList kinds;
    for (const plugins::Viewer &viewer : viewers) {
        std::ranges::transform(viewer.extensions, std::back_inserter(kinds), [](const QString &extension) {
            return u'.' + extension;
        });
        kinds.append(viewer.types);
    }
    kinds.removeDuplicates();
    return inWords(kinds);
}

// Each "syntax: program".
QString toolsOf(const QList<plugins::Tool> &tools)
{
    QStringList entries;
    std::ranges::transform(tools, std::back_inserter(entries), [](const plugins::Tool &tool) {
        return tool.syntax + u": "_s + tool.command.section(u' ', 0, 0, QString::SectionSkipEmpty);
    });
    return inWords(entries);
}

// What a manifest adds to Kode, each {title, detail}.
QVariantList contributionsOf(const plugins::Manifest &manifest)
{
    QVariantList rows;
    const auto add{[&rows](const QString &title, const QString &detail) {
        if (!detail.isEmpty()) {
            rows.append(QVariantMap{{u"title"_s, title}, {u"detail"_s, detail}});
        }
    }};
    QStringList commands;
    std::ranges::transform(manifest.commands, std::back_inserter(commands), &plugins::Command::title);
    add(Plugins::tr("Commands"), inWords(commands));
    add(Plugins::tr("Sidebar pages"), titlesOf(manifest.sidebarPages));
    add(Plugins::tr("Panel pages"), titlesOf(manifest.panelPages));
    const auto items{static_cast<qint32>(manifest.statusItems.size())};
    add(Plugins::tr("Status bar"), items > 0 ? Plugins::tr("%n item(s)", "", items) : QString{});
    add(Plugins::tr("Formatting bar"), documentsOf(manifest.toolbars));
    add(Plugins::tr("Formatted text"), documentsOf(manifest.presenters));
    add(Plugins::tr("Suggestions"), documentsOf(manifest.suggesters));
    add(Plugins::tr("Shows files"), filesOf(manifest.viewers));
    add(Plugins::tr("Previews files"), filesOf(manifest.previews));
    add(Plugins::tr("Language servers"), toolsOf(manifest.languageServers));
    add(Plugins::tr("Formatters"), toolsOf(manifest.formatters));
    add(Plugins::tr("Linters"), toolsOf(manifest.linters));
    return rows;
}

// What loads a manifest's code (Plugins::activate()'s callers).
QStringList activationOf(const plugins::Manifest &manifest)
{
    QStringList events;
    if (!manifest.syntaxes.isEmpty()) {
        events.append(Plugins::tr("opening %1").arg(documentsOf(manifest.syntaxes)));
    }
    if (!manifest.folderContains.isEmpty()) {
        events.append(Plugins::tr("opening a folder holding %1").arg(inWords(manifest.folderContains)));
    }
    if (!manifest.commands.isEmpty() || !manifest.activationCommands.isEmpty()) {
        events.append(Plugins::tr("running one of its commands"));
    }
    if (!manifest.sidebarPages.isEmpty() || !manifest.panelPages.isEmpty()) {
        events.append(Plugins::tr("showing one of its pages"));
    }
    if (!manifest.viewers.isEmpty() || !manifest.previews.isEmpty()) {
        events.append(Plugins::tr("opening a file it shows"));
    }
    const bool documents{
        !manifest.toolbars.isEmpty() || !manifest.presenters.isEmpty() || !manifest.suggesters.isEmpty()
    };
    if (documents && manifest.syntaxes.isEmpty()) {
        events.append(Plugins::tr("opening a document it works on"));
    }
    return events;
}

// The version of the plugin in `folder`, as its manifest says; empty: unreadable.
QString installedVersion(const QString &folder)
{
    QFile file{QDir{folder}.filePath(u"kode-plugin.json"_s)};
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const auto manifest{plugins::readManifest(file.readAll(), SdkMajor, SdkMinor)};
    return manifest ? manifest->version : QString{};
}

} // namespace

PluginCommands::PluginCommands(QObject *parent) : QAbstractListModel{parent} {}

qint32 PluginCommands::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant PluginCommands::data(const QModelIndex &index, qint32 role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const Entry &entry{m_entries.at(m_shown.at(index.row()))};
    switch (role) {
    case CommandRole:
        return entry.command.id;
    case TitleRole:
        return entry.command.title;
    case IconRole:
        return entry.command.icon;
    case ShortcutRole:
        return entry.shortcut;
    default:
        return {};
    }
}

QHash<qint32, QByteArray> PluginCommands::roleNames() const
{
    return {
        {CommandRole, "command"},
        {TitleRole, "title"},
        {IconRole, "icon"},
        {ShortcutRole, "shortcut"},
    };
}

void PluginCommands::reset(QList<Entry> entries)
{
    const bool counted{!m_shown.isEmpty()};
    beginResetModel();
    m_entries = std::move(entries);
    m_shown.clear();
    endResetModel();
    if (counted) {
        emit countChanged();
    }
}

void PluginCommands::evaluate(const QString &syntax, const QString &scheme, const QHash<QString, QString> &context)
{
    QList<qsizetype> shown;
    for (qsizetype at{0}; at < m_entries.size(); ++at) {
        if (plugins::holds(m_entries.at(at).command.when, syntax, scheme, context)) {
            shown.emplace_back(at);
        }
    }
    if (shown == m_shown) {
        return;
    }
    const bool counted{shown.size() != m_shown.size()};
    beginResetModel();
    m_shown = std::move(shown);
    endResetModel();
    if (counted) {
        emit countChanged();
    }
}

Plugins::Plugins(PluginHost &host, QQmlEngine *engine) : m_host{&host}, m_engine{engine}
{
    for (const QString &menu : plugins::menus()) {
        m_commands.insert(menu, std::make_unique<PluginCommands>(this).release());
    }
    connect(&host, &PluginHost::activeDocumentChanged, this, &Plugins::activeDocumentChanged);
    connect(&host, &PluginHost::documentStateChanged, this, [this](quint64 id) {
        if (id == m_host->activeDocument()) {
            activeDocumentChanged();
        }
    });
    connect(&host, &PluginHost::activeFolderChanged, this, [this]() { activateForFolder(m_host->activeFolder()); });
    connect(this, &Plugins::countChanged, this, &Plugins::viewersChanged);
    connect(this, &Plugins::dataChanged, this, &Plugins::viewersChanged);
    connect(this, &Plugins::countChanged, this, &Plugins::updatePlaces);
    connect(this, &Plugins::dataChanged, this, &Plugins::updatePlaces);
    connect(this, &Plugins::modelReset, this, &Plugins::updatePlaces);
    connect(this, &Plugins::indexChanged, this, &Plugins::updatesChanged);
    connect(this, &Plugins::dataChanged, this, &Plugins::updatesChanged);
    connect(this, &Plugins::modelReset, this, &Plugins::updatesChanged);
    connect(this, &Plugins::rowsRemoved, this, &Plugins::updatesChanged);
}

Plugins::~Plugins() = default;

Plugins *Plugins::create(QQmlEngine *engine, QJSEngine * /*scriptEngine*/)
{
    Plugins *const plugins{&engine->singletonInstance<PluginHost *>("Kode", "PluginHost")->plugins()};
    QJSEngine::setObjectOwnership(plugins, QJSEngine::CppOwnership);
    return plugins;
}

void Plugins::setFolders(const QString &installed, const QStringList &development)
{
    m_installed = installed;
    m_development = development;
}

void Plugins::setIndex(QUrl url, QByteArray publicKey)
{
    m_indexUrl = std::move(url);
    m_indexKey = std::move(publicKey);
}

void Plugins::scan()
{
    removePending();
    beginResetModel();
    m_plugins.clear();
    if (!m_installed.isEmpty()) {
        for (const QFileInfo &folder : QDir{m_installed}.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            read(folder.absoluteFilePath(), false);
        }
    }
    for (const QString &folder : std::as_const(m_development)) {
        read(QFileInfo{folder}.absoluteFilePath(), true);
    }
    readCrashGuard();
    resolveDependencies();
    endResetModel();
    emit countChanged();
    rebuildCommands();
    activeDocumentChanged();
}

void Plugins::read(const QString &folder, bool development)
{
    Entry entry;
    entry.folder = folder;
    entry.flags = development ? Entry::Development : 0U;
    QFile file{QDir{folder}.filePath(u"kode-plugin.json"_s)};
    auto manifest{
        file.open(QIODevice::ReadOnly) ? plugins::readManifest(file.readAll(), SdkMajor, SdkMinor)
                                       : std::unexpected{tr("It has no kode-plugin.json.")}
    };
    if (manifest) {
        entry.manifest = std::move(*manifest);
    } else {
        entry.manifest.id = QFileInfo{folder}.fileName();
        entry.manifest.name = entry.manifest.id;
        entry.error = manifest.error();
    }
    if (entry.error.isEmpty() && !development && quarantined(folder)) {
        entry.error = tr("Downloaded and unpacked by the Finder: install its zip with Install… instead.");
    }
    if (entry.error.isEmpty() && !development && entry.manifest.id != QFileInfo{folder}.fileName()) {
        entry.error = tr("Its id, %1, is not its folder's name.").arg(entry.manifest.id);
        // Listed by its folder: another plugin may have that id.
        entry.manifest.id = QFileInfo{folder}.fileName();
    }
    if (!QSettings{}.value(disabledKey).toStringList().contains(entry.manifest.id)) {
        entry.flags |= Entry::Enabled;
    }
    // One being made replaces the installed one of its id.
    const auto same{std::ranges::find_if(m_plugins, [&entry](const Entry &other) {
        return !other.has(Entry::Development) && other.manifest.id == entry.manifest.id;
    })};
    if (development && same != m_plugins.end()) {
        *same = std::move(entry);
        return;
    }
    m_plugins.emplace_back(std::move(entry));
}

void Plugins::removePending()
{
    QSettings settings;
    const QStringList removed{settings.value(removedKey).toStringList()};
    settings.remove(removedKey);
    if (m_installed.isEmpty()) {
        return;
    }
    for (const QString &id : removed) {
        if (!id.isEmpty() && QFileInfo{id}.fileName() == id && !id.startsWith(u'.')) {
            QDir{QDir{m_installed}.filePath(id)}.removeRecursively();
        }
    }
}

void Plugins::install(const QUrl &zip)
{
    if (m_archive != nullptr || m_installed.isEmpty()) {
        return;
    }
    startArchive(std::make_unique<PluginArchive>(zip.toLocalFile(), m_installed, SdkMajor, SdkMinor), {});
}

void Plugins::installListed(const QString &id)
{
    const plugins::Listed *const plugin{listed(id)};
    if (m_archive != nullptr || m_installed.isEmpty() || plugin == nullptr) {
        return;
    }
    startArchive(std::make_unique<PluginArchive>(id, plugin->release, m_installed, SdkMajor, SdkMinor), id);
}

void Plugins::startArchive(std::unique_ptr<PluginArchive> archive, const QString &id)
{
    m_archive.reset(archive.release());
    m_installingId = id;
    connect(m_archive.get(), &PluginArchive::finished, this, &Plugins::archiveFinished, Qt::QueuedConnection);
    emit installingChanged();
    m_archive->start();
}

bool Plugins::remove(const QString &id)
{
    Entry *const entry{find(id)};
    if (entry == nullptr || entry->has(Entry::Development) || entry->has(Entry::Removed)) {
        return false;
    }
    QSettings settings;
    if (entry->has(Entry::Active) || entry->has(Entry::Loaded)) {
        QStringList removed{settings.value(removedKey).toStringList()};
        removed.append(id);
        settings.setValue(removedKey, removed);
        entry->flags |= Entry::Removed;
        entry->pending.clear();
        changed(id);
        emit restartNeededChanged();
        return true;
    }
    if (!QDir{entry->folder}.removeRecursively()) {
        return false;
    }
    QStringList disabled{settings.value(disabledKey).toStringList()};
    disabled.removeAll(id);
    settings.setValue(disabledKey, disabled);
    const auto row{static_cast<qint32>(std::distance(m_plugins.data(), entry))};
    beginRemoveRows({}, row, row);
    m_plugins.erase(m_plugins.begin() + row);
    endRemoveRows();
    for (const QString &other : resolveDependencies()) {
        changed(other);
    }
    emit countChanged();
    emit indexChanged();
    rebuildCommands();
    activeDocumentChanged();
    return true;
}

void Plugins::readIndex()
{
    if (m_indexUrl.isEmpty() || readingIndex()) {
        return;
    }
    QUrl signature{m_indexUrl};
    signature.setPath(m_indexUrl.path() + u".sig"_s);
    m_indexReply.reset(sdk::Http::send({.url = m_indexUrl, .timeout = indexTimeout}).release());
    m_signatureReply.reset(sdk::Http::send({.url = signature, .timeout = indexTimeout}).release());
    for (const sdk::HttpReply *const reply : {m_indexReply.get(), m_signatureReply.get()}) {
        connect(reply, &sdk::HttpReply::finished, this, [this]() {
            if (m_indexReply->isFinished() && m_signatureReply->isFinished()) {
                indexRead();
            }
        });
    }
    emit indexChanged();
}

void Plugins::indexRead()
{
    // From their own signal: they go once it returns.
    const std::unique_ptr<sdk::HttpReply, DeleteLater> list{std::move(m_indexReply)};
    const std::unique_ptr<sdk::HttpReply, DeleteLater> signature{std::move(m_signatureReply)};
    const auto failure{[](const sdk::HttpReply &reply) {
        return !reply.error().isEmpty() ? reply.error()
               : reply.status() != 200  ? tr("HTTP %1").arg(reply.status())
                                        : QString{};
    }};
    if (const QString error{failure(*list).isEmpty() ? failure(*signature) : failure(*list)}; !error.isEmpty()) {
        m_indexError = tr("The plugins' list could not be read: %1").arg(error);
        emit indexChanged();
        return;
    }
    auto read{plugins::readIndex(list->readAll(), signature->readAll(), m_indexKey, SdkMajor, SdkMinor)};
    m_indexError = read ? QString{} : read.error();
    m_index = read ? std::move(*read) : QList<plugins::Listed>{};
    emit indexChanged();
    if (!m_plugins.empty()) {
        emit dataChanged(index(0), index(count() - 1), {UpdateRole});
    }
}

const plugins::Listed *Plugins::listed(const QString &id) const
{
    const auto found{std::ranges::find(m_index, id, &plugins::Listed::id)};
    return found == m_index.end() ? nullptr : &*found;
}

QVariantList Plugins::available() const
{
    QVariantList plugins;
    for (const plugins::Listed &plugin : m_index) {
        if (find(plugin.id) != nullptr) {
            continue;
        }
        plugins.append(QVariantMap{
            {u"pluginId"_s, plugin.id},
            {u"name"_s, plugin.name},
            {u"version"_s, plugin.release.version},
            {u"description"_s, plugin.description},
            {u"symbol"_s, plugin.icon},
            {u"repository"_s, plugin.repository},
        });
    }
    return plugins;
}

void Plugins::archiveFinished(const QString &id, const QString &error)
{
    if (m_archive == nullptr) {
        return;
    }
    m_archive.reset();
    m_installingId.clear();
    emit installingChanged();
    if (!error.isEmpty()) {
        emit installFailed(error);
        return;
    }
    // Installed again: no longer removed when Kode opens.
    QSettings settings;
    QStringList removed{settings.value(removedKey).toStringList()};
    if (removed.removeAll(id) > 0) {
        settings.setValue(removedKey, removed);
    }
    const auto old{std::ranges::find_if(m_plugins, [&id](const Entry &entry) { return entry.manifest.id == id; })};
    // A loaded one stays (its library, its objects), as one being made does.
    if (old != m_plugins.end() && (old->has(Entry::Active) || old->has(Entry::Development))) {
        old->flags &= ~Entry::Removed;
        if (!old->has(Entry::Development)) {
            old->pending = installedVersion(QDir{m_installed}.filePath(id));
        }
        changed(id);
        emit restartNeededChanged();
        emit installed(old->manifest.name, true);
        return;
    }
    if (old != m_plugins.end()) {
        const auto row{static_cast<qint32>(std::distance(m_plugins.begin(), old))};
        beginRemoveRows({}, row, row);
        m_plugins.erase(old);
        endRemoveRows();
    }
    // Where scan() puts it: installed ones by name, before those being made.
    const auto place{std::ranges::find_if(m_plugins, [&id](const Entry &entry) {
        return entry.has(Entry::Development) || entry.manifest.id > id;
    })};
    const auto row{static_cast<qint32>(std::distance(m_plugins.begin(), place))};
    beginInsertRows({}, row, row);
    read(QDir{m_installed}.filePath(id), false);
    std::ranges::rotate(m_plugins.begin() + row, m_plugins.end() - 1, m_plugins.end());
    endInsertRows();
    for (const QString &other : resolveDependencies()) {
        changed(other);
    }
    emit countChanged();
    rebuildCommands();
    activeDocumentChanged();
    emit indexChanged();
    emit installed(m_plugins.at(static_cast<std::size_t>(row)).manifest.name, false);
}

void Plugins::readCrashGuard()
{
    QSettings settings;
    const QString loading{settings.value(loadingKey).toString()};
    if (loading.isEmpty()) {
        return;
    }
    settings.remove(loadingKey);
    QStringList disabled{settings.value(disabledKey).toStringList()};
    if (!disabled.contains(loading)) {
        disabled.append(loading);
        settings.setValue(disabledKey, disabled);
    }
    if (Entry *const entry{find(loading)}; entry != nullptr) {
        entry->flags &= ~Entry::Enabled;
        m_crashed = entry->manifest.name;
        emit crashedChanged();
    }
}

void Plugins::rebuildCommands()
{
    QHash<QString, QList<PluginCommands::Entry>> byMenu;
    for (const Entry &plugin : m_plugins) {
        if (!plugin.usable()) {
            continue;
        }
        for (const plugins::Command &command : plugin.manifest.commands) {
            const QString shortcut{QKeySequence{command.shortcut}.toString(QKeySequence::PortableText)};
            byMenu[command.menu].emplace_back(PluginCommands::Entry{
                .command = command,
                .shortcut = m_reserved.contains(shortcut) ? QString{} : shortcut,
            });
        }
    }
    for (auto menu{m_commands.cbegin()}; menu != m_commands.cend(); ++menu) {
        menu.value()->reset(byMenu.value(menu.key()));
    }
    evaluateCommands();
    emit contributionsChanged();
}

void Plugins::evaluateCommands()
{
    const sdk::Host::DocumentState state{m_host->documentState(m_host->activeDocument())};
    const QString scheme{state.url.isEmpty() ? QString{} : state.url.scheme()};
    for (const QPointer<PluginCommands> &commands : std::as_const(m_commands)) {
        commands->evaluate(state.syntax, scheme, m_context);
    }
}

void Plugins::activeDocumentChanged()
{
    evaluateCommands();
    if (const QString syntax{m_host->documentState(m_host->activeDocument()).syntax}; !syntax.isEmpty()) {
        activateFor(syntax);
    }
}

void Plugins::activateFor(const QString &syntax)
{
    QStringList wanted;
    for (const Entry &plugin : m_plugins) {
        const QStringList &syntaxes{plugin.manifest.syntaxes};
        if (plugin.usable() && !plugin.has(Entry::Active) && (syntaxes.contains(syntax) || syntaxes.contains(u"*"_s))) {
            wanted.append(plugin.manifest.id);
        }
    }
    for (const QString &id : std::as_const(wanted)) {
        activate(id);
    }
}

void Plugins::activateForFolder(const QUrl &folder)
{
    if (folder.isEmpty()) {
        return;
    }
    for (const Entry &plugin : m_plugins) {
        if (!plugin.usable() || plugin.has(Entry::Active)) {
            continue;
        }
        for (const QString &name : plugin.manifest.folderContains) {
            QUrl entry{folder};
            entry.setPath(folder.path() + u'/' + name);
            sdk::Host::Stated found{[this, id = plugin.manifest.id](std::expected<sdk::FileEntry, QString> stat) {
                if (stat && stat->exists()) {
                    activate(id);
                }
            }};
            m_host->stat(entry, this, std::move(found));
        }
    }
}

bool Plugins::activate(const QString &id)
{
    Entry *const entry{find(id)};
    if (entry == nullptr || !entry->usable() || safeMode()) {
        return false;
    }
    if (entry->has(Entry::Active)) {
        return true;
    }
    if (m_engine == nullptr) {
        return false;
    }
    addDependencyImports(*entry);
    m_engine->addImportPath(QDir{entry->folder}.filePath(u"qml"_s));
    entry->flags |= Entry::Active;
    m_host->followEdits();
    if (!entry->manifest.service.isEmpty()) {
        guarded(*entry, [this, entry] {
            QQmlComponent component{m_engine};
            component.loadFromModule(entry->manifest.module, entry->manifest.service);
            std::unique_ptr<QObject> service{component.isReady() ? component.create() : nullptr};
            if (service == nullptr) {
                entry->error = component.errorString().trimmed();
                entry->flags &= ~Entry::Active;
                return false;
            }
            QJSEngine::setObjectOwnership(service.get(), QJSEngine::CppOwnership);
            entry->service.reset(service.release());
            return true;
        });
    }
    changed(id);
    if (!entry->error.isEmpty()) {
        rebuildCommands();
    }
    return entry->has(Entry::Active);
}

QQmlComponent *Plugins::component(Entry &entry, const QString &name)
{
    if (!activate(entry.manifest.id) || m_engine == nullptr) {
        return nullptr;
    }
    const QString key{entry.manifest.id + u'/' + name};
    if (QQmlComponent *const made{m_components.value(key)}; made != nullptr) {
        return made;
    }
    auto component{std::make_unique<QQmlComponent>(m_engine, this)};
    // Its library may load only now (a plugin without a service).
    guarded(entry, [&component, &entry, &name] {
        component->loadFromModule(entry.manifest.module, name);
        return component->isReady();
    });
    if (!component->isReady()) {
        entry.error = component->errorString().trimmed();
        changed(entry.manifest.id);
        return nullptr;
    }
    QJSEngine::setObjectOwnership(component.get(), QJSEngine::CppOwnership);
    m_components.insert(key, component.get());
    return component.release();
}

std::pair<Plugins::Entry *, QString>
Plugins::componentFor(QList<plugins::ComponentFor> plugins::Manifest::*list, const QString &syntax)
{
    if (safeMode() || syntax.isEmpty()) {
        return {nullptr, {}};
    }
    for (Entry &entry : m_plugins) {
        if (!entry.usable()) {
            continue;
        }
        if (QString name{plugins::componentFor(entry.manifest.*list, syntax)}; !name.isEmpty()) {
            return {&entry, std::move(name)};
        }
    }
    return {nullptr, {}};
}

QString Plugins::viewerFor(const QUrl &file) const
{
    return shownBy(&plugins::Manifest::viewers, file);
}

QString Plugins::previewFor(const QUrl &file) const
{
    return shownBy(&plugins::Manifest::previews, file);
}

QStringList Plugins::viewedExtensions() const
{
    QStringList extensions;
    if (safeMode()) {
        return extensions;
    }
    for (const Entry &entry : m_plugins | std::views::filter(&Entry::usable)) {
        for (const plugins::Viewer &viewer : entry.manifest.viewers) {
            extensions.append(viewer.extensions);
        }
    }
    extensions.removeDuplicates();
    return extensions;
}

QString Plugins::shownBy(QList<plugins::Viewer> plugins::Manifest::*list, const QUrl &file) const
{
    if (safeMode()) {
        return {};
    }
    const QString name{file.fileName()};
    for (const Entry &entry : m_plugins) {
        if (!entry.usable()) {
            continue;
        }
        if (const QString component{plugins::viewerFor(entry.manifest.*list, name)}; !component.isEmpty()) {
            return entry.manifest.id + u'/' + component;
        }
    }
    return {};
}

QQmlComponent *Plugins::viewerComponent(const QString &viewer)
{
    Entry *const entry{find(viewer.section(u'/', 0, 0))};
    return entry != nullptr ? component(*entry, viewer.section(u'/', 1)) : nullptr;
}

QVariantList Plugins::places(QList<plugins::Place> plugins::Manifest::*list, bool active) const
{
    QVariantList places;
    if (safeMode()) {
        return places;
    }
    for (const Entry &entry : m_plugins) {
        if (!entry.usable() || (active && !entry.has(Entry::Active))) {
            continue;
        }
        for (const plugins::Place &place : entry.manifest.*list) {
            places.append(QVariantMap{
                {u"key"_s, entry.manifest.id + u'/' + place.component},
                {u"title"_s, place.title},
                {u"icon"_s, place.icon},
                {u"at"_s, place.at},
                {u"folderContains"_s, place.folderContains},
                {u"titled"_s, place.headed()},
            });
        }
    }
    return places;
}

QString Plugins::badge(const QString &place, const QUrl &folder) const
{
    return m_badges.value(place).value(folder.adjusted(QUrl::StripTrailingSlash));
}

void Plugins::setBadge(const QString &place, const QUrl &folder, const QString &text)
{
    const QUrl key{folder.adjusted(QUrl::StripTrailingSlash)};
    if (badge(place, key) == text) {
        return;
    }
    if (text.isEmpty()) {
        m_badges[place].remove(key);
    } else {
        m_badges[place].insert(key, text);
    }
    ++m_badgeRevision;
    emit badgesChanged();
}

void Plugins::setContext(const QString &key, const QString &value)
{
    if (m_context.value(key) == value) {
        return;
    }
    if (value.isEmpty()) {
        m_context.remove(key);
    } else {
        m_context.insert(key, value);
    }
    evaluateCommands();
}

void Plugins::updatePlaces()
{
    const auto update{[this](QVariantList &kept, QVariantList made, void (Plugins::*changed)()) {
        if (kept != made) {
            kept = std::move(made);
            emit(this->*changed)();
        }
    }};
    update(m_panelPages, places(&plugins::Manifest::panelPages, false), &Plugins::panelPagesChanged);
    update(m_sidebarPages, places(&plugins::Manifest::sidebarPages, false), &Plugins::sidebarPagesChanged);
    update(m_statusItems, places(&plugins::Manifest::statusItems, true), &Plugins::statusItemsChanged);
}

QQmlComponent *Plugins::placeComponent(const QString &key)
{
    Entry *const entry{find(key.section(u'/', 0, 0))};
    const QString name{key.section(u'/', 1)};
    if (entry == nullptr || !entry->usable() || name.isEmpty()) {
        return nullptr;
    }
    const plugins::Manifest &manifest{entry->manifest};
    const auto declared{[&name](const QList<plugins::Place> &list) {
        return std::ranges::contains(list, name, &plugins::Place::component);
    }};
    const bool known{
        declared(manifest.panelPages) || declared(manifest.sidebarPages) || declared(manifest.statusItems) ||
        manifest.settingsPage == name
    };
    return known ? component(*entry, name) : nullptr;
}

QString Plugins::settingsPageOf(const QString &id) const
{
    const Entry *const entry{find(id)};
    if (entry == nullptr || !entry->usable() || safeMode() || entry->manifest.settingsPage.isEmpty()) {
        return {};
    }
    return id + u'/' + entry->manifest.settingsPage;
}

QVariantMap Plugins::detailsOf(const QString &id) const
{
    const Entry *const entry{find(id)};
    if (entry == nullptr) {
        return {};
    }
    const plugins::Manifest &manifest{entry->manifest};
    return {
        {u"repository"_s, manifest.repository},
        {u"license"_s, manifest.license},
        {u"folder"_s, entry->folder},
        {u"folderUrl"_s, QUrl::fromLocalFile(entry->folder)},
        {u"usable"_s, entry->usable() && !entry->has(Entry::Removed)},
        {u"loaded"_s, entry->has(Entry::Active)},
        {u"loads"_s, activationOf(manifest)},
        {u"contributes"_s, contributionsOf(manifest)},
    };
}

QString Plugins::updateOf(const Entry &entry) const
{
    const plugins::Listed *const plugin{listed(entry.manifest.id)};
    const QString &current{entry.pending.isEmpty() ? entry.manifest.version : entry.pending};
    const bool newer{
        plugin != nullptr && entry.error.isEmpty() && !entry.has(Entry::Development) && !entry.has(Entry::Removed) &&
        plugins::newer(plugin->release.version, current)
    };
    return newer ? plugin->release.version : QString{};
}

bool Plugins::restartNeeded() const
{
    return std::ranges::any_of(m_plugins, [](const Entry &entry) {
        return !entry.pending.isEmpty() || entry.has(Entry::Removed);
    });
}

QStringList Plugins::updates() const
{
    QStringList names;
    for (const Entry &entry : m_plugins) {
        const QString version{updateOf(entry)};
        if (!version.isEmpty() && !m_seenUpdates.contains(entry.manifest.id + u' ' + version)) {
            names.append(tr("%1 %2").arg(entry.manifest.name, version));
        }
    }
    return names;
}

void Plugins::dismissUpdates()
{
    for (const Entry &entry : m_plugins) {
        if (const QString version{updateOf(entry)}; !version.isEmpty()) {
            m_seenUpdates.append(entry.manifest.id + u' ' + version);
        }
    }
    emit updatesChanged();
}

QQmlComponent *Plugins::toolbarFor(const QString &syntax)
{
    const auto [entry, name]{componentFor(&plugins::Manifest::toolbars, syntax)};
    return entry != nullptr ? component(*entry, name) : nullptr;
}

LinePresenter *Plugins::presenterFor(Document *document, const QString &syntax)
{
    if (document == nullptr) {
        return nullptr;
    }
    const auto [entry, name]{componentFor(&plugins::Manifest::presenters, syntax)};
    const QString key{entry != nullptr ? entry->manifest.id + u'/' + name : QString{}};
    PluginPresenter *const existing{m_presenters.value(document)};
    if (existing != nullptr && existing->key() == key) {
        return existing;
    }
    if (existing != nullptr) {
        existing->deleteLater();
        m_presenters.remove(document);
    }
    QQmlComponent *const made{entry != nullptr ? component(*entry, name) : nullptr};
    if (made == nullptr) {
        return nullptr;
    }
    std::unique_ptr<QObject> object{made->create()};
    auto *const presenter{qobject_cast<sdk::Presenter *>(object.get())};
    if (presenter == nullptr) {
        entry->error = made->isError() ? made->errorString().trimmed() : tr("Its %1 is not a Presenter.").arg(name);
        changed(entry->manifest.id);
        return nullptr;
    }
    presenter->setDocument(m_host->refFor(document));
    // The adapter's child from here on.
    auto adapter{std::make_unique<PluginPresenter>(key, *presenter, this)};
    QObject const *const child{object.release()};
    Q_ASSERT(child->parent() == adapter.get());
    QJSEngine::setObjectOwnership(adapter.get(), QJSEngine::CppOwnership);
    QJSEngine::setObjectOwnership(presenter, QJSEngine::CppOwnership);
    connect(document, &QObject::destroyed, adapter.get(), &QObject::deleteLater);
    connect(document, &QObject::destroyed, this, [this, document] { m_presenters.remove(document); });
    m_presenters.insert(document, adapter.get());
    return adapter.release();
}

InlineSuggester *Plugins::suggesterFor(Document *document, const QString &syntax)
{
    if (document == nullptr) {
        return nullptr;
    }
    const auto [entry, name]{componentFor(&plugins::Manifest::suggesters, syntax)};
    const QString key{entry != nullptr ? entry->manifest.id + u'/' + name : QString{}};
    PluginSuggester *const existing{m_suggesterViews.value(document)};
    if (existing != nullptr && existing->key() == key) {
        return existing;
    }
    if (existing != nullptr) {
        existing->deleteLater();
        m_suggesterViews.remove(document);
    }
    sdk::Suggester *const shared{entry != nullptr ? suggester(*entry, name) : nullptr};
    if (shared == nullptr) {
        return nullptr;
    }
    auto adapter{std::make_unique<PluginSuggester>(key, *shared, m_host->refFor(document), ++m_suggesterSerial, this)};
    QJSEngine::setObjectOwnership(adapter.get(), QJSEngine::CppOwnership);
    connect(document, &QObject::destroyed, adapter.get(), &QObject::deleteLater);
    connect(document, &QObject::destroyed, this, [this, document] { m_suggesterViews.remove(document); });
    m_suggesterViews.insert(document, adapter.get());
    return adapter.release();
}

sdk::Suggester *Plugins::suggester(Entry &entry, const QString &name)
{
    const QString key{entry.manifest.id + u'/' + name};
    if (sdk::Suggester *const made{m_suggesters.value(key)}; made != nullptr) {
        return made;
    }
    QQmlComponent *const made{component(entry, name)};
    if (made == nullptr) {
        return nullptr;
    }
    std::unique_ptr<QObject> object{made->create()};
    auto *const suggester{qobject_cast<sdk::Suggester *>(object.get())};
    if (suggester == nullptr) {
        entry.error = made->isError() ? made->errorString().trimmed() : tr("Its %1 is not a Suggester.").arg(name);
        changed(entry.manifest.id);
        return nullptr;
    }
    // This one's child from here on.
    object->setParent(this);
    QObject const *const child{object.release()};
    Q_ASSERT(child->parent() == this);
    QJSEngine::setObjectOwnership(suggester, QJSEngine::CppOwnership);
    m_suggesters.insert(key, suggester);
    return suggester;
}

bool Plugins::isActive(const QString &id) const
{
    const Entry *const entry{find(id)};
    return entry != nullptr && entry->has(Entry::Active);
}

qint32 Plugins::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant Plugins::data(const QModelIndex &index, qint32 role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const Entry &entry{m_plugins.at(static_cast<std::size_t>(index.row()))};
    const plugins::Manifest &manifest{entry.manifest};
    switch (role) {
    case IdRole:
        return manifest.id;
    case NameRole:
        return manifest.name;
    case VersionRole:
        return manifest.version;
    case DescriptionRole:
        return manifest.description;
    case RepositoryRole:
        return manifest.repository;
    case IconRole:
        return manifest.icon;
    case FolderRole:
        return entry.folder;
    case ErrorRole:
        return entry.error;
    case EnabledRole:
        return entry.has(Entry::Enabled);
    case ActiveRole:
        return entry.has(Entry::Active);
    case DevelopmentRole:
        return entry.has(Entry::Development);
    case CommandsRole: {
        QStringList titles;
        std::ranges::transform(manifest.commands, std::back_inserter(titles), &plugins::Command::title);
        return titles;
    }
    case SettingsRole:
        return settingsOf(manifest.id);
    case UpdateRole:
        return updateOf(entry);
    case RemovedRole:
        return entry.has(Entry::Removed);
    case PendingRole:
        return entry.pending;
    case UnmetRole:
        return entry.unmet;
    case ConflictsRole: {
        QStringList conflicts;
        for (const plugins::Command &command : manifest.commands) {
            if (!command.shortcut.isEmpty() &&
                m_reserved.contains(QKeySequence{command.shortcut}.toString(QKeySequence::PortableText))) {
                conflicts.append(command.title);
            }
        }
        return conflicts;
    }
    default:
        return {};
    }
}

QHash<qint32, QByteArray> Plugins::roleNames() const
{
    return {
        {IdRole, "pluginId"},
        {NameRole, "name"},
        {VersionRole, "version"},
        {DescriptionRole, "description"},
        {RepositoryRole, "repository"},
        {IconRole, "symbol"},
        {FolderRole, "folder"},
        {ErrorRole, "error"},
        {EnabledRole, "on"},
        {ActiveRole, "loaded"},
        {DevelopmentRole, "development"},
        {CommandsRole, "commands"},
        {SettingsRole, "settings"},
        {ConflictsRole, "conflicts"},
        {UpdateRole, "update"},
        {RemovedRole, "removed"},
        {UnmetRole, "unmet"},
        {PendingRole, "pending"},
    };
}

void Plugins::setEnabled(const QString &id, bool enabled)
{
    Entry *const entry{find(id)};
    if (entry == nullptr || entry->has(Entry::Enabled) == enabled) {
        return;
    }
    QSettings settings;
    QStringList disabled{settings.value(disabledKey).toStringList()};
    disabled.removeAll(id);
    if (!enabled) {
        disabled.append(id);
    }
    settings.setValue(disabledKey, disabled);
    entry->flags = enabled ? (entry->flags | Entry::Enabled) : (entry->flags & ~Entry::Enabled);
    changed(id);
    for (const QString &other : resolveDependencies()) {
        changed(other);
    }
    rebuildCommands();
}

PluginCommands *Plugins::commandsIn(const QString &menu) const
{
    return m_commands.value(menu).data();
}

bool Plugins::run(const QString &command, const QUrl &target)
{
    const QString id{owner(command)};
    if (id.isEmpty() || !activate(id)) {
        return false;
    }
    sdk::Command *const handler{m_handlers.value(command).data()};
    if (handler == nullptr) {
        return false;
    }
    handler->triggerOn(target);
    return true;
}

void Plugins::reserveShortcuts(QObject *window)
{
    // Every window has the same: the first one's, before the plugins' items join it.
    if (!m_reserved.isEmpty()) {
        return;
    }
    QStringList reserved;
    for (const QObject *const object : window->findChildren<QObject *>()) {
        // The plugins' own items, made already when the window was.
        if (object->objectName() == "kode.pluginCommand"_L1) {
            continue;
        }
        for (const char *const name : {"shortcut", "sequence"}) {
            if (const QString shortcut{portable(object->property(name))}; !shortcut.isEmpty()) {
                reserved.append(shortcut);
            }
        }
        for (const QVariant &sequence : object->property("sequences").toList()) {
            if (const QString shortcut{portable(sequence)}; !shortcut.isEmpty()) {
                reserved.append(shortcut);
            }
        }
    }
    reserved.removeDuplicates();
    m_reserved = std::move(reserved);
    rebuildCommands();
    if (!m_plugins.empty()) {
        emit dataChanged(index(0), index(count() - 1), {ConflictsRole});
    }
}

qsizetype Plugins::indexOfModule(const QUrl &source) const
{
    const QString module{moduleOf(source)};
    if (module.isEmpty()) {
        return -1;
    }
    const auto found{std::ranges::find_if(m_plugins, [&module](const Entry &entry) {
        return entry.error.isEmpty() && entry.manifest.module == module;
    })};
    return found != m_plugins.end() ? std::distance(m_plugins.begin(), found) : -1;
}

const plugins::Manifest *Plugins::manifest(qsizetype index) const
{
    return index >= 0 && std::cmp_less(index, m_plugins.size())
               ? &m_plugins.at(static_cast<std::size_t>(index)).manifest
               : nullptr;
}

QUrl Plugins::folder(qsizetype index) const
{
    return index >= 0 && std::cmp_less(index, m_plugins.size())
               ? QUrl::fromLocalFile(m_plugins.at(static_cast<std::size_t>(index)).folder)
               : QUrl{};
}

QObject *Plugins::service(const QString &id) const
{
    const Entry *const entry{find(id)};
    return entry != nullptr ? entry->service.get() : nullptr;
}

QVariantList Plugins::settingsOf(const QString &id) const
{
    const Entry *const entry{find(id)};
    QVariantList settings;
    if (entry == nullptr) {
        return settings;
    }
    for (const plugins::Setting &setting : entry->manifest.settings) {
        settings.append(QVariantMap{
            {u"key"_s, setting.key},
            {u"title"_s, setting.title},
            {u"type"_s, setting.type},
            {u"options"_s, setting.options},
            {u"minimum"_s, setting.minimum},
            {u"maximum"_s, setting.maximum},
        });
    }
    return settings;
}

void Plugins::contributedTools(QVariantList &servers, QVariantList &formatters, QVariantList &linters) const
{
    if (safeMode()) {
        return;
    }
    const auto collect = [](const QList<plugins::Tool> &tools, QVariantList &into) {
        for (const plugins::Tool &tool : tools) {
            into.append(QVariantMap{
                {u"syntax"_s, tool.syntax},
                {u"command"_s, tool.command},
                {u"languageId"_s, tool.languageId},
            });
        }
    };
    for (const Entry &plugin : m_plugins) {
        if (!plugin.usable()) {
            continue;
        }
        collect(plugin.manifest.languageServers, servers);
        collect(plugin.manifest.formatters, formatters);
        collect(plugin.manifest.linters, linters);
    }
}

QVariant Plugins::setting(const QString &id, const QString &key) const
{
    const Entry *const entry{find(id)};
    if (entry == nullptr) {
        return {};
    }
    const auto declared{std::ranges::find(entry->manifest.settings, key, &plugins::Setting::key)};
    if (declared != entry->manifest.settings.end() && declared->type == secretType) {
        return secretSetting(id, key);
    }
    const QVariant fallback{declared != entry->manifest.settings.end() ? declared->defaultValue : QVariant{}};
    return QSettings{}.value(settingKey(id, key), fallback);
}

void Plugins::setSetting(const QString &id, const QString &key, const QVariant &value)
{
    const Entry *const entry{find(id)};
    if (entry == nullptr || setting(id, key) == value) {
        return;
    }
    const auto declared{std::ranges::find(entry->manifest.settings, key, &plugins::Setting::key)};
    if (declared != entry->manifest.settings.end() && declared->type == secretType) {
        if (!sdk::Secrets::store(id, key, value.toString())) {
            return;
        }
    } else {
        QSettings{}.setValue(settingKey(id, key), value);
    }
    emit settingChanged(id, key);
}

QString Plugins::secretSetting(const QString &id, const QString &key)
{
    // Kept in Kode's settings before SDK 1.5: moved to the Keychain once read.
    QSettings settings;
    if (const QString old{settings.value(settingKey(id, key)).toString()}; !old.isEmpty()) {
        if (sdk::Secrets::store(id, key, old)) {
            settings.remove(settingKey(id, key));
        }
        return old;
    }
    return sdk::Secrets::read(id, key).value_or(QString{});
}

void Plugins::registerCommand(sdk::Command &command)
{
    m_handlers.insert(command.name(), &command);
}

Plugins::Entry *Plugins::find(const QString &id)
{
    const auto found{std::ranges::find(m_plugins, id, [](const Entry &entry) { return entry.manifest.id; })};
    return found != m_plugins.end() ? &*found : nullptr;
}

const Plugins::Entry *Plugins::find(const QString &id) const
{
    const auto found{std::ranges::find(m_plugins, id, [](const Entry &entry) { return entry.manifest.id; })};
    return found != m_plugins.end() ? &*found : nullptr;
}

QString Plugins::owner(const QString &command) const
{
    for (const Entry &entry : m_plugins) {
        const bool declared{std::ranges::any_of(entry.manifest.commands, [&command](const plugins::Command &each) {
            return each.id == command;
        })};
        if (entry.usable() && (declared || entry.manifest.activationCommands.contains(command))) {
            return entry.manifest.id;
        }
    }
    return {};
}

template <typename Load> void Plugins::guarded(Entry &entry, Load load)
{
    if (entry.has(Entry::Loaded)) {
        load();
        return;
    }
    // Written to disk before: a crash in the library leaves it there for the next launch.
    QSettings settings;
    settings.setValue(loadingKey, entry.manifest.id);
    settings.sync();
    if (load()) {
        entry.flags |= Entry::Loaded;
    }
    settings.remove(loadingKey);
}

QStringList Plugins::resolveDependencies()
{
    QStringList changedIds;
    // Each pass settles at least one plugin's state: no more passes than plugins.
    for (qsizetype pass{0}; pass <= m_plugins.size(); ++pass) {
        bool moved{false};
        for (Entry &entry : m_plugins) {
            QString unmet{unmetDependency(entry)};
            if (unmet == entry.unmet) {
                continue;
            }
            entry.unmet = std::move(unmet);
            moved = true;
            if (!changedIds.contains(entry.manifest.id)) {
                changedIds.append(entry.manifest.id);
            }
        }
        if (!moved) {
            break;
        }
    }
    return changedIds;
}

QString Plugins::unmetDependency(const Entry &entry) const
{
    for (const QString &id : entry.manifest.depends) {
        const Entry *const dependency{find(id)};
        if (dependency == nullptr) {
            return tr("Needs the %1 plugin, which is not installed.").arg(id);
        }
        if (!dependency->usable()) {
            return tr("Needs the %1 plugin, which is off.").arg(dependency->manifest.name);
        }
    }
    return {};
}

void Plugins::addDependencyImports(const Entry &entry)
{
    QStringList pending{entry.manifest.depends};
    QStringList seen;
    while (!pending.isEmpty()) {
        const QString id{pending.takeFirst()};
        const Entry *const dependency{find(id)};
        if (seen.contains(id) || dependency == nullptr) {
            continue;
        }
        seen.append(id);
        m_engine->addImportPath(QDir{dependency->folder}.filePath(u"qml"_s));
        pending.append(dependency->manifest.depends);
    }
}

void Plugins::changed(const QString &id)
{
    const auto found{std::ranges::find(m_plugins, id, [](const Entry &entry) { return entry.manifest.id; })};
    if (found == m_plugins.end()) {
        return;
    }
    const QModelIndex at{index(static_cast<qint32>(std::distance(m_plugins.begin(), found)))};
    emit dataChanged(at, at);
}

} // namespace kode
