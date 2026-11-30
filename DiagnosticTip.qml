pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.impl
import QtQuick.Window

import Rask.Platform

// A problem's message where the pointer rests on it, as Qt Creator's: unlike
// a help tag it stays while the pointer moves onto it, so its text can be
// selected or copied (the button) to look it up elsewhere.
Item {
    id: tip

    // The message under the pointer; empty: none.
    property string message
    // Its linter and check ("clang-tidy: readability-…"), and the check's page.
    property string check
    property string link
    // Where the problem starts, and whether the server has a fix for it.
    property int position
    property bool fixable

    // Fix: the quick fixes at `position` (a native menu: the tip goes first).
    signal fixRequested(int position)
    // Where the pointer is, in global coordinates, for placing it.
    property point point
    // Problems under the pointer: leaving one may come after entering the next.
    property int hovered: 0
    // Just copied: a checkmark for a moment.
    property bool copied: false

    readonly property bool dark: Application.styleHints.colorScheme === Qt.ColorScheme.Dark

    // The pointer rests on `problem` (a diagnostic area) at `globalPoint`.
    function enter(problem: var, globalPoint: point) {
        tip.message = problem.message;
        tip.check = [problem.source, problem.code].filter(part => part !== "").join(": ");
        tip.link = problem.link;
        tip.position = problem.position;
        tip.fixable = problem.fixable;
        tip.point = globalPoint;
        tip.hovered += 1;
        hideTimer.stop();
        if (window.visible)
            tip.place();
        else
            showTimer.restart();
    }

    // The pointer left it (or pressed): gone unless it reaches the tip in time.
    function leave() {
        tip.hovered = Math.max(0, tip.hovered - 1);
        if (tip.hovered > 0)
            return;
        showTimer.stop();
        hideTimer.restart();
    }

    function hide() {
        tip.hovered = 0;
        showTimer.stop();
        hideTimer.stop();
        window.visible = false;
    }

    function place() {
        window.x = tip.point.x;
        window.y = tip.point.y + 20;
    }

    // A flat icon button, as the bars' (with its name as a help tag).
    component TipButton: Rectangle {
        id: button

        required property string icon
        required property string label

        signal tapped

        width: 22
        height: 20
        radius: 5
        color: hover.hovered ? Qt.alpha(SystemColors.label, tap.pressed ? 0.16 : 0.08) : "transparent"

        Accessible.role: Accessible.Button
        Accessible.name: button.label

        IconImage {
            anchors.centerIn: parent
            name: button.icon
            sourceSize.width: 12
            sourceSize.height: 12
            color: SystemColors.label
            opacity: hover.hovered ? 1 : 0.7
        }

        HoverHandler {
            id: hover
        }

        TapHandler {
            id: tap

            onTapped: button.tapped()
        }
    }

    Timer {
        id: showTimer

        // As the help tags of the problems before.
        interval: 500
        onTriggered: {
            if (tip.message === "")
                return;
            tip.copied = false;
            tip.place();
            window.visible = true;
        }
    }

    Timer {
        id: hideTimer

        // Time to cross the gap between the problem and the tip.
        interval: 300
        onTriggered: {
            if (!tipHover.hovered && tip.hovered === 0)
                window.visible = false;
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

        HoverHandler {
            id: tipHover

            onHoveredChanged: {
                if (!hovered)
                    hideTimer.restart();
            }
        }

        Rectangle {
            id: bubble

            width: Math.max(messageText.width, checkLabel.visible ? checkLabel.implicitWidth : 0) + buttons.width + 22
            height: Math.max(messageText.implicitHeight + (checkLabel.visible ? checkLabel.implicitHeight + 3 : 0), buttons.height) + 10
            radius: 6
            color: tip.dark ? "#2c2c2e" : "#f6f6f6"
            border.width: 1
            border.color: tip.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.12)

            TextEdit {
                id: messageText

                x: 8
                y: 5
                width: Math.min(implicitWidth, 560)
                text: tip.message
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                readOnly: true
                selectByMouse: true
                font.pixelSize: 11
                color: tip.dark ? Qt.rgba(1, 1, 1, 0.9) : Qt.rgba(0, 0, 0, 0.85)
                selectionColor: Qt.alpha(SystemColors.controlAccent, 0.4)
                selectedTextColor: color
            }

            // The check, a link to its page where the server gives one.
            Text {
                id: checkLabel

                x: 8
                y: messageText.y + messageText.implicitHeight + 3
                visible: tip.check !== ""
                text: tip.check
                font.pixelSize: 11
                font.underline: tip.link !== "" && checkHover.hovered
                color: tip.link !== "" ? SystemColors.controlAccent : (tip.dark ? Qt.rgba(1, 1, 1, 0.55) : Qt.rgba(0, 0, 0, 0.5))

                HoverHandler {
                    id: checkHover

                    enabled: tip.link !== ""
                    cursorShape: Qt.PointingHandCursor
                }

                TapHandler {
                    enabled: tip.link !== ""
                    onTapped: Qt.openUrlExternally(tip.link)
                }
            }

            // What the Copy button copies: the message and its check.
            TextEdit {
                id: copiedText

                visible: false
                text: tip.check === "" ? tip.message : tip.message + "\n" + tip.check
            }

            Row {
                id: buttons

                anchors.right: parent.right
                anchors.rightMargin: 5
                y: 4
                spacing: 2

                // The server's fixes for it, as ⌥↩ shows them.
                TipButton {
                    visible: tip.fixable
                    icon: "wrench.and.screwdriver"
                    label: qsTr("Fix")
                    onTapped: {
                        const position = tip.position;
                        tip.hide();
                        tip.fixRequested(position);
                    }
                }

                // Copies the whole message (a selection in it copies with ⌘C as usual).
                TipButton {
                    icon: tip.copied ? "checkmark" : "doc.on.doc"
                    label: qsTr("Copy")
                    onTapped: {
                        copiedText.selectAll();
                        copiedText.copy();
                        tip.copied = true;
                        copiedTimer.restart();
                    }
                }
            }

            Timer {
                id: copiedTimer

                interval: 1500
                onTriggered: tip.copied = false
            }
        }
    }
}
