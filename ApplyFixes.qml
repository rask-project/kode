pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

import Rask.Controls
import Rask.Platform

import Kode

// The panel's Apply Fixes (Edit > Apply Fixes…, ⌥⇧↩): the document's
// problems that have a fix, by check, each chosen or not; Apply makes them at
// once (one undo step). Its Project scope (Edit > Analyze Project): every
// file's findings by the project's linters, those with a fix chosen and made
// across files. A click on a finding shows its place.
Item {
    id: root

    // The window's: what was chosen stays while the panel is made again.
    required property Fixes fixes
    property Document document: null
    // The window's folder: the project analyzed.
    property url folder
    readonly property Linters linters: OpenDocuments.linters
    readonly property bool analyzed: linters.folder.toString() === folder.toString()

    // At the bottom, wide and short: the controls beside the list, not above it.
    property bool horizontal: false

    signal placeChosen(url file, int line, int column, int position)

    GridLayout {
        anchors.fill: parent
        anchors.margins: 12
        anchors.topMargin: 0
        columns: root.horizontal ? 2 : 1
        columnSpacing: 16
        rowSpacing: 10

        ColumnLayout {
            Layout.row: 0
            Layout.column: 0
            Layout.fillWidth: !root.horizontal
            Layout.preferredWidth: root.horizontal ? 300 : -1
            spacing: 10

            // The scope: this document's problems, or the project's analysis.
            SegmentedControl {
                visible: root.folder.toString() !== ""
                segments: [qsTr("This File"), qsTr("Project")]
                currentIndex: root.fixes.project ? 1 : 0
                onActivated: index => root.fixes.project = index === 1
            }

            Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                text: root.fixes.project ? decodeURIComponent(root.folder.toString().replace(/\/$/, "").split("/").pop()) : (root.document?.fileName ?? "")
                color: SystemColors.secondaryLabel
            }

            // The analysis: where it is, what it could not do; Analyze or Stop.
            Label {
                Layout.fillWidth: true
                visible: root.fixes.project
                wrapMode: Text.Wrap
                color: SystemColors.secondaryLabel
                text: {
                    const linters = root.linters;
                    const notes = linters.notes.join("\n");
                    if (linters.analyzing)
                        return linters.filesTotal === 0 ? qsTr("Listing the project's files…") : qsTr("Analyzing %1 of %2 files…").arg(linters.filesDone).arg(linters.filesTotal);
                    if (!root.analyzed)
                        return qsTr("Analyze the project to list the problems its linters find in every file (Settings > Linters).");
                    const done = linters.filesDone === 1 ? qsTr("1 file analyzed") : qsTr("%1 files analyzed").arg(linters.filesDone);
                    return notes === "" ? done : done + "\n" + notes;
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.fixes.project
                spacing: 8

                BusyIndicator {
                    visible: root.linters.analyzing
                    running: visible
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                }
                Item {
                    Layout.fillWidth: true
                }
                // Its findings dropped: memory back until the next analysis.
                Button {
                    visible: root.analyzed && !root.linters.analyzing
                    text: qsTr("Clear")
                    onClicked: root.linters.clear()
                }
                Button {
                    text: root.linters.analyzing ? qsTr("Stop") : qsTr("Analyze")
                    onClicked: root.linters.analyzing ? root.linters.stop() : root.linters.analyze(root.folder)
                }
            }
        }

        ColumnLayout {
            Layout.row: root.horizontal ? 0 : 1
            Layout.column: root.horizontal ? 1 : 0
            Layout.rowSpan: root.horizontal ? 2 : 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            // Every fix at once, as each group's box does for its own.
            CheckBox {
                Layout.leftMargin: 18
                visible: root.fixes.fixCount > 0
                text: qsTr("All Fixes")
                tristate: true
                checkable: false
                checkState: root.fixes.allChecked
                onClicked: root.fixes.setAllChecked(root.fixes.allChecked !== Qt.Checked)
            }

            ListView {
                id: list

                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: root.fixes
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
                    required property bool collapsed

                    width: ListView.view.width
                    height: row.isGroup ? 26 : 36

                    // A group's disclosure, as a list's in the Finder: its fixes shown or hidden.
                    IconImage {
                        x: 2
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.isGroup
                        name: "chevron.right"
                        sourceSize.width: 10
                        sourceSize.height: 10
                        rotation: row.collapsed ? 0 : 90
                        color: SystemColors.secondaryLabel

                        Behavior on rotation {
                            NumberAnimation {
                                duration: 120
                            }
                        }
                        TapHandler {
                            margin: 6
                            onTapped: root.fixes.toggleCollapsed(row.index)
                        }
                    }

                    CheckBox {
                        id: box

                        x: row.isGroup ? 18 : 40
                        anchors.verticalCenter: parent.verticalCenter
                        // A finding without a fix: listed, not chosen.
                        opacity: row.fixable ? 1 : 0
                        enabled: row.fixable
                        tristate: row.isGroup
                        // The model keeps the state: a click asks it.
                        checkable: false
                        checkState: row.checked
                        onClicked: root.fixes.toggle(row.index)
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

                        // The name too shows or hides the group's fixes.
                        TapHandler {
                            onTapped: root.fixes.toggleCollapsed(row.index)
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
        }

        ColumnLayout {
            Layout.row: root.horizontal ? 1 : 2
            Layout.column: 0
            Layout.fillWidth: !root.horizontal
            Layout.preferredWidth: root.horizontal ? 300 : -1
            // At the bottom: under the controls, at the panel's foot.
            Layout.fillHeight: root.horizontal
            spacing: 10

            Item {
                visible: root.horizontal
                Layout.fillHeight: true
            }
            // Asking, none, or how many and how many must wait.
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: SystemColors.secondaryLabel
                visible: text !== ""
                text: {
                    if (root.fixes.loading)
                        return qsTr("Asking the language server for fixes…");
                    const left = root.fixes.leftOut === 0 ? "" : qsTr(" · %1 left: their files changed since the analysis").arg(root.fixes.leftOut);
                    if (root.fixes.project && root.fixes.fixCount === 0)
                        return root.fixes.rowCount() === 0 ? left : qsTr("None of these problems has a fix.") + left;
                    if (root.fixes.fixCount === 0)
                        return qsTr("No fixes for this document's problems.");
                    const chosen = root.fixes.selectedCount === 1 ? qsTr("1 fix chosen") : qsTr("%1 fixes chosen").arg(root.fixes.selectedCount);
                    if (root.fixes.overlapping === 0)
                        return chosen + left;
                    return qsTr("%1 · %2 overlap others and wait for the next pass").arg(chosen).arg(root.fixes.overlapping) + left;
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Button {
                    visible: list.count > 0
                    text: root.fixes.allCollapsed ? qsTr("Expand All") : qsTr("Collapse All")
                    onClicked: root.fixes.setAllCollapsed(!root.fixes.allCollapsed)
                }
                Item {
                    Layout.fillWidth: true
                }
                Button {
                    readonly property int made: root.fixes.selectedCount - root.fixes.overlapping

                    enabled: made > 0
                    highlighted: true
                    text: made === 1 ? qsTr("Apply 1 Fix") : qsTr("Apply %1 Fixes").arg(made)
                    onClicked: root.fixes.apply()
                }
            }
        }
    }
}
