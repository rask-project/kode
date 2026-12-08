#pragma once

#include <QObject>

// Each linter's output read into findings with their fixes; Analyze Project
// with stand-in linters: what is linted, applying across files, a file
// changed since left.
class TestLint : public QObject
{
    Q_OBJECT
private slots:
    void readsClangTidysFixes();
    void readsQmllint();
    void readsQmllintsDocumentEdits();
    void readsRuff();
    void readsEslint();
    void prefersTheProjectsEslint();
    void readsShellcheck();
    void readsCompilerLines();
    void linksClangTidyChecks();
    void analyzesAProject();
    void skipsEveryBuildFolder();
    void headerFindingCountsOnce();
    void appliesAcrossFiles();
    void readsLineEndsAndByteOrderMarks();
    void fixesKeepLineEnds();
    void leavesAFileChangedSince();
    void customLinterReplacesTheTable();
    void aPluginLinterTakesAfterTheUsers();
    // The real linters installed here (others skipped): each one's finding and fix.
    void analyzesWithRealLinters();
    // A QML file linted with its module's options from the build (imports found).
    void formatsClangTidysFixes();
    void readsQmllintResponseFiles();
    void lintsQmlAsItsBuildDoes();
    // A file linted alone (as it opens or saves): its findings replace its own,
    // shown in a text while it is the one linted.
    void lintsAHeaderAlone();
    void lintsAFileAlone();
    // Another project's analysis keeps this one's findings; the sheet lists its folder's only.
    void projectsKeepTheirFindings();
    void analysisOutlivesTheSheet();
};
