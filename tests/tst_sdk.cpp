#include "tst_sdk.h"

#include "Document.h"
#include "FileDecorations.h"
#include "OpenDocuments.h"
#include "PluginHost.h"
#include "PluginViews.h"
#include "TextDocument.h"

#include <Kode/Sdk/Builds.h>
#include <Kode/Sdk/Diagnostics.h>
#include <Kode/Sdk/Diff.h>
#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/FileWatch.h>
#include <Kode/Sdk/Files.h>
#include <Kode/Sdk/Http.h>
#include <Kode/Sdk/JsonRpc.h>
#include <Kode/Sdk/Notification.h>
#include <Kode/Sdk/Plugin.h>
#include <Kode/Sdk/Process.h>
#include <Kode/Sdk/Secrets.h>
#include <Kode/Sdk/Workspace.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <QTest>
#include <functional>

#include <memory>
#include <optional>

using namespace Qt::StringLiterals;
using kode::sdk::Diagnostics;
using kode::sdk::DocumentRef;
using kode::sdk::Edit;
using kode::sdk::LineMark;
using kode::sdk::Problem;
using kode::sdk::Workspace;

namespace
{

QUrl createFile(const QTemporaryDir &dir, const QString &name, const QByteArray &bytes)
{
    QFile file{dir.filePath(name)};
    if (!file.open(QIODevice::WriteOnly)) {
        return {};
    }
    file.write(bytes);
    return QUrl::fromLocalFile(file.fileName());
}

// A local HTTP server: answers each request with `answer(request)`'s parts,
// one every 50 ms, then closes.
class StandInServer : public QTcpServer
{
public:
    std::function<QList<QByteArray>(const QByteArray &)> answer;

    StandInServer()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *const socket{nextPendingConnection()};
            connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                QByteArray &request{m_requests[socket]};
                request += socket->readAll();
                const qsizetype end{request.indexOf("\r\n\r\n")};
                const qsizetype length{request.contains("Content-Length:") ? request.split(':').size() : 0};
                if (end < 0 || (length > 0 && !complete(request, end))) {
                    return;
                }
                QList<QByteArray> parts{answer(request)};
                for (qsizetype i{0}; i < parts.size(); ++i) {
                    QTimer::singleShot(i * 50, socket, [socket, part = parts.at(i), last = i + 1 == parts.size()] {
                        socket->write(part);
                        if (last) {
                            socket->disconnectFromHost();
                        }
                    });
                }
            });
        });
    }

    [[nodiscard]] QUrl url(const QString &path) const
    {
        return QUrl{u"http://127.0.0.1:%1%2"_s.arg(serverPort()).arg(path)};
    }

private:
    static bool complete(const QByteArray &request, qsizetype end)
    {
        const qsizetype at{request.indexOf("Content-Length:")};
        const qsizetype length{request.mid(at + 15, request.indexOf("\r\n", at) - at - 15).trimmed().toLongLong()};
        return request.size() - end - 4 >= length;
    }

    QHash<const QTcpSocket *, QByteArray> m_requests;
};

QByteArray chunk(const QByteArray &bytes)
{
    return QByteArray::number(bytes.size(), 16) + "\r\n" + bytes + "\r\n";
}

} // namespace

void TestSdk::followsTheOpenDocuments()
{
    kode::OpenDocuments documents;
    kode::Document *const first{documents.open(createFile(m_files, u"one.md"_s, "# One\n"))};
    const kode::PluginHost host{documents};
    Workspace *const workspace{Workspace::shared()};
    QVERIFY(workspace != nullptr);
    QCOMPARE(workspace->documents().size(), 1);
    QCOMPARE(workspace->documents().constFirst()->name(), u"one.md"_s);

    const QSignalSpy opened{workspace, &Workspace::documentOpened};
    kode::Document *const second{documents.open(createFile(m_files, u"two.cpp"_s, "int x;\n"))};
    QCOMPARE(opened.count(), 1);
    QCOMPARE(workspace->documents().size(), 2);
    QPointer<DocumentRef> ref{workspace->document(second->fileUrl())};
    QVERIFY(ref != nullptr);
    QCOMPARE(ref->syntax(), u"C++"_s);
    QVERIFY(!ref->remote());

    const QSignalSpy closed{ref.data(), &DocumentRef::closed};
    documents.close(second);
    QCOMPARE(closed.count(), 1);
    QCOMPARE(workspace->documents().size(), 1);
    QTRY_VERIFY(ref == nullptr);
    QCOMPARE(workspace->document(first->fileUrl())->url(), first->fileUrl());
}

void TestSdk::readsADocumentsText()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    const kode::Document *const document{documents.open(createFile(m_files, u"text.txt"_s, "alpha\nbeta\ngamma"))};
    const DocumentRef *const ref{Workspace::shared()->document(document->fileUrl())};
    QCOMPARE(ref->text(), u"alpha\nbeta\ngamma"_s);
    QCOMPARE(ref->lineCount(), 3);
    QCOMPARE(ref->line(1), u"beta"_s);
    QCOMPARE(ref->line(3), QString{});
    QCOMPARE(ref->textRange(6, 4), u"beta"_s);
    QCOMPARE(ref->textRange(13, 100), u"mma"_s);
    QCOMPARE(ref->textRange(-5, 2), u"al"_s);
}

void TestSdk::appliesEditsInOneUndoStep()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    // As once a plugin is active: edits reach the documents' versions.
    host.followEdits();
    kode::Document *const document{documents.open(createFile(m_files, u"edit.txt"_s, "one two three"))};
    DocumentRef *const ref{Workspace::shared()->document(document->fileUrl())};
    const QSignalSpy changed{ref, &DocumentRef::changed};
    const qint64 version{ref->version()};

    // Given in any order, for the text as it was.
    QVERIFY(ref->applyEdits(
        QList<Edit>{{.position = 8, .count = 5, .text = u"3"_s}, {.position = 0, .count = 3, .text = u"1"_s}},
        version
    ));
    QCOMPARE(ref->text(), u"1 two 3"_s);
    QVERIFY(ref->version() > version);
    QVERIFY(!changed.isEmpty());
    QVERIFY(ref->modified());

    // The version it was for is gone.
    QVERIFY(!ref->applyEdits(QList<Edit>{{.position = 0, .count = 1, .text = u"x"_s}}, version));
    QCOMPARE(ref->text(), u"1 two 3"_s);

    document->textDocument()->undo();
    QCOMPARE(ref->text(), u"one two three"_s);
}

