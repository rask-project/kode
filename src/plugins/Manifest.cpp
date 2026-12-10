#include "Manifest.h"

#include "FileTypes.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QKeySequence>
#include <QRegularExpression>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins
{

namespace
{

QString tr(const char *text)
{
    return QCoreApplication::translate("Manifest", text);
}

QStringList strings(const QJsonValue &value)
{
    QStringList list;
    for (const auto &item : value.toArray()) {
        if (item.isString()) {
            list.emplace_back(item.toString());
        }
    }
    return list;
}

std::expected<QList<Condition>, QString> readCondition(const QString &when)
{
    QList<Condition> conditions;
    if (when.trimmed().isEmpty()) {
        return conditions;
    }
    // `syntax`, `scheme`, or a key the plugin sets (`Plugin.setContext()`): `<id>.<key>`.
    static const QRegularExpression clause{
        u"^\\s*(syntax|scheme|[a-z0-9][a-z0-9-]*\\.[A-Za-z][A-Za-z0-9]*)\\s*(==|!=)\\s*(.+?)\\s*$"_s
    };
    for (const QString &part : when.split(u"&&"_s)) {
        const QRegularExpressionMatch match{clause.match(part)};
        if (!match.hasMatch()) {
            return std::unexpected{tr("Its condition “%1” is not understood.").arg(part.trimmed())};
        }
        conditions.emplace_back(
            Condition{.subject = match.captured(1), .op = match.captured(2), .value = match.captured(3)}
        );
    }
    return conditions;
}

std::expected<Command, QString> readCommand(const QJsonObject &object, const QString &prefix)
{
    Command command{
        .id = object.value(u"id"_s).toString(),
        .title = object.value(u"title"_s).toString(),
        .icon = object.value(u"icon"_s).toString(),
        .menu = object.value(u"menu"_s).toString(u"Tools"_s),
        .shortcut = object.value(u"shortcut"_s).toString(),
        .when = {},
    };
    if (!command.id.startsWith(prefix) || command.title.isEmpty()) {
        return std::unexpected{tr("A command needs a title and an id starting with “%1”.").arg(prefix)};
    }
    if (!menus().contains(command.menu)) {
        return std::unexpected{tr("The command %1 goes to an unknown menu, %2.").arg(command.id, command.menu)};
    }
    if (!command.shortcut.isEmpty() && QKeySequence{command.shortcut}.isEmpty()) {
        return std::unexpected{tr("The command %1's shortcut is not understood.").arg(command.id)};
    }
    auto when{readCondition(object.value(u"when"_s).toString())};
    if (!when) {
        return std::unexpected{when.error()};
    }
    const auto foreign{std::ranges::find_if(*when, [&prefix](const Condition &condition) {
        return condition.subject != u"syntax"_s && condition.subject != u"scheme"_s &&
               !condition.subject.startsWith(prefix);
    })};
    if (foreign != when->end()) {
        return std::unexpected{
            tr("The command %1's condition reads another plugin's key, %2.").arg(command.id, foreign->subject)
        };
    }
    command.when = std::move(*when);
    return command;
}

std::expected<QList<Setting>, QString> readSettings(const QJsonArray &array)
{
    static const QStringList types{u"bool"_s, u"int"_s, u"string"_s, u"choice"_s, u"folder"_s, u"secret"_s};
    QList<Setting> settings;
    for (const auto &value : array) {
        const QJsonObject object{value.toObject()};
        Setting setting{
            .key = object.value(u"key"_s).toString(),
            .title = object.value(u"title"_s).toString(),
            .type = object.value(u"type"_s).toString(),
            .defaultValue = object.value(u"default"_s).toVariant(),
            .options = {},
            .minimum = object.value(u"min"_s).toInteger(0),
            .maximum = object.value(u"max"_s).toInteger(1000000),
        };
        if (setting.key.isEmpty() || setting.title.isEmpty() || !types.contains(setting.type)) {
            return std::unexpected{tr("A setting needs a key, a title and a known type.")};
        }
        // A choice's options: {value, title}, or a value alone (its own title).
        for (const auto &option : object.value(u"options"_s).toArray()) {
            const QJsonObject pair{option.toObject()};
            const QString value{option.isString() ? option.toString() : pair.value(u"value"_s).toString()};
            const QString title{pair.value(u"title"_s).toString(value)};
            setting.options.append(QVariantMap{{u"value"_s, value}, {u"title"_s, title}});
        }
        if (setting.type == u"choice"_s && setting.options.isEmpty()) {
            return std::unexpected{tr("A choice setting needs its options.")};
        }
        settings.emplace_back(std::move(setting));
    }
    return settings;
}

std::expected<void, QString> checkIdentity(const Manifest &manifest, qint32 sdkMajor, qint32 sdkMinor)
{
    static const QRegularExpression id{u"^[a-z0-9][a-z0-9-]*$"_s};
    static const QRegularExpression module{u"^KodePlugins\\.[A-Z][A-Za-z0-9]*$"_s};
    if (!id.match(manifest.id).hasMatch()) {
        return std::unexpected{tr("Its id must be lowercase letters, digits and dashes.")};
    }
    if (manifest.name.isEmpty() || manifest.version.isEmpty()) {
        return std::unexpected{tr("It needs a name and a version.")};
    }
    if (!module.match(manifest.module).hasMatch()) {
        return std::unexpected{tr("Its module must be named KodePlugins.<Name>.")};
    }
    if (manifest.sdkMajor != sdkMajor) {
        return std::unexpected{tr("It was made for another version of Kode (SDK %1).").arg(manifest.sdkMajor)};
    }
    if (manifest.sdkMinor > sdkMinor) {
        return std::unexpected{tr("It needs a newer Kode (SDK %1.%2).").arg(manifest.sdkMajor).arg(manifest.sdkMinor)};
    }
    return {};
}

std::expected<QList<ComponentFor>, QString> readComponents(const QJsonArray &array, const QString &kind)
{
    static const QRegularExpression name{u"^[A-Z][A-Za-z0-9]*$"_s};
    QList<ComponentFor> components;
    for (const auto &value : array) {
        const QJsonObject object{value.toObject()};
        ComponentFor component{
            .syntaxes = strings(object.value(u"syntaxes"_s)),
            .component = object.value(u"component"_s).toString()
        };
        if (component.syntaxes.isEmpty() || !name.match(component.component).hasMatch()) {
            return std::unexpected{tr("Each of its %1 needs syntaxes and a component.").arg(kind)};
        }
        components.emplace_back(std::move(component));
    }
    return components;
}

// The tools a plugin contributes as data (section 6); `languageId`: only a server's.
std::expected<QList<Tool>, QString> readTools(const QJsonArray &array, const QString &kind, bool languageId)
{
    QList<Tool> tools;
    for (const auto &value : array) {
        const QJsonObject object{value.toObject()};
        Tool tool{
            .syntax = object.value(u"syntax"_s).toString(),
            .command = object.value(u"command"_s).toString(),
            .languageId = languageId ? object.value(u"languageId"_s).toString() : QString{},
        };
        if (tool.syntax.isEmpty() || tool.command.isEmpty()) {
            return std::unexpected{tr("Each of its %1 needs a syntax and a command.").arg(kind)};
        }
        tools.emplace_back(std::move(tool));
    }
    return tools;
}

std::expected<QList<Viewer>, QString> readViewers(const QJsonArray &array)
{
    static const QRegularExpression name{u"^[A-Z][A-Za-z0-9]*$"_s};
    QList<Viewer> viewers;
    for (const auto &value : array) {
        const QJsonObject object{value.toObject()};
        Viewer viewer{
            .types = strings(object.value(u"types"_s)),
            .extensions = strings(object.value(u"extensions"_s)),
            .component = object.value(u"component"_s).toString(),
        };
        if ((viewer.types.isEmpty() && viewer.extensions.isEmpty()) || !name.match(viewer.component).hasMatch()) {
            return std::unexpected{tr("Each of its viewers needs types or extensions and a component.")};
        }
        viewers.emplace_back(std::move(viewer));
    }
    return viewers;
}

// `kind`'s places; `titled`: each needs a title and an icon.
std::expected<QList<Place>, QString> readPlaces(const QJsonArray &array, const QString &kind, bool titled)
{
    static const QRegularExpression name{u"^[A-Z][A-Za-z0-9]*$"_s};
    QList<Place> places;
    for (const auto &value : array) {
        const QJsonObject object{value.toObject()};
        Place place{
            .component = object.value(u"component"_s).toString(),
            .title = object.value(u"title"_s).toString(),
            .icon = object.value(u"icon"_s).toString(),
            .at = object.value(u"at"_s).toString(u"right"_s),
            .folderContains = strings(object.value(u"folderContains"_s)),
            .flags = object.value(u"titled"_s).toBool(true) ? Place::Headed : 0U,
        };
        if (place.at != u"right"_s && place.at != u"bottom"_s) {
            return std::unexpected{tr("Each of its %1 is at the right or at the bottom.").arg(kind)};
        }
        if (!name.match(place.component).hasMatch() || (titled && (place.title.isEmpty() || place.icon.isEmpty()))) {
            return std::unexpected{
                titled ? tr("Each of its %1 needs a component, a title and an icon.").arg(kind)
                       : tr("Each of its %1 needs a component.").arg(kind)
            };
        }
        places.emplace_back(std::move(place));
    }
    return places;
}

std::expected<void, QString> readPlacesOf(Manifest &manifest, const QJsonObject &contributes)
{
    static const QRegularExpression name{u"^[A-Z][A-Za-z0-9]*$"_s};
    auto panelPages{readPlaces(contributes.value(u"panelPages"_s).toArray(), u"panel pages"_s, true)};
    if (!panelPages) {
        return std::unexpected{panelPages.error()};
    }
    manifest.panelPages = std::move(*panelPages);
    auto sidebarPages{readPlaces(contributes.value(u"sidebarPages"_s).toArray(), u"sidebar pages"_s, true)};
    if (!sidebarPages) {
        return std::unexpected{sidebarPages.error()};
    }
    manifest.sidebarPages = std::move(*sidebarPages);
    auto statusItems{readPlaces(contributes.value(u"statusItems"_s).toArray(), u"status items"_s, false)};
    if (!statusItems) {
        return std::unexpected{statusItems.error()};
    }
    manifest.statusItems = std::move(*statusItems);
    manifest.settingsPage = contributes.value(u"settingsPage"_s).toString();
    if (!manifest.settingsPage.isEmpty() && !name.match(manifest.settingsPage).hasMatch()) {
        return std::unexpected{tr("Its settingsPage must be a component's name.")};
    }
    return {};
}

std::expected<void, QString> readContributions(Manifest &manifest, const QJsonObject &contributes)
{
    if (auto places{readPlacesOf(manifest, contributes)}; !places) {
        return places;
    }
    auto toolbars{readComponents(contributes.value(u"toolbars"_s).toArray(), u"toolbars"_s)};
    if (!toolbars) {
        return std::unexpected{toolbars.error()};
    }
    manifest.toolbars = std::move(*toolbars);
    auto presenters{readComponents(contributes.value(u"presenters"_s).toArray(), u"presenters"_s)};
    if (!presenters) {
        return std::unexpected{presenters.error()};
    }
    manifest.presenters = std::move(*presenters);
    auto suggesters{readComponents(contributes.value(u"suggesters"_s).toArray(), u"suggesters"_s)};
    if (!suggesters) {
        return std::unexpected{suggesters.error()};
    }
    manifest.suggesters = std::move(*suggesters);
    auto languageServers{readTools(contributes.value(u"languageServers"_s).toArray(), u"language servers"_s, true)};
    if (!languageServers) {
        return std::unexpected{languageServers.error()};
    }
    manifest.languageServers = std::move(*languageServers);
    auto formatters{readTools(contributes.value(u"formatters"_s).toArray(), u"formatters"_s, false)};
    if (!formatters) {
        return std::unexpected{formatters.error()};
    }
    manifest.formatters = std::move(*formatters);
    auto linters{readTools(contributes.value(u"linters"_s).toArray(), u"linters"_s, false)};
    if (!linters) {
        return std::unexpected{linters.error()};
    }
    manifest.linters = std::move(*linters);
    auto viewers{readViewers(contributes.value(u"viewers"_s).toArray())};
    if (!viewers) {
        return std::unexpected{viewers.error()};
    }
    manifest.viewers = std::move(*viewers);
    auto previews{readViewers(contributes.value(u"previews"_s).toArray())};
    if (!previews) {
        return std::unexpected{previews.error()};
    }
    manifest.previews = std::move(*previews);
    for (const auto &value : contributes.value(u"commands"_s).toArray()) {
        auto command{readCommand(value.toObject(), manifest.id + u'.')};
        if (!command) {
            return std::unexpected{command.error()};
        }
        manifest.commands.emplace_back(std::move(*command));
    }
    auto settings{readSettings(contributes.value(u"settings"_s).toArray())};
    if (!settings) {
        return std::unexpected{settings.error()};
    }
    manifest.settings = std::move(*settings);
    return {};
}

} // namespace

const QStringList &menus()
{
    static const QStringList
        names{u"File"_s, u"Edit"_s, u"View"_s, u"Navigate"_s, u"Tools"_s, u"editor/context"_s, u"sidebar/context"_s};
    return names;
}

std::expected<Manifest, QString> readManifest(const QByteArray &json, qint32 sdkMajor, qint32 sdkMinor)
{
    QJsonParseError error{};
    const QJsonDocument document{QJsonDocument::fromJson(json, &error)};
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return std::unexpected{tr("Its kode-plugin.json is not valid JSON.")};
    }
    const QJsonObject root{document.object()};
    const QStringList sdk{root.value(u"sdk"_s).toString().split(u'.')};
    const QJsonObject activation{root.value(u"activation"_s).toObject()};
    Manifest manifest{
        .id = root.value(u"id"_s).toString(),
        .name = root.value(u"name"_s).toString(),
        .version = root.value(u"version"_s).toString(),
        .description = root.value(u"description"_s).toString(),
        .repository = root.value(u"repository"_s).toString(),
        .license = root.value(u"license"_s).toString(),
        .module = root.value(u"module"_s).toString(),
        .icon = root.value(u"icon"_s).toString(),
        .service = root.value(u"service"_s).toString(),
        .syntaxes = strings(activation.value(u"syntaxes"_s)),
        .activationCommands = strings(activation.value(u"commands"_s)),
        .folderContains = strings(activation.value(u"folderContains"_s)),
        .depends = strings(root.value(u"depends"_s)),
        .commands = {},
        .settings = {},
        .toolbars = {},
        .presenters = {},
        .suggesters = {},
        .languageServers = {},
        .formatters = {},
        .linters = {},
        .viewers = {},
        .previews = {},
        .panelPages = {},
        .sidebarPages = {},
        .statusItems = {},
        .settingsPage = {},
        .sdkMajor = sdk.size() == 2 ? sdk.at(0).toInt() : 0,
        .sdkMinor = sdk.size() == 2 ? sdk.at(1).toInt() : 0,
    };
    if (auto identity{checkIdentity(manifest, sdkMajor, sdkMinor)}; !identity) {
        return std::unexpected{identity.error()};
    }
    if (manifest.depends.contains(manifest.id)) {
        return std::unexpected{tr("It depends on itself.")};
    }
    if (auto contributions{readContributions(manifest, root.value(u"contributes"_s).toObject())}; !contributions) {
        return std::unexpected{contributions.error()};
    }
    return manifest;
}

