pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

import Rask.Platform
import Rask.Window

import Kode

// The window's panel, as Xcode's inspectors at the right or its debug area
// at the bottom: one page at a time (Apply Fixes, for now; tools later),
// moved by dragging its header to the other place. Its page is made while
// it shows and gone when it hides; what must outlive it (Apply Fixes' list,
// the analysis) is kept outside.
Item {
    id: panel

    // The window's: Apply Fixes' list and what it acts on.
    required property Fixes fixes
    property Document document: null
    property url folder
    property bool atBottom: false
    // At the right: under the title bar, this tall.
    property real topInset: 0
    property NativeWindow nativeWindow: null
    // Its pages: the header's titles, the status bar's short ones and icons.
    readonly property list<string> titles: [qsTr("Apply Fixes")]
    readonly property list<string> pages: [qsTr("Fixes")]
    readonly property list<string> icons: ["wrench.and.screwdriver"]
    property int page: 0

    signal placeChosen(url file, int line, int column, int position)
    // Its header dragged: where the pointer is (scene coordinates), then let go.
    signal moveDragged(point position)
    signal moveDropped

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

    // At the right, the title bar: empty space does the system's double click.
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
    }

    // The page's title; dragged, it moves the panel.
    Item {
        id: header

        anchors.top: titleBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 30

        Label {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: panel.titles[panel.page] ?? ""
            font.weight: Font.DemiBold
            color: SystemColors.secondaryLabel
        }

        // While the pointer is on it the window stays put: the drag moves the panel.
        HoverHandler {
            id: headerHover

            cursorShape: move.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            onHoveredChanged: TitleBarButtons.hovered = Math.max(0, TitleBarButtons.hovered + (hovered ? 1 : -1))
        }
        Component.onDestruction: {
            if (headerHover.hovered)
                TitleBarButtons.hovered = Math.max(0, TitleBarButtons.hovered - 1);
        }

        DragHandler {
            id: move

            target: null
            onCentroidChanged: {
                if (active)
                    panel.moveDragged(centroid.scenePosition);
            }
            onActiveChanged: {
                if (!active)
                    panel.moveDropped();
            }
        }
    }

    Loader {
        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        active: panel.visible
        sourceComponent: ApplyFixes {
            fixes: panel.fixes
            document: panel.document
            folder: panel.folder
            horizontal: panel.atBottom
            onPlaceChosen: (file, line, column, position) => panel.placeChosen(file, line, column, position)
        }
    }
}
