pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

import Rask.Controls
import Rask.Dialogs
import Rask.Platform

import Kode

// The Search panel page, as Xcode's Find navigator: find (and replace) in
// the window's folder, the options beside the field, the files to look in or
// leave out, the results by file (a click goes to a match, × drops it from
// Replace All; all expanded or collapsed). Also a language server's
// references (ProjectSearch.showReferences()), under their title. At the
// bottom (`horizontal`) the fields are beside the results.
Item {
    id: page

    required property ProjectSearch search
    property int fontSize: 13
    property int iconSize: 16
    property int rowHeight: 24
    property int indentation: 14
    property bool horizontal: false
    // New files arrive expanded until Collapse All.
    property bool autoExpand: true

    // What Replace All did, until the next search.
    property string replacedText

    signal placeChosen(url file, int line, int column)

    function counted(count: int, one: string, many: string): string {
        return (count === 1 ? one : many).arg(count);
    }

    // Focuses the find field with `text` (the editor's selection), selected; searched for at once.
    function focusFind(text: string) {
        findField.forceActiveFocus();
        if (text !== "") {
            findField.text = text;
            page.run();
        }
        findField.selectAll();
    }

    function run() {
        page.replacedText = "";
        page.autoExpand = true;
        page.search.pattern = findField.text;
        page.search.search();
    }

    Alert {
        id: replaceAlert

        window: page.Window.window
        style: Alert.Warning
        text: page.counted(page.search.matchCount, qsTr("Replace %1 match?"), qsTr("Replace %1 matches?"))
        informativeText: page.counted(page.search.fileCount, qsTr("In %1 file."), qsTr("In %1 files.")) + " " + qsTr("Only the matches listed are replaced. Open documents can be undone; the others are written now.")
        buttons: [qsTr("Replace All"), qsTr("Cancel")]
        onFinished: button => {
            if (button !== 0)
                return;
            const failed = page.search.replaceAll(replaceField.text);
            if (failed.length > 0) {
                failedAlert.informativeText = failed.join("\n");
                failedAlert.open();
            }
        }
    }

    Connections {
        target: page.search

        function onReplaced(count: int, files: int) {
            page.replacedText = page.counted(count, qsTr("%1 match replaced"), qsTr("%1 matches replaced")) + " " + page.counted(files, qsTr("in %1 file"), qsTr("in %1 files"));
        }

        // A host's file, written after Replace All answered.
        function onNotReplaced(files: list<string>) {
            failedAlert.informativeText = files.join("\n");
            failedAlert.open();
        }
    }

    Alert {
        id: failedAlert

        window: page.Window.window
        style: Alert.Critical
        text: qsTr("Some files changed since the search and were left as they are.")
    }

    ColumnLayout {
        id: form

        x: 10
        y: 10
        width: page.horizontal ? Math.min(420, page.width * 0.45) : page.width - 20
        spacing: 6

        // The fields in one column (one width), then the options, then Find All and Replace All (one width).
        GridLayout {
            Layout.fillWidth: true
            columns: 3
            columnSpacing: 6
            rowSpacing: 6

            FilledTextField {
                id: findField

                Layout.fillWidth: true
                placeholderText: qsTr("Find in Folder")
                Accessible.name: qsTr("Find in folder")
                Keys.onReturnPressed: page.run()
                Keys.onEnterPressed: page.run()
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 4

                BarButton {
                    icon.name: "textformat"
                    icon.width: 20
                    checkable: true
                    checked: page.search.caseSensitive
                    toolTip: qsTr("Match Case")
                    onToggled: page.search.caseSensitive = checked
                }
                BarButton {
                    icon.name: "textformat.abc.dottedunderline"
                    checkable: true
                    checked: page.search.wholeWords
                    toolTip: qsTr("Whole Words")
                    onToggled: page.search.wholeWords = checked
                }
                BarButton {
                    icon.name: "asterisk"
                    checkable: true
                    checked: page.search.regularExpression
                    toolTip: qsTr("Regular Expression")
                    onToggled: page.search.regularExpression = checked
                }
            }

            Button {
                id: findAllButton

                Layout.preferredWidth: Math.max(implicitWidth, replaceAllButton.implicitWidth)
                // The native style draws `highlighted` once: both stay so, Replace All dimmed until there are matches.
                highlighted: true
                text: qsTr("Find All")
                enabled: findField.text !== ""
                onClicked: page.run()
            }

            FilledTextField {
                id: replaceField

                Layout.fillWidth: true
                placeholderText: qsTr("Replace")
                Accessible.name: qsTr("Replace")
            }
            Item {
                Layout.preferredWidth: 1
            }
            Button {
                id: replaceAllButton

                Layout.preferredWidth: Math.max(implicitWidth, findAllButton.implicitWidth)
                highlighted: true
                text: qsTr("Replace All")
                enabled: page.search.replaceable && page.search.matchCount > 0 && !page.search.searching
                onClicked: replaceAlert.open()
            }
        }

        FilledTextField {
            Layout.fillWidth: true
            placeholderText: qsTr("Files to Include (*.cpp, src/*)")
            Accessible.name: qsTr("Files to include")
            text: page.search.includes
            onTextEdited: page.search.includes = text
            Keys.onReturnPressed: page.run()
            Keys.onEnterPressed: page.run()
        }
        FilledTextField {
            Layout.fillWidth: true
            placeholderText: qsTr("Files to Exclude")
            Accessible.name: qsTr("Files to exclude")
            text: page.search.excludes
            onTextEdited: page.search.excludes = text
            Keys.onReturnPressed: page.run()
            Keys.onEnterPressed: page.run()
        }

        // What the results are: their count, the search running, an error, or the references' title.
        RowLayout {
            Layout.topMargin: 2
            spacing: 6

            BusyIndicator {
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                visible: page.search.searching
                running: visible
            }
            Text {
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pixelSize: 11
                color: page.search.error !== "" ? (Appearance.dark ? "#ff453a" : "#ff3b30") : SystemColors.secondaryLabel
                text: {
                    if (page.search.error !== "")
                        return page.search.error;
                    if (page.replacedText !== "")
                        return page.replacedText;
                    const count = page.counted(page.search.matchCount, qsTr("%1 result"), qsTr("%1 results")) + " " + page.counted(page.search.fileCount, qsTr("in %1 file"), qsTr("in %1 files"));
                    if (page.search.title !== "")
                        return page.search.title + " — " + count;
                    if (page.search.matchCount === 0)
                        return page.search.searching || page.search.pattern === "" ? "" : qsTr("No results");
                    return page.search.capped ? qsTr("%1 (stopped there)").arg(count) : count;
                }
            }
            BarButton {
                icon.name: "rectangle.expand.vertical"
                icon.width: 13
                icon.height: 13
                visible: page.search.fileCount > 0
                toolTip: qsTr("Expand All")
                onClicked: {
                    page.autoExpand = true;
                    results.expandRecursively();
                }
            }
            BarButton {
                icon.name: "rectangle.compress.vertical"
                icon.width: 13
                icon.height: 13
                visible: page.search.fileCount > 0
                toolTip: qsTr("Collapse All")
                onClicked: {
                    page.autoExpand = false;
                    results.collapseRecursively();
                }
            }
            BarButton {
                icon.name: "xmark.circle"
                icon.width: 13
                icon.height: 13
                visible: page.search.matchCount > 0 || page.search.title !== ""
                toolTip: qsTr("Clear Results")
                onClicked: page.search.clear()
            }
        }
    }

    TreeView {
        id: results

        anchors.top: page.horizontal ? parent.top : form.bottom
        anchors.topMargin: page.horizontal ? 6 : 4
        anchors.left: page.horizontal ? form.right : parent.left
        anchors.leftMargin: page.horizontal ? 8 : 0
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: page.search
        columnWidthProvider: () => results.width
        onWidthChanged: results.forceLayout()
        ScrollBar.vertical: OverlayScrollBar {}

        // Files arrive closed: each opened as it comes.
        Connections {
            target: page.search

            function onRowsInserted() {
                if (page.autoExpand)
                    Qt.callLater(results.expandRecursively);
            }

            function onModelReset() {
                page.autoExpand = true;
            }
        }

        delegate: Item {
            id: entry

            required property TreeView treeView
            required property bool expanded
            required property int row
            required property bool isFile
            required property string fileName
            required property string markedText
            required property string path
            required property url fileUrl
            required property int line
            required property int column
            required property int count
            required property string iconSource

            implicitWidth: results.width
            implicitHeight: page.rowHeight

            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                radius: 5
                color: hover.hovered ? Qt.alpha(SystemColors.label, 0.06) : "transparent"
            }

            HoverHandler {
                id: hover
            }

            TapHandler {
                onTapped: {
                    if (entry.isFile)
                        entry.treeView.toggleExpanded(entry.row);
                    else
                        page.placeChosen(entry.fileUrl, entry.line, entry.column);
                }
            }

            IconImage {
                id: disclosure

                x: 10
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.isFile
                name: "chevron.right"
                sourceSize.width: 10
                sourceSize.height: 10
                fillMode: Image.Pad
                color: SystemColors.secondaryLabel
                rotation: entry.expanded ? 90 : 0
            }

            Image {
                id: icon

                x: disclosure.x + 14
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.isFile
                width: page.iconSize
                height: page.iconSize
                sourceSize.width: page.iconSize * 2
                sourceSize.height: page.iconSize * 2
                asynchronous: true
                source: entry.isFile ? entry.iconSource : ""
            }

            Text {
                id: name

                anchors.left: icon.right
                anchors.leftMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.isFile
                width: Math.min(implicitWidth, entry.width - x - countLabel.width - 40)
                elide: Text.ElideRight
                text: entry.fileName
                font.pixelSize: page.fontSize
                color: SystemColors.label
            }

            Text {
                anchors.left: name.right
                anchors.leftMargin: 6
                anchors.right: countLabel.left
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.isFile
                // The end of a long path is what tells it apart.
                elide: Text.ElideLeft
                text: entry.path
                font.pixelSize: page.fontSize - 2
                color: SystemColors.secondaryLabel
            }

            Text {
                id: countLabel

                anchors.right: dismiss.left
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.isFile
                text: entry.count
                font.pixelSize: page.fontSize - 2
                color: SystemColors.secondaryLabel
            }

            Text {
                id: lineLabel

                x: 10 + page.indentation + 4
                anchors.verticalCenter: parent.verticalCenter
                visible: !entry.isFile
                text: entry.line + 1
                font.pixelSize: page.fontSize - 2
                font.features: {
                    "tnum": 1
                }
                color: SystemColors.secondaryLabel
            }

            Text {
                anchors.left: lineLabel.right
                anchors.leftMargin: 6
                anchors.right: dismiss.left
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                visible: !entry.isFile
                // Rich text is not elided.
                clip: true
                textFormat: Text.RichText
                text: entry.markedText
                font.family: Preferences.fontFamily
                font.pixelSize: page.fontSize - 1
                color: SystemColors.label
            }

            BarButton {
                id: dismiss

                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                implicitWidth: 18
                implicitHeight: 18
                icon.name: "xmark"
                icon.width: 9
                icon.height: 9
                opacity: hover.hovered ? 1 : 0
                toolTip: entry.isFile ? qsTr("Leave This File Out") : qsTr("Leave This Match Out")
                onClicked: page.search.dismiss(entry.treeView.index(entry.row, 0))
            }
        }
    }
}
