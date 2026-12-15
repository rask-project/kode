#include "tst_editorview.h"

#include "EditorView.h"
#include "InlineSuggester.h"
#include "LinePresenter.h"
#include "Minimap.h"
#include "TextDocument.h"

#include <QAccessible>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>

namespace
{

void press(
    kode::EditorView &editor,
    Qt::Key key,
    Qt::KeyboardModifiers modifiers = Qt::NoModifier,
    const QString &text = {}
)
{
    QKeyEvent event{QEvent::KeyPress, key, modifiers, text};
    QCoreApplication::sendEvent(&editor, &event);
}

void type(kode::EditorView &editor, const QString &text)
{
    for (const QChar character : text) {
        press(editor, Qt::Key_unknown, Qt::NoModifier, QString{character});
    }
}

// Answers when told to, recording what it was asked.
class StandInSuggester : public kode::InlineSuggester
{
public:
    qint64 request(qint64 position, bool asked) override
    {
        positions.append(position);
        lastAsked = asked;
        return ++tickets;
    }
    void cancel(qint64 ticket) override { cancelled.append(ticket); }
    void accepted(qint64 /*position*/, const QString &text) override { taken.append(text); }
    void answer(const QString &text, qint64 ticket = 0)
    {
        emit suggested(ticket != 0 ? ticket : tickets, text);
        QCoreApplication::processEvents();
    }

    QList<qint64> positions;
    QList<qint64> cancelled;
    QStringList taken;
    qint64 tickets{0};
    bool lastAsked{false};
};

// Each line's heading level, told as a plugin's presenter tells it.
class StandInPresenter : public kode::LinePresenter
{
public:
    kode::sdk::LineLook look(qsizetype line) override
    {
        kode::sdk::LineLook look;
        look.heading = headings.value(line);
        look.block = blocks.value(line);
        look.marks = marks.value(line);
        asked.append(line);
        return look;
    }

    QHash<qsizetype, qint32> headings;
    QHash<qsizetype, quint32> blocks;
    QHash<qsizetype, QList<kode::sdk::LineLook::Mark>> marks;
    QList<qsizetype> asked;
};

} // namespace

void TestEditorView::minimapScrollsTheView()
{
    // As TextEditor.qml: a Flickable that scrolls by wheel only, the view and the minimap in it.
    qmlRegisterType<kode::EditorView>("KodeTest", 1, 0, "EditorView");
    qmlRegisterType<kode::Minimap>("KodeTest", 1, 0, "Minimap");
    QQmlEngine engine;
    QQmlComponent component{&engine};
    component.setData(
        R"(
import QtQuick
import KodeTest
Window {
    width: 600
    height: 400
    visible: true
    property alias flick: flick
    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: Math.max(height, view.contentHeight + Math.round(height / 2))
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        EditorView {
            id: view
            objectName: "view"
            x: flick.contentX
            y: flick.contentY
            width: flick.width - 100
            height: flick.height
            contentX: flick.contentX
            contentY: flick.contentY
        }
        Minimap {
            x: flick.contentX + flick.width - width
            y: flick.contentY
            width: 100
            height: flick.height
            view: view
            onScrollRequested: contentY => flick.contentY = Math.max(0, Math.min(contentY, flick.contentHeight - flick.height))
        }
    }
})",
        QUrl{}
    );
    const std::unique_ptr<QObject> root{component.create()};
    QVERIFY2(root != nullptr, qPrintable(component.errorString()));
    auto *const window{qobject_cast<QQuickWindow *>(root.get())};
    QVERIFY(window != nullptr);
    auto *const view{window->findChild<kode::EditorView *>(QStringLiteral("view"))};
    QStringList lines;
    for (qint32 i{0}; i < 3000; ++i) {
        lines.append(QStringLiteral("line %1").arg(i));
    }
    view->setText(lines.join(u'\n'));
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QObject *const flick{root->property("flick").value<QObject *>()};
    QCOMPARE(flick->property("contentY").toReal(), 0.0);
    // A click below the slider centers the line there.
    QTest::mouseClick(window, Qt::LeftButton, {}, QPoint{550, 300});
    QTRY_VERIFY(flick->property("contentY").toReal() > 0.0);
}

void TestEditorView::typingMergesIntoOneUndo()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("ab"));
    editor.setCursorPosition(1);
    type(editor, QStringLiteral("hello"));
    QCOMPARE(editor.text(), QStringLiteral("ahellob"));
    QVERIFY(editor.canUndo());
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("ab"));
    QCOMPARE(editor.cursorPosition(), 1);
    QVERIFY(!editor.canUndo());
}

void TestEditorView::newlineStartsANewUndo()
{
    kode::EditorView editor;
    type(editor, QStringLiteral("one"));
    press(editor, Qt::Key_Return);
    type(editor, QStringLiteral("two"));
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("one\n"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("one"));
    editor.undo();
    QCOMPARE(editor.text(), QString{});
}

void TestEditorView::backspaceMergesAndUndoRestoresCaret()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("hello world"));
    editor.setCursorPosition(11);
    for (qint32 i{0}; i < 5; ++i) {
        press(editor, Qt::Key_Backspace);
    }
    QCOMPARE(editor.text(), QStringLiteral("hello "));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("hello world"));
    QCOMPARE(editor.cursorPosition(), 11);
    QVERIFY(!editor.canUndo());
}

void TestEditorView::redoAfterUndo()
{
    kode::EditorView editor;
    type(editor, QStringLiteral("abc"));
    editor.undo();
    QVERIFY(editor.canRedo());
    editor.redo();
    QCOMPARE(editor.text(), QStringLiteral("abc"));
    QCOMPARE(editor.cursorPosition(), 3);
    QVERIFY(!editor.canRedo());
}

void TestEditorView::editAfterUndoDropsRedo()
{
    kode::EditorView editor;
    type(editor, QStringLiteral("abc"));
    editor.undo();
    type(editor, QStringLiteral("x"));
    QVERIFY(!editor.canRedo());
    QCOMPARE(editor.text(), QStringLiteral("x"));
}

void TestEditorView::modifiedFollowsSavedState()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("saved"));
    const QSignalSpy spy{&editor, &kode::EditorView::modifiedChanged};
    QVERIFY(!editor.modified());
    type(editor, QStringLiteral("!"));
    QVERIFY(editor.modified());
    editor.undo();
    QVERIFY(!editor.modified());
    editor.redo();
    QVERIFY(editor.modified());
    editor.markSaved();
    QVERIFY(!editor.modified());
    // Typing after a save starts a new edit, so undo returns to the saved text.
    type(editor, QStringLiteral("?"));
    editor.undo();
    QVERIFY(!editor.modified());
    QCOMPARE(spy.count(), 6);
}

void TestEditorView::selectionReplacesAndDeletes()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("one two three"));
    editor.select(4, 7);
    QVERIFY(editor.hasSelection());
    QCOMPARE(editor.selectedText(), QStringLiteral("two"));
    type(editor, QStringLiteral("2"));
    QCOMPARE(editor.text(), QStringLiteral("one 2 three"));
    QVERIFY(!editor.hasSelection());
    editor.select(0, 4);
    press(editor, Qt::Key_Backspace);
    QCOMPARE(editor.text(), QStringLiteral("2 three"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("one 2 three"));
    QCOMPARE(editor.selectedText(), QStringLiteral("one "));
}

void TestEditorView::shiftArrowsSelect()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("abcdef"));
    editor.setCursorPosition(1);
    press(editor, Qt::Key_Right, Qt::ShiftModifier);
    press(editor, Qt::Key_Right, Qt::ShiftModifier);
    QCOMPARE(editor.selectedText(), QStringLiteral("bc"));
    // Left without Shift collapses to the selection's start.
    press(editor, Qt::Key_Left);
    QVERIFY(!editor.hasSelection());
    QCOMPARE(editor.cursorPosition(), 1);
    // ⌘⇧→ selects to the end of the line.
    press(editor, Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(editor.selectedText(), QStringLiteral("bcdef"));
    editor.selectAll();
    QCOMPARE(editor.selectedText(), QStringLiteral("abcdef"));
}

