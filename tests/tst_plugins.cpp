#include "tst_plugins.h"

#include "Document.h"
#include "FolderPlaces.h"
#include "Manifest.h"
#include "OpenDocuments.h"
#include "PluginHost.h"
#include "PluginIndex.h"
#include "PluginViews.h"
#include "Plugins.h"
#include "TextDocument.h"

#include <Kode/Sdk/Secrets.h>

#include <monocypher-ed25519.h>

#include <QAction>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QQmlEngine>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

#include <array>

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

// A plugin contributing tools as data (section 6): no code, only entries.
QByteArray toolsManifest()
{
    return R"({"id": "tools", "name": "Tools", "version": "1.0.0", "sdk": "1.0", "module": "KodePlugins.Tools",
        "contributes": {
            "languageServers": [{"syntax": "Python", "command": "pyright --stdio", "languageId": "python"}],
            "formatters": [{"syntax": "Go", "command": "my-formatter"}],
            "linters": [{"syntax": "Python", "command": "mylint {file}"}]
        }})"_ba;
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

// A key pair for the tests' indexes (a fixed seed).
struct IndexKey {
    std::array<quint8, 64> secret{};
    std::array<quint8, 32> open{};

    IndexKey()
    {
        std::array<quint8, 32> seed{};
        seed.fill(7);
        crypto_ed25519_key_pair(secret.data(), open.data(), seed.data());
    }

    [[nodiscard]] QByteArray publicKey() const
    {
        return QByteArray{reinterpret_cast<const char *>(open.data()), qsizetype{32}}.toBase64();
    }

    [[nodiscard]] QByteArray sign(const QByteArray &message) const
    {
        std::array<quint8, 64> signature{};
        crypto_ed25519_sign(
            signature.data(),
            secret.data(),
            reinterpret_cast<const quint8 *>(message.constData()),
            static_cast<std::size_t>(message.size())
        );
        return QByteArray{reinterpret_cast<const char *>(signature.data()), qsizetype{64}}.toBase64();
    }
};

// A local HTTP server: each path's body (404 for others).
class StandInServer : public QTcpServer
{
public:
    QHash<QString, QByteArray> files;

    StandInServer()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *const socket{nextPendingConnection()};
            connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                const QByteArray request{socket->readAll()};
                const QString path{QString::fromLatin1(request.split(' ').value(1))};
                const bool found{files.contains(path)};
                const QByteArray body{files.value(path)};
                socket->write(
                    (found ? "HTTP/1.1 200 OK\r\n"_ba : "HTTP/1.1 404 Not Found\r\n"_ba) +
                    "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body
                );
                socket->disconnectFromHost();
            });
        });
    }

    [[nodiscard]] QString url(const QString &path) const
    {
        return u"http://127.0.0.1:%1%2"_s.arg(serverPort()).arg(path);
    }
};

