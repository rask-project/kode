#include "FileIcons.h"
#include "PluginHost.h"
#include "Plugins.h"

#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QStandardPaths>
#include <QUrl>

#include <memory>

int main(int argc, char *argv[])
{
    // In domain order: QSettings reverses it (com.github.rask-project.Kode).
    QCoreApplication::setOrganizationDomain(QStringLiteral("rask-project.github.com"));
    QCoreApplication::setOrganizationName(QStringLiteral("rask-project"));
    QCoreApplication::setApplicationName(QStringLiteral("Kode"));
    QCoreApplication::setApplicationVersion(
        QStringLiteral(KODE_VERSION) + QStringLiteral(" (") + QStringLiteral(KODE_GIT_COMMIT) + QStringLiteral(")")
    );

    const QGuiApplication app{argc, argv};

    // kode [--plugin-folder FOLDER]… [--safe-mode] [FILE | FOLDER] (not --plugin: Qt's own). parse(), not process():
    // unknown options (macOS adds some when launching from the Finder) are ignored rather than fatal.
    QCommandLineParser parser;
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("The file or folder to open."));
    const QCommandLineOption pluginOption{
        QStringLiteral("plugin-folder"),
        QStringLiteral("Loads the plugin built in FOLDER."),
        QStringLiteral("folder")
    };
    const QCommandLineOption safeModeOption{QStringLiteral("safe-mode"), QStringLiteral("Loads no plugin.")};
    parser.addOption(pluginOption);
    parser.addOption(safeModeOption);
    parser.parse(QCoreApplication::arguments());
    const QStringList files{parser.positionalArguments()};
    const QUrl initialFile{files.isEmpty() ? QUrl{} : QUrl::fromLocalFile(QFileInfo{files.first()}.absoluteFilePath())};

    QQmlApplicationEngine engine;
    // The engine owns its image providers.
    engine.addImageProvider(QStringLiteral("fileicon"), std::make_unique<kode::FileIcons>().release());
    engine.addImageProvider(QStringLiteral("codeicon"), std::make_unique<kode::CodeIcons>().release());
    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection
    );
    // Plugins (docs/PLUGINS.md): the installed ones, those being made, none in safe mode (or ⌥ held).
    kode::Plugins &plugins{engine.singletonInstance<kode::PluginHost *>("Kode", "PluginHost")->plugins()};
    QStringList development{parser.values(pluginOption)};
    development.append(qEnvironmentVariable("KODE_PLUGIN_PATH").split(u':', Qt::SkipEmptyParts));
    plugins.setFolders(
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Plugins"),
        development
    );
    plugins.setIndex(QUrl{QStringLiteral(KODE_PLUGINS_INDEX_URL)}, QByteArrayLiteral(KODE_PLUGINS_PUBLIC_KEY));
    plugins.setSafeMode(
        parser.isSet(safeModeOption) || QGuiApplication::queryKeyboardModifiers().testFlag(Qt::AltModifier)
    );
    plugins.scan();
    engine.setInitialProperties({
        {QStringLiteral("initialFile"), initialFile},
    });
    engine.loadFromModule("Kode", "Main");

    return QGuiApplication::exec();
}