void TestEditorView::wordNavigationAndDeletion()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("auto value = some_name(42);"));
    press(editor, Qt::Key_Right, Qt::AltModifier);
    QCOMPARE(editor.cursorPosition(), 4);
    press(editor, Qt::Key_Right, Qt::AltModifier);
    QCOMPARE(editor.cursorPosition(), 10);
    // Punctuation is a stop of its own, as in VS Code and Qt Creator.
    press(editor, Qt::Key_Right, Qt::AltModifier);
    QCOMPARE(editor.cursorPosition(), 12);
    press(editor, Qt::Key_Right, Qt::AltModifier);
    QCOMPARE(editor.cursorPosition(), 22);
    press(editor, Qt::Key_Backspace, Qt::AltModifier);
    QCOMPARE(editor.text(), QStringLiteral("auto value = (42);"));
    press(editor, Qt::Key_Left, Qt::AltModifier);
    QCOMPARE(editor.cursorPosition(), 11);
    press(editor, Qt::Key_Left, Qt::AltModifier);
    QCOMPARE(editor.cursorPosition(), 5);
    // Each caret stops at the punctuation, not at the next word further on
    // (a space inside the quotes is skipped as a space).
    editor.setText(QStringLiteral("['E', 'L']\n[' ', 'Z']"));
    press(editor, Qt::Key_Down, Qt::AltModifier);
    press(editor, Qt::Key_Right, Qt::AltModifier);
    press(editor, Qt::Key_Right, Qt::AltModifier);
    type(editor, QStringLiteral("|"));
    QCOMPARE(editor.text(), QStringLiteral("['E|', 'L']\n[' ',| 'Z']"));
}

void TestEditorView::verticalMovesKeepColumn()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("a long line\nab\nanother long line"));
    editor.setCursorPosition(8);
    press(editor, Qt::Key_Down);
    QCOMPARE(editor.cursorLine(), 1);
    QCOMPARE(editor.cursorColumn(), 2); // the short line's end
    press(editor, Qt::Key_Down);
    QCOMPARE(editor.cursorLine(), 2);
    QCOMPARE(editor.cursorColumn(), 8); // back to the column it came from
}

void TestEditorView::inputMethodCommitAndReplacement()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("cafe"));
    editor.setCursorPosition(4);
    // A composition in progress changes nothing in the text.
    QInputMethodEvent compose{QStringLiteral("´"), {}};
    QCoreApplication::sendEvent(&editor, &compose);
    QCOMPARE(editor.text(), QStringLiteral("cafe"));
    // Press and hold: the accent replaces the character before the caret.
    QInputMethodEvent accent;
    accent.setCommitString(QStringLiteral("é"), -1, 1);
    QCoreApplication::sendEvent(&editor, &accent);
    QCOMPARE(editor.text(), QStringLiteral("café"));
    QCOMPARE(editor.cursorPosition(), 4);
    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral(" au lait"));
    QCoreApplication::sendEvent(&editor, &commit);
    QCOMPARE(editor.text(), QStringLiteral("café au lait"));
}

void TestEditorView::accessibleText()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("first line\nsecond words here"));
    QAccessibleInterface *const accessible{QAccessible::queryAccessibleInterface(&editor)};
    QVERIFY(accessible != nullptr);
    QCOMPARE(accessible->role(), QAccessible::EditableText);
    QVERIFY(accessible->state().multiLine);
    QAccessibleTextInterface *const text{accessible->textInterface()};
    QVERIFY(text != nullptr);
    QCOMPARE(text->characterCount(), 28);
    QCOMPARE(text->text(0, 5), QStringLiteral("first"));
}

void TestEditorView::accessibleSelection()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("first line\nsecond words here"));
    QAccessibleTextInterface *const text{QAccessible::queryAccessibleInterface(&editor)->textInterface()};
    text->setSelection(0, 0, 5);
    QCOMPARE(editor.selectedText(), QStringLiteral("first"));
    QCOMPARE(text->selectionCount(), 1);
    text->setCursorPosition(4);
    QCOMPARE(editor.cursorPosition(), 4);
    QCOMPARE(text->selectionCount(), 0);
}

void TestEditorView::accessibleBoundaries()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("first line\nsecond words here"));
    QAccessibleTextInterface *const text{QAccessible::queryAccessibleInterface(&editor)->textInterface()};
    int start{-1};
    int end{-1};
    QCOMPARE(text->textAtOffset(13, QAccessible::WordBoundary, &start, &end), QStringLiteral("second"));
    QCOMPARE(start, 11);
    QCOMPARE(end, 17);
    QCOMPARE(text->textAtOffset(3, QAccessible::LineBoundary, &start, &end), QStringLiteral("first line\n"));
    QCOMPARE(text->textAfterOffset(3, QAccessible::LineBoundary, &start, &end), QStringLiteral("second words here"));
    QCOMPARE(text->textBeforeOffset(13, QAccessible::LineBoundary, &start, &end), QStringLiteral("first line\n"));
}

void TestEditorView::accessibleEditingIsUndoable()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("hello"));
    QAccessibleEditableTextInterface *const editable{
        QAccessible::queryAccessibleInterface(&editor)->editableTextInterface()
    };
    QVERIFY(editable != nullptr);
    editable->insertText(5, QStringLiteral(" world"));
    editable->replaceText(0, 5, QStringLiteral("HELLO"));
    QCOMPARE(editor.text(), QStringLiteral("HELLO world"));
    editor.undo();
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("hello"));
}

void TestEditorView::findNextSelectsMatches()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("one two one\none"));
    editor.setSearchPattern(QStringLiteral("one"));
    QCOMPARE(editor.searchMatchCount(), 3);
    QVERIFY(editor.searchComplete());
    QVERIFY(editor.findNext());
    QCOMPARE(editor.searchCurrent(), 0);
    QVERIFY(editor.findNext());
    QCOMPARE(editor.selectionStart(), 8);
    QCOMPARE(editor.searchCurrent(), 1);
}

void TestEditorView::findWraps()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("one two one\none"));
    editor.setSearchPattern(QStringLiteral("one"));
    editor.select(12, 15);
    QCOMPARE(editor.searchCurrent(), 2);
    QVERIFY(editor.findNext());
    QCOMPARE(editor.searchCurrent(), 0);
    QVERIFY(editor.findPrevious());
    QCOMPARE(editor.searchCurrent(), 2);
}

void TestEditorView::replaceAllIsOneUndo()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("a1 b2\nc3"));
    editor.setSearchRegularExpression(true);
    editor.setSearchPattern(QStringLiteral("([a-z])(\\d)"));
    QCOMPARE(editor.replaceAll(QStringLiteral("$2$1")), 3);
    QCOMPARE(editor.text(), QStringLiteral("1a 2b\n3c"));
    QCOMPARE(editor.searchMatchCount(), 0);
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("a1 b2\nc3"));
    QCOMPARE(editor.searchMatchCount(), 3);
}

void TestEditorView::goesToLineAndColumn()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("first\nsecond\nthird"));
    QVERIFY(editor.goToLine(QStringLiteral("2")));
    QCOMPARE(editor.cursorPosition(), 6);
    QVERIFY(editor.goToLine(QStringLiteral(" 3:4 ")));
    QCOMPARE(editor.cursorPosition(), 16);
    // Clamped to the text.
    QVERIFY(editor.goToLine(QStringLiteral("99:99")));
    QCOMPARE(editor.cursorPosition(), editor.length());
    QVERIFY(!editor.goToLine(QStringLiteral("two")));
    QVERIFY(!editor.goToLine(QStringLiteral("1:2:3")));
}

void TestEditorView::returnKeepsIndentation()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("    foo();"));
    editor.setCursorPosition(editor.length());
    press(editor, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
    QCOMPARE(editor.text(), QStringLiteral("    foo();\n    "));
    // A level more after a bracket left open.
    editor.setText(QStringLiteral("    if (x) {"));
    editor.setCursorPosition(editor.length());
    press(editor, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
    QCOMPARE(editor.text(), QStringLiteral("    if (x) {\n        "));
    // Between brackets, the closing one goes on a line of its own.
    editor.setText(QStringLiteral("f() {}"));
    editor.setCursorPosition(5);
    press(editor, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
    QCOMPARE(editor.text(), QStringLiteral("f() {\n    \n}"));
    QCOMPARE(editor.cursorLine(), 1);
    QCOMPARE(editor.cursorColumn(), 4);
}

void TestEditorView::typingPairsWithASyntax()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("C++"));
    type(editor, QStringLiteral("f("));
    QCOMPARE(editor.text(), QStringLiteral("f()"));
    QCOMPARE(editor.cursorPosition(), 2);
    // The closing one typed before itself steps over it.
    type(editor, QStringLiteral(")"));
    QCOMPARE(editor.text(), QStringLiteral("f()"));
    QCOMPARE(editor.cursorPosition(), 3);
    // Backspace in an empty pair takes both.
    type(editor, QStringLiteral("["));
    QCOMPARE(editor.text(), QStringLiteral("f()[]"));
    press(editor, Qt::Key_Backspace, Qt::NoModifier, QString{});
    QCOMPARE(editor.text(), QStringLiteral("f()"));
    // Quotes, but not after a word (an apostrophe); nothing before other text.
    type(editor, QStringLiteral(" \""));
    QCOMPARE(editor.text(), QStringLiteral("f() \"\""));
    editor.setText(QStringLiteral("it"));
    editor.setCursorPosition(2);
    type(editor, QStringLiteral("'"));
    QCOMPARE(editor.text(), QStringLiteral("it'"));
    editor.setText(QStringLiteral("x"));
    editor.setCursorPosition(0);
    type(editor, QStringLiteral("("));
    QCOMPARE(editor.text(), QStringLiteral("(x"));
    // Plain text: as typed.
    editor.setSyntax({});
    editor.setText({});
    type(editor, QStringLiteral("("));
    QCOMPARE(editor.text(), QStringLiteral("("));
}

