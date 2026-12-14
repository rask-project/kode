#include "Builds.h"

#include <QQmlEngine>

#include <algorithm>

namespace kode::sdk
{

BuildExtension::BuildExtension(QObject *parent) : QObject{parent} {}

BuildExtension::~BuildExtension() = default;

QList<Platform *> BuildExtension::platforms() const
{
    return {};
}

QString BuildExtension::configurationTitle() const
{
    return m_configurationTitle;
}

void BuildExtension::setConfigurationTitle(const QString &title)
{
    if (title != m_configurationTitle) {
        m_configurationTitle = title;
        emit changed();
    }
}

QQmlComponent *BuildExtension::configurationSheet() const
{
    return m_configurationSheet;
}

void BuildExtension::setConfigurationSheet(QQmlComponent *sheet)
{
    if (sheet != m_configurationSheet) {
        m_configurationSheet = sheet;
        emit changed();
    }
}

BuildExtensions &BuildExtensions::instance()
{
    static BuildExtensions extensions;
    return extensions;
}

BuildExtensions *BuildExtensions::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine)
{
    Q_UNUSED(qmlEngine)
    Q_UNUSED(jsEngine)
    BuildExtensions *const extensions{&instance()};
    QQmlEngine::setObjectOwnership(extensions, QQmlEngine::CppOwnership);
    return extensions;
}

QList<QObject *> BuildExtensions::all() const
{
    QList<QObject *> list;
    std::ranges::for_each(m_extensions, [&list](const QPointer<BuildExtension> &extension) {
        if (extension != nullptr) {
            list.append(extension.get());
        }
    });
    return list;
}

QList<Platform *> BuildExtensions::platforms() const
{
    QList<Platform *> list;
    std::ranges::for_each(m_extensions, [&list](const QPointer<BuildExtension> &extension) {
        if (extension != nullptr) {
            list.append(extension->platforms());
        }
    });
    return list;
}

void BuildExtensions::addEnvironment(BuildEnvironment *environment)
{
    if (environment == nullptr || m_environments.contains(environment)) {
        return;
    }
    m_environments.append(environment);
    connect(environment, &QObject::destroyed, this, [this] {
        m_environments.removeAll(nullptr);
        emit changed();
    });
    emit changed();
}

void BuildExtensions::removeEnvironment(BuildEnvironment *environment)
{
    if (environment == nullptr || m_environments.removeAll(environment) == 0) {
        return;
    }
    disconnect(environment, nullptr, this, nullptr);
    emit changed();
}

QList<BuildEnvironment *> BuildExtensions::environments() const
{
    QList<BuildEnvironment *> list;
    std::ranges::for_each(m_environments, [&list](const QPointer<BuildEnvironment> &environment) {
        if (environment != nullptr) {
            list.append(environment.get());
        }
    });
    return list;
}

BuildEnvironment *BuildExtensions::environment(const QString &id) const
{
    const QList<BuildEnvironment *> list{environments()};
    const auto found{std::ranges::find_if(list, [&id](const BuildEnvironment *environment) {
        return environment->id() == id;
    })};
    return found != list.end() ? *found : nullptr;
}

void BuildExtensions::add(BuildExtension *extension)
{
    if (extension == nullptr || m_extensions.contains(extension)) {
        return;
    }
    m_extensions.append(extension);
    std::ranges::for_each(extension->platforms(), [this](const Platform *platform) {
        connect(platform, &Platform::devicesChanged, this, &BuildExtensions::devicesChanged);
    });
    connect(extension, &BuildExtension::changed, this, &BuildExtensions::changed);
    connect(extension, &QObject::destroyed, this, [this] {
        m_extensions.removeAll(nullptr);
        emit changed();
    });
    emit changed();
}

void BuildExtensions::remove(BuildExtension *extension)
{
    if (extension == nullptr || m_extensions.removeAll(extension) == 0) {
        return;
    }
    disconnect(extension, nullptr, this, nullptr);
    std::ranges::for_each(extension->platforms(), [this](const Platform *platform) {
        disconnect(platform, nullptr, this, nullptr);
    });
    emit changed();
}

} // namespace kode::sdk
