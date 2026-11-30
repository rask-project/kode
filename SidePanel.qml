pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

import Rask.Platform
import Rask.Window

import Kode

// The window's panel at the right, as Xcode's inspectors: under the title
// bar, its width the user's. Its page is made while it shows and gone when
// it hides; what must outlive it (Apply Fixes' list, the analysis) is kept
// outside.
Item {
    id: panel

    // The window's: Apply Fixes' list and what it acts on.
    required property Fixes fixes
    property Document document: null
    property url folder
    property real topInset: 0
    property NativeWindow nativeWindow: null

    signal placeChosen(url file, int line, int column, int position)

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(SystemColors.label, 0.035)
    }

    // The title bar: empty space does the system's double click.
    Item {
        id: titleBar

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: panel.topInset

        TapHandler {
            onDoubleTapped: {
                if (panel.nativeWindow)
                    panel.nativeWindow.titleBarDoubleClicked();
            }
        }
    }

    Loader {
        anchors.top: titleBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        active: panel.visible
        sourceComponent: ApplyFixes {
            fixes: panel.fixes
            document: panel.document
            folder: panel.folder
            onPlaceChosen: (file, line, column, position) => panel.placeChosen(file, line, column, position)
        }
    }
}
