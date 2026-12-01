#include "tst_sdk.h"

#include "Document.h"
#include "OpenDocuments.h"
#include "PluginHost.h"
#include "TextDocument.h"

#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/Files.h>
#include <Kode/Sdk/Workspace.h>

#include <QFile>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSignalSpy>
#include <QTest>

#include <memory>

using namespace Qt::StringLiterals;
using kode::sdk::DocumentRef;
using kode::sdk::Edit;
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
    const kode::PluginHost host{documents};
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
    const kode::PluginHost host{documents};
    const QSignalSpy requested{&host, &kode::PluginHost::openRequested};
    const QUrl file{createFile(m_files, u"open.txt"_s, "x")};
    Workspace::shared()->open(file, 4, 2);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.at(0).at(0).toUrl(), file);
    QCOMPARE(requested.at(0).at(1).toInt(), 4);
    QCOMPARE(requested.at(0).at(2).toInt(), 2);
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
    documents.open(file);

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
    Component.onCompleted: Files.readText(file, (error, text) => read = error || text)
})"_ba,
        QUrl{u"qrc:/test.qml"_s}
    );
    const std::unique_ptr<QObject> object{component.createWithInitialProperties({{u"file"_s, file}})};
    QVERIFY2(object != nullptr, qPrintable(component.errorString()));
    QCOMPARE(object->property("count").toInt(), 1);
    QCOMPARE(object->property("name").toString(), u"qml.txt"_s);
    QTRY_COMPARE(object->property("read").toString(), u"from QML"_s);
}

QTEST_MAIN(TestSdk)
