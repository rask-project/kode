#include "tst_filetree.h"

#include "FileKinds.h"
#include "FileOperations.h"
#include "FileSearch.h"
#include "FileTree.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace
{

QStringList names(const kode::FileTree &tree)
{
    QStringList list;
    const QModelIndex root{tree.rootIndex()};
    for (qint32 row{0}; row < tree.rowCount(root); ++row) {
        list.append(tree.index(row, 0, root).data(Qt::DisplayRole).toString());
    }
    return list;
}

} // namespace

void TestFileTree::initTestCase()
{
    QVERIFY(m_dir.isValid());
    const QDir dir{m_dir.path()};
    QVERIFY(dir.mkdir(QStringLiteral("src")));
    QVERIFY(dir.mkdir(QStringLiteral("Assets")));
    for (const QString &name :
         {QStringLiteral("file10.txt"),
          QStringLiteral("file9.txt"),
          QStringLiteral("README.md"),
          QStringLiteral(".hidden")}) {
        QFile file{dir.filePath(name)};
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
}

void TestFileTree::sortsFoldersFirstByName()
{
    kode::FileTree tree;
    tree.setFolder(QUrl::fromLocalFile(m_dir.path()));
    QVERIFY(tree.rootIndex().isValid());
    QCOMPARE(tree.columnCount(tree.rootIndex()), 1);
    QTRY_COMPARE(
        names(tree),
        (QStringList{
            QStringLiteral("Assets"),
            QStringLiteral("src"),
            QStringLiteral("file9.txt"),
            QStringLiteral("file10.txt"),
            QStringLiteral("README.md")
        })
    );
    const QModelIndex first{tree.index(0, 0, tree.rootIndex())};
    QVERIFY(first.data(kode::FileTree::IsFolderRole).toBool());
    QCOMPARE(
        first.data(kode::FileTree::FileUrlRole).toUrl(),
        QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("Assets")))
    );
    QVERIFY(tree.contains(QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("src/x.cpp")))));
    QVERIFY(!tree.contains(QUrl::fromLocalFile(m_dir.path() + QStringLiteral("-other/x.cpp"))));
    QCOMPARE(tree.indexOf(QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("Assets")))), first);
    QVERIFY(first.data(kode::FileTree::IconSourceRole).toString().startsWith(QStringLiteral("image://fileicon/")));
    const QModelIndex readme{tree.index(4, 0, tree.rootIndex())};
    QCOMPARE(readme.data(kode::FileTree::IconSourceRole).toString(), QStringLiteral("image://codeicon/md"));
}

void TestFileTree::showsHiddenFilesOnRequest()
{
    kode::FileTree tree;
    tree.setFolder(QUrl::fromLocalFile(m_dir.path()));
    QTRY_COMPARE(names(tree).size(), 5);
    tree.setShowHidden(true);
    QTRY_VERIFY(names(tree).contains(QStringLiteral(".hidden")));
    tree.setShowHidden(false);
    QTRY_VERIFY(!names(tree).contains(QStringLiteral(".hidden")));
}

void TestFileTree::dropsTheTrailingSlash()
{
    kode::FileTree tree;
    tree.setFolder(QUrl::fromLocalFile(m_dir.path() + QLatin1Char('/')));
    QCOMPARE(tree.folder(), QUrl::fromLocalFile(m_dir.path()));
    QVERIFY(tree.contains(QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("src/x.cpp")))));
    QCOMPARE(tree.parentFolder(), QUrl::fromLocalFile(QFileInfo{m_dir.path()}.absolutePath()));
    tree.setFolder(QUrl::fromLocalFile(QStringLiteral("/")));
    QVERIFY(tree.parentFolder().isEmpty());
}

void TestFileTree::showsPackagesAsFiles()
{
    const QTemporaryDir dir;
    QVERIFY(QDir{dir.path()}.mkpath(QStringLiteral("Look.icon/Assets")));
    QVERIFY(QDir{dir.path()}.mkdir(QStringLiteral("zeta")));
    kode::FileTree tree;
    tree.setPackages({QStringLiteral("icon")});
    tree.setFolder(QUrl::fromLocalFile(dir.path()));
    QTRY_COMPARE(names(tree), (QStringList{QStringLiteral("zeta"), QStringLiteral("Look.icon")}));
    const QModelIndex package{tree.index(1, 0, tree.rootIndex())};
    QVERIFY(!package.data(kode::FileTree::IsFolderRole).toBool());
    QVERIFY(!tree.hasChildren(package));
    QVERIFY(!tree.isFolder(QUrl::fromLocalFile(dir.filePath(QStringLiteral("Look.icon")))));
    tree.setPackages({});
    QTRY_COMPARE(names(tree), (QStringList{QStringLiteral("Look.icon"), QStringLiteral("zeta")}));
}

