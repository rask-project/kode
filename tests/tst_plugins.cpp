#include "tst_plugins.h"

#include "Manifest.h"
#include "OpenDocuments.h"
#include "PluginHost.h"
#include "Plugins.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QQmlEngine>
#include <QSettings>
#include <QTest>

using namespace Qt::StringLiterals;

namespace
{

const QString helloFolder{QStringLiteral(KODE_TEST_PLUGIN)};

QByteArray manifestWith(const QString &replace, const QString &with)
{
    QByteArray json{
        R"({"id": "demo", "name": "Demo", "version": "1.0.0", "sdk": "1.0", "module": "KodePlugins.Demo",
            "contributes": {"commands": [{"id": "demo.run", "title": "Run"}]}})"_ba
    };
    if (!replace.isEmpty()) {
        json.replace(replace.toUtf8(), with.toUtf8());
    }
    return json;
}

QString writePlugin(const QTemporaryDir &dir, const QString &folder, const QByteArray &manifest)
{
    const QString path{dir.filePath(folder)};
    QDir{}.mkpath(path);
    QFile file{path + u"/kode-plugin.json"_s};
    if (file.open(QIODevice::WriteOnly)) {
        file.write(manifest);
    }
    return path;
}

QUrl createFile(const QTemporaryDir &dir, const QString &name)
{
    QFile file{dir.filePath(name)};
    if (file.open(QIODevice::WriteOnly)) {
        file.write("text\n");
    }
    return QUrl::fromLocalFile(file.fileName());
}

struct Kode {
    QQmlEngine engine;
    kode::OpenDocuments documents;
    kode::PluginHost host{documents, &engine};

    explicit Kode(const QString &installed = {}, const QStringList &development = {helloFolder})
    {
        host.plugins().setFolders(installed, development);
        host.plugins().scan();
    }

    [[nodiscard]] kode::Plugins &plugins() const { return host.plugins(); }
    [[nodiscard]] QObject *service() const { return plugins().service(u"hello"_s); }
};

QVariant roleOf(const kode::Plugins &plugins, const QString &id, qint32 role)
{
    for (qint32 row{0}; row < plugins.rowCount(); ++row) {
        if (plugins.data(plugins.index(row), kode::Plugins::IdRole).toString() == id) {
            return plugins.data(plugins.index(row), role);
        }
    }
    return {};
}

} // namespace

void TestPlugins::initTestCase()
{
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
}

void TestPlugins::init()
{
    QSettings{}.clear();
}

void TestPlugins::readsAManifest()
{
    QFile file{helloFolder + u"/kode-plugin.json"_s};
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto manifest{kode::plugins::readManifest(file.readAll(), 1, 0)};
    QVERIFY2(manifest.has_value(), qPrintable(manifest.error()));
    QCOMPARE(manifest->id, u"hello"_s);
    QCOMPARE(manifest->module, u"KodePlugins.Hello"_s);
    QCOMPARE(manifest->service, u"Service"_s);
    QCOMPARE(manifest->syntaxes, QStringList{u"Markdown"_s});
    QCOMPARE(manifest->commands.size(), 2);
    QCOMPARE(manifest->commands.at(1).menu, u"View"_s);
    QCOMPARE(manifest->commands.at(1).when.size(), 2);
    QCOMPARE(manifest->settings.constFirst().defaultValue.toString(), u"Hello"_s);

    // Its default menu.
    const auto demo{kode::plugins::readManifest(manifestWith({}, {}), 1, 0)};
    QVERIFY(demo.has_value());
    QCOMPARE(demo->commands.constFirst().menu, u"Tools"_s);
}

void TestPlugins::refusesManifests_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("reason");
    QTest::newRow("not JSON") << "{"_ba << u"not valid JSON"_s;
    QTest::newRow("bad id") << manifestWith(u"\"demo\""_s, u"\"Demo!\""_s) << u"lowercase"_s;
    QTest::newRow("no version") << manifestWith(u"\"1.0.0\""_s, u"\"\""_s) << u"version"_s;
    QTest::newRow("module") << manifestWith(u"KodePlugins.Demo"_s, u"Demo"_s) << u"KodePlugins"_s;
    QTest::newRow("older SDK major") << manifestWith(u"\"1.0\""_s, u"\"0.9\""_s) << u"another version"_s;
    QTest::newRow("newer SDK") << manifestWith(u"\"1.0\""_s, u"\"1.4\""_s) << u"newer Kode"_s;
    QTest::newRow("command id") << manifestWith(u"demo.run"_s, u"other.run"_s) << u"starting with"_s;
    QTest::newRow("menu") << manifestWith(u"\"title\": \"Run\""_s, u"\"title\": \"Run\", \"menu\": \"Help\""_s)
                          << u"unknown menu"_s;
    QTest::newRow("condition") << manifestWith(u"\"title\": \"Run\""_s, u"\"title\": \"Run\", \"when\": \"x > 1\""_s)
                               << u"not understood"_s;
}

