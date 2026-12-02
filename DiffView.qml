pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rask.Controls
import Rask.Platform

// A comparison's two sides (docs/GIT.md, "Diffs"): read-only editors side by
// side, each line facing the same line of the other, scrolled together, or
// one inline (`Preferences.unifiedDiff`, the bar's button);
// Navigate > Next/Previous Change (⌥F5, ⌥⇧F5) and the bar's arrows go from
// change to change.
Item {
    id: root

    required property Comparison comparison
    // Behind the text, as the editor's.
    property color backgroundColor: "transparent"

    readonly property bool unified: Preferences.unifiedDiff

    function goToChange(forward: bool) {
        const side = root.unified ? single : (before.editor.activeFocus ? before : after);
        const line = root.comparison.changeFrom(side.editor.cursorLine, forward);
        if (line < 0)
            return;
        if (root.unified) {
            single.editor.jumpTo(line, 0);
            return;
        }
        before.editor.jumpTo(line, 0);
        after.editor.jumpTo(line, 0);
    }

    function focusEditor() {
        (root.unified ? single : after).editor.forceActiveFocus();
    }

    Binding {
        target: root.comparison
        property: "unified"
        value: root.unified
    }

    // Each side's title, the count of changes and the arrows.
    Rectangle {
        id: header

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 26
        color: Qt.alpha(SystemColors.text, 0.03)

        Label {
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.right: divider.left
            anchors.verticalCenter: parent.verticalCenter
            visible: !root.unified
            text: root.comparison.titles[0] ?? ""
            elide: Text.ElideRight
            font.pixelSize: 11
            font.weight: Font.DemiBold
            color: SystemColors.secondaryLabel
        }

        RowLayout {
            anchors.left: root.unified ? parent.left : divider.right
            anchors.leftMargin: 10
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Label {
                Layout.fillWidth: true
                text: root.unified ? `${root.comparison.titles[0] ?? ""} → ${root.comparison.titles[1] ?? ""}` : (root.comparison.titles[1] ?? "")
                elide: Text.ElideRight
                font.pixelSize: 11
                font.weight: Font.DemiBold
                color: SystemColors.secondaryLabel
            }
            Label {
                visible: root.comparison.ready
                text: root.comparison.changeCount === 0 ? qsTr("No changes") : root.comparison.changeCount === 1 ? qsTr("1 change") : qsTr("%1 changes").arg(root.comparison.changeCount)
                font.pixelSize: 11
                color: SystemColors.tertiaryLabel
            }
            BarButton {
                implicitWidth: 22
                implicitHeight: 20
                enabled: root.comparison.changeCount > 0
                icon.name: "chevron.up"
                icon.width: 11
                icon.height: 11
                toolTip: qsTr("Previous Change (⌥⇧F5)")
                onClicked: root.goToChange(false)
            }
            BarButton {
                implicitWidth: 22
                implicitHeight: 20
                enabled: root.comparison.changeCount > 0
                icon.name: "chevron.down"
                icon.width: 11
                icon.height: 11
                toolTip: qsTr("Next Change (⌥F5)")
                onClicked: root.goToChange(true)
            }
            BarButton {
                implicitWidth: 22
                implicitHeight: 20
                icon.name: root.unified ? "rectangle.split.2x1" : "rectangle.split.1x2"
                icon.width: 12
                icon.height: 12
                toolTip: root.unified ? qsTr("Side by Side") : qsTr("Inline")
                onClicked: Preferences.unifiedDiff = !root.unified
            }
        }

        Rectangle {
            id: divider

            x: Math.round(parent.width / 2)
            visible: !root.unified
            width: 1
            height: parent.height
            color: Qt.alpha(SystemColors.label, 0.1)
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Qt.alpha(SystemColors.label, 0.1)
        }
    }

    component Side: TextEditor {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: Math.round(root.width / 2)
        backgroundColor: root.backgroundColor
        // Lines face lines: no wrapping.
        editor.wrap: false
        editor.syntaxTheme: Syntaxes.themeName(Preferences.theme, Appearance.dark)
        editor.showInvisibles: Preferences.showInvisibles
        editor.showIndentGuides: Preferences.showIndentGuides
        editor.font: Preferences.font
        editor.accentColor: SystemColors.controlAccent
        editor.codeColor: Qt.alpha(SystemColors.text, 0.06)
    }

    Side {
        id: before

        anchors.left: parent.left
        visible: !root.unified
        editor.document: root.comparison.before
        onContentYChanged: after.contentY = before.contentY
    }

    Side {
        id: after

        anchors.right: parent.right
        width: root.width - before.width - 1
        visible: !root.unified
        editor.document: root.comparison.after
        onContentYChanged: before.contentY = after.contentY
    }

    Rectangle {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        x: before.width
        width: 1
        visible: !root.unified
        color: Qt.alpha(SystemColors.label, 0.1)
    }

    Side {
        id: single

        anchors.left: parent.left
        width: root.width
        visible: root.unified
        editor.document: root.comparison.unifiedText
    }
}