void TestFileTree::createsUntitledEntries()
{
    const QTemporaryDir dir;
    QCOMPARE(QFileInfo{*kode::files::createFile(dir.path())}.fileName(), QStringLiteral("untitled"));
    QCOMPARE(QFileInfo{*kode::files::createFile(dir.path())}.fileName(), QStringLiteral("untitled 2"));
    const QString folder{*kode::files::createFolder(dir.path())};
    QVERIFY(QFileInfo{folder}.isDir());
    QCOMPARE(QFileInfo{folder}.fileName(), QStringLiteral("untitled folder"));
}

void TestFileTree::renamesUnlessTaken()
{
    const QTemporaryDir dir;
    const QString notes{*kode::files::createFile(dir.path())};
    const std::expected<QString, QString> renamed{kode::files::rename(notes, QStringLiteral("notes.txt"))};
    QVERIFY(renamed);
    QCOMPARE(*renamed, QDir{dir.path()}.filePath(QStringLiteral("notes.txt")));
    const QString other{*kode::files::createFile(dir.path())};
    QVERIFY(!kode::files::rename(other, QStringLiteral("notes.txt")));
    QVERIFY(!kode::files::rename(other, QStringLiteral("a/../b")));
    QVERIFY(!kode::files::rename(other, QStringLiteral(" / ")));
    QVERIFY(!kode::files::rename(other, QString{}));
    QVERIFY(QFileInfo::exists(other));
}

// As mkdir -p: a path makes its folders; a trailing '/' turns New File's empty file into folders.
void TestFileTree::renamesToAPath()
{
    const QTemporaryDir dir;
    const QDir root{dir.path()};
    const QString file{*kode::files::createFile(dir.path())};
    const std::expected<QString, QString> moved{kode::files::rename(file, QStringLiteral("/src//app/main.cpp"))};
    QVERIFY(moved);
    QCOMPARE(*moved, root.filePath(QStringLiteral("src/app/main.cpp")));
    QVERIFY(QFileInfo{*moved}.isFile());
    QVERIFY(!QFileInfo::exists(file));

    const QString folder{*kode::files::createFolder(dir.path())};
    QCOMPARE(
        *kode::files::rename(folder, QStringLiteral("src/lib/core")),
        root.filePath(QStringLiteral("src/lib/core"))
    );
    QVERIFY(QFileInfo{root.filePath(QStringLiteral("src/lib/core"))}.isDir());

    const QString empty{*kode::files::createFile(dir.path())};
    QCOMPARE(*kode::files::rename(empty, QStringLiteral("docs/api/")), root.filePath(QStringLiteral("docs/api")));
    QVERIFY(QFileInfo{root.filePath(QStringLiteral("docs/api"))}.isDir());
    QVERIFY(!QFileInfo::exists(empty));

    // One with contents stays a file.
    const QString full{*kode::files::createFile(dir.path())};
    QFile written{full};
    QVERIFY(written.open(QIODevice::WriteOnly));
    written.write("text");
    written.close();
    QVERIFY(!kode::files::rename(full, QStringLiteral("notes/")));
    QVERIFY(QFileInfo{full}.isFile());

    QCOMPARE(*kode::files::typedPath(QStringLiteral(" a//b/ ")), QStringLiteral("a/b/"));
    QVERIFY(!kode::files::typedPath(QStringLiteral("./a")));
}

void TestFileTree::copiesAndDuplicates()
{
    const QTemporaryDir dir;
    const QDir root{dir.path()};
    QVERIFY(root.mkpath(QStringLiteral("src/deep")));
    QFile file{root.filePath(QStringLiteral("src/deep/a.cpp"))};
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x");
    file.close();
    QCOMPARE(
        QFileInfo{*kode::files::copyInto(file.fileName(), root.filePath(QStringLiteral("src/deep")))}.fileName(),
        QStringLiteral("a copy.cpp")
    );
    QCOMPARE(
        QFileInfo{*kode::files::copyInto(file.fileName(), root.filePath(QStringLiteral("src/deep")))}.fileName(),
        QStringLiteral("a copy 2.cpp")
    );
    const std::expected<QString, QString> folder{kode::files::copyInto(root.filePath(QStringLiteral("src")), dir.path())
    };
    QVERIFY(folder);
    QCOMPARE(QFileInfo{*folder}.fileName(), QStringLiteral("src copy"));
    QVERIFY(QFileInfo::exists(QDir{*folder}.filePath(QStringLiteral("deep/a.cpp"))));
    QVERIFY(!kode::files::copyInto(root.filePath(QStringLiteral("src")), root.filePath(QStringLiteral("src/deep"))));
}

