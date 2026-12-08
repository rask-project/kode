#pragma once

#include <QObject>
#include <QTemporaryDir>

// TextDiff against applying its changes; Formatters with stand-in
// formatters (and clang-format, when installed).
class TestFormat : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void diffOfTheSameIsEmpty();
    void diffNarrowsToCharacters();
    void lineDiffFindsTheRuns();
    void randomDiffsRebuildTheText();
    void tooManyEditsStillRebuildTheText();
    void formatsAsOneUndoStep();
    void unchangedOutputMakesNoUndoStep();
    void failureKeepsTheText();
    void editWhileFormattingDropsTheResult();
    void slowFormatterTimesOut();
    void projectConfigurationChooses();
    void nothingFormatsWithoutAFormatter();
    void largeTextDoesNotBlock();
    void clangFormatUsesTheProjectStyle();
    void customReplacesTheTable();
    void aPluginFormatterTakesAfterTheUsers();
    void missingCustomFormatterFails();
    void serverFormatsWhereNoFormatterDoes();
    void editedLinesFormatOnlyThem();
    void editedLinesWithoutARangeFormatAll();
    void rangesAsEachFormatterTakesThem();
    void saveWaitsForFormatting();
    void saveStopsWaitingAfterTwoSeconds();
    void saveGoesOnWhenFormattingFails();
    void serverFormattingDroppedAfterAnEdit();
    void saveDropsALateServerAnswer();
    void nothingToFormatSavesNow();

private:
    QTemporaryDir m_bin;
};