void TestSdk::decoratesADocumentsLines()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    kode::Document *const document{documents.open(createFile(m_files, u"blamed.txt"_s, "a\nb\nc\nd"))};
    DocumentRef *const ref{Workspace::shared()->document(document->fileUrl())};
    const kode::TextDocument &text{*document->textDocument()};
    const kode::Decorations &decorations{text.decorations()};
    QSignalSpy changed{&text, &kode::TextDocument::decorationsChanged};

    QObject markTip;
    ref->setMarks(
        {{.line = 1, .count = 2, .kind = LineMark::Changed},
         {.line = 3, .count = 1, .kind = LineMark::RemovedAbove | LineMark::RemovedBelow}},
        &markTip
    );
    QCOMPARE(changed.count(), 1);
    QCOMPARE(decorations.markTip(), &markTip);
    QCOMPARE(decorations.mark(0), 0U);
    QCOMPARE(decorations.mark(1), kode::Decorations::Changed);
    QCOMPARE(decorations.mark(2), kode::Decorations::Changed);
    QCOMPARE(decorations.mark(3), kode::Decorations::RemovedAbove | kode::Decorations::RemovedBelow);

    // Runs of labels; a run naming no label is left out.
    QObject tip;
    ref->setLabels(
        {{.key = u"c1"_s, .annotation = u"Ann • one"_s, .column = u"Ann"_s, .color = u"#ff0000"_s},
         {.key = u"you"_s, .annotation = u"You • Uncommitted changes"_s, .column = {}, .color = {}}},
        {{.line = 0, .count = 2, .label = 0}, {.line = 2, .count = 2, .label = 7}},
        1,
        &tip
    );
    QCOMPARE(decorations.label(1)->key, u"c1"_s);
    QCOMPARE(decorations.label(1)->color, QColor{Qt::red});
    QVERIFY(decorations.label(2) == nullptr);
    QCOMPARE(decorations.tip(), &tip);

    // The column, by the document's ref.
    const QSignalSpy column{ref, &DocumentRef::labelColumnChanged};
    QVERIFY(!ref->labelColumn());
    ref->setLabelColumn(true);
    QVERIFY(ref->labelColumn());
    QVERIFY(decorations.columnShown());
    QCOMPARE(column.count(), 1);

    ref->setBands({{.line = 2, .count = 1, .color = u"#3300ff00"_s}});
    QCOMPARE(decorations.bands().size(), 1);
    QCOMPARE(decorations.bands().front().color.alpha(), 0x33);

    // Actions: set by the plugin, a view's click told back.
    ref->setActions({{.key = u"keep"_s, .text = u"Keep"_s, .line = 1}, {.key = u"drop"_s, .text = u"Drop"_s, .line = 1}}
    );
    QCOMPARE(decorations.actionsOn(1).size(), 2);
    QCOMPARE(decorations.actionsOn(1).back().key, u"drop"_s);
    const QSignalSpy triggered{ref, &DocumentRef::actionTriggered};
    emit document->textDocument()->actionActivated(1, u"keep"_s);
    QCOMPARE(triggered.count(), 1);
    QCOMPARE(triggered.front().at(1).toString(), u"keep"_s);

    // Each kind replaced as a whole.
    ref->setMarks({});
    QCOMPARE(decorations.mark(1), 0U);
    QVERIFY(decorations.label(0) != nullptr);
}

void TestSdk::choosesABuildFolder()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    Workspace &workspace{host.workspace()};
    const kode::lsp::LanguageServers &servers{*documents.languageServers()};
    QSignalSpy changed{&workspace, &Workspace::buildFolderChanged};

    workspace.setBuildFolder(QUrl{u"file:///work/app/"_s}, QUrl{u"file:///work/app/build/Debug"_s});
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).toUrl(), QUrl{u"file:///work/app"_s});
    QCOMPARE(workspace.buildFolder(QUrl{u"file:///work/app"_s}), QUrl{u"file:///work/app/build/Debug"_s});
    // The project's root at the folder, above it or under it; not a sibling's, nor a host's.
    QCOMPARE(servers.buildFolderFor(QUrl{u"file:///work/app"_s}), u"/work/app/build/Debug"_s);
    QCOMPARE(servers.buildFolderFor(QUrl{u"file:///work/app/sub"_s}), u"/work/app/build/Debug"_s);
    QCOMPARE(servers.buildFolderFor(QUrl{u"file:///work"_s}), u"/work/app/build/Debug"_s);
    QVERIFY(servers.buildFolderFor(QUrl{u"file:///work/apps"_s}).isEmpty());
    QVERIFY(servers.buildFolderFor(QUrl{u"ssh://me@host/work/app"_s}).isEmpty());

    // The deepest folder set wins.
    workspace.setBuildFolder(QUrl{u"file:///work/app/sub"_s}, QUrl{u"file:///work/app/sub/out"_s});
    QCOMPARE(servers.buildFolderFor(QUrl{u"file:///work/app/sub/x"_s}), u"/work/app/sub/out"_s);
    workspace.setBuildFolder(QUrl{u"ssh://me@host/work/app"_s}, QUrl{u"ssh://me@host/tmp/build"_s});
    QCOMPARE(servers.buildFolderFor(QUrl{u"ssh://me@host/work/app"_s}), u"/tmp/build"_s);

    // Set again: told again (after configuring); cleared: Kode's own choice.
    changed.clear();
    workspace.setBuildFolder(QUrl{u"file:///work/app"_s}, QUrl{u"file:///work/app/build/Debug"_s});
    QCOMPARE(changed.count(), 1);
    workspace.setBuildFolder(QUrl{u"file:///work/app"_s}, {});
    workspace.setBuildFolder(QUrl{u"file:///work/app"_s}, {});
    QCOMPARE(changed.count(), 2);
    QVERIFY(workspace.buildFolder(QUrl{u"file:///work/app"_s}).isEmpty());
    QCOMPARE(servers.buildFolderFor(QUrl{u"file:///work/app"_s}), u"/work/app/sub/out"_s);
    workspace.setBuildFolder(QUrl{u"file:///work/app/sub"_s}, {});
    QVERIFY(servers.buildFolderFor(QUrl{u"file:///work/app"_s}).isEmpty());
}

