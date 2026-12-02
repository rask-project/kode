#include "tst_sdk.h"

#include "Document.h"
#include "OpenDocuments.h"
#include "PluginHost.h"
#include "TextDocument.h"

#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/Files.h>
#include <Kode/Sdk/Http.h>
#include <Kode/Sdk/Workspace.h>

#include <QFile>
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
