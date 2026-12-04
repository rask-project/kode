pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window

// A plugin's tip over one of a document's labels (git's blame: the commit),
// as the problems' tip: where the pointer rests on the label (500 ms), or at
// once on a click; it stays while the pointer is on the label or on it
// (300 ms to cross the gap). Its content is the plugin's component
// (`view`'s `labelTip()`), made with the label's `line` and `key` and gone
// when it hides.
Item {
    id: tip

    // The label under the pointer (its line and key, EditorView.labelAt()),
    // and where the pointer is (global).
    property int line: -1
    property string key
    property point point
    // A clicked mark's tip (view.markTip()), not a label's.
    property bool mark: false
    required property EditorView view

    readonly property bool dark: Application.styleHints.colorScheme === Qt.ColorScheme.Dark
    // When its window last changed size: its hover is lost then, the pointer not moving (Date.now()).
    property double resizedAt: 0

    // The pointer rests on a label.
    function enter(line: int, key: string, globalPoint: point) {
        if (window.visible && line === tip.line && key === tip.key) {
            hideTimer.stop();
            return;
        }
        tip.line = line;
        tip.key = key;
        tip.mark = false;
        tip.point = globalPoint;
        hideTimer.stop();
        if (window.visible)
            tip.show();
        else
            showTimer.restart();
    }

    // Shown at once (a click on a label, or on a mark).
    function showNow(line: int, key: string, globalPoint: point, mark: bool) {
        tip.line = line;
        tip.key = key;
        tip.mark = mark;
        tip.point = globalPoint;
        tip.show();
    }

    // The pointer is still on what it shows.
    function stay() {
        hideTimer.stop();
    }

    function leave() {
        showTimer.stop();
        if (window.visible)
            hideTimer.restart();
    }

    function hide() {
        showTimer.stop();
        hideTimer.stop();
        window.visible = false;
        holder.made?.destroy();
        holder.made = null;
        tip.mark = false;
    }

    function show() {
        holder.made?.destroy();
        holder.made = (tip.mark ? tip.view.markTip() : tip.view.labelTip())?.createObject(holder, {
            line: tip.line,
            key: tip.key
        }) ?? null;
        if (holder.made === null) {
            tip.hide();
            return;
        }
        window.x = tip.point.x;
        window.y = tip.point.y + 16;
        window.visible = true;
    }

    Timer {
        id: showTimer

        interval: 500
        onTriggered: tip.show()
    }

    Timer {
        id: hideTimer

        interval: 300
        onTriggered: {
            // A resize under a still pointer is no leaving.
            if (!tipHover.hovered && Date.now() - tip.resizedAt > hideTimer.interval + 100)
                tip.hide();
        }
    }

    // Takes the pointer (not the focus: typing stays in the editor).
    Window {
        id: window

        transientParent: tip.Window.window
        flags: Qt.ToolTip | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
        color: "transparent"
        width: bubble.width
        height: bubble.height
        visible: false
        onWidthChanged: tip.resizedAt = Date.now()
        onHeightChanged: tip.resizedAt = Date.now()

        HoverHandler {
            id: tipHover

            onHoveredChanged: {
                if (!hovered)
                    hideTimer.restart();
            }
        }

        Rectangle {
            id: bubble

            width: Math.min(holder.childrenRect.width, 640) + 20
            height: Math.min(holder.childrenRect.height, 480) + 16
            radius: 6
            color: tip.dark ? "#2c2c2e" : "#f6f6f6"
            border.width: 1
            border.color: tip.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.12)

            Item {
                id: holder

                property QtObject made: null

                x: 10
                y: 8
                width: bubble.width - 20
                height: bubble.height - 16
                clip: true
            }
        }
    }
}