void TestSdk::showsAPluginsProblems()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    const QUrl built{createFile(m_files, u"built.cpp"_s, "int a;\nint b;\nint c;")};
    const QUrl later{createFile(m_files, u"later.cpp"_s, "int d;\nint e;")};
    // Set before the file opens: shown once it does.
    Diagnostics::set(
        u"build"_s,
        later,
        {{.message = u"later"_s, .line = 1, .column = 4, .endLine = 1, .endColumn = 5}}
    );
    kode::Document *const document{documents.open(built)};
    kode::TextDocument &text{*document->textDocument()};
    QSignalSpy changed{&text, &kode::TextDocument::diagnosticsChanged};

    text.setDiagnostics({{.message = u"server"_s, .start = 0, .end = 3}});
    // A problem past the text is left out; one without an end goes to its line's end.
    Diagnostics::set(
        u"cmake"_s,
        built,
        {{.message = u"b"_s, .code = u"E1"_s, .line = 1, .column = 4, .endLine = 1, .endColumn = 5},
         {.message = u"gone"_s, .line = 9},
         {.message = u"c"_s, .line = 2, .column = 4, .severity = Problem::Warning}}
    );
    QCOMPARE(changed.count(), 2);
    QCOMPARE(text.diagnostics().size(), 3);
    const kode::TextDocument::Diagnostic &b{text.diagnostics().at(1)};
    QCOMPARE(b.message, u"b"_s);
    QCOMPARE(b.source, u"cmake"_s);
    QCOMPARE(b.code, u"E1"_s);
    QCOMPARE(b.start, 11);
    QCOMPARE(b.end, 12);
    QCOMPARE(text.diagnostics().at(2).end, 20);
    QCOMPARE(text.errorCount(), 2);
    QCOMPARE(text.warningCount(), 1);
    // A plugin reads them back, by place.
    const DocumentRef *const ref{Workspace::shared()->document(built)};
    QVERIFY(ref != nullptr);
    const QList<Problem> read{ref->problems()};
    QCOMPARE(read.size(), 3);
    QCOMPARE(read.at(1).message, u"b"_s);
    QCOMPARE(read.at(1).line, 1);
    QCOMPARE(read.at(1).column, 4);
    QCOMPARE(read.at(1).endColumn, 5);
    QCOMPARE(read.at(2).severity, Problem::Warning);

    // Each source its own set: another beside it, the server's kept.
    Diagnostics::set(u"other"_s, built, {{.message = u"o"_s, .line = 0}});
    Diagnostics::set(u"cmake"_s, built, {{.message = u"b2"_s, .line = 1, .column = 4}});
    QCOMPARE(text.diagnostics().size(), 3);
    QCOMPARE(text.diagnostics().at(0).message, u"server"_s);
    QVERIFY(std::ranges::any_of(text.diagnostics(), [](const auto &d) { return d.message == u"b2"_s; }));
    QVERIFY(std::ranges::any_of(text.diagnostics(), [](const auto &d) { return d.message == u"o"_s; }));

    // Edits move them.
    text.replace(0, 0, u"//\n"_s, false, {});
    const auto b2{std::ranges::find(text.diagnostics(), u"b2"_s, &kode::TextDocument::Diagnostic::message)};
    QCOMPARE(b2->start, 14);

    // New text drops every diagnostic; the plugins' come back.
    text.setText(u"int a;\nint b;\nint c;"_s);
    QCOMPARE(text.diagnostics().size(), 2);

    Diagnostics::clear(u"cmake"_s);
    QCOMPARE(text.diagnostics().size(), 1);
    Diagnostics::set(u"other"_s, built, {});
    QVERIFY(text.diagnostics().isEmpty());

    kode::Document *const opened{documents.open(later)};
    QCOMPARE(opened->textDocument()->diagnostics().size(), 1);
    QCOMPARE(opened->textDocument()->diagnostics().front().start, 11);
    Diagnostics::clear(u"build"_s);
    QVERIFY(opened->textDocument()->diagnostics().isEmpty());
}

void TestSdk::trashesFiles()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    const QString path{m_files.filePath(u"trashed.txt"_s)};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    std::optional<std::expected<void, QString>> trashed;
    kode::sdk::Files::trash(QUrl::fromLocalFile(path), &documents, [&trashed](std::expected<void, QString> result) {
        trashed = std::move(result);
    });
    QTRY_VERIFY(trashed.has_value());
    QVERIFY(trashed->has_value());
    QVERIFY(!QFile::exists(path));

    std::optional<std::expected<void, QString>> missing;
    kode::sdk::Files::trash(QUrl::fromLocalFile(path), &documents, [&missing](std::expected<void, QString> result) {
        missing = std::move(result);
    });
    QTRY_VERIFY(missing.has_value());
    QVERIFY(!missing->has_value());
}

namespace
{

// A platform whose build names a <target>_app target.
class StandInPlatform : public kode::sdk::Platform
{
public:
    [[nodiscard]] QString id() const override { return u"stand-in"_s; }
    [[nodiscard]] QStringList apps(const QStringList &targets) const override
    {
        QStringList apps;
        std::ranges::for_each(targets, [&apps](const QString &target) {
            if (target.endsWith(u"_app"_s)) {
                apps.append(target.chopped(4));
            }
        });
        return apps;
    }
    [[nodiscard]] QList<kode::sdk::PlatformDevice> devices() const override
    {
        return {{.id = u"stand-in:1"_s, .name = u"One"_s, .serial = u"1"_s}};
    }
    void findDevices(const QUrl &folder) override
    {
        Q_UNUSED(folder)
        emit devicesChanged();
    }
    [[nodiscard]] QStringList
    deploy(const kode::sdk::PlatformDevice &device, const kode::sdk::PlatformRun &run) const override
    {
        return {u"-c"_s, u"deploy"_s, device.serial, run.target};
    }
    [[nodiscard]] QStringList
    run(const kode::sdk::PlatformDevice &device, const kode::sdk::PlatformRun &run) const override
    {
        return {u"-c"_s, u"run"_s, device.serial, run.target};
    }
    [[nodiscard]] QStringList
    shownRun(const kode::sdk::PlatformDevice &device, const kode::sdk::PlatformRun &run) const override
    {
        return {device.name, run.target};
    }
    [[nodiscard]] bool takesEnvironment() const override { return false; }
};

class StandInExtension : public kode::sdk::BuildExtension
{
public:
    [[nodiscard]] QList<kode::sdk::Platform *> platforms() const override
    {
        return {const_cast<StandInPlatform *>(&m_platform)};
    }
    StandInPlatform m_platform;
};

} // namespace

void TestSdk::registersBuildExtensions()
{
    kode::sdk::BuildExtensions &extensions{kode::sdk::BuildExtensions::instance()};
    QSignalSpy changed{&extensions, &kode::sdk::BuildExtensions::changed};
    QSignalSpy devices{&extensions, &kode::sdk::BuildExtensions::devicesChanged};
    {
        StandInExtension extension;
        extensions.add(&extension);
        extensions.add(&extension);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(extensions.all().size(), 1);
        const QList<kode::sdk::Platform *> platforms{extensions.platforms()};
        QCOMPARE(platforms.size(), 1);
        QCOMPARE(platforms.first()->apps({u"demo"_s, u"demo_app"_s, u"lib"_s}), QStringList{u"demo"_s});
        platforms.first()->findDevices({});
        QCOMPARE(devices.count(), 1);
        extension.setConfigurationTitle(u"New Stand-in Configuration…"_s);
        QCOMPARE(changed.count(), 2);
        extensions.remove(&extension);
        QCOMPARE(changed.count(), 3);
        QVERIFY(extensions.all().isEmpty());
        // Gone while added: taken off.
        extensions.add(&extension);
        changed.clear();
    }
    QCOMPARE(changed.count(), 1);
    QVERIFY(extensions.all().isEmpty());

    // From QML: an extension made and added there, read in C++.
    QQmlEngine engine;
    QQmlComponent component{&engine};
    component.setData(
        R"(import QtQml
import Kode.Sdk
BuildExtension {
    id: extension
    configurationTitle: "New QML Configuration…"
    configurationSheet: Component { QtObject {} }
    Component.onCompleted: BuildExtensions.add(extension)
})"_ba,
        QUrl{u"qrc:/extension.qml"_s}
    );
    const std::unique_ptr<QObject> object{component.create()};
    QVERIFY2(object != nullptr, qPrintable(component.errorString()));
    QCOMPARE(extensions.all().size(), 1);
    const auto *const added{qobject_cast<kode::sdk::BuildExtension *>(extensions.all().first())};
    QCOMPARE(added->configurationTitle(), u"New QML Configuration…"_s);
    QVERIFY(added->configurationSheet() != nullptr);
    QVERIFY(extensions.platforms().isEmpty());
}