void TestEditorView::returnAfterAnOpenBraceAddsItsClosing()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("QML"));
    editor.setText(QStringLiteral("Item {\n    Rectangle {"));
    editor.setCursorPosition(editor.length());
    press(editor, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
    QCOMPARE(editor.text(), QStringLiteral("Item {\n    Rectangle {\n        \n    }"));
    QCOMPARE(editor.cursorLine(), 2);
    QCOMPARE(editor.cursorColumn(), 8);
    // Its block already there (indented deeper below): no second closing one.
    editor.setText(QStringLiteral("Item {\n    width: 1\n}"));
    editor.setCursorPosition(6);
    press(editor, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
    QCOMPARE(editor.text(), QStringLiteral("Item {\n    \n    width: 1\n}"));
}

void TestEditorView::recordsNavigationPlaces()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("one\ntwo\nthree\nfour"));
    QSignalSpy places{&editor, &kode::EditorView::navigationPoint};
    // Moving around without editing records nothing.
    editor.setCursorPosition(5);
    editor.setCursorPosition(10);
    QVERIFY(places.isEmpty());
    // An edit on line 1, then moves on it: still pending; leaving it: recorded.
    editor.setCursorPosition(5);
    type(editor, QStringLiteral("x"));
    press(editor, Qt::Key_Left, Qt::NoModifier, QString{});
    QVERIFY(places.isEmpty());
    press(editor, Qt::Key_Down, Qt::NoModifier, QString{});
    QCOMPARE(places.size(), 1);
    QCOMPARE(places.first().at(0).toLongLong(), 1);
    QCOMPARE(places.first().at(1).toLongLong(), 2);
    // Go to Line: where it left from, then its line once the caret leaves it.
    places.clear();
    QVERIFY(editor.goToLine(QStringLiteral("4")));
    QCOMPARE(places.size(), 1);
    QCOMPARE(places.first().at(0).toLongLong(), 2);
    press(editor, Qt::Key_Up, Qt::NoModifier, QString{});
    QCOMPARE(places.size(), 2);
    QCOMPARE(places.at(1).at(0).toLongLong(), 3);
    // Back at a place (the history's own move): nothing recorded.
    places.clear();
    editor.restorePlace(0, 0);
    press(editor, Qt::Key_Down, Qt::NoModifier, QString{});
    QVERIFY(places.isEmpty());
}

void TestEditorView::movesPastALinesButtons()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("one\ntwo\nthree"));
    editor.document()->decorations().setActions({{.key = QStringLiteral("k"), .text = QStringLiteral("Keep"), .line = 1}
    });
    emit editor.document()->decorationsChanged();
    // The buttons' row above line 1 is skipped both ways.
    editor.setCursorPosition(5);
    press(editor, Qt::Key_Up, Qt::NoModifier, QString{});
    QCOMPARE(editor.cursorLine(), 0);
    press(editor, Qt::Key_Down, Qt::NoModifier, QString{});
    QCOMPARE(editor.cursorLine(), 1);
    press(editor, Qt::Key_Down, Qt::NoModifier, QString{});
    QCOMPARE(editor.cursorLine(), 2);
    press(editor, Qt::Key_Up, Qt::NoModifier, QString{});
    QCOMPARE(editor.cursorLine(), 1);
    press(editor, Qt::Key_Up, Qt::NoModifier, QString{});
    QCOMPARE(editor.cursorLine(), 0);
}

void TestEditorView::closingBracketGoesUnderItsOpening()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("    if (x) {\n        a();\n        "));
    editor.setCursorPosition(editor.length());
    type(editor, QStringLiteral("}"));
    QCOMPARE(editor.text(), QStringLiteral("    if (x) {\n        a();\n    }"));
    QCOMPARE(editor.cursorColumn(), 5);
    // Not after other text.
    type(editor, QStringLiteral(")"));
    QCOMPARE(editor.text(), QStringLiteral("    if (x) {\n        a();\n    })"));
}

void TestEditorView::reindentsByBrackets()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("C++"));
    editor.setText(QStringLiteral("void f() {\nif (a) {\nx = \"{\";   // {\n}\n\n  /* a\n   * b */\nfoo(1,\n2);\n}"));
    editor.selectAll();
    editor.reindent();
    // Brackets in strings and comments don't count; a comment's lines move with it.
    QCOMPARE(
        editor.text(),
        QStringLiteral(
            "void f() {\n    if (a) {\n        x = \"{\";   // {\n    }\n\n    /* a\n     * b */\n    foo(1,\n        "
            "2);\n}"
        )
    );
    // One line: the caret stays on its text.
    editor.setText(QStringLiteral("{\nab\n}"));
    editor.setCursorPosition(3);
    editor.reindent();
    QCOMPARE(editor.text(), QStringLiteral("{\n    ab\n}"));
    QCOMPARE(editor.cursorColumn(), 5);
}

void TestEditorView::reindentsEditedLinesKeepingTheCaret()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("a {\nb {\nc;\n}\n}"));
    // Nothing edited: nothing moves.
    editor.reindentEdited();
    QVERIFY(!editor.canUndo());
    editor.setCursorPosition(editor.text().indexOf(QLatin1Char('c')) + 1);
    editor.insert(QStringLiteral("x"));
    editor.reindentEdited();
    // Only the edited line, under the line above it.
    QCOMPARE(editor.text(), QStringLiteral("a {\nb {\n    cx;\n}\n}"));
    QCOMPARE(editor.cursorLine(), 2);
    QCOMPARE(editor.cursorColumn(), 6);
    // One undo.
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("a {\nb {\ncx;\n}\n}"));
}

void TestEditorView::reindentsManyEditedLinesAtOnce()
{
    // More lines than are changed one by one: one replacement, one undo.
    kode::EditorView editor;
    editor.setText(QStringLiteral("{\n}"));
    editor.setCursorPosition(2);
    const QString pasted{QStringLiteral("x;\n").repeated(1500)};
    editor.insert(pasted);
    editor.reindentEdited();
    QCOMPARE(editor.text(), QStringLiteral("{\n") + QStringLiteral("    x;\n").repeated(1500) + QStringLiteral("}"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("{\n") + pasted + QStringLiteral("}"));
}

void TestEditorView::followsEditedLinesAcrossEdits()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("C++"));
    editor.setText(QStringLiteral("a {\n  b;\n}\nd {\n  c;\n}"));
    editor.setCursorPosition(editor.text().indexOf(QStringLiteral("c;")) + 2);
    editor.insert(QStringLiteral("x"));
    // A line added above moves the edited one down.
    editor.setCursorPosition(3);
    editor.insert(QStringLiteral("\n"));
    editor.reindentEdited();
    QCOMPARE(editor.text(), QStringLiteral("a {\n\n  b;\n}\nd {\n    c;x\n}"));
    // Saved: nothing edited any more.
    editor.document()->markSaved();
    editor.reindentEdited();
    QCOMPARE(editor.text(), QStringLiteral("a {\n\n  b;\n}\nd {\n    c;x\n}"));
}

void TestEditorView::colonOpensABlockInPython()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("def f():"));
    editor.setCursorPosition(editor.length());
    press(editor, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
    QCOMPARE(editor.text(), QStringLiteral("def f():\n"));
    editor.setSyntax(QStringLiteral("Python"));
    editor.setText(QStringLiteral("def f():  # x"));
    editor.setCursorPosition(editor.length());
    press(editor, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
    QCOMPARE(editor.text(), QStringLiteral("def f():  # x\n    "));
    // Python's indentation is its own: Re-Indent leaves it.
    editor.setText(QStringLiteral("if a:\nb"));
    editor.selectAll();
    editor.reindent();
    QCOMPARE(editor.text(), QStringLiteral("if a:\nb"));
}

void TestEditorView::tabIndentsSelectedLines()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("a\nb\nc"));
    editor.setIndentWidth(2);
    editor.select(0, 3);
    QKeyEvent tab{QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier, QStringLiteral("\t")};
    QCoreApplication::sendEvent(&editor, &tab);
    QCOMPARE(editor.text(), QStringLiteral("  a\n  b\nc"));
    QCOMPARE(editor.selectedText(), QStringLiteral("  a\n  b"));
    editor.outdent();
    QCOMPARE(editor.text(), QStringLiteral("a\nb\nc"));
    editor.undo();
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("a\nb\nc"));
}

