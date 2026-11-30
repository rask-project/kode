#include "tst_splits.h"

#include "DocumentHistory.h"
#include "OpenDocuments.h"
#include "Splits.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace
{

QList<QObject *> viewsOf(const kode::Splits &splits)
{
    QList<QObject *> views;
    for (const QVariant &view : splits.views()) {
        views.emplace_back(view.value<QObject *>());
    }
    return views;
}

QUrl createFile(const QTemporaryDir &dir, const QString &name, const QByteArray &bytes = {})
{
    QFile file{dir.filePath(name)};
    if (!file.open(QIODevice::WriteOnly)) {
        return {};
    }
    file.write(bytes);
    return QUrl::fromLocalFile(file.fileName());
}

} // namespace

using namespace Qt::StringLiterals;

void TestSplits::initTestCase()
{
    QVERIFY(m_files.isValid());
    m_view = std::make_unique<QQmlComponent>(&m_engine);
    m_view->setData(
        "import QtQuick\nQtObject { property url initialFile; property url fileUrl: initialFile }",
        QUrl{QStringLiteral("qrc:/view.qml")}
    );
    QVERIFY2(m_view->isReady(), qPrintable(m_view->errorString()));
}

void TestSplits::splitsViews()
{
    kode::Splits splits;
    splits.setViewComponent(m_view.get());
    QObject *const first{splits.addView()};
    QVERIFY(first != nullptr);
    QCOMPARE(splits.addView(), nullptr);
    QObject *const right{splits.split(first, Qt::Horizontal)};
    QObject *const below{splits.split(right, Qt::Vertical)};
    QCOMPARE(viewsOf(splits), (QList<QObject *>{first, right, below}));
    QCOMPARE(splits.activeView(), below);
    const kode::SplitNode *const root{splits.root()};
    QCOMPARE(root->orientation(), static_cast<qint32>(Qt::Horizontal));
    QCOMPARE(root->first()->view(), first);
    QCOMPARE(root->second()->orientation(), static_cast<qint32>(Qt::Vertical));
}

void TestSplits::removesSplits()
{
    kode::Splits splits;
    splits.setViewComponent(m_view.get());
    QObject *const first{splits.addView()};
    QObject *const right{splits.split(first, Qt::Horizontal)};
    QObject *const below{splits.split(right, Qt::Vertical)};
    QVERIFY(splits.remove(right));
    QCOMPARE(viewsOf(splits), (QList<QObject *>{first, below}));
    QCOMPARE(splits.activeView(), below);
    QVERIFY(splits.remove(below));
    QVERIFY(splits.root()->leaf());
    QCOMPARE(splits.activeView(), first);
    // The last view stays.
    QVERIFY(!splits.remove(first));
    QCOMPARE(splits.count(), 1);
}

void TestSplits::activatesViewsInTurn()
{
    kode::Splits splits;
    splits.setViewComponent(m_view.get());
    QObject *const first{splits.addView()};
    QObject *const second{splits.split(first, Qt::Horizontal)};
    splits.activateAdjacent(1);
    QCOMPARE(splits.activeView(), first);
    splits.activateAdjacent(-1);
    QCOMPARE(splits.activeView(), second);
}

void TestSplits::savesAndRestoresTheLayout()
{
    const QUrl one{createFile(m_files, QStringLiteral("one.txt"))};
    const QUrl gone{QUrl::fromLocalFile(m_files.filePath(QStringLiteral("gone.txt")))};
    kode::Splits saved;
    saved.setViewComponent(m_view.get());
    QObject *const top{saved.addView({{QStringLiteral("initialFile"), one}})};
    saved.split(top, Qt::Vertical, {{QStringLiteral("initialFile"), gone}});

    kode::Splits restored;
    restored.setViewComponent(m_view.get());
    QVERIFY(restored.restore(saved.state()));
    QCOMPARE(restored.root()->orientation(), static_cast<qint32>(Qt::Vertical));
    QCOMPARE(restored.root()->first()->view()->property("fileUrl").toUrl(), one);
    // A file gone since keeps its split, without the file.
    QVERIFY(restored.root()->second()->view()->property("fileUrl").toUrl().isEmpty());
    QCOMPARE(restored.activeView(), restored.root()->first()->view());
}

void TestSplits::opensEachFileOnce()
{
    const QUrl file{createFile(m_files, QStringLiteral("text.txt"), "text\n")};
    kode::OpenDocuments documents;
    kode::Document *const opened{documents.open(file)};
    QVERIFY(opened != nullptr);
    QCOMPARE(documents.open(file), opened);
    QCOMPARE(documents.count(), 1);
    QCOMPARE(opened->textDocument()->text(), QStringLiteral("text\n"));

    const QSignalSpy closing{&documents, &kode::OpenDocuments::documentClosing};
    documents.close(opened);
    QCOMPARE(closing.count(), 1);
    QCOMPARE(documents.count(), 0);
}

