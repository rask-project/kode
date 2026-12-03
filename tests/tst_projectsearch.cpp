#include "tst_projectsearch.h"

#include "Document.h"
#include "OpenDocuments.h"
#include "ProjectSearch.h"
#include "editor/TextDocument.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTest>

namespace
{

void write(const QString &path, const QByteArray &bytes)
{
    QDir{}.mkpath(QFileInfo{path}.path());
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

QByteArray read(const QString &path)
{
    QFile file{path};
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

// Searches `search`'s folder for `pattern` and waits for it to end.
void run(kode::ProjectSearch &search, const QString &pattern)
{
    search.setPattern(pattern);
    search.search();
    QTRY_VERIFY(!search.searching());
}

QStringList names(const kode::ProjectSearch &search)
{
    QStringList found;
    for (const kode::ProjectSearch::FileResult &result : search.results()) {
        found.append(QFileInfo{result.path}.fileName());
    }
    found.sort();
    return found;
}

} // namespace

void TestProjectSearch::init()
{
    QVERIFY(m_folder.isValid());
    QDir{m_folder.path()}.removeRecursively();
    QDir{}.mkpath(m_folder.path());
    write(m_folder.filePath(QStringLiteral("src/a.cpp")), "int foo = 1;\nint foobar = foo + 2;\n");
    write(m_folder.filePath(QStringLiteral("notes.txt")), "Foo is here\nnothing\n");
    write(m_folder.filePath(QStringLiteral("crlf.txt")), "foo\r\nfoo again\r\n");
    write(m_folder.filePath(QStringLiteral("build/made.txt")), "foo\n");
    write(m_folder.filePath(QStringLiteral(".git/config")), "foo\n");
    write(m_folder.filePath(QStringLiteral("image.bin")), QByteArray{"foo\0\1\2", 6});
}

void TestProjectSearch::findsByFileAndLine()
{
    kode::ProjectSearch search;
    search.setFolder(QUrl::fromLocalFile(m_folder.path()));
    run(search, QStringLiteral("foo"));
    QCOMPARE(
        names(search),
        (QStringList{QStringLiteral("a.cpp"), QStringLiteral("crlf.txt"), QStringLiteral("notes.txt")})
    );
    QCOMPARE(search.matchCount(), 6);
    const auto file{std::ranges::find_if(search.results(), [](const kode::ProjectSearch::FileResult &result) {
        return result.path.endsWith(QStringLiteral("a.cpp"));
    })};
    QCOMPARE(file->matches.size(), 3);
    QCOMPARE(file->matches.at(2).line, 1);
    QCOMPARE(file->matches.at(2).column, 13);
    QCOMPARE(file->matches.at(2).preview, QStringLiteral("int foobar = foo + 2;"));
    QCOMPARE(search.rowCount(), 3);
    QCOMPARE(search.rowCount(search.index(0, 0)), static_cast<qint32>(search.results().first().matches.size()));
}

void TestProjectSearch::honoursTheOptions()
{
    kode::ProjectSearch search;
    search.setFolder(QUrl::fromLocalFile(m_folder.path()));
    search.setWholeWords(true);
    search.setCaseSensitive(true);
    run(search, QStringLiteral("foo"));
    QCOMPARE(search.matchCount(), 4);
    search.setCaseSensitive(false);
    search.setWholeWords(false);
    search.setRegularExpression(true);
    run(search, QStringLiteral("foo\\w+"));
    QCOMPARE(search.matchCount(), 1);
    search.setPattern(QStringLiteral("("));
    QVERIFY(!search.error().isEmpty());
}

void TestProjectSearch::leavesFilesOut()
{
    kode::ProjectSearch search;
    search.setFolder(QUrl::fromLocalFile(m_folder.path()));
    search.setIncludes(QStringLiteral("*.txt"));
    run(search, QStringLiteral("foo"));
    QCOMPARE(names(search), (QStringList{QStringLiteral("crlf.txt"), QStringLiteral("notes.txt")}));
    search.setIncludes({});
    search.setExcludes(QStringLiteral("src/*, crlf.txt"));
    run(search, QStringLiteral("foo"));
    QCOMPARE(names(search), QStringList{QStringLiteral("notes.txt")});
}

void TestProjectSearch::searchesOpenDocumentsAsTheyAre()
{
    kode::OpenDocuments documents;
    kode::Document *const notes{documents.open(QUrl::fromLocalFile(m_folder.filePath(QStringLiteral("notes.txt"))))};
    QVERIFY(notes != nullptr);
    notes->textDocument()->setText(QStringLiteral("nothing now\nbut unsaved foo foo\n"));
    kode::ProjectSearch search;
    search.setProperty("documents", QVariant::fromValue(&documents));
    search.setFolder(QUrl::fromLocalFile(m_folder.path()));
    search.setIncludes(QStringLiteral("notes.txt"));
    run(search, QStringLiteral("foo"));
    QCOMPARE(search.matchCount(), 2);
    QCOMPARE(search.results().first().matches.first().line, 1);
}

void TestProjectSearch::replacesOnDiskAsFilesWere()
{
    kode::ProjectSearch search;
    search.setFolder(QUrl::fromLocalFile(m_folder.path()));
    search.setWholeWords(true);
    run(search, QStringLiteral("foo"));
    const QSignalSpy replaced{&search, &kode::ProjectSearch::replaced};
    QVERIFY(search.replaceAll(QStringLiteral("bar")).isEmpty());
    QCOMPARE(replaced.count(), 1);
    QCOMPARE(replaced.first().at(0).toInt(), 5);
    QCOMPARE(read(m_folder.filePath(QStringLiteral("src/a.cpp"))), QByteArray{"int bar = 1;\nint foobar = bar + 2;\n"});
    QCOMPARE(read(m_folder.filePath(QStringLiteral("crlf.txt"))), QByteArray{"bar\r\nbar again\r\n"});
    QCOMPARE(read(m_folder.filePath(QStringLiteral("notes.txt"))), QByteArray{"bar is here\nnothing\n"});
    QCOMPARE(read(m_folder.filePath(QStringLiteral("build/made.txt"))), QByteArray{"foo\n"});

    search.setRegularExpression(true);
    search.setWholeWords(false);
    run(search, QStringLiteral("(\\w+) is (\\w+)"));
    QVERIFY(search.replaceAll(QStringLiteral("$2 is $1")).isEmpty());
    QCOMPARE(read(m_folder.filePath(QStringLiteral("notes.txt"))), QByteArray{"here is bar\nnothing\n"});
}

void TestProjectSearch::replacesInOpenDocumentsInOneUndoStep()
{
    kode::OpenDocuments documents;
    const QString path{m_folder.filePath(QStringLiteral("src/a.cpp"))};
    kode::Document *const source{documents.open(QUrl::fromLocalFile(path))};
    QVERIFY(source != nullptr);
    kode::ProjectSearch search;
    search.setProperty("documents", QVariant::fromValue(&documents));
    search.setFolder(QUrl::fromLocalFile(m_folder.path()));
    search.setIncludes(QStringLiteral("*.cpp"));
    search.setWholeWords(true);
    run(search, QStringLiteral("foo"));
    QVERIFY(search.replaceAll(QStringLiteral("bar")).isEmpty());
    QCOMPARE(source->textDocument()->text(), QStringLiteral("int bar = 1;\nint foobar = bar + 2;\n"));
    QCOMPARE(read(path), QByteArray{"int foo = 1;\nint foobar = foo + 2;\n"});
    source->textDocument()->undo();
    QCOMPARE(source->textDocument()->text(), QStringLiteral("int foo = 1;\nint foobar = foo + 2;\n"));
}

void TestProjectSearch::leavesFilesChangedSinceTheSearch()
{
    kode::ProjectSearch search;
    search.setFolder(QUrl::fromLocalFile(m_folder.path()));
    run(search, QStringLiteral("foo"));
    write(m_folder.filePath(QStringLiteral("notes.txt")), "Foo was changed\n");
    const QStringList failed{search.replaceAll(QStringLiteral("bar"))};
    QCOMPARE(failed, QStringList{m_folder.filePath(QStringLiteral("notes.txt"))});
    QCOMPARE(read(m_folder.filePath(QStringLiteral("notes.txt"))), QByteArray{"Foo was changed\n"});
    QCOMPARE(read(m_folder.filePath(QStringLiteral("crlf.txt"))), QByteArray{"bar\r\nbar again\r\n"});
}

void TestProjectSearch::showsPlacesWithTheirLines()
{
    kode::ProjectSearch search;
    search.setFolder(QUrl::fromLocalFile(m_folder.path()));
    const QUrl file{QUrl::fromLocalFile(m_folder.filePath(QStringLiteral("src/a.cpp")))};
    search.showLocations(
        QStringLiteral("References to foo"),
        {
            QVariantMap{
                {QStringLiteral("file"), file},
                {QStringLiteral("line"), 1},
                {QStringLiteral("column"), 13},
                {QStringLiteral("length"), 3}
            },
            QVariantMap{
                {QStringLiteral("file"), file},
                {QStringLiteral("line"), 0},
                {QStringLiteral("column"), 4},
                {QStringLiteral("length"), 3}
            },
        }
    );
    QCOMPARE(search.title(), QStringLiteral("References to foo"));
    QVERIFY(!search.replaceable());
    QCOMPARE(search.matchCount(), 2);
    QCOMPARE(search.results().first().matches.first().preview, QStringLiteral("int foo = 1;"));
    QCOMPARE(search.results().first().matches.last().line, 1);
}

QTEST_MAIN(TestProjectSearch)
