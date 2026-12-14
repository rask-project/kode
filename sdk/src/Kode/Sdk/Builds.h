#pragma once

#include <Kode/Sdk/kodesdk_export.h>

#include <QList>
#include <QObject>
#include <QPointer>
#include <QQmlComponent>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

class QQmlEngine;
class QJSEngine;

// SDK 1.10: what one plugin adds to another's builds — the Qt support to the
// CMake plugin's. The build plugin's projects are BuildProjects; another
// plugin gives BuildExtensions (a "New … Configuration" and Platforms) to
// BuildExtensions, and the build plugin reads them there. Neither sees the
// other's types: only these.
namespace kode::sdk
{

// A device a platform deploys to and runs on: id "<platform>:<serial>".
struct PlatformDevice {
    QString id;
    QString name;
    // The platform's own id for it (adb's serial…).
    QString serial;
};

// What a platform deploys and runs: the build folder (on the project's
// machine), its build preset (empty: none), the target, and the run's
// arguments (as typed) and environment ("NAME=value"; "NAME": unset).
struct PlatformRun {
    QString build;
    QString buildPreset;
    QString target;
    QString arguments;
    QStringList environment;
};

// A kind of build the build plugin builds but does not run itself (Qt for
// Android): its apps told by the targets' names, its devices, the commands
// that deploy and run there (for `sh`: "-c", script, $0…; the build plugin
// runs them as its tasks, where the project is).
class KODE_SDK_EXPORT Platform : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    // Its devices' prefix ("android").
    [[nodiscard]] virtual QString id() const = 0;
    // The targets that are its apps; none: not its build.
    [[nodiscard]] virtual QStringList apps(const QStringList &targets) const = 0;
    [[nodiscard]] virtual QList<PlatformDevice> devices() const = 0;
    // Looked for again from `folder` (a host's: there); devicesChanged() then.
    virtual void findDevices(const QUrl &folder) = 0;
    [[nodiscard]] virtual QStringList deploy(const PlatformDevice &device, const PlatformRun &run) const = 0;
    [[nodiscard]] virtual QStringList run(const PlatformDevice &device, const PlatformRun &run) const = 0;
    // What the output shows for run().
    [[nodiscard]] virtual QStringList shownRun(const PlatformDevice &device, const PlatformRun &run) const = 0;
    // Its apps get the run's environment.
    [[nodiscard]] virtual bool takesEnvironment() const = 0;

signals:
    void devicesChanged();
};

// What a build environment runs a command for (SDK 1.19): the project's folder
// (file:// or ssh://), its path and the build folder's where the project is,
// the preset's `container` (the environment's own settings) and environment.
struct EnvironmentRun {
    QUrl folder;
    QString root;
    QString build;
    QVariantMap settings;
    QVariantMap environment;
};

// Where a build's commands run other than the project's machine: a container
// (SDK 1.19). A configuration names it by id (Kode's vendor map's
// `container.type`); the build plugin runs every command of that
// configuration through wrap(). Given to BuildExtensions::addEnvironment().
class KODE_SDK_EXPORT BuildEnvironment : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    // "docker".
    [[nodiscard]] virtual QString id() const = 0;
    // `command` (a program and its arguments) run inside it, as a program and
    // its arguments where the project is; empty: `run.settings` refused.
    [[nodiscard]] virtual QStringList wrap(const EnvironmentRun &run, const QStringList &command) const = 0;
};

// A build plugin's project, as an extension's sheet gets it (`project`).
class KODE_SDK_EXPORT BuildProject : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("A build plugin's project.")
    Q_PROPERTY(QUrl folder READ folder CONSTANT)
public:
    using QObject::QObject;

    [[nodiscard]] virtual QUrl folder() const = 0;
    // A build folder as typed (relative to the project, absolute, ~/…):
    // {binaryDir (as a preset says it: "${sourceDir}/…" inside), shown}; empty: refused (told).
    Q_INVOKABLE virtual QVariantMap buildFolder(const QString &typed) = 0;
    // A configuration added and chosen: for CMake, `preset` a configure
    // preset (written to CMakeUserPresets.json with its build preset, named
    // `name`, or `name`-2…).
    Q_INVOKABLE virtual void addConfiguration(const QString &name, const QVariantMap &preset) = 0;
};

// What a plugin adds to a build plugin's projects.
class KODE_SDK_EXPORT BuildExtension : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // The Configuration menu's item; empty: none.
    Q_PROPERTY(QString configurationTitle READ configurationTitle WRITE setConfigurationTitle NOTIFY changed)
    // Made when the item is chosen, given `project` (a BuildProject) and `behind`, then opened: a Sheet.
    Q_PROPERTY(QQmlComponent *configurationSheet READ configurationSheet WRITE setConfigurationSheet NOTIFY changed)
public:
    explicit BuildExtension(QObject *parent = nullptr);
    ~BuildExtension() override;
    Q_DISABLE_COPY_MOVE(BuildExtension)

    [[nodiscard]] virtual QList<Platform *> platforms() const;
    [[nodiscard]] QString configurationTitle() const;
    void setConfigurationTitle(const QString &title);
    [[nodiscard]] QQmlComponent *configurationSheet() const;
    void setConfigurationSheet(QQmlComponent *sheet);

signals:
    void changed();

private:
    QString m_configurationTitle;
    QPointer<QQmlComponent> m_configurationSheet;
};

// Every plugin's extensions, in the SDK's library (one for all plugins).
class KODE_SDK_EXPORT BuildExtensions : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QList<QObject *> all READ all NOTIFY changed)
public:
    [[nodiscard]] static BuildExtensions &instance();
    static BuildExtensions *create(QQmlEngine *qmlEngine, QJSEngine *jsEngine);

    [[nodiscard]] QList<QObject *> all() const;
    // Every extension's platforms.
    [[nodiscard]] QList<Platform *> platforms() const;
    // Borrowed while it lives.
    Q_INVOKABLE void add(kode::sdk::BuildExtension *extension);
    Q_INVOKABLE void remove(kode::sdk::BuildExtension *extension);
    // SDK 1.19: the environments given, borrowed while each lives. Here, not in
    // BuildExtension: a virtual added there would not be in the vtables of
    // plugins built against an older SDK.
    void addEnvironment(BuildEnvironment *environment);
    void removeEnvironment(BuildEnvironment *environment);
    [[nodiscard]] QList<BuildEnvironment *> environments() const;
    // The one with `id`; none: nullptr.
    [[nodiscard]] BuildEnvironment *environment(const QString &id) const;

signals:
    // Added, removed, or one changed (its title, its sheet).
    void changed();
    // A platform's devices.
    void devicesChanged();

private:
    BuildExtensions() = default;

    QList<QPointer<BuildExtension>> m_extensions;
    QList<QPointer<BuildEnvironment>> m_environments;
};

} // namespace kode::sdk
