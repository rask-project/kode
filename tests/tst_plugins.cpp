#include "tst_plugins.h"

#include "Document.h"
#include "Manifest.h"
#include "OpenDocuments.h"
#include "PluginHost.h"
#include "PluginViews.h"
#include "Plugins.h"
#include "TextDocument.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QQmlEngine>
#include <QSettings>
#include <QSignalSpy>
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

// `folder` (under `dir`) zipped as the Finder and package-plugin do: the folder at the top.
QUrl zip(const QTemporaryDir &dir, const QString &folder, const QString &name)
{
    const QString path{dir.filePath(name)};
    QProcess::execute(u"/usr/bin/ditto"_s, {u"-c"_s, u"-k"_s, u"--keepParent"_s, dir.filePath(folder), path});
    return QUrl::fromLocalFile(path);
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
    QTest::newRow("viewer"
    ) << manifestWith(u"\"commands\""_s, u"\"viewers\": [{\"types\": [\"public.image\"]}], \"commands\""_s)
      << u"viewers"_s;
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
    // As the Finder unpacks a download.
    writePlugin(m_files, u"installed/quarantined"_s, manifestWith(u"\"demo"_s, u"\"quarantined"_s));
    QProcess::execute(
        u"/usr/bin/xattr"_s,
        {u"-w"_s, u"com.apple.quarantine"_s, u"0081;00000000;Test;"_s, installed + u"/quarantined/kode-plugin.json"_s}
    );
    // Being made: replaces an installed one of its id.
    writePlugin(m_files, u"installed/hello"_s, manifestWith(u"\"demo"_s, u"\"hello"_s));

    const Kode kode{installed};
    const kode::Plugins &plugins{kode.plugins()};
    QCOMPARE(plugins.count(), 6);
    QVERIFY(roleOf(plugins, u"demo"_s, kode::Plugins::ErrorRole).toString().isEmpty());
    QVERIFY(roleOf(plugins, u"misnamed"_s, kode::Plugins::ErrorRole).toString().contains(u"folder's name"_s));
    QVERIFY(roleOf(plugins, u"broken"_s, kode::Plugins::ErrorRole).toString().contains(u"JSON"_s));
    QVERIFY(roleOf(plugins, u"empty"_s, kode::Plugins::ErrorRole).toString().contains(u"no kode-plugin.json"_s));
    QVERIFY(roleOf(plugins, u"quarantined"_s, kode::Plugins::ErrorRole).toString().contains(u"Install…"_s));
    QCOMPARE(roleOf(plugins, u"hello"_s, kode::Plugins::NameRole).toString(), u"Hello"_s);
    QVERIFY(roleOf(plugins, u"hello"_s, kode::Plugins::DevelopmentRole).toBool());
    QVERIFY(roleOf(plugins, u"hello"_s, kode::Plugins::EnabledRole).toBool());
    QVERIFY(!roleOf(plugins, u"hello"_s, kode::Plugins::ActiveRole).toBool());
}

void TestPlugins::installsAZip()
{
    const QString installed{m_files.filePath(u"zipped"_s)};
    writePlugin(m_files, u"zipped/demo"_s, manifestWith(u"Demo\""_s, u"Old\""_s));
    writePlugin(m_files, u"zipped/zeta"_s, manifestWith(u"\"demo"_s, u"\"zeta"_s));
    const Kode kode{installed, {}};
    kode::Plugins &plugins{kode.plugins()};
    QCOMPARE(roleOf(plugins, u"demo"_s, kode::Plugins::NameRole).toString(), u"Old"_s);

    writePlugin(m_files, u"new/demo"_s, manifestWith({}, {}));
    QFile extra{m_files.filePath(u"new/demo/qml/Extra.qml"_s)};
    QVERIFY(QDir{}.mkpath(m_files.filePath(u"new/demo/qml"_s)) && extra.open(QIODevice::WriteOnly));
    extra.close();
    QSignalSpy spy{&plugins, &kode::Plugins::installed};
    plugins.install(zip(m_files, u"new/demo"_s, u"demo.zip"_s));
    QVERIFY(plugins.installing());
    QVERIFY(spy.wait());
    QCOMPARE(spy.at(0).at(0).toString(), u"Demo"_s);
    QVERIFY(!spy.at(0).at(1).toBool());
    QVERIFY(!plugins.installing());
    QCOMPARE(plugins.count(), 2);
    QCOMPARE(plugins.data(plugins.index(0), kode::Plugins::NameRole).toString(), u"Demo"_s);
    QVERIFY(QFileInfo::exists(installed + u"/demo/qml/Extra.qml"_s));
    // Nothing left beside the plugins.
    QCOMPARE(
        QDir{installed}.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
        (QStringList{u"demo"_s, u"zeta"_s})
    );
}