void TestSdk::diffsAndDecoratesFiles()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    std::optional<QList<kode::sdk::LineChange>> found;
    kode::sdk::Diff::lines(
        u"a\nb\nc\n"_s,
        u"a\nB\nc\nd\n"_s,
        &documents,
        [&found](QList<kode::sdk::LineChange> changes) { found = std::move(changes); }
    );
    QVERIFY(!found.has_value());
    QTRY_VERIFY(found.has_value());
    QCOMPARE(found->size(), 2);
    QCOMPARE(found->at(0).before, 1);
    QCOMPARE(found->at(0).afterCount, 1);
    QCOMPARE(found->at(1).beforeCount, 0);
    QCOMPARE(found->at(1).after, 3);

    // The tree's: a file's letter and color, its folders' dot, a dimmed one.
    const QUrl folder{QUrl::fromLocalFile(m_files.path())};
    const kode::FileDecorations &tree{kode::FileDecorations::shared()};
    const QSignalSpy changed{&tree, &kode::FileDecorations::changed};
    kode::sdk::Files::decorate(
        folder,
        {{.path = u"src/a.cpp"_s, .letter = u"M"_s, .color = u"#ff0000"_s, .flags = 0U},
         {.path = u"build"_s, .letter = {}, .color = u"#888888"_s, .flags = kode::sdk::FileDecoration::Dimmed}}
    );
    QCOMPARE(changed.count(), 1);
    const QVariantMap file{tree.at(QUrl::fromLocalFile(m_files.filePath(u"src/a.cpp"_s)))};
    QCOMPARE(file.value(u"letter"_s).toString(), u"M"_s);
    QCOMPARE(file.value(u"color"_s).value<QColor>(), QColor{Qt::red});
    const QVariantMap src{tree.at(QUrl::fromLocalFile(m_files.filePath(u"src"_s) + u'/'))};
    QVERIFY(src.value(u"folder"_s).toBool());
    QVERIFY(tree.at(QUrl::fromLocalFile(m_files.filePath(u"build"_s))).value(u"dimmed"_s).toBool());
    QVERIFY(tree.at(QUrl::fromLocalFile(m_files.filePath(u"other.txt"_s))).isEmpty());
    // Replaced as a whole.
    kode::sdk::Files::decorate(folder, {});
    QVERIFY(tree.at(QUrl::fromLocalFile(m_files.filePath(u"src/a.cpp"_s))).isEmpty());
    QCOMPARE(changed.count(), 2);
}

void TestSdk::followsEditsOnceAPluginIsActive()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    kode::Document *const document{documents.open(createFile(m_files, u"later.txt"_s, "one"))};
    DocumentRef *const ref{Workspace::shared()->document(document->fileUrl())};
    const QSignalSpy changed{ref, &DocumentRef::changed};

    // No plugin yet: typing costs nothing more.
    document->textDocument()->replace(3, 0, u" two"_s, false, {});
    QVERIFY(changed.isEmpty());

    // A document open before it is followed too.
    host.followEdits();
    const qint64 version{ref->version()};
    document->textDocument()->replace(7, 0, u" three"_s, false, {});
    QCOMPARE(changed.count(), 1);
    QVERIFY(ref->version() > version);
    QCOMPARE(ref->text(), u"one two three"_s);
}

void TestSdk::refusesEditsThatDoNotFit()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    const kode::Document *const document{documents.open(createFile(m_files, u"fit.txt"_s, "abcdef"))};
    DocumentRef *const ref{Workspace::shared()->document(document->fileUrl())};
    const qint64 version{ref->version()};
    QVERIFY(!ref->applyEdits(QList<Edit>{{.position = 4, .count = 5, .text = {}}}, version));
    QVERIFY(!ref->applyEdits(QList<Edit>{{.position = -1, .count = 1, .text = {}}}, version));
    QVERIFY(!ref->applyEdits(
        QList<Edit>{{.position = 0, .count = 3, .text = {}}, {.position = 2, .count = 1, .text = {}}},
        version
    ));
    QVERIFY(!ref->applyEdits(QList<Edit>{}, version));
    QCOMPARE(ref->text(), u"abcdef"_s);
    QCOMPARE(ref->version(), version);

    // From QML's shape: {position, count, text}.
    QVERIFY(
        ref->applyEdits(QVariantList{QVariantMap{{u"position"_s, 6}, {u"count"_s, 0}, {u"text"_s, u"!"_s}}}, version)
    );
    QCOMPARE(ref->text(), u"abcdef!"_s);
}

void TestSdk::tellsTheActiveDocumentAndFolder()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    kode::Document *const document{documents.open(createFile(m_files, u"active.txt"_s, "x"))};
    Workspace *const workspace{Workspace::shared()};
    QCOMPARE(workspace->activeDocument(), nullptr);

    const QSignalSpy active{workspace, &Workspace::activeDocumentChanged};
    const QSignalSpy folder{workspace, &Workspace::folderChanged};
    host.setActiveDocument(document);
    host.setActiveFolder(QUrl::fromLocalFile(m_files.path()));
    QCOMPARE(active.count(), 1);
    QCOMPARE(folder.count(), 1);
    QCOMPARE(workspace->activeDocument()->url(), document->fileUrl());
    QCOMPARE(workspace->folder(), QUrl::fromLocalFile(m_files.path()));
}

void TestSdk::opensThroughKode()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    const QSignalSpy requested{&host, &kode::PluginHost::openRequested};
    const QUrl file{createFile(m_files, u"open.txt"_s, "x")};
    Workspace::shared()->open(file, 4, 2);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.at(0).at(0).toUrl(), file);
    QCOMPARE(requested.at(0).at(1).toInt(), 4);
    QCOMPARE(requested.at(0).at(2).toInt(), 2);

    // A folder: its window, or the active one.
    const QSignalSpy folders{&host, &kode::PluginHost::folderOpenRequested};
    Workspace::shared()->openFolder(QUrl::fromLocalFile(m_files.path()), true);
    QCOMPARE(folders.count(), 1);
    QCOMPARE(folders.at(0).at(0).toUrl(), QUrl::fromLocalFile(m_files.path()));
    QVERIFY(folders.at(0).at(1).toBool());

    // Closing one: asked of Kode, its answer told to the plugins.
    const QSignalSpy closing{&host, &kode::PluginHost::folderCloseRequested};
    const QSignalSpy closed{Workspace::shared(), &Workspace::folderClosed};
    Workspace::shared()->closeFolder(QUrl::fromLocalFile(m_files.path()));
    QCOMPARE(closing.count(), 1);
    host.finishFolderClose(QUrl::fromLocalFile(m_files.path()), false);
    QCOMPARE(closed.count(), 1);
    QVERIFY(!closed.at(0).at(1).toBool());

    // A folder moved: its documents follow, the windows are told.
    QDir{m_files.path()}.mkpath(u"before"_s);
    const QUrl inside{createFile(m_files, u"before/moved.txt"_s, "x")};
    const kode::Document *const document{documents.open(inside)};
    QVERIFY(document != nullptr);
    QVERIFY(QDir{m_files.path()}.rename(u"before"_s, u"after"_s));
    const QSignalSpy moved{&host, &kode::PluginHost::folderMoved};
    Workspace::shared()->followMove(
        QUrl::fromLocalFile(m_files.filePath(u"before"_s)),
        QUrl::fromLocalFile(m_files.filePath(u"after"_s))
    );
    QCOMPARE(moved.count(), 1);
    QCOMPARE(document->fileUrl(), QUrl::fromLocalFile(m_files.filePath(u"after/moved.txt"_s)));
}

