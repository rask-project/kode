pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

import Rask.Controls
import Rask.Platform

import Kode
import Kode.Sdk

// The window's status bar, under the splits and the panel (the sidebar goes
// to the bottom). At its right the language server of the document in view
// and what it is busy with (a remote folder's host instead while it is not
// online), its width bounded; before it the plugins' items (of the active
// plugins, each given the window's `folder`) and the plugins' notification;
// the bottom panel's pages from the left, up to them (a right click: a page's
// menu). Short of room the pages keep their icons: the plugins' items go
// first, then the server's text shortens.
Item {
    id: bar

    property TextDocument currentText: null
    property url folder
    // The bottom panel's pages; the one shown (-1: the panel hidden).
    property list<string> pages
    property list<string> pageIcons
    property int currentPage: -1
    property bool pagesShown: false

    readonly property string server: currentText?.languageServer ?? ""
    readonly property string activity: currentText?.languageServerActivity ?? ""
    readonly property Host host: OpenDocuments.isRemote(folder.toString()) ? Hosts.forUrl(folder) : null
    readonly property bool hostShown: host !== null && host.state !== Host.Online
    readonly property Notification notification: PluginHost.notification
    readonly property bool busy: hostShown ? (host.state === Host.Connecting || host.state === Host.Installing || host.state === Host.Offline) : activity !== ""

    // A page's button: shows it, or hides the panel when it is the one shown.
    signal pageActivated(int index)
    // A right click on a page's button: its menu.
    signal pageMenuRequested(int index)
    // The plugins' updates clicked.
    signal pluginUpdatesRequested

    // Where the pages' icons alone end: nothing on their right comes closer.
    readonly property real pagesEnd: pagesShown ? pageButtons.x + pageButtons.iconsWidth + 14 : 12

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
                // Bounded: the pages reach up to it, and their icons stay.
                width: Math.max(0, Math.min(implicitWidth, 280, bar.width - 12 - bar.pagesEnd - (bar.busy ? 17 : 0)))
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

    // The plugins' items, then their notification, right to left from the server.
    Row {
        id: pluginRow

        readonly property real end: serverRow.visible ? serverRow.x - 14 : bar.width - 12
        // Hidden, not shrunk, when it would reach the pages' icons (opacity: hiding it would empty the Row).
        readonly property bool fits: end - implicitWidth >= bar.pagesEnd

        x: end - width
        height: parent.height
        opacity: fits ? 1 : 0
        enabled: fits
        spacing: 12
        layoutDirection: Qt.RightToLeft

        Repeater {
            model: Plugins.statusItems

            delegate: Loader {
                id: itemLoader

                required property var modelData

                anchors.verticalCenter: parent.verticalCenter
                // Bounded, as the server's.
                width: Math.min(implicitWidth, 200)
                clip: true
                sourceComponent: Plugins.placeComponent(itemLoader.modelData.key)

                Binding {
                    target: itemLoader.item
                    property: "folder"
                    value: bar.folder
                    when: itemLoader.item !== null
                }
            }
        }

        // The plugins' updates the index has (Main.qml's daily check): Settings > Plugins, where they go.
        AbstractButton {
            id: updatesButton

            anchors.verticalCenter: parent.verticalCenter
            visible: Plugins.updates.length > 0
            focusPolicy: Qt.NoFocus
            implicitWidth: updatesRow.implicitWidth
            implicitHeight: updatesRow.implicitHeight
            onClicked: bar.pluginUpdatesRequested()

            Row {
                id: updatesRow

                spacing: 4

                IconImage {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "arrow.down.circle"
                    sourceSize.width: 12
                    sourceSize.height: 12
                    color: updatesButton.hovered ? SystemColors.label : SystemColors.secondaryLabel
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("%n plugin update(s)", "", Plugins.updates.length)
                    color: updatesButton.hovered ? SystemColors.label : SystemColors.secondaryLabel
                    font.pixelSize: 11
                }
            }

            HelpTag {
                text: qsTr("%1: in Settings > Plugins.").arg(Plugins.updates.join(", "))
                delay: 500
            }
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 5
            visible: bar.notification !== null

            BusyIndicator {
                anchors.verticalCenter: parent.verticalCenter
                width: 12
                height: 12
                padding: 0
                running: visible
                visible: bar.notification?.busy ?? false
            }
            ProgressBar {
                anchors.verticalCenter: parent.verticalCenter
                width: 60
                visible: (bar.notification?.progress ?? -1) >= 0
                value: bar.notification?.progress ?? 0
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, 240)
                elide: Text.ElideRight
                text: bar.notification?.text ?? ""
                color: SystemColors.secondaryLabel
                font.pixelSize: 11
            }
        }
    }

    SegmentedControl {
        id: pageButtons

        readonly property real end: pluginRow.fits && pluginRow.width > 0 ? pluginRow.x - 14 : pluginRow.end

        x: 12
        anchors.verticalCenter: parent.verticalCenter
        // Icons alone when the bar is too narrow for the titles; never narrower than they are.
        width: Math.max(iconsWidth, Math.min(implicitWidth, end - x))
        // The bar is 28 tall.
        implicitHeight: 22
        font.pixelSize: 11
        visible: bar.pagesShown
        segments: bar.pages
        icons: bar.pageIcons
        // ⌘ held: ⌘1…⌘9.
        numbered: Window.active && HeldModifiers.modifiers === Qt.ControlModifier
        currentIndex: bar.currentPage
        onActivated: index => bar.pageActivated(index)

        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: eventPoint => {
                const index = Math.floor((eventPoint.position.x - pageButtons.leftPadding) / pageButtons.segmentWidth);
                if (index >= 0 && index < bar.pages.length)
                    bar.pageMenuRequested(index);
            }
        }
    }
}
