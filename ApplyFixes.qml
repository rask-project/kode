pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

import Rask.Controls
import Rask.Platform

import Kode

// Edit > Apply Fixes… (⌥⇧↩): the document's problems that have a fix, by
// check, each chosen or not; Apply makes them at once (one undo step). Its
// Project scope (Edit > Analyze Project): every file's findings by the
// project's linters, those with a fix chosen and made across files. A click
// on a finding shows its place.
Popup {
    id: root

    property Document document: null
    // The window's folder: the project analyzed.
    property url folder
    // What it blurs: the window's content.
    property Item behind: null
    readonly property Linters linters: OpenDocuments.linters

    signal placeChosen(url file, int line, int column, int position)

    // Edit > Analyze Project: the Project scope, the analysis started.
    function analyze() {
        fixes.project = true;
        root.open();
        root.linters.analyze(root.folder);
    }

    // Apply Fixes…: the document's.
    function showDocument() {
        fixes.project = false;
        root.open();
    }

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
        linters: root.linters
        active: root.visible
    }

    contentItem: ColumnLayout {
        spacing: 12

        Keys.onReturnPressed: applyButton.clicked()
        Keys.onEnterPressed: applyButton.clicked()

        RowLayout {
            Layout.fillWidth: true

            spacing: 12

            Label {
                text: qsTr("Apply Fixes")
                font.bold: true
                color: SystemColors.label
            }

            // The scope: this document's problems, or the project's analysis.
            Row {
                ButtonGroup {
                    id: scopes
                }
                Button {
                    checkable: true
                    checked: !fixes.project
                    ButtonGroup.group: scopes
                    text: qsTr("This File")
                    onClicked: fixes.project = false
                }
                Button {
                    checkable: true
                    checked: fixes.project
                    enabled: root.folder.toString() !== ""
                    ButtonGroup.group: scopes
                    text: qsTr("Project")
                    onClicked: fixes.project = true
                }
            }

            Item {
                Layout.fillWidth: true
            }
            Label {
                elide: Text.ElideMiddle
                Layout.maximumWidth: 300
                text: fixes.project ? decodeURIComponent(root.folder.toString().replace(/\/$/, "").split("/").pop()) : (root.document?.fileName ?? "")
                color: SystemColors.secondaryLabel
            }
        }

        // The analysis: where it is, what it could not do; Analyze or Stop.
        RowLayout {
            Layout.fillWidth: true
            visible: fixes.project
            spacing: 8

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: SystemColors.secondaryLabel
                text: {
                    const linters = root.linters;
                    const notes = linters.notes.join("\n");
                    if (linters.analyzing)
                        return linters.filesTotal === 0 ? qsTr("Listing the project's files…") : qsTr("Analyzing %1 of %2 files…").arg(linters.filesDone).arg(linters.filesTotal);
                    if (linters.folder.toString() !== root.folder.toString())
                        return qsTr("Analyze the project to list the problems its linters find in every file (Settings > Linters).");
                    const done = linters.filesDone === 1 ? qsTr("1 file analyzed") : qsTr("%1 files analyzed").arg(linters.filesDone);
                    return notes === "" ? done : done + "\n" + notes;
                }
            }
            BusyIndicator {
                visible: root.linters.analyzing
                running: visible
                Layout.preferredWidth: 18
                Layout.preferredHeight: 18
            }
            Button {
                text: root.linters.analyzing ? qsTr("Stop") : qsTr("Analyze")
                onClicked: root.linters.analyzing ? root.linters.stop() : root.linters.analyze(root.folder)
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
                required property int column
                required property string file
                required property url fileUrl
                required property bool fixable

                width: ListView.view.width
                height: row.isGroup ? 26 : 36

                CheckBox {
                    id: box

                    x: row.isGroup ? 0 : 22
                    anchors.verticalCenter: parent.verticalCenter
                    // A finding without a fix: listed, not chosen.
                    opacity: row.fixable ? 1 : 0
                    enabled: row.fixable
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
                        text: row.file !== "" ? qsTr("%1:%2: %3").arg(row.file).arg(row.line + 1).arg(row.title) : qsTr("Line %1: %2").arg(row.line + 1).arg(row.title)
                        color: placeHover.hovered ? SystemColors.label : SystemColors.secondaryLabel
                        font.pixelSize: 11
                    }
                    Label {
                        width: parent.width
                        visible: row.fixable && row.before !== row.after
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
                        onTapped: root.placeChosen(row.fileUrl, row.line, row.column, row.position)
                    }
                }
            }
        }

        // Asking, none, or how many and how many must wait.
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: SystemColors.secondaryLabel
            visible: text !== ""
            text: {
                if (fixes.loading)
                    return qsTr("Asking the language server for fixes…");
                const left = fixes.leftOut === 0 ? "" : qsTr(" · %1 left: their files changed since the analysis").arg(fixes.leftOut);
                if (fixes.project && fixes.fixCount === 0)
                    return fixes.rowCount() === 0 ? left : qsTr("None of these problems has a fix.") + left;
                if (fixes.fixCount === 0)
                    return qsTr("No fixes for this document's problems.");
                const chosen = fixes.selectedCount === 1 ? qsTr("1 fix chosen") : qsTr("%1 fixes chosen").arg(fixes.selectedCount);
                if (fixes.overlapping === 0)
                    return chosen + left;
                return qsTr("%1 · %2 overlap others and wait for the next pass").arg(chosen).arg(fixes.overlapping) + left;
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
                    // The project's: what is left stays listed.
                    if (!fixes.project)
                        root.close();
                }
            }
        }
    }
}