void TestSplits::reportsMissingFiles()
{
    kode::OpenDocuments documents;
    const QSignalSpy errors{&documents, &kode::OpenDocuments::errorOccurred};
    QCOMPARE(documents.open(QUrl::fromLocalFile(m_files.filePath(QStringLiteral("missing.txt")))), nullptr);
    QCOMPARE(errors.count(), 1);
    QCOMPARE(documents.count(), 0);
}

// `kode new.txt`: a kode: URL names a file that does not exist yet.
void TestSplits::opensACommandsNewFile()
{
    kode::OpenDocuments documents;
    const QString path{m_files.filePath(QStringLiteral("new file.txt"))};
    QUrl url{QUrl::fromLocalFile(path)};
    url.setScheme(QStringLiteral("kode"));
    kode::Document *const document{documents.open(url)};
    QVERIFY(document != nullptr);
    QCOMPARE(document->fileUrl(), QUrl::fromLocalFile(path));
    QCOMPARE(documents.open(url), document);
    QCOMPARE(documents.open(QUrl::fromLocalFile(path)), document);
}

void TestSplits::keepsTheMostRecentFirst()
{
    kode::OpenDocuments documents;
    kode::Document *const first{documents.create()};
    kode::Document *const second{documents.create()};
    QCOMPARE(documents.documents().first().value<kode::Document *>(), second);
    documents.touch(first);
    QCOMPARE(documents.documents().first().value<kode::Document *>(), first);
    QCOMPARE(documents.other(first), second);
    QCOMPARE(documents.other(nullptr), first);
}

void TestSplits::numbersUntitledDocuments()
{
    kode::OpenDocuments documents;
    kode::Document *const first{documents.create()};
    kode::Document *const second{documents.create()};
    QCOMPARE(first->fileName(), QStringLiteral("Untitled"));
    QCOMPARE(second->fileName(), QStringLiteral("Untitled 2"));
    documents.close(first);
    QCOMPARE(second->fileName(), QStringLiteral("Untitled"));
}

void TestSplits::tellsWhetherAnyIsModified()
{
    kode::OpenDocuments documents;
    const QSignalSpy changed{&documents, &kode::OpenDocuments::anyModifiedChanged};
    kode::Document *const first{documents.create()};
    kode::Document *const second{documents.create()};
    QVERIFY(!documents.anyModified());
    first->textDocument()->replace(0, 0, QStringLiteral("a"), false, {});
    second->textDocument()->replace(0, 0, QStringLiteral("b"), false, {});
    QVERIFY(documents.anyModified());
    QCOMPARE(documents.modifiedDocuments().size(), 2);
    // Closed with their changes: none left.
    documents.close(first);
    QVERIFY(documents.anyModified());
    documents.close(second);
    QVERIFY(!documents.anyModified());
    QVERIFY(!changed.isEmpty());
}

void TestSplits::formatsClangTidysFixesOnDisk()
{
    const QString llvm{QStringLiteral("/opt/homebrew/opt/llvm/bin")};
    if (!QFileInfo::exists(llvm + QStringLiteral("/clang-tidy")) ||
        !QFileInfo::exists(llvm + QStringLiteral("/clang-format"))) {
        QSKIP("no clang-tidy and clang-format");
    }
    QTemporaryDir project;
    const auto write{[&project](const QString &name, const QByteArray &bytes) {
        QDir{}.mkpath(QFileInfo{project.filePath(name)}.path());
        QFile file{project.filePath(name)};
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    }};
    QVERIFY(write(QStringLiteral(".clang-tidy"), "Checks: \"-*,misc-const-correctness\"\n"));
    QVERIFY(write(QStringLiteral(".clang-format"), "BasedOnStyle: LLVM\nIndentWidth: 4\n"));
    QVERIFY(
        write(QStringLiteral("a.cpp"), "struct S {};\nS *g();\nvoid f()\n{\n    S *const p{g()};\n    (void)p;\n}\n")
    );
    QVERIFY(write(
        QStringLiteral("build/compile_commands.json"),
        QStringLiteral(R"([{"directory": "%1", "file": "a.cpp", "arguments": ["c++", "-std=c++17", "-c", "a.cpp"]}])")
            .arg(project.path())
            .toUtf8()
    ));
    kode::OpenDocuments documents;
    documents.languageServers()->setSearchFolders({llvm});
    kode::lint::Linters &linters{*documents.linters()};
    QVERIFY(linters.analyze(QUrl::fromLocalFile(project.path())));
    QTRY_VERIFY_WITH_TIMEOUT(!linters.analyzing(), 60000);
    QCOMPARE(linters.findings().size(), 1);
    // a.cpp is not open: written raw, then its fixed line formatted and saved.
    QCOMPARE(linters.apply({0}).made, 1);
    const auto text{[&project] {
        QFile file{project.filePath(QStringLiteral("a.cpp"))};
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    }};
    QTRY_COMPARE_WITH_TIMEOUT(
        text(),
        QByteArray{"struct S {};\nS *g();\nvoid f()\n{\n    S const *const p{g()};\n    (void)p;\n}\n"},
        30000
    );
    QVERIFY(documents.documents().isEmpty());
}