void TestSdk::comparesThroughKode()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    const QSignalSpy shown{&host, &kode::PluginHost::showRequested};
    const QUrl file{createFile(m_files, u"compared.txt"_s, "b\n")};
    Workspace::shared()->compare(file, u"a\n"_s, u"b\n"_s, {u"Index"_s, u"Working Tree"_s});
    QCOMPARE(shown.count(), 1);
    auto *const comparison{shown.at(0).at(0).value<kode::Document *>()};
    QVERIFY(comparison != nullptr && comparison->comparison() != nullptr);
    QCOMPARE(comparison->fileName(), u"compared.txt (Index ↔ Working Tree)"_s);
    QTRY_VERIFY(comparison->comparison()->ready());
    QCOMPARE(comparison->comparison()->changeCount(), 1);
    // Kode's: not the file's document, not a plugin's.
    QCOMPARE(documents.find(file), nullptr);
    QVERIFY(Workspace::shared()->documents().isEmpty());

    // The same file and sides again: the same document, its texts replaced.
    Workspace::shared()->compare(file, u"b\n"_s, u"b\n"_s, {u"Index"_s, u"Working Tree"_s});
    QCOMPARE(shown.at(1).at(0).value<kode::Document *>(), comparison);
    QTRY_COMPARE(comparison->comparison()->changeCount(), 0);
    QCOMPARE(documents.count(), 1);
}

void TestSdk::reviewsThroughKode()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    const QSignalSpy shown{&host, &kode::PluginHost::showRequested};
    const QSignalSpy completed{Workspace::shared(), &Workspace::reviewCompleted};
    const QUrl file{createFile(m_files, u"reviewed.txt"_s, "a\nb\nc\n")};
    Workspace::shared()->review(file, u"a\nb\nc\n"_s, u"A\nb\nC\n"_s, {u"Now"_s, u"Agent"_s});
    QCOMPARE(shown.count(), 1);
    auto *const review{shown.at(0).at(0).value<kode::Document *>()};
    QVERIFY(review != nullptr && review->comparison() != nullptr);
    kode::Comparison *const comparison{review->comparison()};
    QVERIFY(comparison->reviewing());
    QTRY_VERIFY(comparison->ready());
    QCOMPARE(comparison->changeCount(), 2);
    // Not the same file's comparison.
    Workspace::shared()->compare(file, u"a\n"_s, u"b\n"_s, {u"Now"_s, u"Agent"_s});
    QVERIFY(shown.at(1).at(0).value<kode::Document *>() != review);

    comparison->decide(0, kode::Comparison::Rejected);
    comparison->decide(1, kode::Comparison::Accepted);
    comparison->complete();
    QCOMPARE(completed.count(), 1);
    QCOMPARE(completed.at(0).at(0).toUrl(), file);
    QCOMPARE(completed.at(0).at(1).toString(), u"a\nb\nC\n"_s);
    const auto rejected{completed.at(0).at(2).value<QList<kode::sdk::LineChange>>()};
    QCOMPARE(rejected.size(), 1);
    QCOMPARE(rejected.at(0).before, 0);
    QCOMPARE(rejected.at(0).beforeCount, 1);

    // Asked again: the same document, one answer per Done.
    Workspace::shared()->review(file, u"a\n"_s, u"b\n"_s, {u"Now"_s, u"Agent"_s});
    QCOMPARE(shown.at(2).at(0).value<kode::Document *>(), review);
    QTRY_COMPARE(comparison->undecided(), 1);
    comparison->decideAll(kode::Comparison::Accepted);
    comparison->complete();
    QCOMPARE(completed.count(), 2);
    QCOMPARE(completed.at(1).at(1).toString(), u"b\n"_s);
}

void TestSdk::notifiesThroughKode()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    const QSignalSpy requested{&host, &kode::PluginHost::notificationRequested};
    const QSignalSpy activated{Workspace::shared(), &Workspace::notificationActivated};
    Workspace::shared()->notify(u"Agent finished"_s, u"Session"_s, u"agents/s1"_s);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.at(0).at(0).toString(), u"Agent finished"_s);
    QCOMPARE(requested.at(0).at(2).toString(), u"agents/s1"_s);
    host.activateNotification(u"agents/s1"_s);
    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated.at(0).at(0).toString(), u"agents/s1"_s);
}

void TestSdk::opensANewDocumentThroughKode()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    const QSignalSpy shown{&host, &kode::PluginHost::showRequested};
    Workspace::shared()->openNew(u"# Notes\n"_s, u"Markdown"_s);
    QCOMPARE(shown.count(), 1);
    auto *const document{shown.at(0).at(0).value<kode::Document *>()};
    QVERIFY(document != nullptr);
    QVERIFY(document->fileUrl().isEmpty());
    QCOMPARE(document->textDocument()->text(), u"# Notes\n"_s);
    QCOMPARE(document->textDocument()->syntax(), u"Markdown"_s);
    QVERIFY(document->modified());
    QCOMPARE(documents.count(), 1);
}

void TestSdk::givesTerminalsTheirShellAndFont()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    Workspace &workspace{host.workspace()};

    // A folder here: the shell starts there, no command; a host's: ssh to it through Kode's master connection.
    QVERIFY(workspace.shellCommand(QUrl::fromLocalFile(u"/tmp"_s)).isEmpty());
    const QString remote{workspace.shellCommand(QUrl{u"ssh://me@box/srv/my app"_s})};
    QVERIFY2(remote.startsWith(u"'/usr/bin/ssh' '-t' "_s), qPrintable(remote));
    QVERIFY2(remote.contains(u"ControlPath="_s), qPrintable(remote));
    QVERIFY2(remote.contains(u"'--' 'me@box' "_s), qPrintable(remote));
    QVERIFY2(remote.contains(u"/srv/my app"_s), qPrintable(remote));

    // The editor's font, followed.
    QSignalSpy font{&workspace, &Workspace::editorFontChanged};
    host.setEditorFontFamily(u"SF Mono"_s);
    host.setEditorFontSize(15);
    QCOMPARE(font.count(), 2);
    QCOMPARE(workspace.editorFontFamily(), u"SF Mono"_s);
    QCOMPARE(workspace.editorFontSize(), 15);
    host.setEditorFontSize(15);
    QCOMPARE(font.count(), 2);

    // A command run from the sidebar's menu knows its entry; from another menu, none.
    kode::sdk::Command command;
    command.triggerOn(QUrl{u"file:///work/app/src"_s});
    QCOMPARE(command.target(), QUrl{u"file:///work/app/src"_s});
    command.trigger();
    QVERIFY(command.target().isEmpty());
}

