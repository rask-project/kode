pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

import Rask.Controls
import Rask.Platform
import Rask.Window

import Kode

// One of the window's two panels, as Xcode's inspectors at the right and its
// debug area at the bottom: the pages placed on its side (Search, Apply Fixes, the
// plugins' Plugins.panelPages, each given the window's `folder`), one at a
// time. At the right its pages are a segmented control in the title bar,
// icons alone (a pop-up button when they do not fit); at the bottom the
// status bar has them. A right click on a page's title or segment asks to
// move it to the other side. Its page is made while it shows and gone when
// it hides; what must outlive it (Apply Fixes' list, the analysis) is kept
// outside.
Item {
    id: panel

    // The window's: Apply Fixes' list and what it acts on.
    required property Fixes fixes
    // The window's: Find in Folder's results and references.
    required property ProjectSearch search
    property Document document: null
    property url folder
    property bool atBottom: false
    // Its side's pages, each {key, title, icon, titled}, and the one shown.
    property var pages: []
    property string pageKey
    // At the right: under the title bar, this tall; the title bar's room kept at its right (the panel button).
    property real topInset: 0
    property real trailingRoom: 0
    property NativeWindow nativeWindow: null

    // focusSearch()'s text while the Search page is not made yet.
    property var searchFocus: null
    readonly property var shownPage: pages.find(page => page.key === pageKey) ?? null

    signal placeChosen(url file, int line, int column, int position)
    // A search result or reference (0-based line and column).
    signal locationChosen(url file, int line, int column)
    signal pageChosen(string key)
    // A right click on a page: its menu (move it to the other side).
    signal pageMenuRequested(string key)

    // The Search page's find field, with `text` (the editor's selection).
    function focusSearch(text: string) {
        const page = searchPage.item as SearchPage;
        if (page)
            page.focusFind(text);
        else
            panel.searchFocus = text;
    }

    clip: true

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(SystemColors.label, 0.035)
    }

    // Its edge toward the editor.
    Rectangle {
        width: panel.atBottom ? parent.width : 1
        height: panel.atBottom ? 1 : parent.height
        color: Qt.alpha(SystemColors.label, 0.12)
    }

    // At the right, the title bar: its pages; empty space does the system's double click.
    Item {
        id: titleBar

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: panel.atBottom ? 0 : panel.topInset

        TapHandler {
            onDoubleTapped: {
                if (panel.nativeWindow)
                    panel.nativeWindow.titleBarDoubleClicked();
            }
        }
        TitleBarDrag {}

        SegmentedControl {
            id: pageButtons

            readonly property real room: titleBar.width - 12 - panel.trailingRoom
            anchors.right: parent.right
            anchors.rightMargin: panel.trailingRoom
            anchors.verticalCenter: parent.verticalCenter
            width: iconsWidth
            font.pixelSize: 12
            visible: !panel.atBottom && panel.pages.length > 1 && iconsWidth <= room
            segments: panel.pages.map(page => page.title)
            icons: panel.pages.map(page => page.icon)
            // ⌥⌘ held: ⌥⌘1…⌥⌘9.
            numbered: Window.active && HeldModifiers.modifiers === (Qt.ControlModifier | Qt.AltModifier)
            currentIndex: panel.pages.findIndex(page => page.key === panel.pageKey)
            onActivated: index => panel.pageChosen(panel.pages[index].key)

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: eventPoint => {
                    const index = Math.floor((eventPoint.position.x - pageButtons.leftPadding) / pageButtons.segmentWidth);
                    if (index >= 0 && index < panel.pages.length)
                        panel.pageMenuRequested(panel.pages[index].key);
                }
            }
        }

        // Too many to fit: the page shown, the others in a menu.
        BarButton {
            id: pagePopUp

            anchors.right: parent.right
            anchors.rightMargin: panel.trailingRoom
            anchors.verticalCenter: parent.verticalCenter
            visible: !panel.atBottom && panel.pages.length > 1 && !pageButtons.visible
            icon.name: panel.shownPage?.icon ?? ""
            Accessible.name: qsTr("Pages")
            toolTip: qsTr("Pages")
            onClicked: pagesMenu.popup(pagePopUp, 0, pagePopUp.height)
        }

        Menu {
            id: pagesMenu

            popupType: Popup.Native

            Instantiator {
                model: panel.pages

                delegate: MenuItem {
                    required property var modelData

                    text: modelData.title
                    checkable: true
                    checked: modelData.key === panel.pageKey
                    onTriggered: panel.pageChosen(modelData.key)
                }

                onObjectAdded: (index, object) => pagesMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => pagesMenu.removeItem(object)
            }
        }
    }

    // The page's title (not for a plugin's page whose manifest says "titled": false); a right click offers to move it.
    Item {
        id: header

        anchors.top: titleBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: panel.shownPage?.titled === false ? 0 : 30
        visible: height > 0

        Label {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: panel.shownPage?.title ?? ""
            font.weight: Font.DemiBold
            color: SystemColors.secondaryLabel
        }

        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: {
                if (panel.shownPage)
                    panel.pageMenuRequested(panel.pageKey);
            }
        }
    }

    Loader {
        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        active: panel.visible && panel.pageKey === "kode/fixes"
        sourceComponent: ApplyFixes {
            fixes: panel.fixes
            document: panel.document
            folder: panel.folder
            horizontal: panel.atBottom
            onPlaceChosen: (file, line, column, position) => panel.placeChosen(file, line, column, position)
        }
    }

    Loader {
        id: searchPage

        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        active: panel.visible && panel.pageKey === "kode/search"
        sourceComponent: SearchPage {
            search: panel.search
            horizontal: panel.atBottom
            onPlaceChosen: (file, line, column) => panel.locationChosen(file, line, column)
            Component.onCompleted: {
                if (panel.searchFocus === null)
                    return;
                focusFind(panel.searchFocus);
                panel.searchFocus = null;
            }
        }
    }

    // A plugin's page.
    Loader {
        id: pluginPage

        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        active: panel.visible && panel.shownPage !== null && !panel.pageKey.startsWith("kode/")
        sourceComponent: active ? Plugins.placeComponent(panel.pageKey) : null
    }
    Binding {
        target: pluginPage.item
        property: "folder"
        value: panel.folder
        when: pluginPage.item !== null
    }
}