QString componentFor(const QList<ComponentFor> &list, const QString &syntax)
{
    const auto found{std::ranges::find_if(list, [&syntax](const ComponentFor &component) {
        return component.syntaxes.contains(syntax) || component.syntaxes.contains(u"*"_s);
    })};
    return found != list.end() ? found->component : QString{};
}

QString viewerFor(const QList<Viewer> &viewers, const QString &fileName)
{
    const QString extension{fileName.section(u'.', -1).toLower()};
    const bool hasExtension{fileName.contains(u'.')};
    const auto found{std::ranges::find_if(viewers, [&](const Viewer &viewer) {
        return (hasExtension && viewer.extensions.contains(extension, Qt::CaseInsensitive)) ||
               std::ranges::any_of(viewer.types, [&fileName](const QString &type) {
                   return conformsToType(fileName, type);
               });
    })};
    return found != viewers.end() ? found->component : QString{};
}

bool holds(
    const QList<Condition> &when,
    const QString &syntax,
    const QString &scheme,
    const QHash<QString, QString> &context
)
{
    return std::ranges::all_of(when, [&](const Condition &condition) {
        const QString actual{
            condition.subject == QLatin1String("syntax")
                ? syntax
                : (condition.subject == QLatin1String("scheme") ? scheme : context.value(condition.subject))
        };
        return (actual == condition.value) == (condition.op == QLatin1String("=="));
    });
}

} // namespace kode::plugins
