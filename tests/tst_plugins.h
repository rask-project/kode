#pragma once

#include <QObject>
#include <QTemporaryDir>

// Plugins: manifests read and refused, activation (by command, by syntax,
// by folder; not before), the crash guard, safe mode, the menus' commands
// from the manifests, Kode's shortcuts first, settings, the tests' plugin
// (QML and C++) loaded from its build folder.
class TestPlugins : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void init();
    void readsAManifest();
    void refusesManifests_data();
    void refusesManifests();
    void evaluatesConditions();
    void listsThePluginsFound();
    void opensAFileInAViewer();
    void previewsATextFile();
    void installsAZip();
    void refusesZips_data();
    void refusesZips();
    void readsASignedIndex();
    void installsAndUpdatesFromTheIndex();
    void refusesDownloads_data();
    void refusesDownloads();
    void removesAPlugin();
    void showsCommandsWithoutLoading();
    void activatesOnACommand();
    void activatesForASyntax();
    void activatesForAFolder();
    void disablesThePluginKodeEndedLoading();
    void loadsNothingInSafeMode();
    void givesWayToKodesShortcuts();
    void keepsSettings();
    void placesPagesAndItems();
    void showsPagesForTheirFolders();
    void keepsBadgesByFolder();
    void keepsSecretSettingsInTheKeychain();
    void hidesADisabledPluginsCommands();

private:
    QTemporaryDir m_settings;
    QTemporaryDir m_files;
};