void TestSdk::opensTextThroughKode()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    const QSignalSpy shown{&host, &kode::PluginHost::showRequested};
    const QUrl file{createFile(m_files, u"old.cpp"_s, "int now;\n")};
    Workspace::shared()->openText(file, u"int before;\n"_s, u"a1b2c3d"_s);
    QCOMPARE(shown.count(), 1);
    auto *const old{shown.at(0).at(0).value<kode::Document *>()};
    QVERIFY(old != nullptr);
    QCOMPARE(old->fileName(), u"old.cpp (a1b2c3d)"_s);
    QCOMPARE(old->textDocument()->text(), u"int before;\n"_s);
    QCOMPARE(old->textDocument()->syntax(), u"C++"_s);
    QVERIFY(old->textDocument()->readOnly());
    QVERIFY(old->save());
    QVERIFY(!old->modified());
    // Kode's: not the file's document, not a plugin's.
    QCOMPARE(documents.find(file), nullptr);
    QVERIFY(Workspace::shared()->documents().isEmpty());

    Workspace::shared()->openText(file, u"int again;\n"_s, u"a1b2c3d"_s);
    QCOMPARE(shown.at(1).at(0).value<kode::Document *>(), old);
    QCOMPARE(old->textDocument()->text(), u"int again;\n"_s);
    QCOMPARE(documents.count(), 1);
}

void TestSdk::showsTheActiveViewAndPages()
{
    kode::OpenDocuments documents;
    kode::PluginHost host{documents};
    const QSignalSpy viewChanged{Workspace::shared(), &Workspace::activeViewChanged};
    QCOMPARE(Workspace::shared()->activeView(), nullptr);
    {
        kode::PluginView view;
        host.setActiveView(&view);
        QCOMPARE(viewChanged.count(), 1);
        QCOMPARE(Workspace::shared()->activeView(), &view);
    }
    // Gone with its split.
    QCOMPARE(Workspace::shared()->activeView(), nullptr);

    const QSignalSpy pages{&host, &kode::PluginHost::pageRequested};
    host.showPage(u"git/GitPage"_s);
    QCOMPARE(pages.count(), 1);
    QCOMPARE(pages.at(0).at(0).toString(), u"git/GitPage"_s);
    const QSignalSpy hidden{&host, &kode::PluginHost::pageHideRequested};
    host.hidePage(u"git/GitPage"_s, QUrl::fromLocalFile(u"/srv/app"_s));
    QCOMPARE(hidden.count(), 1);
    QCOMPARE(hidden.at(0).at(1).toUrl(), QUrl::fromLocalFile(u"/srv/app"_s));
}

void TestSdk::watchesFilesAndFolders()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    QVERIFY(QDir{m_files.path()}.mkpath(u"watched"_s));
    const QUrl folder{QUrl::fromLocalFile(m_files.filePath(u"watched"_s))};
    const QUrl file{createFile(m_files, u"watched/HEAD"_s, "one")};
    kode::sdk::FileWatch watch;
    QSignalSpy changed{&watch, &kode::sdk::FileWatch::changed};
    // A trailing slash is not part of the URL told.
    watch.setUrls({QUrl{folder.toString() + u'/'}, file});
    QCOMPARE(watch.urls(), (QList<QUrl>{folder, file}));

    // A folder's new entry.
    createFile(m_files, u"watched/new"_s, "x");
    QTRY_VERIFY(changed.contains(QVariantList{folder}));
    changed.clear();
    // A file replaced by renaming over it (git's locks), twice: still watched.
    for (const QByteArray bytes : {"two"_ba, "three"_ba}) {
        createFile(m_files, u"watched/HEAD.lock"_s, bytes);
        QFile::remove(file.toLocalFile());
        QVERIFY(QFile::rename(m_files.filePath(u"watched/HEAD.lock"_s), file.toLocalFile()));
        QTRY_VERIFY(changed.contains(QVariantList{file}));
        changed.clear();
    }

    // Unwatched: nothing more.
    watch.setUrls({});
    createFile(m_files, u"watched/later"_s, "x");
    QTest::qWait(300);
    QVERIFY(changed.isEmpty());
}

void TestSdk::readsAndWritesFilesHere()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    const QUrl file{QUrl::fromLocalFile(m_files.filePath(u"made/in/folders.txt"_s))};

    bool written{false};
    kode::sdk::Files::write(file, "bytes", nullptr, [&written](const std::expected<void, QString> &result) {
        written = result.has_value();
    });
    QTRY_VERIFY(written);

    QByteArray read;
    kode::sdk::Files::read(file, nullptr, [&read](const std::expected<QByteArray, QString> &result) {
        read = result.value_or(QByteArray{});
    });
    QTRY_COMPARE(read, "bytes"_ba);

    std::optional<kode::sdk::FileEntry> entry;
    kode::sdk::Files::stat(file, nullptr, [&entry](const std::expected<kode::sdk::FileEntry, QString> &result) {
        entry = result.value_or(kode::sdk::FileEntry{});
    });
    QTRY_VERIFY(entry.has_value());
    QVERIFY(entry->exists());
    QVERIFY(!entry->folder());
    QCOMPARE(entry->size, 5);

    std::optional<kode::sdk::FileEntry> missing;
    kode::sdk::Files::stat(
        QUrl::fromLocalFile(m_files.filePath(u"missing"_s)),
        nullptr,
        [&missing](const std::expected<kode::sdk::FileEntry, QString> &result) {
            missing = result.value_or(kode::sdk::FileEntry{.name = u"error"_s});
        }
    );
    QTRY_VERIFY(missing.has_value());
    QCOMPARE(missing->name, u"missing"_s);
    QVERIFY(!missing->exists());

    QList<kode::sdk::FileEntry> listed;
    kode::sdk::Files::list(
        QUrl::fromLocalFile(m_files.filePath(u"made"_s)),
        nullptr,
        [&listed](const std::expected<QList<kode::sdk::FileEntry>, QString> &result) {
            listed = result.value_or(QList<kode::sdk::FileEntry>{});
        }
    );
    QTRY_COMPARE(listed.size(), 1);
    QCOMPARE(listed.constFirst().name, u"in"_s);
    QVERIFY(listed.constFirst().folder());

    // As Find File finds them: by name, best first.
    createFile(m_files, u"made/infolders.cpp"_s, "x");
    std::optional<QList<QUrl>> found;
    kode::sdk::Files::find(QUrl::fromLocalFile(m_files.path()), u"folders"_s, 5, nullptr, [&found](QList<QUrl> urls) {
        found = std::move(urls);
    });
    QTRY_VERIFY(found.has_value());
    QCOMPARE(found->size(), 2);
    QCOMPARE(found->constFirst().fileName(), u"folders.txt"_s);
    QCOMPARE(found->constLast().fileName(), u"infolders.cpp"_s);

    // Not called once its context is gone.
    bool called{false};
    {
        const QObject context;
        kode::sdk::Files::read(file, &context, [&called](const std::expected<QByteArray, QString> &) {
            called = true;
        });
    }
    QTest::qWait(100);
    QVERIFY(!called);
}

void TestSdk::reachesTheSdkFromQml()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    const QUrl file{createFile(m_files, u"qml.txt"_s, "from QML")};
    kode::Document *const document{documents.open(file)};

    QQmlEngine engine;
    QQmlComponent component{&engine};
    component.setData(
        R"(import QtQml
import Kode.Sdk
QtObject {
    required property url file
    property int count: Workspace.documents.length
    property string name: Workspace.document(file)?.name ?? ""
    property string read
    Component.onCompleted: {
        Files.readText(file, (error, text) => read = error || text);
        Diagnostics.setProblems("qml", file, [{line: 0, column: 5, endLine: 0, endColumn: 8, message: "m", severity: 2}]);
    }
})"_ba,
        QUrl{u"qrc:/test.qml"_s}
    );
    const std::unique_ptr<QObject> object{component.createWithInitialProperties({{u"file"_s, file}})};
    QVERIFY2(object != nullptr, qPrintable(component.errorString()));
    QCOMPARE(object->property("count").toInt(), 1);
    QCOMPARE(object->property("name").toString(), u"qml.txt"_s);
    QTRY_COMPARE(object->property("read").toString(), u"from QML"_s);
    const QList<kode::TextDocument::Diagnostic> &problems{document->textDocument()->diagnostics()};
    QCOMPARE(problems.size(), 1);
    QCOMPARE(problems.front().start, 5);
    QCOMPARE(problems.front().end, 8);
    QCOMPARE(problems.front().severity, kode::TextDocument::Diagnostic::Warning);
}