void TestEditorView::wrappedLinesAddRowsAndMoveByRow()
{
    kode::EditorView editor;
    // Narrow: lines wrap at the fewest columns (20).
    editor.setWidth(10.0);
    editor.setText(QString(45, QLatin1Char('a')) + QStringLiteral("\nb"));
    const qreal unwrapped{editor.contentHeight()};
    editor.setWrap(true);
    const qreal rowHeight{editor.cursorRectangle().height()};
    const qreal firstRow{editor.cursorRectangle().y()};
    QCOMPARE(editor.contentHeight(), unwrapped + (2 * rowHeight));
    QCOMPARE(editor.contentWidth(), editor.width());

    QKeyEvent down{QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier};
    QCoreApplication::sendEvent(&editor, &down);
    QCOMPARE(editor.cursorLine(), 0);
    QVERIFY(editor.cursorPosition() > 15 && editor.cursorPosition() <= 20);
    QCOMPARE(editor.cursorRectangle().y(), firstRow + rowHeight);
    QCoreApplication::sendEvent(&editor, &down);
    QCoreApplication::sendEvent(&editor, &down);
    QCOMPARE(editor.cursorLine(), 1);
}

void TestEditorView::wrappingFollowsEditsAndNewText()
{
    kode::EditorView editor;
    editor.setWidth(10.0);
    editor.setText(QStringLiteral("b"));
    const qreal oneRow{editor.contentHeight()};
    const qreal rowHeight{editor.cursorRectangle().height()};
    const qreal unwrapped{oneRow + rowHeight};
    editor.setWrap(true);

    // Wrapping survives replacing the text (opening a file).
    editor.setText(QString(45, QLatin1Char('a')) + QStringLiteral("\nb"));
    QVERIFY(editor.wrap());
    QCOMPARE(editor.contentHeight(), unwrapped + (2 * rowHeight));

    // An edit that wraps one more row.
    editor.setCursorPosition(0);
    editor.insert(QString(20, QLatin1Char('b')));
    QCOMPARE(editor.contentHeight(), unwrapped + (3 * rowHeight));
}

void TestEditorView::relayoutKeepsTheTopLine()
{
    kode::EditorView editor;
    editor.setWidth(10.0);
    editor.setText(QString(45, QLatin1Char('a')).append(QLatin1Char('\n')).repeated(100));
    const qreal top{editor.cursorRectangle().y()};
    const qreal rowHeight{editor.cursorRectangle().height()};
    // Line 50 at the top, the caret far above it.
    editor.setContentY(top + (50 * rowHeight));
    const QSignalSpy scrolls{&editor, &kode::EditorView::scrollRequested};
    const QSignalSpy caretMoves{&editor, &kode::EditorView::caretMoved};
    editor.setWrap(true);
    // Each line now takes three rows; the view follows line 50, not the caret.
    QCOMPARE(scrolls.count(), 1);
    QCOMPARE(scrolls.first().first().toReal(), top + (150 * rowHeight));
    QCOMPARE(caretMoves.count(), 0);
}

void TestEditorView::newTextStartsWithTheDefaultIndentation()
{
    kode::EditorView editor;
    editor.setDefaultIndentWithTabs(true);
    editor.setDefaultIndentWidth(8);
    editor.setIndentWithTabs(false);
    editor.setIndentWidth(2);
    editor.setText(QStringLiteral("no indentation here"));
    QVERIFY(editor.indentWithTabs());
    QCOMPARE(editor.indentWidth(), 8);
    // A file's own indentation wins over the default.
    editor.setText(QStringLiteral("a {\n  b\n}\n"));
    editor.detectIndentation();
    QVERIFY(!editor.indentWithTabs());
    QCOMPARE(editor.indentWidth(), 2);
}

void TestEditorView::viewsShareADocument()
{
    kode::TextDocument document;
    kode::EditorView first;
    kode::EditorView second;
    first.setDocument(&document);
    second.setDocument(&document);
    document.setText(QStringLiteral("hello world"));
    second.setCursorPosition(6);
    const QSignalSpy secondModified{&second, &kode::EditorView::modifiedChanged};
    first.setCursorPosition(0);
    type(first, QStringLiteral(">> "));
    QCOMPARE(second.text(), QStringLiteral(">> hello world"));
    // The other view's caret stays on "world".
    QCOMPARE(second.cursorPosition(), 9);
    QCOMPARE(first.cursorPosition(), 3);
    QVERIFY(second.modified());
    QCOMPARE(secondModified.count(), 1);
}

void TestEditorView::undoInOneViewReachesTheOther()
{
    kode::TextDocument document;
    kode::EditorView first;
    kode::EditorView second;
    first.setDocument(&document);
    second.setDocument(&document);
    document.setText(QStringLiteral("text"));
    first.setCursorPosition(4);
    type(first, QStringLiteral("!"));
    QVERIFY(second.canUndo());
    second.undo();
    QCOMPARE(first.text(), QStringLiteral("text"));
    QVERIFY(!first.modified());
    QCOMPARE(second.cursorPosition(), 4);
}

void TestEditorView::switchingDocumentsKeepsEachPlace()
{
    kode::TextDocument one;
    kode::TextDocument two;
    one.setText(QStringLiteral("first document"));
    two.setText(QStringLiteral("second"));
    kode::EditorView view;
    view.setDocument(&one);
    view.setCursorPosition(6);
    view.setDocument(&two);
    QCOMPARE(view.text(), QStringLiteral("second"));
    QCOMPARE(view.cursorPosition(), 0);
    view.setDocument(&one);
    QCOMPARE(view.cursorPosition(), 6);
    // Deleting the document shown leaves the view with its own, empty one.
    {
        kode::TextDocument gone;
        gone.setText(QStringLiteral("gone"));
        view.setDocument(&gone);
    }
    QVERIFY(view.text().isEmpty());
}

void TestEditorView::optionArrowsAddCaretsAboveAndBelow()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("abcd\nabcd\nab\nabcd"));
    editor.setCursorPosition(3);
    press(editor, Qt::Key_Down, Qt::AltModifier);
    press(editor, Qt::Key_Down, Qt::AltModifier);
    press(editor, Qt::Key_Down, Qt::AltModifier);
    // Past the last line: nothing more.
    press(editor, Qt::Key_Down, Qt::AltModifier);
    QCOMPARE(editor.caretCount(), 4);
    // The short line gets its end; the next one the column again.
    type(editor, QStringLiteral("X"));
    QCOMPARE(editor.text(), QStringLiteral("abcXd\nabcXd\nabX\nabcXd"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("abcd\nabcd\nab\nabcd"));
    editor.setCursorPosition(6);
    press(editor, Qt::Key_Up, Qt::AltModifier);
    press(editor, Qt::Key_Up, Qt::AltModifier);
    QCOMPARE(editor.caretCount(), 2);
    type(editor, QStringLiteral("<"));
    QCOMPARE(editor.text(), QStringLiteral("a<bcd\na<bcd\nab\nabcd"));
}

