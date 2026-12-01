#pragma once

#include <QObject>
#include <QTemporaryDir>

// The plugins' SDK over Kode's host: the documents a plugin sees, their
// text and edits, the active one, opening, files here, and the same from QML.
class TestSdk : public QObject
{
    Q_OBJECT
private slots:
    void followsTheOpenDocuments();
    void readsADocumentsText();
    void appliesEditsInOneUndoStep();
    void refusesEditsThatDoNotFit();
    void tellsTheActiveDocumentAndFolder();
    void opensThroughKode();
    void readsAndWritesFilesHere();
    void reachesTheSdkFromQml();

private:
    QTemporaryDir m_files;
};
