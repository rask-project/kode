#pragma once

#include <QObject>

// The Language Server Protocol's framing, and diagnostics following edits.
class TestLsp : public QObject
{
    Q_OBJECT
private slots:
    void readsMessagesArrivingInPieces();
    void tellsAHostsDistribution();
    void installsForAHostsDistribution();
    void readsSeveralMessagesAtOnce();
    void skipsAMalformedMessage();
    void diagnosticsMoveWithEdits();
    void newTextClearsDiagnostics();
    // With clangd installed: an error in a file shows as a diagnostic, and
    // goes once fixed.
    void clangdReportsAnError();
    void clangdRunsThroughAToolCommand();
    // With clangd installed: completions after "s." list the struct's member.
    void clangdCompletesAMember();
    // clangd's legend: a variable's scope, virtual, static, a constructor and mixins.
    void legendStylesAsQtCreator();
    // The protocol's relative encoding, by line; types without a style skipped.
    void decodesRelativeTokens();
    void appliesTokenEdits();
    // qmlls's tokens as Qt Creator shows QML: bindings, ids, JS plain.
    void refinesQmlTokens();
    // Tokens move with an edit on their line; those it touches go; lines split.
    void semanticTokensMoveWithEdits();
    // With clangd installed: a type's name styled as a type.
    void clangdStylesAType();
    // With clangd installed: a missing ';' fixed by its quick fix.
    void clangdFixesAnError();
    // With clangd installed: a .clang-tidy check's finding comes as clang-tidy's,
    // with its code, page and fix (moved by an edit); with the check off, none.
    void clangdReportsAClangTidyCheck();
    // Apply Fixes…'s model: fixes grouped by check, made in one undo step;
    // one overlapping another waits; a check turned off stays off.
    void fixesApplyAsOneUndoStep();
    void overlappingFixWaits();
    void checkTurnedOffStaysOff();
    // A check's fixes hidden and shown; still applied while hidden.
    void choosesEveryFix();
    void groupsCollapse();
    // The linter's diagnostics beside the server's: one where both report it,
    // each list kept by its own setter, all moved by edits.
    void lintDiagnosticsMerge();
    // Quick Fix offers the linter's fix, even without a server.
    void quickFixOffersTheLintersFix();
    // A server that does not send its fixes along: asked over the whole
    // document, its quick fix and its "fix all" listed and made.
    void fixesAskedOfAServer();
    // With clangd installed: two clang-tidy checks' findings fixed at once.
    void clangdFixesTwoChecksAtOnce();
};
