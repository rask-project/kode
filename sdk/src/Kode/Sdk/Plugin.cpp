#include "Plugin.h"

#include "Host.h"
#include "Secrets.h"

#include <QPointer>
#include <QQmlContext>
#include <QQmlEngine>

namespace kode::sdk
{

class PluginAttachedPrivate
{
public:
    QPointer<Host> host;
    Host::PluginInfo info;
};

PluginAttached::PluginAttached(QObject *object) : QObject{object}, d{std::make_unique<PluginAttachedPrivate>()}
{
    d->host = Host::instance();
    const QQmlContext *const context{qmlContext(object)};
    if (d->host == nullptr || context == nullptr) {
        return;
    }
    d->info = d->host->pluginFor(context->baseUrl());
    connect(d->host, &Host::settingChanged, this, [this](const QString &plugin, const QString &key) {
        if (plugin == d->info.id) {
            emit settingChanged(key);
        }
    });
}

PluginAttached::~PluginAttached() = default;

QString PluginAttached::id() const
{
    return d->info.id;
}

QString PluginAttached::name() const
{
    return d->info.name;
}

QString PluginAttached::version() const
{
    return d->info.version;
}

QUrl PluginAttached::folder() const
{
    return d->info.folder;
}

QObject *PluginAttached::service() const
{
    return d->host != nullptr && !d->info.id.isEmpty() ? d->host->service(d->info.id) : nullptr;
}

QVariant PluginAttached::setting(const QString &key) const
{
    return d->host != nullptr && !d->info.id.isEmpty() ? d->host->setting(d->info.id, key) : QVariant{};
}

void PluginAttached::setSetting(const QString &key, const QVariant &value)
{
    if (d->host != nullptr && !d->info.id.isEmpty()) {
        d->host->setSetting(d->info.id, key, value);
    }
}

QString PluginAttached::secret(const QString &key) const
{
    return d->info.id.isEmpty() ? QString{} : Secrets::read(d->info.id, key).value_or(QString{});
}

bool PluginAttached::setSecret(const QString &key, const QString &value)
{
    return !d->info.id.isEmpty() && Secrets::store(d->info.id, key, value).has_value();
}

void PluginAttached::setBadge(const QString &page, const QUrl &folder, const QString &text)
{
    if (d->host != nullptr && !d->info.id.isEmpty()) {
        d->host->setBadge(d->info.id + u'/' + page, folder, text);
    }
}

void PluginAttached::setContext(const QString &key, const QString &value)
{
    if (d->host != nullptr && !d->info.id.isEmpty()) {
        d->host->setContext(d->info.id + u'.' + key, value);
    }
}

void PluginAttached::setActivity(const QString &key, const QString &text)
{
    if (d->host != nullptr && !d->info.id.isEmpty()) {
        d->host->setActivity(d->info.id + u'.' + key, text);
    }
}

void PluginAttached::showPage(const QString &page)
{
    if (d->host != nullptr && !d->info.id.isEmpty()) {
        d->host->showPage(d->info.id + u'/' + page);
    }
}

void PluginAttached::hidePage(const QString &page, const QUrl &folder)
{
    if (d->host != nullptr && !d->info.id.isEmpty()) {
        d->host->hidePage(d->info.id + u'/' + page, folder);
    }
}

PluginAttached *Plugin::qmlAttachedProperties(QObject *object)
{
    // Owned by `object`, its parent.
    return std::make_unique<PluginAttached>(object).release();
}

Command::Command(QObject *parent) : QObject{parent} {}

void Command::setName(const QString &name)
{
    if (m_name == name) {
        return;
    }
    m_name = name;
    emit nameChanged();
}

void Command::trigger()
{
    triggerOn({});
}

void Command::triggerOn(const QUrl &target)
{
    m_target = target;
    emit triggered();
}

void Command::componentComplete()
{
    if (Host *const host{Host::instance()}; host != nullptr && !m_name.isEmpty()) {
        host->registerCommand(*this);
    }
}

Service::Service(QObject *parent) : QObject{parent} {}

QQmlListProperty<QObject> Service::data()
{
    return QQmlListProperty<QObject>{
        this,
        &m_data,
        [](QQmlListProperty<QObject> *list, QObject *object) {
            object->setParent(list->object);
            static_cast<QList<QObject *> *>(list->data)->emplace_back(object);
        },
        [](QQmlListProperty<QObject> *list) { return static_cast<QList<QObject *> *>(list->data)->size(); },
        [](QQmlListProperty<QObject> *list, qsizetype index) {
            return static_cast<QList<QObject *> *>(list->data)->at(index);
        },
        nullptr,
    };
}

} // namespace kode::sdk