void TestSplits::goesBackAndForward()
{
    kode::OpenDocuments documents;
    kode::Document *const a{documents.create()};
    kode::Document *const b{documents.create()};
    kode::Document *const c{documents.create()};
    kode::DocumentHistory history;
    history.add(a, 1, 0);
    history.add(b, 2, 3);
    QVERIFY(history.canGoBack());
    QVERIFY(!history.canGoForward());
    // From the caret in c: back to b, then a; forward comes back to the caret.
    QVariantMap place{history.back(c, 5, 1)};
    QCOMPARE(place.value(u"document"_s).value<kode::Document *>(), b);
    QCOMPARE(place.value(u"line"_s).toLongLong(), 2);
    QCOMPARE(place.value(u"column"_s).toLongLong(), 3);
    QCOMPARE(history.back(b, 2, 3).value(u"document"_s).value<kode::Document *>(), a);
    QVERIFY(history.back(a, 1, 0).isEmpty());
    QCOMPARE(history.forward(a, 1, 0).value(u"document"_s).value<kode::Document *>(), b);
    place = history.forward(b, 2, 3);
    QCOMPARE(place.value(u"document"_s).value<kode::Document *>(), c);
    QCOMPARE(place.value(u"line"_s).toLongLong(), 5);
    QVERIFY(history.forward(c, 5, 1).isEmpty());
}

void TestSplits::visitingDropsWhatWasAhead()
{
    kode::OpenDocuments documents;
    kode::Document *const a{documents.create()};
    kode::Document *const b{documents.create()};
    kode::DocumentHistory history;
    // The same line as the place before: nothing new to come back to.
    history.add(a, 1, 0);
    history.add(a, 1, 7);
    history.add(b, 4, 0);
    QCOMPARE(history.back(b, 9, 0).value(u"document"_s).value<kode::Document *>(), b);
    QCOMPARE(history.back(b, 4, 0).value(u"line"_s).toLongLong(), 1);
    QVERIFY(!history.canGoBack());
}

void TestSplits::forgetsClosedDocuments()
{
    kode::OpenDocuments documents;
    kode::Document *const a{documents.create()};
    kode::Document *const b{documents.create()};
    kode::Document *const c{documents.create()};
    kode::DocumentHistory history;
    history.visit(a);
    history.visit(b);
    history.visit(c);
    history.add(a, 1, 0);
    history.add(b, 2, 0);
    history.add(a, 3, 0);
    history.forget(a);
    // Only b's place is left; the most recent document is still c.
    QCOMPARE(history.current(), c);
    QCOMPARE(history.back(c, 0, 0).value(u"document"_s).value<kode::Document *>(), b);
    QVERIFY(!history.canGoBack());
    // A deleted document leaves no place behind: c's is the only one, the current.
    documents.close(b);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(history.forward(nullptr, 0, 0).isEmpty());
    QVERIFY(history.back(nullptr, 0, 0).isEmpty());
}

void TestSplits::keepsTheSplitsRecentDocuments()
{
    kode::OpenDocuments documents;
    kode::Document *const a{documents.create()};
    kode::Document *const b{documents.create()};
    kode::Document *const c{documents.create()};
    kode::DocumentHistory history;
    history.visit(a);
    history.visit(b);
    history.visit(c);
    history.visit(a);
    QCOMPARE(history.recent(), (QVariantList{QVariant::fromValue(a), QVariant::fromValue(c), QVariant::fromValue(b)}));
    // Showing it again is a use too.
    history.visit(c);
    QCOMPARE(history.recent().constFirst(), QVariant::fromValue(c));
    history.forget(c);
    QCOMPARE(history.recent(), (QVariantList{QVariant::fromValue(a), QVariant::fromValue(b)}));
}

void TestSplits::ordersEveryOpenDocumentForTheSwitcher()
{
    kode::OpenDocuments documents;
    kode::Document *const a{documents.create()};
    kode::Document *const b{documents.create()};
    kode::Document *const c{documents.create()};
    kode::Document *const d{documents.create()};
    kode::DocumentHistory history;
    history.visit(c);
    history.visit(a);
    // The split's own first (a, c), then the rest as given (d, b).
    const QVariantList
        open{QVariant::fromValue(d), QVariant::fromValue(a), QVariant::fromValue(b), QVariant::fromValue(c)};
    QCOMPARE(
        history.recentAmong(open),
        (QVariantList{QVariant::fromValue(a), QVariant::fromValue(c), QVariant::fromValue(d), QVariant::fromValue(b)})
    );
}

QTEST_MAIN(TestSplits)