void TestEditorView::optionShiftArrowsAddBlockSelections()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("abcdef\nabcdef\nabcdef"));
    editor.select(1, 3);
    press(editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    press(editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    type(editor, QStringLiteral("Z"));
    QCOMPARE(editor.text(), QStringLiteral("aZdef\naZdef\naZdef"));
    // From carets, ⇧ extends each selection: to the line's end with ⌘.
    editor.setCursorPosition(2);
    press(editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    press(editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    press(editor, Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier);
    type(editor, QStringLiteral("!"));
    QCOMPARE(editor.text(), QStringLiteral("aZ!\naZ!\naZ!"));
    // Home and End move every caret (⇧: selecting).
    press(editor, Qt::Key_Home);
    type(editor, QStringLiteral("["));
    press(editor, Qt::Key_End);
    type(editor, QStringLiteral("]"));
    QCOMPARE(editor.text(), QStringLiteral("[aZ!]\n[aZ!]\n[aZ!]"));
    press(editor, Qt::Key_Home, Qt::ShiftModifier);
    type(editor, QStringLiteral("-"));
    QCOMPARE(editor.text(), QStringLiteral("-\n-\n-"));
}

namespace
{

// Lines: 0 int main(), 1 {, 2 if (x) {, 3 a();, 4 b();, 5 }, 6 return 0;, 7 }.
const QString cppSource{
    QStringLiteral("int main()\n{\n    if (x) {\n        a();\n        b();\n    }\n    return 0;\n}\n")
};

} // namespace

void TestEditorView::foldsTheBlockAroundTheCaret()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("C++"));
    editor.setText(cppSource);
    const qreal height{editor.contentHeight()};
    editor.setCursorPosition(editor.text().indexOf(QStringLiteral("b();")));
    editor.fold();
    // a() and b() hidden; the caret on the if, at its end; "}" still shown.
    QCOMPARE(editor.cursorLine(), 2);
    QCOMPARE(editor.cursorColumn(), 12);
    const qreal folded{editor.contentHeight()};
    QVERIFY(folded < height);
    // Folding again from there folds the function's body around it.
    editor.fold();
    QVERIFY(editor.contentHeight() < folded);
    QCOMPARE(editor.cursorLine(), 1);
    editor.unfoldAll();
    QCOMPARE(editor.contentHeight(), height);
}

void TestEditorView::selectsGrowingBlocks()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("C++"));
    editor.setText(cppSource);
    editor.setCursorPosition(editor.text().indexOf(QStringLiteral("b();")));
    editor.selectBlock();
    QCOMPARE(editor.selectedText(), QStringLiteral("        a();\n        b();"));
    editor.selectBlock();
    QCOMPARE(editor.selectedText(), QStringLiteral("    if (x) {\n        a();\n        b();\n    }"));
    editor.selectBlock();
    QVERIFY(editor.selectedText().startsWith(QStringLiteral("    if (x) {")));
    QVERIFY(editor.selectedText().endsWith(QStringLiteral("return 0;")));
    editor.selectBlock();
    QCOMPARE(editor.selectedText(), cppSource.chopped(1));
    // Back down the same steps, to the caret.
    editor.unselectBlock();
    QVERIFY(editor.selectedText().endsWith(QStringLiteral("return 0;")));
    editor.unselectBlock();
    editor.unselectBlock();
    QCOMPARE(editor.selectedText(), QStringLiteral("        a();\n        b();"));
    editor.unselectBlock();
    QVERIFY(!editor.hasSelection());
    QCOMPARE(editor.cursorPosition(), editor.text().indexOf(QStringLiteral("b();")));
}

void TestEditorView::togglesCommentsByTheLanguage()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("C++"));
    editor.setText(cppSource);
    const qsizetype a{editor.text().indexOf(QStringLiteral("a();"))};
    editor.select(a, editor.text().indexOf(QStringLiteral("b();")) + 4);
    editor.toggleLineComment();
    QVERIFY(editor.text().contains(QStringLiteral("        // a();\n        // b();\n")));
    editor.undo();
    QCOMPARE(editor.text(), cppSource);
    editor.redo();
    editor.select(editor.text().indexOf(QStringLiteral("// a();")), editor.text().indexOf(QStringLiteral("b();")) + 4);
    editor.toggleLineComment();
    QCOMPARE(editor.text(), cppSource);
    // A block around the selection.
    editor.select(a, a + 3);
    editor.toggleBlockComment();
    QVERIFY(editor.text().contains(QStringLiteral("/* a() */;")));
    editor.toggleBlockComment();
    QCOMPARE(editor.text(), cppSource);

    // Python has no block comments: the line's.
    editor.setSyntax(QStringLiteral("Python"));
    editor.setText(QStringLiteral("if x:\n    y = 1\n"));
    editor.setCursorPosition(8);
    editor.toggleBlockComment();
    QCOMPARE(editor.text(), QStringLiteral("if x:\n    # y = 1\n"));
}

void TestEditorView::movesLinesUpAndDown()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("one\ntwo\nthree"));
    // The caret's line, the caret along at its column.
    editor.setCursorPosition(5);
    editor.moveLines(false);
    QCOMPARE(editor.text(), QStringLiteral("two\none\nthree"));
    QCOMPARE(editor.cursorPosition(), 1);
    editor.moveLines(false);
    QCOMPARE(editor.text(), QStringLiteral("two\none\nthree"));
    // Down past the last line, which has no line break.
    editor.setCursorPosition(4);
    editor.moveLines(true);
    QCOMPARE(editor.text(), QStringLiteral("two\nthree\none"));
    QCOMPARE(editor.cursorPosition(), 10);
    editor.moveLines(true);
    QCOMPARE(editor.text(), QStringLiteral("two\nthree\none"));
    // A selection's lines, a selection ending at a line's start leaving it out; one undo step each.
    editor.select(4, 14);
    editor.moveLines(false);
    QCOMPARE(editor.text(), QStringLiteral("three\none\ntwo"));
    QCOMPARE(editor.selectedText(), QStringLiteral("three\none"));
    editor.select(0, 6);
    editor.moveLines(true);
    QCOMPARE(editor.text(), QStringLiteral("one\nthree\ntwo"));
    QCOMPARE(editor.selectedText(), QStringLiteral("three\n"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("three\none\ntwo"));

    // ⌥⌘↑/↓ in the editor itself, not ⌘↑'s start of the text.
    editor.setCursorPosition(7);
    press(editor, Qt::Key_Down, Qt::ControlModifier | Qt::AltModifier);
    QCOMPARE(editor.text(), QStringLiteral("three\ntwo\none"));
    press(editor, Qt::Key_Up, Qt::ControlModifier | Qt::AltModifier);
    press(editor, Qt::Key_Up, Qt::ControlModifier | Qt::AltModifier);
    QCOMPARE(editor.text(), QStringLiteral("one\nthree\ntwo"));
    QCOMPARE(editor.cursorPosition(), 1);
}

void TestEditorView::duplicatesLines()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("one\ntwo\nthree"));
    // The caret's line, the copy below it with the caret at its column.
    editor.setCursorPosition(5);
    editor.duplicateLines(true);
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo\ntwo\nthree"));
    QCOMPARE(editor.cursorPosition(), 9);
    // Upward: the copy above, the caret on it; one undo step each.
    editor.setCursorPosition(9);
    editor.duplicateLines(false);
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo\ntwo\ntwo\nthree"));
    QCOMPARE(editor.cursorPosition(), 9);
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo\ntwo\nthree"));

    // The last line, which has no line break: the copy joins it, no break at the end.
    editor.setText(QStringLiteral("one\ntwo"));
    editor.setCursorPosition(5);
    editor.duplicateLines(true);
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo\ntwo"));

    // A selection's lines: the copy below holds the selection's shape; one
    // ending at the next line's start leaves that line out.
    editor.setText(QStringLiteral("one\ntwo\nthree\nfour"));
    editor.select(0, 14);
    editor.duplicateLines(true);
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo\nthree\none\ntwo\nthree\nfour"));
    QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo\nthree"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo\nthree\nfour"));

    // ⌘⌃↑/↓ in the editor itself, not ⌘↑'s start of the text.
    editor.setText(QStringLiteral("one\ntwo"));
    editor.setCursorPosition(5);
    press(editor, Qt::Key_Down, Qt::ControlModifier | Qt::MetaModifier);
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo\ntwo"));
    press(editor, Qt::Key_Up, Qt::ControlModifier | Qt::MetaModifier);
    QCOMPARE(editor.text(), QStringLiteral("one\ntwo\ntwo\ntwo"));
}

void TestEditorView::foldsTheBlockStartingOnTheCaretsLine()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("C++"));
    editor.setText(cppSource);
    const qreal height{editor.contentHeight()};
    editor.setCursorPosition(editor.text().indexOf(QStringLiteral("b();")));
    editor.fold();
    const qreal folded{editor.contentHeight()};
    editor.unfoldAll();
    editor.setCursorPosition(editor.text().indexOf(QStringLiteral("if")));
    editor.fold();
    QCOMPARE(editor.contentHeight(), folded);
    QCOMPARE(editor.cursorLine(), 2);
    editor.unfold();
    QCOMPARE(editor.contentHeight(), height);
}

void TestEditorView::movesPastFoldsAndOpensThemForEdits()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("C++"));
    editor.setText(cppSource);
    const qreal height{editor.contentHeight()};
    editor.setCursorPosition(editor.text().indexOf(QStringLiteral("if")));
    editor.fold();
    // ↓ and → go past the hidden lines, ← comes back.
    press(editor, Qt::Key_Down);
    QCOMPARE(editor.cursorLine(), 5);
    press(editor, Qt::Key_Up);
    QCOMPARE(editor.cursorLine(), 2);
    press(editor, Qt::Key_End);
    press(editor, Qt::Key_Right);
    QCOMPARE(editor.cursorLine(), 5);
    QCOMPARE(editor.cursorColumn(), 0);
    press(editor, Qt::Key_Left);
    QCOMPARE(editor.cursorLine(), 2);
    // Two lines hidden. A line added above moves the fold (one line more
    // shown); going to a hidden line opens it.
    const qreal folded{editor.contentHeight()};
    const qreal lineHeight{(height - folded) / 2.0};
    editor.setCursorPosition(0);
    press(editor, Qt::Key_Return);
    QCOMPARE(editor.contentHeight(), folded + lineHeight);
    QVERIFY(editor.goToLine(QStringLiteral("5")));
    QCOMPARE(editor.contentHeight(), height + lineHeight);
}

