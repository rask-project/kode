#pragma once

#include <QObject>
#include <QTemporaryDir>

// Find in Files over a folder: options, the files left out, open
// documents' unsaved text, Replace All on disk and in open documents, and a
// file changed since the search left alone; places shown with their lines.
class TestProjectSearch : public QObject
{
    Q_OBJECT
private slots:
    void init();
    void findsByFileAndLine();
    void honoursTheOptions();
    void leavesFilesOut();
    void searchesOpenDocumentsAsTheyAre();
    void replacesOnDiskAsFilesWere();
    void replacesInOpenDocumentsInOneUndoStep();
    void leavesFilesChangedSinceTheSearch();
    void showsPlacesWithTheirLines();
    void namesWhatCppExposesToQml();
    void findsCppDeclarationsOfQmlNames();
    void addsQmlUsesToCppReferences();

private:
    QTemporaryDir m_folder;
};
