#pragma once

#include <QObject>
#include <QTemporaryDir>

// The plugins' SDK over Kode's host: the documents a plugin sees, their
// text and edits, the active one, opening, files here, HTTP from a local
// server, and the same from QML.
class TestSdk : public QObject
{
    Q_OBJECT
private slots:
    void followsTheOpenDocuments();
    void readsADocumentsText();
    void appliesEditsInOneUndoStep();
    void decoratesADocumentsLines();
    void showsAPluginsProblems();
    void choosesABuildFolder();
    void registersBuildExtensions();
    void diffsAndDecoratesFiles();
    void trashesFiles();
    void followsEditsOnceAPluginIsActive();
    void refusesEditsThatDoNotFit();
    void tellsTheActiveDocumentAndFolder();
    void opensThroughKode();
    void comparesThroughKode();
    void reviewsThroughKode();
    void notifiesThroughKode();
    void opensANewDocumentThroughKode();
    void givesTerminalsTheirShellAndFont();
    void opensTextThroughKode();
    void showsTheActiveViewAndPages();
    void watchesFilesAndFolders();
    void readsAndWritesFilesHere();
    void reachesTheSdkFromQml();
    void streamsAnHttpAnswer();
    void sendsAnHttpBody();
    void failsAndCancelsHttp();
    void runsAProcessHere();
    void writesToAProcess();
    void waitsForTheShellsPath();
    void failsAndStopsAProcess();
    void talksJsonRpc_data();
    void talksJsonRpc();
    void talksToAProgramFromQml();
    void keepsSecrets();
    void showsTheLatestNotification();

private:
    QTemporaryDir m_files;
};