void TestFileTree::movesButNotIntoItself()
{
    const QTemporaryDir dir;
    const QDir root{dir.path()};
    QVERIFY(root.mkpath(QStringLiteral("a/b")));
    QVERIFY(root.mkpath(QStringLiteral("c")));
    QVERIFY(!kode::files::moveInto(root.filePath(QStringLiteral("a")), root.filePath(QStringLiteral("a/b"))));
    const std::expected<QString, QString> moved{
        kode::files::moveInto(root.filePath(QStringLiteral("a")), root.filePath(QStringLiteral("c")))
    };
    QVERIFY(moved);
    QVERIFY(QFileInfo{root.filePath(QStringLiteral("c/a/b"))}.isDir());
    QVERIFY(!QFileInfo::exists(root.filePath(QStringLiteral("a"))));
}

void TestFileTree::pastesACutFileByMovingIt()
{
    const QTemporaryDir dir;
    const QDir root{dir.path()};
    QVERIFY(root.mkpath(QStringLiteral("to")));
    const QUrl file{QUrl::fromLocalFile(*kode::files::createFile(dir.path()))};
    kode::FileTree tree;
    tree.setFolder(QUrl::fromLocalFile(dir.path()));
    const QSignalSpy moved{&tree, &kode::FileTree::moved};
    tree.copy({file}, false);
    QVERIFY(kode::FileTree::canPaste());
    const QUrl copied{tree.paste(QUrl::fromLocalFile(root.filePath(QStringLiteral("to"))))};
    QVERIFY(QFileInfo::exists(copied.toLocalFile()));
    QVERIFY(QFileInfo::exists(file.toLocalFile()));
    QCOMPARE(moved.count(), 0);
    tree.copy({file}, true);
    const QUrl pasted{tree.paste(QUrl::fromLocalFile(root.filePath(QStringLiteral("to"))))};
    QCOMPARE(pasted.fileName(), QStringLiteral("untitled 2"));
    QVERIFY(!QFileInfo::exists(file.toLocalFile()));
    QCOMPARE(moved.count(), 1);
}

void TestFileTree::selectsSeveralEntries()
{
    kode::FileTree tree;
    tree.setFolder(QUrl::fromLocalFile(m_dir.path()));
    QQmlEngine engine;
    QQmlComponent component{&engine};
    component.setData(
        "import QtQuick\nWindow { property alias tree: tree; visible: true; width: 200; height: 400\n"
        "TreeView { id: tree; anchors.fill: parent; delegate: Item { implicitWidth: 100; implicitHeight: 20 } } }",
        {}
    );
    const std::unique_ptr<QObject> window{component.create()};
    QVERIFY2(window != nullptr, qPrintable(component.errorString()));
    QObject *const view{window->property("tree").value<QObject *>()};
    view->setProperty("model", QVariant::fromValue(&tree));
    view->setProperty("rootIndex", tree.rootIndex());
    QTRY_COMPARE(view->property("rows").toInt(), 5);
    const auto url{[this](const QString &name) { return QUrl::fromLocalFile(m_dir.filePath(name)); }};
    const QUrl assets{url(u"Assets"_s)};
    const QUrl src{url(u"src"_s)};
    const QUrl file9{url(u"file9.txt"_s)};
    const QUrl file10{url(u"file10.txt"_s)};
    const QUrl readme{url(u"README.md"_s)};
    const QSignalSpy changed{&tree, &kode::FileTree::selectionChanged};

    tree.select(src);
    QCOMPARE(tree.selection(), (QList<QUrl>{src}));
    QVERIFY(tree.indexOf(src).data(kode::FileTree::SelectedRole).toBool());
    QVERIFY(!tree.indexOf(assets).data(kode::FileTree::SelectedRole).toBool());

    tree.selectThrough(view, file10);
    QCOMPARE(tree.selection(), (QList<QUrl>{src, file9, file10}));
    QCOMPARE(tree.selected(), file10);

    tree.toggleSelected(file9);
    QCOMPARE(tree.selection(), (QList<QUrl>{src, file10}));
    tree.toggleSelected(readme);
    QCOMPARE(tree.selected(), readme);
    QVERIFY(tree.indexOf(readme).data(kode::FileTree::SelectedRole).toBool());

    // From below the rows up to the second: the second down to the last.
    tree.selectRows(view, 5, 1);
    QCOMPARE(tree.selection(), (QList<QUrl>{src, file9, file10, readme}));
    tree.selectRows(view, 5, 5);
    QVERIFY(tree.selection().isEmpty());
    QVERIFY(!tree.indexOf(src).data(kode::FileTree::SelectedRole).toBool());
    QCOMPARE(changed.count(), 6);
}

