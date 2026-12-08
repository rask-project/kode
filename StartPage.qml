pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

import Rask.Application
import Rask.Controls
import Rask.Platform

// What a split without a document shows, as in Qt Creator: how to open one,
// with buttons for New, Open, Open Folder and Connect to Server; beside it
// (under it when narrow) the folders opened lately, a host's too: one on a
// host connects first, its row busy meanwhile, then opens; × (on hover)
// takes one off the list. The list scrolls past the page's height.
Item {
    id: page

    // The folders of Open Recent, most recent first.
    readonly property list<url> recentFolders: RecentDocuments.files.filter(file => OpenDocuments.isFolder(file))
    // The host folder being reached, and its host.
    property url connecting
    property Host connectingHost: null

    signal newRequested
    signal openRequested
    signal openFolderRequested
    signal connectToServerRequested
    signal recentFolderChosen(url folder)

    function choose(folder: url) {
        if (!OpenDocuments.isRemote(folder)) {
            page.recentFolderChosen(folder);
            return;
        }
        const host = Hosts.forUrl(folder);
        // Listed in Settings > Remote from now on, if it was not.
        Preferences.addRemoteHost(host.destination);
        page.connecting = folder;
        page.connectingHost = host;
        if (host.state === Host.Online)
            page.reached();
        else
            host.connectToHost();
    }

    function reached() {
        const folder = page.connecting;
        page.connecting = "";
        page.connectingHost = null;
        page.recentFolderChosen(folder);
    }

    Connections {
        target: page.connectingHost

        function onStateChanged() {
            if (page.connectingHost.state === Host.Online)
                page.reached();
        }
    }

    // Centered while it fits, scrolled when the split is shorter than it.
    Flickable {
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: Math.max(height, content.implicitHeight + 32)
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: OverlayScrollBar {}

        GridLayout {
            id: content

            x: Math.round((parent.width - width) / 2)
            y: Math.round(Math.max(16, (page.height - implicitHeight) / 2))
            columns: page.width >= 800 && page.recentFolders.length > 0 ? 2 : 1
            columnSpacing: 40
            rowSpacing: 32

            Column {
                id: intro

                Layout.preferredWidth: Math.min(430, page.width - 32)
                Layout.alignment: Qt.AlignVCenter
                spacing: 12

                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Open a document")
                    color: SystemColors.secondaryLabel
                    font.pixelSize: 20
                }

                // In a row when they fit; else two columns, or one, as wide as the page.
                GridLayout {
                    id: buttons

                    // Wider than the column if the page has room (as when the list is beside it).
                    readonly property bool inRow: page.width - 32 >= 470

                    anchors.horizontalCenter: parent.horizontalCenter
                    width: inRow ? implicitWidth : parent.width
                    columns: inRow ? 4 : (parent.width >= 260 ? 2 : 1)
                    columnSpacing: 8
                    rowSpacing: 8

                    Button {
                        Layout.fillWidth: !buttons.inRow
                        text: qsTr("New")
                        focusPolicy: Qt.TabFocus
                        onClicked: page.newRequested()
                    }
                    Button {
                        Layout.fillWidth: !buttons.inRow
                        text: qsTr("Open…")
                        focusPolicy: Qt.TabFocus
                        onClicked: page.openRequested()
                    }
                    Button {
                        Layout.fillWidth: !buttons.inRow
                        text: qsTr("Open Folder…")
                        focusPolicy: Qt.TabFocus
                        onClicked: page.openFolderRequested()
                    }
                    Button {
                        Layout.fillWidth: !buttons.inRow
                        text: qsTr("Connect to Server…")
                        focusPolicy: Qt.TabFocus
                        onClicked: page.connectToServerRequested()
                    }
                }

                Rectangle {
                    width: parent.width
                    height: 1
                    color: Qt.alpha(SystemColors.label, 0.25)
                }

                Repeater {
                    model: [qsTr("Or from the File menu: ⌘N, ⌘O, ⇧⌘O"), qsTr("A folder on a server over SSH: File > Connect to Server… (⇧⌘K)"), qsTr("File > Open Recent"), qsTr("Switch between the open documents with ⌃Tab"), qsTr("Split with ⌘D (side by side) or ⇧⌘D (top and bottom)"), qsTr("Drag and drop files here")]

                    // The bullet apart: a wrapped line keeps the text's indent.
                    Row {
                        id: tip

                        required property string modelData

                        width: parent.width
                        spacing: 8

                        Label {
                            id: bullet

                            text: "•"
                            color: SystemColors.secondaryLabel
                            font.pixelSize: 13
                        }
                        Label {
                            width: tip.width - bullet.width - tip.spacing
                            text: tip.modelData
                            color: SystemColors.secondaryLabel
                            font.pixelSize: 13
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            // The folders opened lately: a click opens one in this window.
            ColumnLayout {
                Layout.preferredWidth: Math.min(280, page.width - 32)
                Layout.alignment: Qt.AlignTop
                visible: page.recentFolders.length > 0
                spacing: 2

                Label {
                    id: recentTitle

                    Layout.leftMargin: 8
                    Layout.bottomMargin: 6
                    text: qsTr("Recent Folders")
                    color: SystemColors.secondaryLabel
                    font.pixelSize: 13
                    font.bold: true
                }

                ListView {
                    id: folders

                    // What the page leaves it, at least a few rows (the page scrolls then).
                    readonly property real available: page.height - 32 - recentTitle.implicitHeight - 6 - (content.columns === 1 ? intro.implicitHeight + content.rowSpacing : 0)

                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, Math.max(4 * 44, available))
                    clip: true
                    interactive: contentHeight > height
                    boundsBehavior: Flickable.StopAtBounds
                    spacing: 2
                    model: page.recentFolders
                    ScrollBar.vertical: OverlayScrollBar {}

                    delegate: Item {
                        id: recent

                        required property url modelData
                        readonly property bool remote: OpenDocuments.isRemote(modelData)
                        readonly property bool busy: page.connecting.toString() === modelData.toString()
                        readonly property bool failed: busy && page.connectingHost !== null && page.connectingHost.state === Host.Failed

                        width: folders.width
                        height: 42

                        Rectangle {
                            anchors.fill: parent
                            radius: 6
                            color: hover.hovered || recent.busy ? Qt.alpha(SystemColors.label, 0.08) : "transparent"
                        }

                        IconImage {
                            id: recentIcon

                            x: 8
                            anchors.verticalCenter: parent.verticalCenter
                            name: recent.remote ? "server.rack" : "folder"
                            sourceSize.width: 20
                            sourceSize.height: 20
                            color: recent.remote ? SystemColors.secondaryLabel : SystemColors.controlAccent
                        }

                        Column {
                            anchors.left: recentIcon.right
                            anchors.leftMargin: 10
                            anchors.right: indicator.visible ? indicator.left : (forget.visible ? forget.left : parent.right)
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter

                            Label {
                                width: parent.width
                                elide: Text.ElideRight
                                text: OpenDocuments.entryName(recent.modelData)
                                color: SystemColors.label
                                font.pixelSize: 13
                            }
                            Label {
                                width: parent.width
                                // The host and the folder's end both tell it apart.
                                elide: recent.busy ? Text.ElideRight : Text.ElideMiddle
                                text: recent.busy && page.connectingHost !== null ? page.connectingHost.status : OpenDocuments.recentLocation(recent.modelData)
                                color: recent.failed ? (Appearance.dark ? "#ff453a" : "#ff3b30") : SystemColors.secondaryLabel
                                font.pixelSize: 11
                            }
                        }

                        BusyIndicator {
                            id: indicator

                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            width: 18
                            height: 18
                            visible: running
                            running: recent.busy && !recent.failed
                        }

                        // Off the list, without asking: the folder itself stays.
                        Item {
                            id: forget

                            anchors.right: parent.right
                            anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            width: 20
                            height: 20
                            visible: hover.hovered && !recent.busy
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Remove from Recent Folders")
                            Accessible.onPressAction: RecentDocuments.remove(recent.modelData)

                            Rectangle {
                                anchors.fill: parent
                                radius: width / 2
                                color: forgetHover.hovered ? Qt.alpha(SystemColors.label, 0.12) : "transparent"
                            }
                            IconImage {
                                anchors.centerIn: parent
                                name: "xmark"
                                sourceSize.width: 9
                                sourceSize.height: 9
                                color: forgetHover.hovered ? SystemColors.label : SystemColors.secondaryLabel
                            }
                            HoverHandler {
                                id: forgetHover

                                cursorShape: Qt.ArrowCursor
                            }
                            TapHandler {
                                onTapped: RecentDocuments.remove(recent.modelData)
                            }
                        }

                        HoverHandler {
                            id: hover

                            cursorShape: Qt.PointingHandCursor
                        }
                        TapHandler {
                            // Not on ×: that takes it off the list.
                            enabled: (!recent.busy || recent.failed) && !forgetHover.hovered
                            onTapped: page.choose(recent.modelData)
                        }
                    }
                }
            }
        }
    }
}
