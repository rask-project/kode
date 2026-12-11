#pragma once

#include <QObject>
#include <QTemporaryDir>

// FileTree: folders first, names in the Finder's order, hidden files on
// request; the file operations of the sidebar's menu.
class TestFileTree : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void sortsFoldersFirstByName();
    void showsHiddenFilesOnRequest();
    void dropsTheTrailingSlash();
    void showsPackagesAsFiles();
    void createsUntitledEntries();
    void renamesUnlessTaken();
    void renamesToAPath();
    void copiesAndDuplicates();
    void movesButNotIntoItself();
    void pastesACutFileByMovingIt();
    // A click, ⌘-click, ⇧-click and a drag from the empty space, over a real TreeView's rows.
    void selectsSeveralEntries();
    void addsAfterAnExpandedFolderAtTheEnd();
    void knowsCodeFilesByExtensionOrName();
    // ⌘K's matching: a name starting with the query first, then holding it,
    // then its letters in order, word starts preferred.
    void scoresFileNames();
    // Its listing: build folders, .git and links to folders left out.
    void listsFilesForSearch();

private:
    QTemporaryDir m_dir;
};