void TestEditorView::foldsByIndentation()
{
    kode::EditorView editor;
    editor.setSyntax(QStringLiteral("Python"));
    editor.setText(QStringLiteral("def f():\n    a = 1\n\n    return a\nx = f()\n"));
    const qreal height{editor.contentHeight()};
    editor.fold();
    QCOMPARE(editor.cursorLine(), 0);
    QVERIFY(editor.contentHeight() < height);
    press(editor, Qt::Key_Down);
    QCOMPARE(editor.cursorLine(), 4);
}

QTEST_MAIN(TestEditorView)

void TestEditorView::nextOccurrenceSelectsTheWordThenTheNextOne()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("let foo = foo + bar(foo);"));
    editor.setCursorPosition(5);
    editor.selectNextOccurrence();
    QCOMPARE(editor.selectedText(), QStringLiteral("foo"));
    QCOMPARE(editor.caretCount(), 1);
    editor.selectNextOccurrence();
    QCOMPARE(editor.caretCount(), 2);
    QCOMPARE(editor.selectionStart(), 10);
    editor.selectNextOccurrence();
    QCOMPARE(editor.caretCount(), 3);
    QCOMPARE(editor.selectionStart(), 20);
    // None left: nothing changes.
    editor.selectNextOccurrence();
    QCOMPARE(editor.caretCount(), 3);
}

void TestEditorView::typingAtEveryOccurrenceIsOneUndo()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("let foo = foo + bar(foo);"));
    editor.setCursorPosition(4);
    editor.selectNextOccurrence();
    editor.selectNextOccurrence();
    editor.selectNextOccurrence();
    type(editor, QStringLiteral("value"));
    QCOMPARE(editor.text(), QStringLiteral("let value = value + bar(value);"));
    QCOMPARE(editor.caretCount(), 3);
    QCOMPARE(editor.cursorPosition(), 29);
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("let foo = foo + bar(foo);"));
    QVERIFY(!editor.canUndo());
    editor.redo();
    QCOMPARE(editor.text(), QStringLiteral("let value = value + bar(value);"));
}

void TestEditorView::deletingAndMovingAtEveryCaret()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("ab ab ab"));
    editor.setCursorPosition(0);
    editor.selectNextOccurrence();
    editor.selectNextOccurrence();
    editor.selectNextOccurrence();
    // → collapses each selection to its end; Backspace then deletes the b's.
    press(editor, Qt::Key_Right);
    press(editor, Qt::Key_Backspace);
    QCOMPARE(editor.text(), QStringLiteral("a a a"));
    press(editor, Qt::Key_Left);
    type(editor, QStringLiteral("<"));
    QCOMPARE(editor.text(), QStringLiteral("<a <a <a"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("a a a"));
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("ab ab ab"));
}

void TestEditorView::fromACaretOnlyWholeWords()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("item items item"));
    editor.setCursorPosition(1);
    editor.selectNextOccurrence();
    editor.selectNextOccurrence();
    // "items" is skipped: the word came from the caret.
    QCOMPARE(editor.selectionStart(), 11);
    // A selection made by hand matches inside words too.
    editor.select(0, 4);
    editor.selectNextOccurrence();
    QCOMPARE(editor.selectionStart(), 5);
}

void TestEditorView::escapeOrAClickLeavesOneCaret()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("x x x"));
    editor.setCursorPosition(0);
    editor.selectNextOccurrence();
    editor.selectNextOccurrence();
    QCOMPARE(editor.caretCount(), 2);
    press(editor, Qt::Key_Escape);
    QCOMPARE(editor.caretCount(), 1);
    editor.selectNextOccurrence();
    QCOMPARE(editor.caretCount(), 2);
    press(editor, Qt::Key_Up);
    QCOMPARE(editor.caretCount(), 1);
    type(editor, QStringLiteral("y"));
    QCOMPARE(editor.text().count(QLatin1Char('y')), 1);
}

void TestEditorView::nextOccurrenceWrapsAndSkipsSelected()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("one\ntwo one\none"));
    editor.select(8, 11);
    editor.selectNextOccurrence();
    QCOMPARE(editor.selectionStart(), 12);
    // Around the end: the first one.
    editor.selectNextOccurrence();
    QCOMPARE(editor.selectionStart(), 0);
    QCOMPARE(editor.caretCount(), 3);
    editor.selectNextOccurrence();
    QCOMPARE(editor.caretCount(), 3);
    type(editor, QStringLiteral("1"));
    QCOMPARE(editor.text(), QStringLiteral("1\ntwo 1\n1"));
}

void TestEditorView::suggestionShowsAndTabTakesIt()
{
    kode::EditorView editor;
    StandInSuggester suggester;
    editor.setSuggester(&suggester);
    editor.setText(QStringLiteral("int main\nreturn"));
    editor.setCursorPosition(8);
    const qreal height{editor.contentHeight()};
    const qreal rowHeight{editor.cursorRectangle().height()};
    editor.suggest();
    QCOMPARE(suggester.positions, QList<qint64>{8});
    QVERIFY(suggester.lastAsked);
    suggester.answer(QStringLiteral("()\n{\n}"));
    QVERIFY(editor.suggesting());
    QCOMPARE(editor.suggestion(), QStringLiteral("()\n{\n}"));
    // Its line breaks take rows, the text stays as it was.
    QCOMPARE(editor.contentHeight(), height + (2 * rowHeight));
    QCOMPARE(editor.text(), QStringLiteral("int main\nreturn"));
    press(editor, Qt::Key_Tab);
    QVERIFY(!editor.suggesting());
    QCOMPARE(editor.text(), QStringLiteral("int main()\n{\n}\nreturn"));
    QCOMPARE(editor.cursorPosition(), 14);
    QCOMPARE(editor.contentHeight(), height + (2 * rowHeight));
    QCOMPARE(suggester.taken, QStringList{QStringLiteral("()\n{\n}")});
    editor.undo();
    QCOMPARE(editor.text(), QStringLiteral("int main\nreturn"));
}

void TestEditorView::typedOverTheSuggestionStays()
{
    kode::EditorView editor;
    StandInSuggester suggester;
    editor.setSuggester(&suggester);
    editor.setText(QStringLiteral("main"));
    editor.setCursorPosition(4);
    editor.suggest();
    suggester.answer(QStringLiteral("(int argc)"));
    type(editor, QStringLiteral("(in"));
    QVERIFY(editor.suggesting());
    QCOMPARE(editor.suggestion(), QStringLiteral("t argc)"));
    QCOMPARE(editor.text(), QStringLiteral("main(in"));
    type(editor, QStringLiteral("x"));
    QVERIFY(!editor.suggesting());
    QCOMPARE(editor.text(), QStringLiteral("main(inx"));
}

