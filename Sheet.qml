import QtQuick
import QtQuick.Controls
import QtQuick.Effects

import Rask.Platform

// Every dialog of the window drawn in QML (Apply Fixes, Connect to Server):
// near the top, centered, as wide as the window allows up to
// `maximumWidth`, over a blur of the window's content (`behind`) as ⌘K's.
// Its content sizes its height: lists as tall as their rows up to
// `roomHeight`, then scrolled.
Popup {
    id: root

    // What it blurs: the window's content.
    property Item behind: null
    property real maximumWidth: 900
    // What its content may take, at most, of the window's height.
    readonly property real roomHeight: parent.height * 0.7

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round(parent.height * 0.12)
    width: Math.min(root.maximumWidth, parent.width - 80)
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
}
