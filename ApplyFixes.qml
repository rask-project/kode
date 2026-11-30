pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

import Rask.Controls
import Rask.Platform

import Kode

// Edit > Apply Fixes… (⌥⇧↩): the document's problems that have a fix, by
// check, each chosen or not; Apply makes them at once (one undo step). A
// click on a fix shows its place.
Popup {
    id: root

    property Document document: null
    // What it blurs: the window's content.
    property Item behind: null

    signal placeChosen(int position)

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round(parent.height * 0.12)
    // As wide as the window allows up to a limit; as tall as its fixes up to 70% of the window.
    width: Math.min(900, parent.width - 80)
    padding: 20
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape

    // As ⌘K's: over a blur of the window's content, rounded, a hairline around.
    background: Item {
        ShaderEffectSource {
            id: captured

            anchors.fill: parent
            // Only while shown: a window destroyed with its content still captured crashes in Qt.
            sourceItem: root.visible ? root.behind : null
            sourceRect: Qt.rect(root.x, root.y, root.width, root.height)
            visible: false
        }

        Rectangle {
            id: corners

            anchors.fill: parent
            radius: 12
            visible: false
            layer.enabled: true
        }

        // Opaque under the blur: the editor's own background may be transparent.
        Rectangle {
            anchors.fill: parent
            radius: 12
            color: Appearance.dark ? "#1e1e1e" : "#ececec"
        }

        MultiEffect {
            anchors.fill: parent
            source: captured
            blurEnabled: true
            blur: 1.0
            blurMax: 64
            maskEnabled: true
            maskSource: corners
        }

        Rectangle {
            anchors.fill: parent
            radius: 12
            color: Qt.alpha(Appearance.dark ? "#1f1f1f" : "#f5f5f5", 0.55)
            border.width: 1
            border.color: Qt.alpha(SystemColors.label, 0.15)
        }
    }

    Fixes {
        id: fixes

        document: root.document
        servers: OpenDocuments.languageServers
        active: root.visible
    }

    contentItem: ColumnLayout {
        spacing: 12

        Keys.onReturnPressed: applyButton.clicked()
        Keys.onEnterPressed: applyButton.clicked()

        RowLayout {
            Layout.fillWidth: true

            Label {
                Layout.fillWidth: true
                text: qsTr("Apply Fixes")
                font.bold: true
                color: SystemColors.label
            }
            Label {
                text: root.document?.fileName ?? ""
                color: SystemColors.secondaryLabel
            }
        }

        ListView {
            id: list

            Layout.fillWidth: true
            // Its fixes' height, up to what leaves the header and buttons in 70% of the window.
            Layout.preferredHeight: Math.min(contentHeight, Math.max(120, root.parent.height * 0.7 - 150))
            clip: true
            model: fixes
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: OverlayScrollBar {}

            delegate: Item {
                id: row

                required property int index
                required property bool isGroup
                required property string title
                required property string source
                required property int count
                required property int checked
                required property int line
                required property string before
                required property string after
                required property int position

                width: ListView.view.width
                height: row.isGroup ? 26 : 36

                CheckBox {
                    id: box

                    x: row.isGroup ? 0 : 22
                    anchors.verticalCenter: parent.verticalCenter
                    tristate: row.isGroup
                    // The model keeps the state: a click asks it.
                    checkable: false
                    checkState: row.checked
                    onClicked: fixes.toggle(row.index)
                    Accessible.name: row.title
                }

                // A check: its name, linter and count.
                RowLayout {
                    visible: row.isGroup
                    anchors.left: box.right
                    anchors.leftMargin: 4
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter

                    Label {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: row.source !== "" && row.source !== row.title ? qsTr("%1 (%2)").arg(row.title).arg(row.source) : row.title
                        color: SystemColors.label
                    }
                    Label {
                        text: row.count
                        color: SystemColors.secondaryLabel
                    }
                }

                // A fix: its line, the problem, and what it makes of the line; a click shows the place.
                Column {
                    visible: !row.isGroup
                    anchors.left: box.right
                    anchors.leftMargin: 4
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter

                    Label {
                        width: parent.width
                        elide: Text.ElideRight
                        text: qsTr("Line %1: %2").arg(row.line + 1).arg(row.title)
                        color: placeHover.hovered ? SystemColors.label : SystemColors.secondaryLabel
                        font.pixelSize: 11
                    }
                    Label {
                        width: parent.width
                        visible: row.before !== row.after
                        elide: Text.ElideRight
                        text: qsTr("%1  →  %2").arg(row.before).arg(row.after)
                        color: SystemColors.secondaryLabel
                        font.family: Preferences.fontFamily
                        font.pixelSize: 11
                    }

                    HoverHandler {
                        id: placeHover

                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        onTapped: root.placeChosen(row.position)
                    }
                }
            }
        }

        // Asking, none, or how many and how many must wait.
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: SystemColors.secondaryLabel
            text: {
                if (fixes.loading)
                    return qsTr("Asking the language server for fixes…");
                if (fixes.fixCount === 0)
                    return qsTr("No fixes for this document's problems.");
                const chosen = fixes.selectedCount === 1 ? qsTr("1 fix chosen") : qsTr("%1 fixes chosen").arg(fixes.selectedCount);
                if (fixes.overlapping === 0)
                    return chosen;
                return qsTr("%1 · %2 overlap others and wait for the next pass").arg(chosen).arg(fixes.overlapping);
            }
        }

        // As macOS orders them: Cancel, then the default button last.
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }
            Button {
                text: qsTr("Cancel")
                onClicked: root.close()
            }
            Button {
                id: applyButton

                readonly property int made: fixes.selectedCount - fixes.overlapping

                enabled: made > 0
                highlighted: true
                text: made === 1 ? qsTr("Apply 1 Fix") : qsTr("Apply %1 Fixes").arg(made)
                onClicked: {
                    if (!enabled)
                        return;
                    fixes.apply();
                    root.close();
                }
            }
        }
    }
}
