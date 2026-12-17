#pragma once

#include <Kode/Sdk/kodesdk_export.h>

#include <QObject>
#include <QQmlListProperty>
#include <QQmlParserStatus>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

namespace kode::sdk
{

class PluginAttachedPrivate;

// What `Plugin.` tells a plugin's QML about itself: found by the module the
// object's file belongs to.
class KODE_SDK_EXPORT PluginAttached : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    // Where it is installed (its kode-plugin.json there).
    Q_PROPERTY(QUrl folder READ folder CONSTANT)
    // Its service, once activated.
    Q_PROPERTY(QObject *service READ service CONSTANT)
public:
    explicit PluginAttached(QObject *object);
    ~PluginAttached() override;
    PluginAttached(const PluginAttached &) = delete;
    PluginAttached &operator=(const PluginAttached &) = delete;
    PluginAttached(PluginAttached &&) = delete;
    PluginAttached &operator=(PluginAttached &&) = delete;

    [[nodiscard]] QString id() const;
    [[nodiscard]] QString name() const;
    [[nodiscard]] QString version() const;
    [[nodiscard]] QUrl folder() const;
    [[nodiscard]] QObject *service() const;

    // Its own setting `key` (kept by Kode), else the manifest's default.
    Q_INVOKABLE [[nodiscard]] QVariant setting(const QString &key) const;
    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);
    // Its secret `key` in the Keychain (Secrets; SDK 1.5): empty when none or unreadable.
    Q_INVOKABLE [[nodiscard]] QString secret(const QString &key) const;
    // Stored (an empty value removes it); false: the Keychain refused it.
    Q_INVOKABLE bool setSecret(const QString &key, const QString &value);
    // SDK 1.6: a short text on one of its pages' buttons (`page`: the
    // component's name; a count) for the windows on `folder`; empty: none.
    Q_INVOKABLE void setBadge(const QString &page, const QUrl &folder, const QString &text);
    // SDK 1.6: one of its sidebar or panel pages (by component) shown in the active window.
    Q_INVOKABLE void showPage(const QString &page);
    // SDK 1.17: that page hidden in the windows on `folder` (a page's `folder`) that show it (its
    // panel; a sidebar page: Files).
    Q_INVOKABLE void hidePage(const QString &page, const QUrl &folder);
    // SDK 1.7: `key`'s value for its commands' `when` ("<id>.<key> == <value>"); empty: unset.
    Q_INVOKABLE void setContext(const QString &key, const QString &value);
    // SDK 1.20: work in progress (`key`: its own name for it) that quitting Kode would end, told
    // (`text`: what it is, "Claude is answering") when the user quits; empty: done.
    Q_INVOKABLE void setActivity(const QString &key, const QString &text);

signals:
    void settingChanged(const QString &key);

private:
    std::unique_ptr<PluginAttachedPrivate> d;
};

// The attaching type: `Plugin.id`, `Plugin.setting("key")`.
class KODE_SDK_EXPORT Plugin : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Plugin only attaches.")
    QML_ATTACHED(kode::sdk::PluginAttached)
public:
    [[nodiscard]] static PluginAttached *qmlAttachedProperties(QObject *object);
};

// A command of the plugin's manifest, handled: `Command { name:
// "markdown.preview"; onTriggered: … }`. Kode runs it from its menus; from
// the sidebar's (`sidebar/context`, SDK 1.17) with `target` the file or
// folder it was opened on.
class KODE_SDK_EXPORT Command
    : public QObject
    , public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    // SDK 1.17: what the last run was on (the sidebar's entry); empty from the other menus.
    Q_PROPERTY(QUrl target READ target NOTIFY triggered)
public:
    explicit Command(QObject *parent = nullptr);

    [[nodiscard]] QString name() const { return m_name; }
    void setName(const QString &name);
    [[nodiscard]] QUrl target() const { return m_target; }
    void trigger();
    // Runs it on `target` (SDK 1.17).
    void triggerOn(const QUrl &target);

    void classBegin() override {}
    void componentComplete() override;

signals:
    void nameChanged();
    void triggered();

private:
    QString m_name;
    QUrl m_target;
};

// A plugin's service, the component its manifest names: made once when it
// activates, it holds its commands and whatever lasts while Kode runs.
// In QML `PluginService`, leaving `Service` to the plugin's own file.
class KODE_SDK_EXPORT Service : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PluginService)
    Q_PROPERTY(QQmlListProperty<QObject> data READ data CONSTANT)
    Q_CLASSINFO("DefaultProperty", "data")
public:
    explicit Service(QObject *parent = nullptr);

    [[nodiscard]] QQmlListProperty<QObject> data();

private:
    // Its children (owned as such), in order.
    QList<QObject *> m_data;
};

} // namespace kode::sdk