void TestSdk::runsAProcessHere()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    kode::sdk::Process process;
    process.setFolder(QUrl::fromLocalFile(m_files.path()));
    process.setProgram(u"sh"_s);
    process.setArguments({u"-c"_s, u"pwd -P; echo \"$GREETING\"; echo oops >&2; exit 3"_s});
    process.setEnvironment({{u"GREETING"_s, u"hello"_s}});
    QSignalSpy finished{&process, &kode::sdk::Process::finished};
    process.start();
    QVERIFY(process.isRunning());
    QVERIFY(finished.wait());
    QVERIFY(!process.isRunning());
    QCOMPARE(process.exitCode(), 3);
    QVERIFY(process.error().isEmpty());
    QVERIFY(process.canReadLine());
    QCOMPARE(QString::fromUtf8(process.readLine()), QFileInfo{m_files.path()}.canonicalFilePath());
    QCOMPARE(process.line(), u"hello"_s);
    QVERIFY(!process.canReadLine());
    QCOMPARE(process.errorText(), u"oops\n"_s);
}

void TestSdk::writesToAProcess()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    kode::sdk::Process process;
    process.setProgram(u"/bin/cat"_s);
    QSignalSpy started{&process, &kode::sdk::Process::started};
    QSignalSpy finished{&process, &kode::sdk::Process::finished};
    process.start();
    QVERIFY(started.wait());
    process.write("one\ntwo");
    process.closeWrite();
    QVERIFY(finished.wait());
    QCOMPARE(process.exitCode(), 0);
    QCOMPARE(process.readAll(), "one\ntwo"_ba);
}

void TestSdk::waitsForTheShellsPath()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    // Started as Kode opens, with the user's folders only: found once the shell's PATH is.
    documents.languageServers()->setSearchFolders({m_files.path()});
    QVERIFY(!documents.languageServers()->shellPathKnown());
    kode::sdk::Process process;
    process.setProgram(u"cat"_s);
    QSignalSpy finished{&process, &kode::sdk::Process::finished};
    process.start();
    QVERIFY(process.isRunning());
    process.write("before it starts");
    process.closeWrite();
    QVERIFY(finished.wait(10'000));
    QCOMPARE(process.error(), QString{});
    QCOMPARE(process.exitCode(), 0);
    QCOMPARE(process.readAll(), "before it starts"_ba);
}

void TestSdk::failsAndStopsAProcess()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    kode::sdk::Process missing;
    missing.setProgram(u"kode-no-such-program"_s);
    QSignalSpy failed{&missing, &kode::sdk::Process::finished};
    missing.start();
    QVERIFY(failed.wait());
    QCOMPARE(missing.exitCode(), -1);
    QVERIFY2(missing.error().contains(u"not found"_s), qPrintable(missing.error()));

    kode::sdk::Process sleeping;
    sleeping.setProgram(u"/bin/sleep"_s);
    sleeping.setArguments({u"30"_s});
    QSignalSpy started{&sleeping, &kode::sdk::Process::started};
    QSignalSpy stopped{&sleeping, &kode::sdk::Process::finished};
    sleeping.start();
    QVERIFY(started.wait());
    sleeping.terminate();
    QVERIFY(stopped.wait());
    QCOMPARE(sleeping.exitCode(), -1);
    QVERIFY(!sleeping.error().isEmpty());
}

void TestSdk::talksJsonRpc_data()
{
    QTest::addColumn<kode::sdk::JsonRpc::Framing>("framing");
    QTest::newRow("Content-Length") << kode::sdk::JsonRpc::ContentLength;
    QTest::newRow("lines") << kode::sdk::JsonRpc::Lines;
}

void TestSdk::talksJsonRpc()
{
    QFETCH(kode::sdk::JsonRpc::Framing, framing);
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    // cat sends every message back: a request comes back as the other side's.
    kode::sdk::Process process;
    process.setProgram(u"/bin/cat"_s);
    kode::sdk::JsonRpc rpc;
    rpc.setFraming(framing);
    rpc.setProcess(&process);
    QSignalSpy started{&process, &kode::sdk::Process::started};
    process.start();
    QVERIFY(started.wait());

    QSignalSpy notified{&rpc, &kode::sdk::JsonRpc::notified};
    rpc.notify(u"hello"_s, QJsonObject{{u"to"_s, u"you"_s}});
    QVERIFY(notified.wait());
    QCOMPARE(notified.at(0).at(0).toString(), u"hello"_s);
    QCOMPARE(notified.at(0).at(1).toMap().value(u"to"_s).toString(), u"you"_s);

    connect(&rpc, &kode::sdk::JsonRpc::requested, &rpc, [&rpc](const QVariant &id, const QString &method) {
        if (method == u"ping"_s) {
            rpc.respond(QJsonValue::fromVariant(id), QJsonObject{{u"pong"_s, true}});
        } else if (method == u"refuse"_s) {
            rpc.respondError(QJsonValue::fromVariant(id), qint64{-32601}, u"No such method"_s);
        }
    });
    std::optional<std::expected<QJsonValue, kode::sdk::JsonRpc::Error>> pong;
    rpc.request(u"ping"_s, QJsonObject{{u"n"_s, 1}}, nullptr, [&pong](auto answer) { pong = std::move(answer); });
    QTRY_VERIFY(pong.has_value());
    QVERIFY(pong->has_value());
    QVERIFY((*pong)->toObject().value(u"pong"_s).toBool());

    std::optional<std::expected<QJsonValue, kode::sdk::JsonRpc::Error>> refused;
    rpc.request(u"refuse"_s, {}, nullptr, [&refused](auto answer) { refused = std::move(answer); });
    QTRY_VERIFY(refused.has_value());
    QVERIFY(!refused->has_value());
    QCOMPARE(refused->error().code, -32601);
    QCOMPARE(refused->error().message, u"No such method"_s);

    // Never answered: failed once the program ends.
    std::optional<std::expected<QJsonValue, kode::sdk::JsonRpc::Error>> unanswered;
    rpc.request(u"ignored"_s, {}, nullptr, [&unanswered](auto answer) { unanswered = std::move(answer); });
    QTest::qWait(100);
    QVERIFY(!unanswered.has_value());
    process.closeWrite();
    QTRY_VERIFY(unanswered.has_value());
    QVERIFY(!unanswered->has_value());
}