void TestFileTree::addsAfterAnExpandedFolderAtTheEnd()
{
    QTemporaryDir dir;
    QVERIFY(QDir{dir.path()}.mkpath(u"a/sub"_s));
    QVERIFY(QDir{dir.path()}.mkdir(u"b"_s));
    QFile inside{dir.filePath(u"a/sub/inside.txt"_s)};
    QVERIFY(inside.open(QIODevice::WriteOnly));
    kode::FileTree tree;
    QQmlEngine engine;
    QQmlComponent component{&engine};
    component.setData(
        "import QtQuick\nWindow { property alias tree: tree; visible: true; width: 200; height: 400\n"
        "TreeView { id: tree; anchors.fill: parent; delegate: Item { implicitWidth: 100; implicitHeight: 20 } } }",
        {}
    );
    const std::unique_ptr<QObject> window{component.create()};
    QVERIFY2(window != nullptr, qPrintable(component.errorString()));
    QObject *const view{window->property("tree").value<QObject *>()};
    view->setProperty("model", QVariant::fromValue(&tree));
    // The folder above first, then its "a" (Make Root): "b" stays listed beside it.
    tree.setFolder(QUrl::fromLocalFile(dir.path()));
    view->setProperty("rootIndex", tree.rootIndex());
    QTRY_COMPARE(view->property("rows").toInt(), 2);
    tree.setFolder(QUrl::fromLocalFile(dir.filePath(u"a"_s)));
    view->setProperty("rootIndex", tree.rootIndex());
    QTRY_COMPARE(view->property("rows").toInt(), 1);
    QMetaObject::invokeMethod(view, "expand", Q_ARG(int, 0));
    QTRY_COMPARE(view->property("rows").toInt(), 2);

    // A file after the expanded folder, at the end: the TreeView's rows stay whole.
    QFile added{dir.filePath(u"a/z.txt"_s)};
    QVERIFY(added.open(QIODevice::WriteOnly));
    added.close();
    QTRY_COMPARE(view->property("rows").toInt(), 3);
    QModelIndex last;
    QMetaObject::invokeMethod(view, "index", qReturnArg(last), 2, 0);
    QCOMPARE(last.data().toString(), u"z.txt"_s);
}

void TestFileTree::knowsCodeFilesByExtensionOrName()
{
    QCOMPARE(kode::fileKind(u"main.cpp")->label, QLatin1StringView{"C++"});
    QCOMPARE(kode::fileKind(u"View.H")->key, QLatin1StringView{"h"});
    QCOMPARE(kode::fileKind(u"CMakeLists.txt")->label, QLatin1StringView{"CM"});
    QCOMPARE(kode::fileKind(u"Makefile")->label, QLatin1StringView{"MK"});
    QVERIFY(!kode::fileKind(u"notes.txt"));
    QVERIFY(!kode::fileKind(u".gitignore"));
    QVERIFY(!kode::fileKind(u"README"));
    QCOMPARE(kode::fileKindByKey(u"cpp")->label, QLatin1StringView{"C++"});
    QCOMPARE(kode::fileKindByKey(u"CM")->color, kode::fileKind(u"x.cmake")->color);
}

void TestFileTree::scoresFileNames()
{
    using kode::FileSearch;
    QVERIFY(FileSearch::score(u"main.cpp", u"main") < FileSearch::score(u"domain.cpp", u"main"));
    QVERIFY(FileSearch::score(u"domain.cpp", u"main") < FileSearch::score(u"EditorView.cpp", u"edv"));
    // Word starts: E and V of EditorView before letters scattered in a word.
    QVERIFY(FileSearch::score(u"EditorView.cpp", u"ev") < FileSearch::score(u"beaver.cpp", u"ev"));
    QCOMPARE(FileSearch::score(u"main.cpp", u"xyz"), -1);
    QCOMPARE(FileSearch::matchedLetters(u"EditorView.cpp", u"ev"), (QList<qsizetype>{0, 6}));
    QCOMPARE(FileSearch::matchedLetters(u"domain.cpp", u"main"), (QList<qsizetype>{2, 3, 4, 5}));
}

void TestFileTree::listsFilesForSearch()
{
    const QTemporaryDir folder;
    const QDir root{folder.path()};
    for (const QString &path : {u"src/a.cpp"_s, u"build/b.cpp"_s, u".git/c"_s, u"src/deep/d.h"_s}) {
        QVERIFY(root.mkpath(QFileInfo{root.filePath(path)}.path()));
        QFile file{root.filePath(path)};
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    QVERIFY(QFile::link(root.filePath(u"src"_s), root.filePath(u"loop"_s)));
    QStringList files{kode::FileSearch::listFiles(folder.path(), true, 100)};
    files.sort();
    QCOMPARE(files, (QStringList{u"src/a.cpp"_s, u"src/deep/d.h"_s}));
}

QTEST_MAIN(TestFileTree)
