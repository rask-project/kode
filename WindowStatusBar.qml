pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

import Rask.Controls
import Rask.Platform

import Kode

// The window's status bar, under the splits and the panel (the sidebar goes
// to the bottom). At its right the language server of the document in view
// and what it is busy with (a remote folder's host instead while it is not
// online), its width bounded; with the panel at the bottom, the panel's
// pages from the left, up to it.
Item {
    id: bar

    property TextDocument currentText: null
    property url folder
    // The panel's pages, shown with the panel at the bottom; the one shown (-1: the panel hidden).
    property list<string> pages
    property list<string> pageIcons
    property int currentPage: -1
    property bool pagesShown: false

    readonly property string server: currentText?.languageServer ?? ""
    readonly property string activity: currentText?.languageServerActivity ?? ""
    readonly property Host host: OpenDocuments.isRemote(folder.toString()) ? Hosts.forUrl(folder) : null
    readonly property bool hostShown: host !== null && host.state !== Host.Online
    readonly property bool busy: hostShown ? (host.state === Host.Connecting || host.state === Host.Installing || host.state === Host.Offline) : activity !== ""

    // A page's button: shows it, or hides the panel when it is the one shown.
    signal pageActivated(int index)

    implicitHeight: 28

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(SystemColors.label, 0.035)
    }

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: Qt.alpha(SystemColors.label, 0.1)
    }

    Item {
        id: serverRow

        x: parent.width - width - 12
        width: serverItems.implicitWidth
        height: parent.height
        visible: bar.hostShown || bar.server !== ""

        Row {
            id: serverItems

            anchors.verticalCenter: parent.verticalCenter
            spacing: 5

            BusyIndicator {
                anchors.verticalCenter: parent.verticalCenter
                width: 12
                height: 12
                padding: 0
                running: visible
                visible: bar.busy
            }

            Label {
                anchors.verticalCenter: parent.verticalCenter
                // Bounded: the pages reach up to it.
                width: Math.min(implicitWidth, 280)
                elide: Text.ElideRight
                text: bar.hostShown ? bar.host.status : bar.activity === "" ? bar.server : qsTr("%1: %2").arg(bar.server).arg(bar.activity)
                color: SystemColors.secondaryLabel
                font.pixelSize: 11
            }
        }

        HelpTag {
            text: bar.hostShown ? bar.host.status : bar.server === "" ? "" : bar.activity === "" ? qsTr("%1 checks this file for problems as you type.").arg(bar.server) : qsTr("%1 is busy: %2. Problems show when it is done.").arg(bar.server).arg(bar.activity)
            delay: 500
        }
    }

    SegmentedControl {
        id: pageButtons

        readonly property real end: serverRow.visible ? serverRow.x - 14 : bar.width - 12

        x: 12
        anchors.verticalCenter: parent.verticalCenter
        // Icons alone when the bar is too narrow for the titles.
        width: Math.max(0, Math.min(implicitWidth, end - x))
        implicitHeight: 20
        font.pixelSize: 11
        visible: bar.pagesShown
        segments: bar.pages
        icons: bar.pageIcons
        currentIndex: bar.currentPage
        onActivated: index => bar.pageActivated(index)
    }
}
