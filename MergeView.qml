pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rask.Controls
import Rask.Dialogs
import Rask.Platform

// The merge editor (docs/GIT.md, "The merge editor"): incoming and current
// side by side over the result, as VS Code's; each conflict's Accept above it
// in either side (both: current first), its state tinted in the result;
// Next/Previous Conflict (⌥F5, ⌥⇧F5, the bar's arrows), Accept All, Show Base
// (with diff3's markers), Complete Merge (asked first while conflicts are left).
Item {
    id: root

    required property Merge merge
    property color backgroundColor: "transparent"
    property bool showBase: false

    // Complete Merge gave the result back: the split leaves the merge.
    signal finished

    function goToChange(forward: bool) {
        const conflict = root.merge.conflictFrom(result.editor.cursorLine, forward);
        if (conflict < 0)
            return;
        result.editor.jumpTo(root.merge.resultLine(conflict), 0);
        current.editor.jumpTo(root.merge.paneLine(conflict), 0);
        incoming.editor.jumpTo(root.merge.paneLine(conflict), 0);
        base.editor.jumpTo(root.merge.paneLine(conflict), 0);
    }

    function focusEditor() {
        result.editor.forceActiveFocus();
    }

    function complete() {
        if (root.merge.remaining > 0) {
            completeQuestion.open();
            return;
        }
        root.merge.complete();
        root.finished();
    }

    Component.onCompleted: Qt.callLater(() => root.goToChange(true))

    component Title: Rectangle {
        property alias text: label.text
        property color accent: SystemColors.secondaryLabel

        height: 24
        color: Qt.alpha(SystemColors.text, 0.03)

        Label {
            id: label

            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            font.pixelSize: 11
            font.weight: Font.DemiBold
            color: parent.accent
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Qt.alpha(SystemColors.label, 0.1)
        }
    }

    component Side: TextEditor {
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

    // The conflicts left, the arrows, Accept All, Show Base and Complete Merge.
    Rectangle {
        id: header

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 30
        color: Qt.alpha(SystemColors.text, 0.03)

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 6
            spacing: 4

            Label {
                Layout.fillWidth: true
                text: root.merge.count === 0 ? qsTr("No conflicts") : root.merge.remaining === 0 ? qsTr("No conflicts left") : root.merge.remaining === 1 ? qsTr("1 conflict remaining") : qsTr("%1 conflicts remaining").arg(root.merge.remaining)
                elide: Text.ElideRight
                font.pixelSize: 11
                font.weight: Font.DemiBold
                color: root.merge.remaining > 0 ? (Appearance.dark ? "#ff453a" : "#ff3b30") : SystemColors.secondaryLabel
            }
            BarButton {
                implicitWidth: 22
                implicitHeight: 20
                enabled: root.merge.count > 0
                icon.name: "chevron.up"
                icon.width: 11
                icon.height: 11
                toolTip: qsTr("Previous Conflict (⌥⇧F5)")
                onClicked: root.goToChange(false)
            }
            BarButton {
                implicitWidth: 22
                implicitHeight: 20
                enabled: root.merge.count > 0
                icon.name: "chevron.down"
                icon.width: 11
                icon.height: 11
                toolTip: qsTr("Next Conflict (⌥F5)")
                onClicked: root.goToChange(true)
            }
            BarButton {
                implicitWidth: 22
                implicitHeight: 20
                visible: root.merge.hasBase
                icon.name: "rectangle.split.3x1"
                icon.width: 13
                icon.height: 13
                toolTip: root.showBase ? qsTr("Hide Base") : qsTr("Show Base")
                onClicked: root.showBase = !root.showBase
            }
            Button {
                text: qsTr("Accept All")
                enabled: root.merge.count > 0
                onClicked: acceptAllMenu.popup()

                Menu {
                    id: acceptAllMenu

                    popupType: Popup.Native

                    MenuItem {
                        text: qsTr("Accept All Current")
                        onTriggered: root.merge.acceptAll(1)
                    }
                    MenuItem {
                        text: qsTr("Accept All Incoming")
                        onTriggered: root.merge.acceptAll(2)
                    }
                    MenuItem {
                        text: qsTr("Accept All Both")
                        onTriggered: root.merge.acceptAll(3)
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTr("Reset All")
                        onTriggered: root.merge.acceptAll(0)
                    }
                }
            }
            Button {
                text: qsTr("Complete Merge")
                highlighted: true
                onClicked: root.complete()
            }
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Qt.alpha(SystemColors.label, 0.1)
        }
    }

    SplitView {
        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        orientation: Qt.Vertical
        // A line between the sides and the result, grabbed a little around it.
        handle: Item {
            implicitHeight: 5

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: 1
                color: Qt.alpha(SystemColors.label, 0.15)
            }
        }

        // Incoming, base (on request) and current, lines facing lines, scrolled together.
        Item {
            id: sides

            readonly property int columns: root.showBase ? 3 : 2
            readonly property real columnWidth: (width - (columns - 1)) / columns

            SplitView.fillHeight: true
            SplitView.minimumHeight: 120

            Item {
                id: incomingColumn

                x: 0
                width: Math.round(sides.columnWidth)
                height: parent.height

                Title {
                    id: incomingTitle

                    width: parent.width
                    accent: "#388bfd"
                    text: qsTr("Incoming — %1").arg(root.merge.incomingName)
                }
                Side {
                    id: incoming

                    anchors.top: incomingTitle.bottom
                    anchors.bottom: parent.bottom
                    width: parent.width
                    editor.document: root.merge.incoming
                    onContentYChanged: {
                        current.contentY = incoming.contentY;
                        base.contentY = incoming.contentY;
                    }
                }
            }

            Item {
                id: baseColumn

                x: incomingColumn.width + 1
                width: root.showBase ? Math.round(sides.columnWidth) : 0
                height: parent.height
                visible: root.showBase

                Title {
                    id: baseTitle

                    width: parent.width
                    text: qsTr("Base")
                }
                Side {
                    id: base

                    anchors.top: baseTitle.bottom
                    anchors.bottom: parent.bottom
                    width: parent.width
                    editor.document: root.merge.base
                }
            }

            Item {
                id: currentColumn

                x: root.showBase ? baseColumn.x + baseColumn.width + 1 : incomingColumn.width + 1
                width: sides.width - x
                height: parent.height

                Title {
                    id: currentTitle

                    width: parent.width
                    accent: "#3fb950"
                    text: qsTr("Current — %1").arg(root.merge.currentName)
                }
                Side {
                    id: current

                    anchors.top: currentTitle.bottom
                    anchors.bottom: parent.bottom
                    width: parent.width
                    editor.document: root.merge.current
                    onContentYChanged: incoming.contentY = current.contentY
                }
            }

            Repeater {
                model: sides.columns - 1

                Rectangle {
                    required property int index

                    x: index === 0 ? incomingColumn.width : baseColumn.x + baseColumn.width
                    width: 1
                    height: sides.height
                    color: Qt.alpha(SystemColors.label, 0.1)
                }
            }
        }

        // The result, editable.
        Item {
            SplitView.preferredHeight: root.height * 0.45
            SplitView.minimumHeight: 120

            Title {
                id: resultTitle

                width: parent.width
                text: qsTr("Result")
            }
            Side {
                id: result

                anchors.top: resultTitle.bottom
                anchors.bottom: parent.bottom
                width: parent.width
                editor.document: root.merge.result
            }
        }
    }

    Alert {
        id: completeQuestion

        window: root.Window.window
        style: Alert.Warning
        text: root.merge.remaining === 1 ? qsTr("1 conflict is not resolved.") : qsTr("%1 conflicts are not resolved.").arg(root.merge.remaining)
        informativeText: qsTr("Their markers stay in the file.")
        buttons: [qsTr("Complete Merge"), qsTr("Cancel")]
        onFinished: button => {
            if (button !== 0)
                return;
            root.merge.complete();
            root.finished();
        }
    }
}