QByteArray readAll(const QString &path)
{
    QFile file{path};
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

// An index's release of `zip` (its bytes) at `url`.
QString releaseJson(const QString &version, const QString &sdk, const QString &url, const QByteArray &zip)
{
    return uR"({"version": "%1", "sdk": "%2", "url": "%3", "sha256": "%4", "size": %5})"_s.arg(
        version,
        sdk,
        url,
        QString::fromLatin1(QCryptographicHash::hash(zip, QCryptographicHash::Sha256).toHex()),
        QString::number(zip.size())
    );
}

QByteArray indexJson(const QStringList &plugins)
{
    return (uR"({"plugins": [)"_s + plugins.join(u", "_s) + u"]}"_s).toUtf8();
}

QString pluginJson(const QString &id, const QStringList &releases)
{
    return uR"({"id": "%1", "name": "%1", "description": "The %1 plugin", "icon": "star", "releases": [%2]})"_s.arg(
        id,
        releases.join(u", "_s)
    );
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
    const auto manifest{kode::plugins::readManifest(file.readAll(), 1, 5)};
    QVERIFY2(manifest.has_value(), qPrintable(manifest.error()));
    QCOMPARE(manifest->id, u"hello"_s);
    QCOMPARE(manifest->module, u"KodePlugins.Hello"_s);
    QCOMPARE(manifest->service, u"Service"_s);
    QCOMPARE(manifest->syntaxes, QStringList{u"Markdown"_s});
    QCOMPARE(manifest->commands.size(), 2);
    QCOMPARE(manifest->commands.at(1).menu, u"View"_s);
    QCOMPARE(manifest->commands.at(1).when.size(), 2);
    QCOMPARE(manifest->settings.constFirst().defaultValue.toString(), u"Hello"_s);
    const auto choice{kode::plugins::readManifest(
        manifestWith(
            u"\"commands\""_s,
            u"\"settings\": [{\"key\": \"k\", \"title\": \"K\", \"type\": \"choice\", \"options\": "
            u"[{\"value\": \"a\", \"title\": \"A\"}, \"b\"]}, {\"key\": \"n\", \"title\": \"N\", "
            u"\"type\": \"int\", \"min\": 1, \"max\": 60}], \"commands\""_s
        ),
        1,
        0
    )};
    QVERIFY2(choice.has_value(), qPrintable(choice.error()));
    QCOMPARE(choice->settings.at(0).options.at(1).toMap().value(u"title"_s).toString(), u"b"_s);
    QCOMPARE(choice->settings.at(0).options.at(0).toMap().value(u"title"_s).toString(), u"A"_s);
    QCOMPARE(choice->settings.at(1).maximum, 60);

    // Its default menu.
    const auto demo{kode::plugins::readManifest(manifestWith({}, {}), 1, 0)};
    QVERIFY(demo.has_value());
    QCOMPARE(demo->commands.constFirst().menu, u"Tools"_s);

    // The editor's right-click menu.
    const auto context{kode::plugins::readManifest(
        manifestWith(u"\"title\": \"Run\""_s, u"\"title\": \"Run\", \"menu\": \"editor/context\""_s),
        1,
        0
    )};
    QVERIFY2(context.has_value(), qPrintable(context.error()));
    QCOMPARE(context->commands.constFirst().menu, u"editor/context"_s);

    // The sidebar's right-click menu.
    const auto sidebarContext{kode::plugins::readManifest(
        manifestWith(u"\"title\": \"Run\""_s, u"\"title\": \"Run\", \"menu\": \"sidebar/context\""_s),
        1,
        0
    )};
    QVERIFY2(sidebarContext.has_value(), qPrintable(sidebarContext.error()));
    QCOMPARE(sidebarContext->commands.constFirst().menu, u"sidebar/context"_s);

    // A sidebar page shown in repositories only.
    const auto page{kode::plugins::readManifest(
        manifestWith(
            u"\"contributes\": {"_s,
            u"\"contributes\": {\"sidebarPages\": [{\"component\": \"Page\", \"title\": \"Page\", \"icon\": \"star\", \"folderContains\": [\".git\"]}], "_s
        ),
        1,
        0
    )};
    QVERIFY2(page.has_value(), qPrintable(page.error()));
    QCOMPARE(page->sidebarPages.constFirst().folderContains, QStringList{u".git"_s});
    QVERIFY(page->sidebarPages.constFirst().headed());

    // A panel page heading itself: no title above it.
    const auto bare{kode::plugins::readManifest(
        manifestWith(
            u"\"contributes\": {"_s,
            u"\"contributes\": {\"panelPages\": [{\"component\": \"Page\", \"title\": \"Page\", \"icon\": \"star\", \"titled\": false}], "_s
        ),
        1,
        0
    )};
    QVERIFY2(bare.has_value(), qPrintable(bare.error()));
    QVERIFY(!bare->panelPages.constFirst().headed());

    // The tools it contributes as data.
    const auto tools{kode::plugins::readManifest(toolsManifest(), 1, 0)};
    QVERIFY2(tools.has_value(), qPrintable(tools.error()));
    QCOMPARE(tools->languageServers.constFirst().languageId, u"python"_s);
    QCOMPARE(tools->formatters.constFirst().command, u"my-formatter"_s);
    QVERIFY(tools->formatters.constFirst().languageId.isEmpty());
    QCOMPARE(tools->linters.constFirst().syntax, u"Python"_s);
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
    QTest::newRow("another plugin's key")
        << manifestWith(u"\"title\": \"Run\""_s, u"\"title\": \"Run\", \"when\": \"git.atConflict == true\""_s)
        << u"another plugin's key"_s;
    QTest::newRow("viewer"
    ) << manifestWith(u"\"commands\""_s, u"\"viewers\": [{\"types\": [\"public.image\"]}], \"commands\""_s)
      << u"viewers"_s;
    QTest::newRow("panel page")
        << manifestWith(
               u"\"commands\""_s,
               u"\"panelPages\": [{\"component\": \"Page\", \"title\": \"Page\"}], \"commands\""_s
           )
        << u"a title and an icon"_s;
    QTest::newRow("panel side")
        << manifestWith(
               u"\"commands\""_s,
               u"\"panelPages\": [{\"component\": \"Page\", \"title\": \"Page\", \"icon\": \"x\", \"at\": \"left\"}], \"commands\""_s
           )
        << u"at the right or at the bottom"_s;
    QTest::newRow("status item"
    ) << manifestWith(u"\"commands\""_s, u"\"statusItems\": [{\"component\": \"item\"}], \"commands\""_s)
      << u"status items"_s;
    QTest::newRow("settings page") << manifestWith(u"\"commands\""_s, u"\"settingsPage\": \"a page\", \"commands\""_s)
                                   << u"settingsPage"_s;
    QTest::newRow("choice without options")
        << manifestWith(
               u"\"commands\""_s,
               u"\"settings\": [{\"key\": \"k\", \"title\": \"K\", \"type\": \"choice\"}], \"commands\""_s
           )
        << u"options"_s;
    QTest::newRow("server without command")
        << manifestWith(u"\"commands\""_s, u"\"languageServers\": [{\"syntax\": \"Python\"}], \"commands\""_s)
        << u"syntax and a command"_s;
    QTest::newRow("linter without syntax")
        << manifestWith(u"\"commands\""_s, u"\"linters\": [{\"command\": \"mylint\"}], \"commands\""_s)
        << u"syntax and a command"_s;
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
    // A plugin's own key (Plugin.setContext()): unset is empty.
    const QList<Condition> inBlock{{.subject = u"demo.inBlock"_s, .op = u"=="_s, .value = u"true"_s}};
    QVERIFY(!kode::plugins::holds(inBlock, {}, {}));
    QVERIFY(kode::plugins::holds(inBlock, {}, {}, {{u"demo.inBlock"_s, u"true"_s}}));
    QVERIFY(!kode::plugins::holds(inBlock, {}, {}, {{u"other.inBlock"_s, u"true"_s}}));
    const auto manifest{kode::plugins::readManifest(
        manifestWith(u"\"title\": \"Run\""_s, u"\"title\": \"Run\", \"when\": \"demo.inBlock == true\""_s),
        1,
        0
    )};
    QVERIFY2(manifest.has_value(), manifest.has_value() ? "" : qPrintable(manifest.error()));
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

void TestPlugins::readsASignedIndex()
{
    const IndexKey key;
    const QByteArray zip{"zip"};
    const QByteArray json{indexJson({
        pluginJson(
            u"demo"_s,
            {releaseJson(u"1.0.0"_s, u"1.0"_s, u"https://example.com/1.zip"_s, zip),
             releaseJson(u"1.10.0"_s, u"1.1"_s, u"https://example.com/2.zip"_s, zip),
             releaseJson(u"1.9.0"_s, u"1.0"_s, u"https://example.com/3.zip"_s, zip),
             // For a newer Kode, and another major.
             releaseJson(u"3.0.0"_s, u"1.99"_s, u"https://example.com/4.zip"_s, zip),
             releaseJson(u"9.0.0"_s, u"2.0"_s, u"https://example.com/5.zip"_s, zip)}
        ),
        // Only over plain HTTP to another host, or only for a newer Kode: not listed.
        pluginJson(u"plain"_s, {releaseJson(u"1.0.0"_s, u"1.0"_s, u"http://example.com/1.zip"_s, zip)}),
        pluginJson(u"later"_s, {releaseJson(u"1.0.0"_s, u"1.99"_s, u"https://example.com/1.zip"_s, zip)}),
    })};

    const auto index{kode::plugins::readIndex(json, key.sign(json), key.publicKey(), 1, 4)};
    QVERIFY2(index.has_value(), qPrintable(index.error()));
    QCOMPARE(index->size(), 1);
    QCOMPARE(index->constFirst().id, u"demo"_s);
    QCOMPARE(index->constFirst().icon, u"star"_s);
    QCOMPARE(index->constFirst().release.version, u"1.10.0"_s);
    QCOMPARE(index->constFirst().release.url, QUrl{u"https://example.com/2.zip"_s});
    QCOMPARE(index->constFirst().release.size, zip.size());

    // Changed after signing, signed by another key, not signed.
    QByteArray changed{json};
    changed.replace("1.9.0", "1.9.1");
    QVERIFY(!kode::plugins::readIndex(changed, key.sign(json), key.publicKey(), 1, 4));
    IndexKey other;
    other.secret.fill(0);
    crypto_ed25519_key_pair(other.secret.data(), other.open.data(), std::array<quint8, 32>{}.data());
    QVERIFY(!kode::plugins::readIndex(json, other.sign(json), key.publicKey(), 1, 4));
    QVERIFY(!kode::plugins::readIndex(json, {}, key.publicKey(), 1, 4));
}

void TestPlugins::installsAndUpdatesFromTheIndex()
{
    const QString installed{m_files.filePath(u"listed"_s)};
    writePlugin(m_files, u"listed/demo"_s, manifestWith({}, {}));
    writePlugin(m_files, u"releases/demo"_s, manifestWith(u"1.0.0"_s, u"2.0.0"_s));
    writePlugin(m_files, u"releases/zeta"_s, manifestWith(u"\"demo"_s, u"\"zeta"_s));
    const QByteArray demo{readAll(zip(m_files, u"releases/demo"_s, u"demo-2.zip"_s).toLocalFile())};
    const QByteArray zeta{readAll(zip(m_files, u"releases/zeta"_s, u"zeta-1.zip"_s).toLocalFile())};
    StandInServer server;
    const IndexKey key;
    const QByteArray json{indexJson({
        pluginJson(u"demo"_s, {releaseJson(u"2.0.0"_s, u"1.0"_s, server.url(u"/demo-2.zip"_s), demo)}),
        pluginJson(u"zeta"_s, {releaseJson(u"1.0.0"_s, u"1.0"_s, server.url(u"/zeta-1.zip"_s), zeta)}),
    })};
    server.files = {
        {u"/index.json"_s, json},
        {u"/index.json.sig"_s, key.sign(json)},
        {u"/demo-2.zip"_s, demo},
        {u"/zeta-1.zip"_s, zeta},
    };

    const Kode kode{installed, {}};
    kode::Plugins &plugins{kode.plugins()};
    plugins.setIndex(QUrl{server.url(u"/index.json"_s)}, key.publicKey());
    QSignalSpy read{&plugins, &kode::Plugins::indexChanged};
    plugins.readIndex();
    QVERIFY(plugins.readingIndex());
    QTRY_VERIFY(!plugins.readingIndex());
    QVERIFY2(plugins.indexError().isEmpty(), qPrintable(plugins.indexError()));
    QCOMPARE(roleOf(plugins, u"demo"_s, kode::Plugins::UpdateRole).toString(), u"2.0.0"_s);
    QCOMPARE(plugins.updates().size(), 1);
    QVERIFY(plugins.updates().constFirst().endsWith(u" 2.0.0"_s));
    // Told once: dismissed until a newer one comes.
    plugins.dismissUpdates();
    QVERIFY(plugins.updates().isEmpty());
    QCOMPARE(roleOf(plugins, u"demo"_s, kode::Plugins::UpdateRole).toString(), u"2.0.0"_s);
    QCOMPARE(plugins.available().size(), 1);
    QCOMPARE(plugins.available().constFirst().toMap().value(u"pluginId"_s).toString(), u"zeta"_s);

    QSignalSpy spy{&plugins, &kode::Plugins::installed};
    plugins.installListed(u"zeta"_s);
    QCOMPARE(plugins.installingId(), u"zeta"_s);
    QVERIFY(spy.wait());
    QVERIFY(plugins.installingId().isEmpty());
    QVERIFY(plugins.available().isEmpty());
    plugins.installListed(u"demo"_s);
    QVERIFY(spy.wait());
    QCOMPARE(roleOf(plugins, u"demo"_s, kode::Plugins::VersionRole).toString(), u"2.0.0"_s);
    QVERIFY(roleOf(plugins, u"demo"_s, kode::Plugins::UpdateRole).toString().isEmpty());
    QCOMPARE(plugins.count(), 2);
    QCOMPARE(
        QDir{installed}.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
        (QStringList{u"demo"_s, u"zeta"_s})
    );

    // An index another key signed: nothing offered.
    server.files.insert(u"/index.json.sig"_s, IndexKey{}.sign(json + " "));
    plugins.readIndex();
    QTRY_VERIFY(!plugins.readingIndex());
    QVERIFY(plugins.indexError().contains(u"not signed"_s));
}

void TestPlugins::refusesDownloads_data()
{
    QTest::addColumn<QString>("listed");
    QTest::addColumn<QString>("error");
    QTest::newRow("another SHA-256") << u"sha"_s << u"not the one the list names"_s;
    QTest::newRow("larger") << u"size"_s << u"larger than the list says"_s;
    QTest::newRow("another version") << u"version"_s << u"not the plugin the list names"_s;
    QTest::newRow("another id") << u"id"_s << u"not the plugin the list names"_s;
    QTest::newRow("missing") << u"missing"_s << u"HTTP 404"_s;
}

void TestPlugins::refusesDownloads()
{
    QFETCH(QString, listed);
    QFETCH(QString, error);
    writePlugin(m_files, u"offered/demo"_s, manifestWith({}, {}));
    const QByteArray demo{readAll(zip(m_files, u"offered/demo"_s, u"offered.zip"_s).toLocalFile())};
    StandInServer server;
    const IndexKey key;
    const QString version{listed == u"version"_s ? u"1.0.1"_s : u"1.0.0"_s};
    const QString id{listed == u"id"_s ? u"other"_s : u"demo"_s};
    QString release{releaseJson(version, u"1.0"_s, server.url(u"/demo.zip"_s), demo)};
    if (listed == u"sha"_s) {
        release = releaseJson(version, u"1.0"_s, server.url(u"/demo.zip"_s), demo + "x");
        release.replace(u"\"size\": %1"_s.arg(demo.size() + 1), u"\"size\": %1"_s.arg(demo.size()));
    } else if (listed == u"size"_s) {
        release.replace(u"\"size\": %1"_s.arg(demo.size()), u"\"size\": %1"_s.arg(demo.size() - 1));
    }
    const QByteArray json{indexJson({pluginJson(id, {release})})};
    server.files = {{u"/index.json"_s, json}, {u"/index.json.sig"_s, key.sign(json)}};
    if (listed != u"missing"_s) {
        server.files.insert(u"/demo.zip"_s, demo);
    }

    const QString installed{m_files.filePath(u"refused-downloads"_s)};
    const Kode kode{installed, {}};
    kode::Plugins &plugins{kode.plugins()};
    plugins.setIndex(QUrl{server.url(u"/index.json"_s)}, key.publicKey());
    plugins.readIndex();
    QTRY_VERIFY(!plugins.readingIndex());
    QCOMPARE(plugins.available().size(), 1);
    QSignalSpy spy{&plugins, &kode::Plugins::installFailed};
    plugins.installListed(id);
    QVERIFY(spy.wait());
    QVERIFY2(spy.at(0).at(0).toString().contains(error), qPrintable(spy.at(0).at(0).toString()));
    QCOMPARE(plugins.count(), 0);
    QVERIFY(QDir{installed}.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
}

void TestPlugins::updatesALoadedPlugin()
{
    const QString installed{m_files.filePath(u"updated"_s)};
    QCOMPARE(QProcess::execute(u"/usr/bin/ditto"_s, {helloFolder, installed + u"/hello"_s}), 0);
    QCOMPARE(QProcess::execute(u"/usr/bin/ditto"_s, {helloFolder, m_files.filePath(u"newer/hello"_s)}), 0);
    QFile manifest{m_files.filePath(u"newer/hello/kode-plugin.json"_s)};
    QVERIFY(manifest.open(QIODevice::ReadOnly));
    const QByteArray json{manifest.readAll().replace("\"1.0.0\"", "\"1.0.1\"")};
    manifest.close();
    QVERIFY(manifest.open(QIODevice::WriteOnly | QIODevice::Truncate));
    manifest.write(json);
    manifest.close();

    const Kode kode{installed, {}};
    kode::Plugins &plugins{kode.plugins()};
    QVERIFY(plugins.activate(u"hello"_s));
    QVERIFY(!plugins.restartNeeded());
    QSignalSpy spy{&plugins, &kode::Plugins::installed};
    plugins.install(zip(m_files, u"newer/hello"_s, u"hello.zip"_s));
    QVERIFY(spy.wait());
    QVERIFY(spy.at(0).at(1).toBool());
    QCOMPARE(roleOf(plugins, u"hello"_s, kode::Plugins::VersionRole).toString(), u"1.0.0"_s);
    QCOMPARE(roleOf(plugins, u"hello"_s, kode::Plugins::PendingRole).toString(), u"1.0.1"_s);
    QVERIFY(plugins.restartNeeded());
}

void TestPlugins::removesAPlugin()
{
    const QString installed{m_files.filePath(u"removed"_s)};
    writePlugin(m_files, u"removed/demo"_s, manifestWith({}, {}));
    QCOMPARE(QProcess::execute(u"/usr/bin/ditto"_s, {helloFolder, installed + u"/hello"_s}), 0);
    {
        const Kode kode{installed, {}};
        kode::Plugins &plugins{kode.plugins()};
        plugins.setEnabled(u"demo"_s, false);

        // Not loaded: gone at once, turned off or not.
        QVERIFY(plugins.remove(u"demo"_s));
        QCOMPARE(plugins.count(), 1);
        QVERIFY(!QFileInfo::exists(installed + u"/demo"_s));
        QVERIFY(!QSettings{}.value(u"plugins/disabled"_s).toStringList().contains(u"demo"_s));

        // Loaded: the next time Kode opens.
        QVERIFY(plugins.activate(u"hello"_s));
        QVERIFY(plugins.remove(u"hello"_s));
        QVERIFY(roleOf(plugins, u"hello"_s, kode::Plugins::RemovedRole).toBool());
        QVERIFY(QFileInfo::exists(installed + u"/hello"_s));
        QVERIFY(!plugins.remove(u"hello"_s));
    }
    const Kode again{installed, {}};
    QCOMPARE(again.plugins().count(), 0);
    QVERIFY(!QFileInfo::exists(installed + u"/hello"_s));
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
    QVERIFY(kode.host.runCommand(u"hello.greet"_s, {}));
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
    QVERIFY(!kode.plugins().run(u"other.command"_s));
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
    // A plugin's own item, in the window before it reserves: not Kode's.
    QAction plugins{&window};
    plugins.setObjectName(u"kode.pluginCommand"_s);
    plugins.setShortcut(QKeySequence{u"Ctrl+Alt+Shift+J"_s});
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

void TestPlugins::describesAPlugin()
{
    Kode kode;
    kode::Plugins &plugins{kode.plugins()};
    const QVariantMap details{plugins.detailsOf(u"hello"_s)};
    QCOMPARE(details.value(u"license"_s).toString(), u"MIT"_s);
    QVERIFY(details.value(u"usable"_s).toBool());
    QVERIFY(!details.value(u"loaded"_s).toBool());
    const QStringList loads{details.value(u"loads"_s).toStringList()};
    QCOMPARE(loads.size(), 3);
    QVERIFY(loads.constFirst().contains(u"Markdown"_s));
    QStringList titles;
    for (const QVariant &row : details.value(u"contributes"_s).toList()) {
        titles.append(row.toMap().value(u"title"_s).toString());
    }
    QCOMPARE(titles, (QStringList{u"Commands"_s, u"Sidebar pages"_s, u"Panel pages"_s, u"Status bar"_s}));
    QVERIFY(!plugins.isActive(u"hello"_s));
    QVERIFY(plugins.detailsOf(u"missing"_s).isEmpty());
}

void TestPlugins::placesPagesAndItems()
{
    Kode kode;
    kode::Plugins &plugins{kode.plugins()};
    // From the manifest, the plugin not loaded: its pages, not its items.
    QVERIFY(!plugins.isActive(u"hello"_s));
    QCOMPARE(plugins.panelPages().size(), 1);
    const QVariantMap page{plugins.panelPages().constFirst().toMap()};
    QCOMPARE(page.value(u"key"_s).toString(), u"hello/HelloPanel"_s);
    QCOMPARE(page.value(u"title"_s).toString(), u"Hello"_s);
    QCOMPARE(page.value(u"icon"_s).toString(), u"hand.wave"_s);
    QCOMPARE(page.value(u"at"_s).toString(), u"bottom"_s);
    QCOMPARE(plugins.sidebarPages().constFirst().toMap().value(u"key"_s).toString(), u"hello/HelloSidebar"_s);
    QVERIFY(plugins.statusItems().isEmpty());
    QCOMPARE(plugins.settingsPageOf(u"hello"_s), u"hello/HelloSettings"_s);
    QVERIFY(!plugins.isActive(u"hello"_s));

    // Made when shown: the plugin activated then, its items shown from then on.
    QSignalSpy pages{&plugins, &kode::Plugins::panelPagesChanged};
    QSignalSpy items{&plugins, &kode::Plugins::statusItemsChanged};
    QQmlComponent *const panel{plugins.placeComponent(u"hello/HelloPanel"_s)};
    QVERIFY(panel != nullptr);
    QVERIFY(plugins.isActive(u"hello"_s));
    QCOMPARE(pages.count(), 0);
    QCOMPARE(items.count(), 1);
    QCOMPARE(plugins.statusItems().constFirst().toMap().value(u"key"_s).toString(), u"hello/HelloStatus"_s);
    QVERIFY(kode.service()->property("made").toStringList().isEmpty());
    for (const QString &key :
         {u"hello/HelloPanel"_s, u"hello/HelloSidebar"_s, u"hello/HelloStatus"_s, u"hello/HelloSettings"_s}) {
        QQmlComponent *const component{plugins.placeComponent(key)};
        QVERIFY2(component != nullptr, qPrintable(key));
        const std::unique_ptr<QObject> made{component->createWithInitialProperties({{u"folder"_s, QUrl{u"file:///x"_s}}}
        )};
        QVERIFY2(made != nullptr, qPrintable(component->errorString()));
        QCOMPARE(made->property("text").toString(), key.section(u'/', 1) + u" file:///x"_s);
    }
    QCOMPARE(
        kode.service()->property("made").toStringList(),
        (QStringList{u"HelloPanel"_s, u"HelloSidebar"_s, u"HelloStatus"_s, u"HelloSettings"_s})
    );
    // Only the manifest's places.
    QCOMPARE(plugins.placeComponent(u"hello/Service"_s), nullptr);
    QCOMPARE(plugins.placeComponent(u"hello/Nothing"_s), nullptr);
    QCOMPARE(plugins.placeComponent(u"nobody/HelloPanel"_s), nullptr);

    // Turned off: none.
    plugins.setEnabled(u"hello"_s, false);
    QVERIFY(plugins.panelPages().isEmpty());
    QVERIFY(plugins.statusItems().isEmpty());
    QVERIFY(plugins.settingsPageOf(u"hello"_s).isEmpty());
}

void TestPlugins::keepsBadgesByFolder()
{
    const Kode kode;
    kode::Plugins &plugins{kode.plugins()};
    QSignalSpy changed{&plugins, &kode::Plugins::badgesChanged};
    const QUrl folder{u"file:///work/app"_s};
    plugins.setBadge(u"hello/HelloSidebar"_s, QUrl{u"file:///work/app/"_s}, u"3"_s);
    QCOMPARE(plugins.badge(u"hello/HelloSidebar"_s, folder), u"3"_s);
    QCOMPARE(plugins.badge(u"hello/HelloSidebar"_s, QUrl{u"file:///work/other"_s}), QString{});
    QCOMPARE(changed.count(), 1);
    // The same again: nothing told.
    plugins.setBadge(u"hello/HelloSidebar"_s, folder, u"3"_s);
    QCOMPARE(changed.count(), 1);
    plugins.setBadge(u"hello/HelloSidebar"_s, folder, {});
    QCOMPARE(plugins.badge(u"hello/HelloSidebar"_s, folder), QString{});
    QCOMPARE(changed.count(), 2);
}

void TestPlugins::showsPagesForTheirFolders()
{
    const Kode kode;
    QTemporaryDir dir;
    QVERIFY(QDir{dir.path()}.mkpath(u"sub/deep"_s));
    const QVariantMap always{{u"key"_s, u"p/Always"_s}};
    const QVariantMap inRepository{{u"key"_s, u"p/Git"_s}, {u"folderContains"_s, QStringList{u".git"_s}}};
    kode::FolderPlaces places;
    places.setPlaces({always, inRepository});
    QCOMPARE(places.shown(), (QVariantList{always}));

    // Outside a repository: only the page without a condition.
    places.setFolder(QUrl::fromLocalFile(dir.filePath(u"sub/deep"_s)));
    QTRY_COMPARE(places.shown(), (QVariantList{always}));

    // A repository made above the folder (git init): found when asked again.
    QVERIFY(QDir{dir.path()}.mkdir(u".git"_s));
    places.check();
    QTRY_COMPARE(places.shown(), (QVariantList{always, inRepository}));
    places.setFolder(QUrl::fromLocalFile(dir.path()));
    QTRY_COMPARE(places.shown(), (QVariantList{always, inRepository}));

    // Gone again.
    QVERIFY(QDir{dir.filePath(u".git"_s)}.removeRecursively());
    places.check();
    QTRY_COMPARE(places.shown(), (QVariantList{always}));
}

void TestPlugins::keepsSecretSettingsInTheKeychain()
{
    const QString installed{m_files.filePath(u"secrets"_s)};
    writePlugin(
        m_files,
        u"secrets/demo"_s,
        manifestWith(
            u"\"commands\""_s,
            uR"("settings": [{"key": "token", "title": "Token", "type": "secret", "default": ""}], "commands")"_s
        )
    );
    const QString key{u"plugins/demo/settings/token"_s};
    // Kept in Kode's settings by an older Kode.
    QSettings{}.setValue(key, u"old"_s);
    const Kode kode{installed, {}};
    kode::Plugins &plugins{kode.plugins()};
    if (!kode::sdk::Secrets::store(u"demo"_s, u"probe"_s, u"x"_s)) {
        QSKIP("No Keychain to write to here.");
    }
    QVERIFY(kode::sdk::Secrets::remove(u"demo"_s, u"probe"_s));

    QCOMPARE(plugins.setting(u"demo"_s, u"token"_s).toString(), u"old"_s);
    QVERIFY(!QSettings{}.contains(key));
    QCOMPARE(kode::sdk::Secrets::read(u"demo"_s, u"token"_s).value_or(QString{}), u"old"_s);

    QSignalSpy changed{&plugins, &kode::Plugins::settingChanged};
    plugins.setSetting(u"demo"_s, u"token"_s, u"new"_s);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(plugins.setting(u"demo"_s, u"token"_s).toString(), u"new"_s);
    QVERIFY(!QSettings{}.contains(key));
    plugins.setSetting(u"demo"_s, u"token"_s, QString{});
    QCOMPARE(kode::sdk::Secrets::read(u"demo"_s, u"token"_s).value_or(u"left"_s), QString{});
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

void TestPlugins::contributesTools()
{
    const QString bin{m_files.filePath(u"bin"_s)};
    QDir{}.mkpath(bin);
    QFile script{bin + u"/pyright"_s};
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.write("#!/bin/sh\nexit 0\n");
    script.close();
    QVERIFY(script.setPermissions(script.permissions() | QFileDevice::ExeOwner));
    writePlugin(m_files, u"dev/tools"_s, toolsManifest());
    Kode kode{{}, {m_files.filePath(u"dev/tools"_s)}};
    kode.documents.languageServers()->setSearchFolders({bin});
    const QVariantMap server{kode.documents.languageServers()->pluginServers().constFirst().toMap()};
    QCOMPARE(server.value(u"syntax"_s).toString(), u"Python"_s);
    QCOMPARE(server.value(u"path"_s).toString(), bin + u"/pyright"_s);
    QCOMPARE(kode.documents.formatters()->pluginFormatters().size(), 1);
    QCOMPARE(kode.documents.linters()->pluginLinters().size(), 1);
    // Turned off: it contributes none, and on again: they are back.
    kode.plugins().setEnabled(u"tools"_s, false);
    QCOMPARE(kode.documents.languageServers()->pluginServers().size(), 0);
    QCOMPARE(kode.documents.formatters()->pluginFormatters().size(), 0);
    QCOMPARE(kode.documents.linters()->pluginLinters().size(), 0);
    kode.plugins().setEnabled(u"tools"_s, true);
    QCOMPARE(kode.documents.languageServers()->pluginServers().size(), 1);
}

void TestPlugins::followsItsDependencies()
{
    const auto manifest{[](const QString &id, const QString &depends) {
        return uR"({"id": "%1", "name": "%1", "version": "1.0.0", "sdk": "1.0", "module": "KodePlugins.Dep",
            "depends": [%2], "contributes": {"commands": [{"id": "%1.run", "title": "Run"}]}})"_s.arg(id, depends)
            .toUtf8();
    }};
    QVERIFY(!kode::plugins::readManifest(manifest(u"self"_s, u"\"self\""_s), 1, 0).has_value());
    writePlugin(m_files, u"deps/base"_s, manifest(u"base"_s, {}));
    writePlugin(m_files, u"deps/user"_s, manifest(u"user"_s, u"\"base\""_s));
    writePlugin(m_files, u"deps/chained"_s, manifest(u"chained"_s, u"\"user\""_s));
    writePlugin(m_files, u"deps/orphan"_s, manifest(u"orphan"_s, u"\"missing\""_s));
    Kode kode{
        {},
        {m_files.filePath(u"deps/base"_s),
         m_files.filePath(u"deps/user"_s),
         m_files.filePath(u"deps/chained"_s),
         m_files.filePath(u"deps/orphan"_s)}
    };
    kode::Plugins &plugins{kode.plugins()};
    QCOMPARE(roleOf(plugins, u"user"_s, kode::Plugins::ErrorRole).toString(), QString{});
    QCOMPARE(roleOf(plugins, u"user"_s, kode::Plugins::UnmetRole).toString(), QString{});
    QVERIFY(roleOf(plugins, u"orphan"_s, kode::Plugins::UnmetRole).toString().contains(u"missing"_s));
    QVERIFY(!plugins.activate(u"orphan"_s));
    // Its dependency off: it stays off, and so does the one depending on it.
    plugins.setEnabled(u"base"_s, false);
    QVERIFY(roleOf(plugins, u"user"_s, kode::Plugins::UnmetRole).toString().contains(u"base"_s));
    QVERIFY(!roleOf(plugins, u"chained"_s, kode::Plugins::UnmetRole).toString().isEmpty());
    QVERIFY(!plugins.activate(u"user"_s));
    plugins.setEnabled(u"base"_s, true);
    QCOMPARE(roleOf(plugins, u"chained"_s, kode::Plugins::UnmetRole).toString(), QString{});
}

void TestPlugins::readsTheExamplePlugin()
{
    const QString example{QStringLiteral(QT_TESTCASE_SOURCEDIR) + u"/../examples/example-tools"_s};
    Kode kode{{}, {example}};
    QCOMPARE(kode.documents.languageServers()->pluginServers().size(), 1);
    const QVariantMap server{kode.documents.languageServers()->pluginServers().constFirst().toMap()};
    QCOMPARE(server.value(u"syntax"_s).toString(), u"Python"_s);
    QCOMPARE(server.value(u"command"_s).toString(), u"ruff server"_s);
    QCOMPARE(server.value(u"languageId"_s).toString(), u"python"_s);
    QCOMPARE(kode.documents.formatters()->pluginFormatters().size(), 1);
    const QVariantMap formatter{kode.documents.formatters()->pluginFormatters().constFirst().toMap()};
    QCOMPARE(formatter.value(u"syntax"_s).toString(), u"Python"_s);
    QCOMPARE(formatter.value(u"command"_s).toString(), u"ruff format --stdin-filename {file} -"_s);
    QCOMPARE(kode.documents.linters()->pluginLinters().size(), 1);
    const QVariantMap linter{kode.documents.linters()->pluginLinters().constFirst().toMap()};
    QCOMPARE(linter.value(u"syntax"_s).toString(), u"Bash"_s);
    QCOMPARE(linter.value(u"command"_s).toString(), u"shellcheck -f gcc {file}"_s);
}

QTEST_MAIN(TestPlugins)