void TestPlugins::refusesManifests()
{
    QFETCH(QByteArray, json);
    QFETCH(QString, reason);
    const auto manifest{kode::plugins::readManifest(json, 1, 2)};
    QVERIFY(!manifest.has_value());
    QVERIFY2(manifest.error().contains(reason), qPrintable(manifest.error()));
}

void TestPlugins::evaluatesConditions()
{
    using kode::plugins::Condition;
    const QList<Condition> markdownFile{
        {.subject = u"syntax"_s, .op = u"=="_s, .value = u"Markdown"_s},
        {.subject = u"scheme"_s, .op = u"=="_s, .value = u"file"_s},
    };
    QVERIFY(kode::plugins::holds(markdownFile, u"Markdown"_s, u"file"_s));
    QVERIFY(!kode::plugins::holds(markdownFile, u"Markdown"_s, u"ssh"_s));
    QVERIFY(!kode::plugins::holds(markdownFile, u"C++"_s, u"file"_s));
    QVERIFY(kode::plugins::holds({{.subject = u"syntax"_s, .op = u"!="_s, .value = u"C++"_s}}, u"Python"_s, u"file"_s));
    QVERIFY(kode::plugins::holds({}, {}, {}));
}

void TestPlugins::listsThePluginsFound()
{
    const QString installed{m_files.filePath(u"installed"_s)};
    writePlugin(m_files, u"installed/demo"_s, manifestWith({}, {}));
    writePlugin(m_files, u"installed/misnamed"_s, manifestWith({}, {}));
    writePlugin(m_files, u"installed/broken"_s, "{"_ba);
    QDir{}.mkpath(installed + u"/empty"_s);
    // Being made: replaces an installed one of its id.
    writePlugin(m_files, u"installed/hello"_s, manifestWith(u"\"demo"_s, u"\"hello"_s));

    const Kode kode{installed};
    const kode::Plugins &plugins{kode.plugins()};
    QCOMPARE(plugins.count(), 5);
    QVERIFY(roleOf(plugins, u"demo"_s, kode::Plugins::ErrorRole).toString().isEmpty());
    QVERIFY(roleOf(plugins, u"misnamed"_s, kode::Plugins::ErrorRole).toString().contains(u"folder's name"_s));
    QVERIFY(roleOf(plugins, u"broken"_s, kode::Plugins::ErrorRole).toString().contains(u"JSON"_s));
    QVERIFY(roleOf(plugins, u"empty"_s, kode::Plugins::ErrorRole).toString().contains(u"no kode-plugin.json"_s));
    QCOMPARE(roleOf(plugins, u"hello"_s, kode::Plugins::NameRole).toString(), u"Hello"_s);
    QVERIFY(roleOf(plugins, u"hello"_s, kode::Plugins::DevelopmentRole).toBool());
    QVERIFY(roleOf(plugins, u"hello"_s, kode::Plugins::EnabledRole).toBool());
    QVERIFY(!roleOf(plugins, u"hello"_s, kode::Plugins::ActiveRole).toBool());
}

void TestPlugins::showsCommandsWithoutLoading()
{
    Kode kode;
    const kode::PluginCommands *const tools{kode.plugins().commandsIn(u"Tools"_s)};
    QCOMPARE(tools->count(), 1);
    QCOMPARE(tools->data(tools->index(0), kode::PluginCommands::TitleRole).toString(), u"Greet"_s);
    QCOMPARE(tools->data(tools->index(0), kode::PluginCommands::ShortcutRole).toString(), u"Ctrl+Alt+Shift+H"_s);
    QVERIFY(!kode.plugins().isActive(u"hello"_s));

    // Shown while its condition holds; a Markdown document also activates the plugin.
    const kode::PluginCommands *const view{kode.plugins().commandsIn(u"View"_s)};
    QCOMPARE(view->count(), 0);
    kode.host.setActiveDocument(kode.documents.open(createFile(m_files, u"plain.txt"_s)));
    QCOMPARE(view->count(), 0);
    QVERIFY(!kode.plugins().isActive(u"hello"_s));
    QCOMPARE(kode.plugins().commandsIn(u"Edit"_s)->count(), 0);
}

void TestPlugins::activatesOnACommand()
{
    Kode kode;
    QCOMPARE(kode.service(), nullptr);
    kode.plugins().run(u"hello.greet"_s);
    QVERIFY(kode.plugins().isActive(u"hello"_s));
    QVERIFY2(
        kode.service() != nullptr,
        qPrintable(roleOf(kode.plugins(), u"hello"_s, kode::Plugins::ErrorRole).toString())
    );
    QCOMPARE(kode.service()->property("greeted").toInt(), 1);
    // Its C++ and its own setting, read through Plugin.
    QCOMPARE(kode.service()->property("lastGreeting").toString(), u"Hello, Kode"_s);
    QCOMPARE(kode.service()->property("pluginId").toString(), u"hello"_s);
    kode.plugins().run(u"hello.greet"_s);
    QCOMPARE(kode.service()->property("greeted").toInt(), 2);
    // Not a plugin's command: nothing.
    kode.plugins().run(u"other.command"_s);
}

