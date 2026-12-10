import QtQuick
import QtQuick.Controls

// A page's item in View > Bottom Panel, Right Panel or Sidebar Pages: ⌘1… by its index.
MenuItem {
    id: item

    required property int index
    property string title
    // The shortcut's modifiers: "Ctrl" (⌘), "Ctrl+Alt" (⌥⌘), "Ctrl+Meta" (⌃⌘).
    property string modifiers
    property bool shown
    property bool available: true

    signal chosen

    // Once in its menu: Qt syncs a native item added after the menu was
    // built only when its action changes (as PluginMenuItem's).
    function added() {
        // The shortcut first: Qt syncs the native item on the text's change, not on the shortcut's.
        item.action.shortcut = item.index < 9 ? `${item.modifiers}+${item.index + 1}` : "";
        item.action.text = Qt.binding(() => item.title);
    }

    action: Action {
        checkable: true
        checked: item.shown
        enabled: item.available
        onTriggered: item.chosen()
    }
}
