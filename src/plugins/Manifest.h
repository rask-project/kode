#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <expected>

// A plugin's kode-plugin.json (docs/PLUGINS.md, section 3).
namespace kode::plugins
{

// A command's `when`: clauses joined by "&&", each `syntax == X`,
// `syntax != X`, `scheme == file|ssh` or `scheme != …`.
struct Condition {
    QString subject;
    // "==" or "!=".
    QString op;
    QString value;
};

struct Command {
    QString id;
    QString title;
    QString icon;
    // File, Edit, View, Navigate, Tools.
    QString menu;
    QString shortcut;
    QList<Condition> when;
};

// A setting the plugin keeps (Plugin.setting()), with its default.
struct Setting {
    QString key;
    QString title;
    QString type;
    QVariant defaultValue;
    // A choice's, each {value, title}.
    QVariantList options;
    // An int's bounds.
    qint64 minimum{0};
    qint64 maximum{1000000};
};

// A component of the module for documents of `syntaxes`: a split's toolbar,
// or how their lines look (docs/PLUGINS.md, section 6).
struct ComponentFor {
    QStringList syntaxes;
    QString component;
};

// A language server, formatter or linter a plugin contributes as data
// (section 6), as the user's own in Settings: taken after theirs, before the
// tables' for their syntax.
struct Tool {
    QString syntax;
    QString command;
    // A server's protocol language id; empty: the syntax in lower case.
    QString languageId;
};

// A component of the module showing files Kode does not edit as text, by
// type (a UTType: public.image) or extension, in a split (section 8).
struct Viewer {
    QStringList types;
    QStringList extensions;
    QString component;
};

// A component of the module in a place of the window (docs/PLUGINS.md, section
// 6): a page of the panel or the sidebar (a title and an SF Symbol), an item
// of the status bar.
struct Place {
    QString component;
    QString title;
    QString icon;
    // A panel page's side until the user moves it: "right" or "bottom".
    QString at;
    // Shown only for a folder holding one of these, or under one that does (".git"); empty: always.
    QStringList folderContains;
    // A panel page's title shown above it; without: the page heads itself (a terminal's tabs).
    static constexpr quint64 Headed{1U};
    quint64 flags{Headed};

    [[nodiscard]] bool headed() const noexcept { return (flags & Headed) != 0U; }
};

struct Manifest {
    QString id;
    QString name;
    QString version;
    QString description;
    QString repository;
    QString license;
    QString module;
    QString icon;
    // A component of the module made once on activation; empty: none.
    QString service;
    QStringList syntaxes;
    QStringList activationCommands;
    QStringList folderContains;
    // The ids of plugins it needs (their QML modules): it stays off while one is missing or off.
    QStringList depends;
    QList<Command> commands;
    QList<Setting> settings;
    QList<ComponentFor> toolbars;
    QList<ComponentFor> presenters;
    QList<ComponentFor> suggesters;
    QList<Tool> languageServers;
    QList<Tool> formatters;
    QList<Tool> linters;
    QList<Viewer> viewers;
    // Text files a component shows instead of their text, the text a toggle away (SVG): same fields.
    QList<Viewer> previews;
    QList<Place> panelPages;
    QList<Place> sidebarPages;
    QList<Place> statusItems;
    // A component under its settings in Settings > Plugins; empty: none.
    QString settingsPage;
    qint32 sdkMajor{0};
    qint32 sdkMinor{0};
};

// The menus a command may go to.
[[nodiscard]] const QStringList &menus();

// `json` read and checked: why not, else the manifest. `sdkMajor`/`sdkMinor`: Kode's SDK.
[[nodiscard]] std::expected<Manifest, QString> readManifest(const QByteArray &json, qint32 sdkMajor, qint32 sdkMinor);

// The component of `list` for `syntax` ("*" in its syntaxes: any); empty: none.
[[nodiscard]] QString componentFor(const QList<ComponentFor> &list, const QString &syntax);

// The component of `viewers` for `fileName`; empty: none.
[[nodiscard]] QString viewerFor(const QList<Viewer> &viewers, const QString &fileName);
// `when` holds for a document of `syntax` and `scheme`.
// `context`: the plugins' keys (`<id>.<key>`, Plugin.setContext()); one not set is empty.
[[nodiscard]] bool holds(
    const QList<Condition> &when,
    const QString &syntax,
    const QString &scheme,
    const QHash<QString, QString> &context = {}
);

} // namespace kode::plugins