void TestEditorView::suggestionTakenByLineAndWord()
{
    kode::EditorView editor;
    StandInSuggester suggester;
    editor.setSuggester(&suggester);
    editor.suggest();
    suggester.answer(QStringLiteral("foo(bar)\n  baz"));
    press(editor, Qt::Key_Right, Qt::AltModifier | Qt::KeypadModifier);
    QCOMPARE(editor.text(), QStringLiteral("foo"));
    press(editor, Qt::Key_Right, Qt::AltModifier | Qt::KeypadModifier);
    QCOMPARE(editor.text(), QStringLiteral("foo("));
    press(editor, Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(editor.text(), QStringLiteral("foo(bar)"));
    QCOMPARE(editor.suggestion(), QStringLiteral("\n  baz"));
    press(editor, Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(editor.text(), QStringLiteral("foo(bar)\n  baz"));
    QVERIFY(!editor.suggesting());
}

void TestEditorView::movingOrEscapeDismissesTheSuggestion()
{
    kode::EditorView editor;
    StandInSuggester suggester;
    editor.setSuggester(&suggester);
    editor.setText(QStringLiteral("ab"));
    editor.setCursorPosition(1);
    editor.suggest();
    suggester.answer(QStringLiteral("xyz"));
    press(editor, Qt::Key_Escape);
    QVERIFY(!editor.suggesting());
    QCOMPARE(editor.text(), QStringLiteral("ab"));
    editor.suggest();
    suggester.answer(QStringLiteral("xyz"));
    press(editor, Qt::Key_Right, Qt::KeypadModifier);
    QVERIFY(!editor.suggesting());
    QCOMPARE(editor.cursorPosition(), 2);
    // Tab without one indents as before.
    press(editor, Qt::Key_Tab);
    QVERIFY(editor.text() != QStringLiteral("ab"));
}

void TestEditorView::escapeTwiceIsRepeated()
{
    kode::EditorView editor;
    StandInSuggester suggester;
    editor.setSuggester(&suggester);
    editor.setText(QStringLiteral("ab"));
    editor.setCursorPosition(1);
    const QSignalSpy repeated{&editor, &kode::EditorView::escapeRepeated};
    editor.suggest();
    suggester.answer(QStringLiteral("xyz"));
    // The first leaves the suggestion; then two that nothing uses.
    press(editor, Qt::Key_Escape);
    press(editor, Qt::Key_Escape);
    QCOMPARE(repeated.count(), 0);
    press(editor, Qt::Key_Escape);
    QCOMPARE(repeated.count(), 1);
    press(editor, Qt::Key_Escape);
    QCOMPARE(repeated.count(), 2);
    // Another key between: a sequence again.
    press(editor, Qt::Key_Right);
    press(editor, Qt::Key_Escape);
    QCOMPARE(repeated.count(), 2);
}

void TestEditorView::staleSuggestionsAreDropped()
{
    kode::EditorView editor;
    StandInSuggester suggester;
    editor.setSuggester(&suggester);
    editor.setText(QStringLiteral("abc"));
    editor.setCursorPosition(1);
    editor.suggest();
    const qint64 first{suggester.tickets};
    editor.setCursorPosition(2);
    // The move cancelled it; its answer, late, is not shown.
    QCOMPARE(suggester.cancelled, QList<qint64>{first});
    suggester.answer(QStringLiteral("old"), first);
    QVERIFY(!editor.suggesting());
    editor.suggest();
    suggester.answer(QStringLiteral("old"), first);
    QVERIFY(!editor.suggesting());
    suggester.answer(QStringLiteral("new"));
    QCOMPARE(editor.suggestion(), QStringLiteral("new"));
}

void TestEditorView::suggestionAskedOnlyOnceTypingPauses()
{
    QQuickWindow window;
    kode::EditorView editor;
    editor.setParentItem(window.contentItem());
    editor.setSize({400.0, 300.0});
    window.resize(400, 300);
    window.show();
    editor.forceActiveFocus();
    QTRY_VERIFY(editor.hasActiveFocus());
    StandInSuggester suggester;
    editor.setSuggester(&suggester);
    type(editor, QStringLiteral("hello"));
    QVERIFY(suggester.positions.isEmpty());
    QTRY_COMPARE(suggester.positions, QList<qint64>{5});
    QVERIFY(!suggester.lastAsked);
    const qreal caretX{editor.cursorRectangle().x()};
    suggester.answer(QStringLiteral(" world"));
    QVERIFY(editor.suggesting());
    // Laid out with the suggestion (a grab polishes): the caret stays before it.
    QVERIFY(!window.grabWindow().isNull());
    QCOMPARE(editor.cursorRectangle().x(), caretX);
    press(editor, Qt::Key_Tab);
    QCOMPARE(editor.text(), QStringLiteral("hello world"));
    QVERIFY(editor.cursorRectangle().x() > caretX);
    editor.setSuggester(nullptr);
}

void TestEditorView::presentedLinesChangeAlone()
{
    QQuickWindow window;
    kode::EditorView editor;
    editor.setParentItem(window.contentItem());
    editor.setSize({400.0, 300.0});
    window.resize(400, 300);
    window.show();
    QStringList lines;
    for (qint32 line{0}; line < 200; ++line) {
        lines.append(QStringLiteral("line %1").arg(line));
    }
    editor.setText(lines.join(u'\n'));
    editor.setCursorPosition(editor.text().size());
    StandInPresenter presenter;
    editor.setPresenter(&presenter);
    editor.setPresenting(true);
    QTRY_VERIFY(!presenter.asked.isEmpty());
    const qreal plain{editor.contentHeight()};

    // Line 1 turns a heading: it takes more rows.
    presenter.headings.insert(1, 1);
    emit presenter.linesChanged(1, 1);
    QTRY_VERIFY(editor.contentHeight() > plain);
    const qreal heading{editor.contentHeight()};

    // Back to a plain line.
    presenter.headings.clear();
    emit presenter.linesChanged(1, 1);
    QTRY_COMPARE(editor.contentHeight(), plain);

    // Lines past the text are ignored.
    emit presenter.linesChanged(500, 900);
    QCoreApplication::processEvents();
    QCOMPARE(editor.contentHeight(), plain);
    QVERIFY(heading > plain);
}

void TestEditorView::joinedLinesShowTogether()
{
    using Look = kode::sdk::LineLook;
    QQuickWindow window;
    kode::EditorView editor;
    editor.setParentItem(window.contentItem());
    editor.setSize({400.0, 300.0});
    window.resize(400, 300);
    window.show();
    editor.setText(QStringLiteral("a\nfence\nx\ny\nend\nb"));
    StandInPresenter presenter;
    // Lines 1–4 one block: 1–3 collapsed, 2–4 joined to the line above.
    presenter.blocks = {
        {1, Look::Collapsed},
        {2, Look::Collapsed | Look::Joined},
        {3, Look::Collapsed | Look::Joined},
        {4, Look::Joined}
    };
    editor.setPresenter(&presenter);
    editor.setPresenting(true);
    editor.setCursorPosition(0);
    QTRY_VERIFY(!presenter.asked.isEmpty());
    QVERIFY(!window.grabWindow().isNull());
    const qreal collapsed{editor.contentHeight()};

    // The caret on the block's last line: all of it shows.
    editor.setCursorPosition(editor.text().indexOf(QStringLiteral("end")));
    QVERIFY(!window.grabWindow().isNull());
    QTRY_VERIFY(editor.contentHeight() > collapsed);
    const qreal shown{editor.contentHeight()};

    // On its first line too; off it, collapsed again.
    editor.setCursorPosition(editor.text().indexOf(QStringLiteral("fence")));
    QVERIFY(!window.grabWindow().isNull());
    QCOMPARE(editor.contentHeight(), shown);
    editor.setCursorPosition(editor.text().size());
    QVERIFY(!window.grabWindow().isNull());
    QTRY_COMPARE(editor.contentHeight(), collapsed);
}

void TestEditorView::staleLookIsLeftOut()
{
    using Look = kode::sdk::LineLook;
    QQuickWindow window;
    kode::EditorView editor;
    editor.setParentItem(window.contentItem());
    editor.setSize({400.0, 300.0});
    window.resize(400, 300);
    window.show();
    editor.setText(QStringLiteral("a\n- item\nb"));
    StandInPresenter presenter;
    // A bullet of the line before an edit took most of it: past its text.
    presenter.marks.insert(1, {{.kind = Look::Mark::Bullet, .start = 40, .length = 1}});
    presenter.marks.insert(2, {{.kind = Look::Mark::Task, .start = 0, .length = 3}});
    editor.setPresenter(&presenter);
    editor.setPresenting(true);
    editor.setCursorPosition(0);
    QTRY_VERIFY(!presenter.asked.isEmpty());
    QVERIFY(!window.grabWindow().isNull());
}

void TestEditorView::decorationsFollowEdits()
{
    kode::TextDocument document;
    document.setText(QStringLiteral("a\nb\nc\nd\ne"));
    kode::Decorations &decorations{document.decorations()};
    decorations.setLabels(
        {{.key = QStringLiteral("one"), .annotation = QStringLiteral("Ann • one"), .column = QStringLiteral("Ann")},
         {.key = QStringLiteral("edited"), .annotation = QStringLiteral("You • Uncommitted changes")}},
        {0, 0, 0, 0, 0},
        1,
        nullptr
    );
    decorations.setMarks({0U, quint8{kode::Decorations::Changed}, 0U, quint8{kode::Decorations::Added}, 0U}, nullptr);
    decorations.setBands({{.first = 3, .count = 2, .color = QColor{Qt::yellow}}});

    // A line typed after "b": b edited, x new, the rest one line down.
    document.replace(3, 0, QStringLiteral("\nx"), false, {});
    QCOMPARE(decorations.label(0)->key, QStringLiteral("one"));
    QCOMPARE(decorations.label(1)->key, QStringLiteral("edited"));
    QCOMPARE(decorations.label(2)->key, QStringLiteral("edited"));
    QCOMPARE(decorations.label(3)->key, QStringLiteral("one"));
    QCOMPARE(decorations.mark(1), kode::Decorations::Changed);
    QCOMPARE(decorations.mark(2), 0U);
    QCOMPARE(decorations.mark(4), kode::Decorations::Added);
    QCOMPARE(decorations.bands().size(), 1);
    QCOMPARE(decorations.bands().front().first, 4);
    QCOMPARE(decorations.bands().front().count, 2);

    // "c" and its line removed: d joins line 3, edited.
    document.replace(document.buffer().lineStart(3), 2, {}, false, {});
    QCOMPARE(document.text(), QStringLiteral("a\nb\nx\nd\ne"));
    QCOMPARE(decorations.label(3)->key, QStringLiteral("edited"));
    QCOMPARE(decorations.label(4)->key, QStringLiteral("one"));
    QCOMPARE(decorations.bands().front().first, 3);
    QCOMPARE(decorations.bands().front().count, 2);

    // New text: nothing applies.
    QSignalSpy changed{&document, &kode::TextDocument::decorationsChanged};
    document.setText(QStringLiteral("other"));
    QCOMPARE(changed.count(), 1);
    QVERIFY(decorations.label(0) == nullptr);
    QCOMPARE(decorations.mark(0), 0U);
    QVERIFY(decorations.bands().isEmpty());
}

namespace
{

// The label at a row of `line` of `editor`, scanned across the view; empty: none.
QVariantMap labelOnLine(const kode::EditorView &editor, qreal y)
{
    for (qreal x{0.0}; x < editor.width(); x += 2.0) {
        if (const QVariantMap label{editor.labelAt(x, y)}; !label.isEmpty()) {
            return label;
        }
    }
    return {};
}

} // namespace

void TestEditorView::labelShowsAfterTheCaretsLineOnly()
{
    QQuickWindow window;
    kode::EditorView editor;
    editor.setParentItem(window.contentItem());
    editor.setSize({600.0, 300.0});
    window.resize(600, 300);
    window.show();
    editor.setText(QStringLiteral("one\ntwo\nthree"));
    kode::TextDocument &document{*editor.document()};
    document.decorations().setLabels(
        {{.key = QStringLiteral("c1"), .annotation = QStringLiteral("Ann, 2 days ago • First"), .column = {}}},
        {0, 0, 0},
        -1,
        nullptr
    );
    emit document.decorationsChanged();
    editor.setCursorPosition(document.buffer().lineStart(2));
    QTRY_VERIFY(editor.cursorRectangle().isValid());
    const qreal third{editor.cursorRectangle().center().y()};
    editor.setCursorPosition(0);
    QTRY_VERIFY(editor.cursorRectangle().center().y() < third);
    const qreal first{editor.cursorRectangle().center().y()};

    // After the caret's line, not the others.
    QTRY_VERIFY(!labelOnLine(editor, first).isEmpty());
    const QVariantMap label{labelOnLine(editor, first)};
    QCOMPARE(label.value(QStringLiteral("line")).toInt(), 0);
    QCOMPARE(label.value(QStringLiteral("key")).toString(), QStringLiteral("c1"));
    QVERIFY(labelOnLine(editor, third).isEmpty());

    // It follows the caret.
    editor.setCursorPosition(document.buffer().lineStart(2));
    QTRY_VERIFY(!labelOnLine(editor, third).isEmpty());
    QVERIFY(labelOnLine(editor, first).isEmpty());

    // Not with a selection.
    editor.select(0, 5);
    QTRY_VERIFY(labelOnLine(editor, third).isEmpty());
    QVERIFY(labelOnLine(editor, first).isEmpty());
}

void TestEditorView::marksAreClicked()
{
    QQuickWindow window;
    kode::EditorView editor;
    editor.setParentItem(window.contentItem());
    editor.setSize({600.0, 300.0});
    window.resize(600, 300);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    editor.setText(QStringLiteral("one\ntwo\nthree"));
    kode::TextDocument &document{*editor.document()};
    QObject tip;
    document.decorations().setMarks({0U, quint8{kode::Decorations::Changed}, 0U}, &tip);
    emit document.decorationsChanged();
    editor.setCursorPosition(document.buffer().lineStart(1));
    QTRY_VERIFY(editor.cursorRectangle().isValid());
    const qreal y{editor.cursorRectangle().center().y()};
    // On the gutter's edge, before the text, once laid out.
    const auto markX{[&editor, y] {
        qreal x{0.0};
        while (x < editor.gutterWidth() && editor.markAt(x, y).isEmpty()) {
            x += 1.0;
        }
        return x;
    }};
    QTRY_VERIFY(markX() < editor.gutterWidth());
    const qreal x{markX()};
    QVERIFY(x > editor.gutterWidth() / 2.0);
    QCOMPARE(editor.markAt(x, y).value(QStringLiteral("line")).toInt(), 1);
    QVERIFY(editor.markAt(x, editor.cursorRectangle().top() - editor.cursorRectangle().height()).isEmpty());
    QSignalSpy activated{&editor, &kode::EditorView::markActivated};
    QTest::mouseClick(&window, Qt::LeftButton, {}, QPoint{qRound(x + 1.0), qRound(y)});
    QTRY_COMPARE(activated.count(), 1);
    QCOMPARE(activated.front().front().toInt(), 1);
}

void TestEditorView::goesToChanges()
{
    kode::EditorView editor;
    editor.setText(QStringLiteral("a\nb\nc\nd\ne\nf"));
    QVERIFY(!editor.goToChange(true));
    kode::TextDocument &document{*editor.document()};
    const auto line{[&editor, &document] { return document.buffer().lineAt(editor.cursorPosition()); }};
    // Runs: line 1, lines 3-4.
    document.decorations().setMarks(
        {0U, quint8{kode::Decorations::Changed}, 0U, quint8{kode::Decorations::Added}, quint8{kode::Decorations::Added}
        },
        nullptr
    );
    QVERIFY(editor.goToChange(true));
    QCOMPARE(line(), 1);
    QVERIFY(editor.goToChange(true));
    QCOMPARE(line(), 3);
    // Round the end.
    QVERIFY(editor.goToChange(true));
    QCOMPARE(line(), 1);
    QVERIFY(editor.goToChange(false));
    QCOMPARE(line(), 3);
    QVERIFY(editor.goToChange(false));
    QCOMPARE(line(), 1);
}

void TestEditorView::labelColumnWidensTheGutter()
{
    QQuickWindow window;
    kode::EditorView editor;
    editor.setParentItem(window.contentItem());
    editor.setSize({600.0, 300.0});
    window.resize(600, 300);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    editor.setText(QStringLiteral("one\ntwo\nthree"));
    const qreal plain{editor.gutterWidth()};
    kode::TextDocument &document{*editor.document()};
    document.decorations().setLabels(
        {{.key = QStringLiteral("c1"), .annotation = {}, .column = QStringLiteral("Ann 2024-01-02")},
         {.key = QStringLiteral("c2"), .annotation = {}, .column = QStringLiteral("Bob")}},
        {0, 1, 1},
        -1,
        nullptr
    );
    document.decorations().setColumnShown(true);
    QSignalSpy sized{&editor, &kode::EditorView::contentSizeChanged};
    emit document.decorationsChanged();
    QVERIFY(!sized.isEmpty());
    QVERIFY(editor.gutterWidth() > plain + 14.0);

    // A label in the column, by its row.
    QTRY_VERIFY(editor.cursorRectangle().isValid());
    const qreal first{editor.cursorRectangle().y()};
    editor.setCursorPosition(document.buffer().lineStart(1));
    QTRY_VERIFY(editor.cursorRectangle().y() > first);
    QTRY_VERIFY(!editor.labelAt(4.0, editor.cursorRectangle().center().y()).isEmpty());
    const QVariantMap label{editor.labelAt(4.0, editor.cursorRectangle().center().y())};
    QCOMPARE(label.value(QStringLiteral("line")).toInt(), 1);
    QCOMPARE(label.value(QStringLiteral("key")).toString(), QStringLiteral("c2"));
    QSignalSpy activated{&editor, &kode::EditorView::labelActivated};
    QTest::mouseClick(&window, Qt::LeftButton, {}, QPoint{4, qRound(editor.cursorRectangle().center().y())});
    QTRY_COMPARE(activated.count(), 1);
    QCOMPARE(activated.front().front().toInt(), 1);

    // Hidden again.
    document.decorations().setColumnShown(false);
    emit document.decorationsChanged();
    QCOMPARE(editor.gutterWidth(), plain);
    QVERIFY(editor.labelAt(4.0, editor.cursorRectangle().center().y()).isEmpty());
}