void TestPlugins::refusesZips_data()
{
    QTest::addColumn<QString>("folder");
    QTest::addColumn<QString>("error");
    QTest::newRow("no manifest") << u"none"_s << u"no kode-plugin.json"_s;
    QTest::newRow("misnamed") << u"misnamed"_s << u"folder's name"_s;
    QTest::newRow("not a folder") << u"loose"_s << u"one folder"_s;
    QTest::newRow("not a zip") << u"text"_s << u"not a zip"_s;
}

void TestPlugins::refusesZips()
{
    QFETCH(QString, folder);
    QFETCH(QString, error);
    QDir{}.mkpath(m_files.filePath(u"bad/none/qml"_s));
    writePlugin(m_files, u"bad/misnamed"_s, manifestWith({}, {}));
    writePlugin(m_files, u"bad/loose"_s, manifestWith({}, {}));
    QUrl file;
    if (folder == u"text"_s) {
        file = createFile(m_files, u"text.zip"_s);
    } else if (folder == u"loose"_s) {
        // The manifest alone at the top, as zipping a folder's contents makes.
        file = QUrl::fromLocalFile(m_files.filePath(u"loose.zip"_s));
        QProcess::execute(
            u"/usr/bin/ditto"_s,
            {u"-c"_s, u"-k"_s, m_files.filePath(u"bad/loose/kode-plugin.json"_s), file.toLocalFile()}
        );
    } else {
        file = zip(m_files, u"bad/"_s + folder, folder + u".zip"_s);
    }
    const QString installed{m_files.filePath(u"refused"_s)};
    const Kode kode{installed, {}};
    QSignalSpy spy{&kode.plugins(), &kode::Plugins::installFailed};
    kode.plugins().install(file);
    QVERIFY(spy.wait());
    QVERIFY2(spy.at(0).at(0).toString().contains(error), qPrintable(spy.at(0).at(0).toString()));
    QCOMPARE(kode.plugins().count(), 0);
    QVERIFY(QDir{installed}.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
}

void TestPlugins::opensAFileInAViewer()
{
    const QString installed{m_files.filePath(u"viewers"_s)};
    writePlugin(
        m_files,
        u"viewers/demo"_s,
        manifestWith(
            u"\"commands\""_s,
            u"\"viewers\": [{\"types\": [\"public.image\"], \"extensions\": [\"ICO\", \"demo\"], \"component\": \"Viewer\"}], \"commands\""_s
        )
    );
    Kode kode{installed, {}};
    kode::Plugins &plugins{kode.plugins()};
    QVERIFY(roleOf(plugins, u"demo"_s, kode::Plugins::ErrorRole).toString().isEmpty());
    // By type (PNG, HEIC conform to public.image), by extension (any case); not text.
    QCOMPARE(plugins.viewerFor(QUrl::fromLocalFile(u"/a/b.png"_s)), u"demo/Viewer"_s);
    QCOMPARE(plugins.viewerFor(QUrl{u"ssh://box/home/me/photo.HEIC"_s}), u"demo/Viewer"_s);
    QCOMPARE(plugins.viewerFor(QUrl::fromLocalFile(u"/a/favicon.ico"_s)), u"demo/Viewer"_s);
    QCOMPARE(plugins.viewerFor(QUrl::fromLocalFile(u"/a/thing.demo"_s)), u"demo/Viewer"_s);
    QVERIFY(plugins.viewerFor(QUrl::fromLocalFile(u"/a/main.cpp"_s)).isEmpty());
    QVERIFY(plugins.viewerFor(QUrl::fromLocalFile(u"/a/Makefile"_s)).isEmpty());

    // Opened as a viewed document: no text read, nothing to save.
    const QUrl image{createFile(m_files, u"picture.png"_s)};
    kode::Document *const viewed{kode.documents.open(image)};
    QVERIFY(viewed != nullptr);
    QCOMPARE(viewed->viewer(), u"demo/Viewer"_s);
    QCOMPARE(viewed->fileUrl(), image);
    QCOMPARE(viewed->textDocument()->length(), 0);
    QCOMPARE(kode.documents.open(image), viewed);
    QSignalSpy saved{viewed, &kode::Document::saved};
    QSignalSpy failed{viewed, &kode::Document::saveFailed};
    QVERIFY(viewed->save());
    QCOMPARE(saved.size(), 1);
    QVERIFY(!viewed->modified());
    QVERIFY(!viewed->reload());

    // Its views' changes: Kode's Save asks the views that have some, done when they answered.
    kode::PluginViewer first;
    kode::PluginViewer second;
    first.setTarget(viewed);
    second.setTarget(viewed);
    QCOMPARE(first.url(), image);
    QSignalSpy firstAsked{&first, &kode::sdk::ViewerRef::saveRequested};
    QSignalSpy secondAsked{&second, &kode::sdk::ViewerRef::saveRequested};
    first.setModified(true);
    QVERIFY(viewed->modified());
    QVERIFY(viewed->save());
    QCOMPARE(firstAsked.size(), 1);
    QCOMPARE(secondAsked.size(), 0);
    QCOMPARE(saved.size(), 1);
    first.saveFinished(u"The disk is full."_s);
    QCOMPARE(failed.size(), 1);
    QVERIFY(viewed->modified());
    first.saveFinished({});
    QCOMPARE(saved.size(), 2);
    QVERIFY(!viewed->modified() && !first.modified());
    // Kode's Undo, Redo and zoom go to the view of the active split.
    QSignalSpy undone{&first, &kode::sdk::ViewerRef::undoRequested};
    QSignalSpy zoomed{&first, &kode::sdk::ViewerRef::zoomRequested};
    first.setCanUndo(true);
    QVERIFY(first.canUndo() && !first.canRedo());
    first.undo();
    first.zoom(-1);
    QCOMPARE(undone.size(), 1);
    QCOMPARE(zoomed.at(0).at(0).toInt(), -1);
    // A view that goes takes its changes along.
    {
        kode::PluginViewer gone;
        gone.setTarget(viewed);
        gone.setModified(true);
        QVERIFY(viewed->modified());
    }
    QVERIFY(!viewed->modified());
    kode::Document *const text{kode.documents.open(createFile(m_files, u"notes.txt"_s))};
    QVERIFY(text != nullptr && text->viewer().isEmpty());

    // Turned off: the file is no longer the plugin's.
    plugins.setEnabled(u"demo"_s, false);
    const Kode next{installed, {}};
    QVERIFY(next.plugins().viewerFor(image).isEmpty());
}

void TestPlugins::previewsATextFile()
{
    const QString installed{m_files.filePath(u"previews"_s)};
    writePlugin(
        m_files,
        u"previews/demo"_s,
        manifestWith(
            u"\"commands\""_s,
            u"\"previews\": [{\"extensions\": [\"svg\"], \"component\": \"Preview\"}], \"viewers\": "
            u"[{\"types\": [\"public.image\"], \"component\": \"Viewer\"}], \"commands\""_s
        )
    );
    Kode kode{installed, {}};
    kode::Plugins &plugins{kode.plugins()};
    QVERIFY(roleOf(plugins, u"demo"_s, kode::Plugins::ErrorRole).toString().isEmpty());
    // By extension, as viewers.
    QCOMPARE(plugins.previewFor(QUrl::fromLocalFile(u"/a/logo.SVG"_s)), u"demo/Preview"_s);
    QVERIFY(plugins.previewFor(QUrl::fromLocalFile(u"/a/photo.png"_s)).isEmpty());

    // Read as text, the preview its component, before the viewer of its type; Kode saves and undoes the text.
    QCOMPARE(plugins.viewerFor(QUrl::fromLocalFile(u"/a/logo.svg"_s)), u"demo/Viewer"_s);
    kode::Document *const svg{kode.documents.open(createFile(m_files, u"logo.svg"_s))};
    QVERIFY(svg != nullptr);
    QVERIFY(svg->viewer().isEmpty());
    QCOMPARE(svg->preview(), u"demo/Preview"_s);
    QCOMPARE(svg->textDocument()->text(), u"text\n"_s);
    kode::PluginViewer preview;
    preview.setTarget(svg);
    QVERIFY(preview.document() != nullptr);
    QCOMPARE(preview.document()->text(), u"text\n"_s);
    preview.setModified(true);
    QVERIFY(!svg->modified());
    QVERIFY(preview.document()->applyEdits(
        QVariantList{QVariantMap{{u"position"_s, 0}, {u"count"_s, 4}, {u"text"_s, u"svg"_s}}},
        preview.document()->version()
    ));
    QVERIFY(svg->modified());
    QCOMPARE(svg->textDocument()->text(), u"svg\n"_s);

    // Other text: no preview.
    kode::Document *const text{kode.documents.open(createFile(m_files, u"notes.txt"_s))};
    QVERIFY(text != nullptr && text->preview().isEmpty());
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