void TestSdk::talksToAProgramFromQml()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    QQmlEngine engine;
    QQmlComponent component{&engine};
    component.setData(
        R"(import QtQml
import Kode.Sdk
QtObject {
    property string answer
    property string echoed
    property Process process: Process {
        id: cat
        program: "/bin/cat"
        onStarted: rpc.request("ping", {n: 2}, (error, result) => { answer = error ? error.message : "pong " + result.n; closeWrite(); })
    }
    property JsonRpc rpc: JsonRpc {
        id: rpc
        process: cat
        framing: JsonRpc.Lines
        onRequested: (id, method, params) => respond(id, {n: params.n * 2})
    }
    property Process echo: Process {
        program: "sh"
        arguments: ["-c", "read line; echo \"got $line\""]
        onStarted: { writeText("it\n"); closeWrite(); }
        onFinished: echoed = line()
    }
    Component.onCompleted: { process.start(); echo.start(); }
})"_ba,
        QUrl{u"qrc:/process.qml"_s}
    );
    const std::unique_ptr<QObject> object{component.create()};
    QVERIFY2(object != nullptr, qPrintable(component.errorString()));
    QTRY_COMPARE(object->property("answer").toString(), u"pong 4"_s);
    QTRY_COMPARE(object->property("echoed").toString(), u"got it"_s);
}

void TestSdk::keepsSecrets()
{
    const QString plugin{u"kode-tests"_s};
    if (!kode::sdk::Secrets::store(plugin, u"token"_s, u"first"_s)) {
        QSKIP("No Keychain to write to here.");
    }
    QCOMPARE(kode::sdk::Secrets::read(plugin, u"token"_s).value_or(QString{}), u"first"_s);
    QVERIFY(kode::sdk::Secrets::store(plugin, u"token"_s, u"sécond"_s));
    QCOMPARE(kode::sdk::Secrets::read(plugin, u"token"_s).value_or(QString{}), u"sécond"_s);
    QVERIFY(kode::sdk::Secrets::store(plugin, u"token"_s, {}));
    QCOMPARE(kode::sdk::Secrets::read(plugin, u"token"_s).value_or(u"left"_s), QString{});
    QVERIFY(kode::sdk::Secrets::remove(plugin, u"token"_s));
}

void TestSdk::showsTheLatestNotification()
{
    kode::OpenDocuments documents;
    const kode::PluginHost host{documents};
    QSignalSpy changed{&host, &kode::sdk::Host::notificationChanged};
    QCOMPARE(host.notification(), nullptr);
    auto first{std::make_unique<kode::sdk::Notification>()};
    first->setText(u"Fetching"_s);
    QCOMPARE(host.notification(), first.get());
    kode::sdk::Notification second;
    second.setText(u"Building"_s);
    QCOMPARE(host.notification(), &second);
    second.setActive(false);
    QCOMPARE(host.notification(), first.get());
    // Changed while shown: told again.
    const qsizetype before{changed.count()};
    first->setProgress(0.5);
    QCOMPARE(changed.count(), before + 1);
    first.reset();
    QCOMPARE(host.notification(), nullptr);
    second.setActive(true);
    QCOMPARE(host.notification(), &second);
}

QTEST_MAIN(TestSdk)

void TestSdk::streamsAnHttpAnswer()
{
    StandInServer server;
    server.answer = [](const QByteArray &) {
        return QList<QByteArray>{
            "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nX-Stand-In: yes\r\nTransfer-Encoding: "
            "chunked\r\n\r\n",
            chunk("data: one\n"),
            chunk("data: tw"),
            chunk("o\r\n"),
            "0\r\n\r\n",
        };
    };
    const std::unique_ptr<kode::sdk::HttpReply> reply{kode::sdk::Http::send({.url = server.url(u"/events"_s)})};
    QSignalSpy responded{reply.get(), &kode::sdk::HttpReply::responded};
    QSignalSpy finished{reply.get(), &kode::sdk::HttpReply::finished};
    QStringList lines;
    connect(reply.get(), &kode::sdk::HttpReply::readyRead, this, [&reply, &lines] {
        while (reply->canReadLine()) {
            lines.append(QString::fromUtf8(reply->readLine()));
        }
    });
    QVERIFY(finished.wait(5000));
    QCOMPARE(responded.size(), 1);
    QVERIFY2(reply->error().isEmpty(), qPrintable(reply->error()));
    QCOMPARE(reply->status(), 200);
    QCOMPARE(reply->headers().value(u"x-stand-in"_s).toString(), u"yes"_s);
    QCOMPARE(lines, (QStringList{u"data: one"_s, u"data: two"_s}));
}

void TestSdk::sendsAnHttpBody()
{
    StandInServer server;
    QByteArray received;
    server.answer = [&received](const QByteArray &request) {
        received = request;
        const QByteArray body{request.mid(request.indexOf("\r\n\r\n") + 4)};
        return QList<QByteArray>{
            "HTTP/1.1 404 Not Found\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body
        };
    };
    const std::unique_ptr<kode::sdk::HttpReply> reply{kode::sdk::Http::send({
        .url = server.url(u"/echo"_s),
        .method = "POST",
        .headers = {{"Content-Type", "application/json"}, {"Authorization", "Bearer key"}},
        .body = R"({"prompt": "ä"})",
    })};
    QSignalSpy finished{reply.get(), &kode::sdk::HttpReply::finished};
    QVERIFY(finished.wait(5000));
    // An HTTP error is a status, not a failure.
    QVERIFY(reply->error().isEmpty());
    QCOMPARE(reply->status(), 404);
    QVERIFY(received.startsWith("POST /echo "));
    QVERIFY(received.contains("Authorization: Bearer key"));
    QCOMPARE(reply->readAll(), R"({"prompt": "ä"})"_ba);
}

void TestSdk::failsAndCancelsHttp()
{
    quint16 closed{0};
    {
        QTcpServer probe;
        probe.listen(QHostAddress::LocalHost);
        closed = probe.serverPort();
    }
    const std::unique_ptr<kode::sdk::HttpReply> refused{
        kode::sdk::Http::send({.url = QUrl{u"http://127.0.0.1:%1/"_s.arg(closed)}})
    };
    QSignalSpy failed{refused.get(), &kode::sdk::HttpReply::finished};
    QVERIFY(failed.wait(5000));
    QVERIFY(!refused->error().isEmpty());
    QCOMPARE(refused->status(), 0);

    StandInServer server;
    server.answer = [](const QByteArray &) {
        // A stream: NSURLSession holds back an untyped (or text/plain) answer to sniff its type.
        QList<QByteArray> parts{
            "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\n\r\n"
        };
        for (qint32 i{0}; i < 40; ++i) {
            parts.append(chunk("more\n"));
        }
        return parts;
    };
    const std::unique_ptr<kode::sdk::HttpReply> reply{kode::sdk::Http::send({.url = server.url(u"/slow"_s)})};
    QSignalSpy responded{reply.get(), &kode::sdk::HttpReply::responded};
    QSignalSpy finished{reply.get(), &kode::sdk::HttpReply::finished};
    QVERIFY(responded.wait(5000));
    reply->abort();
    QVERIFY(finished.wait(5000));
    QVERIFY(!reply->error().isEmpty());

    // Destroyed while running: nothing comes after.
    auto dropped{kode::sdk::Http::send({.url = server.url(u"/slow"_s)})};
    QSignalSpy started{dropped.get(), &kode::sdk::HttpReply::responded};
    QVERIFY(started.wait(5000));
    dropped.reset();
    QTest::qWait(200);
}