void TestPlugins::activatesForASyntax()
{
    Kode kode;
    kode.host.setActiveDocument(kode.documents.open(createFile(m_files, u"notes.md"_s)));
    QVERIFY(kode.plugins().isActive(u"hello"_s));
    const kode::PluginCommands *const view{kode.plugins().commandsIn(u"View"_s)};
    QCOMPARE(view->count(), 1);
    QCOMPARE(view->data(view->index(0), kode::PluginCommands::TitleRole).toString(), u"Markdown Only"_s);
}

void TestPlugins::activatesForAFolder()
{
    const QString folder{writePlugin(
        m_files,
        u"folder"_s,
        manifestWith(u"\"contributes\""_s, u"\"activation\": {\"folderContains\": [\".git\"]}, \"contributes\""_s)
    )};
    Kode kode{{}, {folder}};
    QDir{}.mkpath(m_files.filePath(u"project/.git"_s));
    kode.host.setActiveFolder(QUrl::fromLocalFile(m_files.filePath(u"elsewhere"_s)));
    QTest::qWait(100);
    QVERIFY(!kode.plugins().isActive(u"demo"_s));
    kode.host.setActiveFolder(QUrl::fromLocalFile(m_files.filePath(u"project"_s)));
    QTRY_VERIFY(kode.plugins().isActive(u"demo"_s));
}

void TestPlugins::disablesThePluginKodeEndedLoading()
{
    QSettings{}.setValue(u"plugins/loading"_s, u"hello"_s);
    Kode kode;
    QCOMPARE(kode.plugins().crashed(), u"Hello"_s);
    QVERIFY(!roleOf(kode.plugins(), u"hello"_s, kode::Plugins::EnabledRole).toBool());
    QVERIFY(!kode.plugins().activate(u"hello"_s));
    QVERIFY(!QSettings{}.contains(u"plugins/loading"_s));

    // Still off at the next launch, told no more.
    const Kode next;
    QVERIFY(next.plugins().crashed().isEmpty());
    QVERIFY(!roleOf(next.plugins(), u"hello"_s, kode::Plugins::EnabledRole).toBool());

    // A load that ends well leaves no mark.
    next.plugins().setEnabled(u"hello"_s, true);
    QVERIFY(next.plugins().activate(u"hello"_s));
    QVERIFY(!QSettings{}.contains(u"plugins/loading"_s));
}

void TestPlugins::loadsNothingInSafeMode()
{
    Kode kode;
    kode.plugins().setSafeMode(true);
    kode.plugins().run(u"hello.greet"_s);
    QVERIFY(!kode.plugins().isActive(u"hello"_s));
    QCOMPARE(kode.plugins().commandsIn(u"Tools"_s)->count(), 1);
}

void TestPlugins::givesWayToKodesShortcuts()
{
    Kode kode;
    QObject window;
    QAction kodes{&window};
    kodes.setShortcut(QKeySequence{u"Ctrl+Alt+Shift+H"_s});
    QObject standard{&window};
    standard.setProperty("shortcut", static_cast<qint32>(QKeySequence::Copy));
    kode.plugins().reserveShortcuts(&window);

    const kode::PluginCommands *const tools{kode.plugins().commandsIn(u"Tools"_s)};
    QCOMPARE(tools->data(tools->index(0), kode::PluginCommands::ShortcutRole).toString(), QString{});
    QCOMPARE(roleOf(kode.plugins(), u"hello"_s, kode::Plugins::ConflictsRole).toStringList(), QStringList{u"Greet"_s});
    kode.host.setActiveDocument(kode.documents.open(createFile(m_files, u"shortcuts.md"_s)));
    const kode::PluginCommands *const view{kode.plugins().commandsIn(u"View"_s)};
    QCOMPARE(view->data(view->index(0), kode::PluginCommands::ShortcutRole).toString(), u"Ctrl+Alt+Shift+J"_s);
}

void TestPlugins::keepsSettings()
{
    Kode kode;
    kode::Plugins &plugins{kode.plugins()};
    QCOMPARE(plugins.setting(u"hello"_s, u"greeting"_s).toString(), u"Hello"_s);
    plugins.setSetting(u"hello"_s, u"greeting"_s, u"Hi"_s);
    QCOMPARE(plugins.setting(u"hello"_s, u"greeting"_s).toString(), u"Hi"_s);
    plugins.run(u"hello.greet"_s);
    QCOMPARE(kode.service()->property("lastGreeting").toString(), u"Hi, Kode"_s);
    QCOMPARE(plugins.setting(u"nobody"_s, u"greeting"_s), QVariant{});
}

void TestPlugins::hidesADisabledPluginsCommands()
{
    Kode kode;
    kode.plugins().setEnabled(u"hello"_s, false);
    QCOMPARE(kode.plugins().commandsIn(u"Tools"_s)->count(), 0);
    kode.plugins().run(u"hello.greet"_s);
    QVERIFY(!kode.plugins().isActive(u"hello"_s));
    QVERIFY(QSettings{}.value(u"plugins/disabled"_s).toStringList().contains(u"hello"_s));
    kode.plugins().setEnabled(u"hello"_s, true);
    QCOMPARE(kode.plugins().commandsIn(u"Tools"_s)->count(), 1);
}

QTEST_MAIN(TestPlugins)
