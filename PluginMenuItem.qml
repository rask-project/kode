import QtQuick
import QtQuick.Controls

// A plugin's command in a menu, from its manifest: running it activates the plugin.
MenuItem {
    id: item

    // Its row of a PluginCommands: command, title, icon, shortcut.
    required property var model
    // What it runs on: the sidebar's entry (its "sidebar/context" menu); empty from the others.
    property url target

    // Once in its menu: Qt syncs a native item added after the menu was
    // built only when its action changes (as Open Recent's).
    function added() {
        // The shortcut first: Qt syncs the native item on the text's change, not on the shortcut's.
        item.action.shortcut = Qt.binding(() => item.model.shortcut);
        item.action.text = Qt.binding(() => item.model.title);
        item.action.icon.name = Qt.binding(() => item.model.icon);
    }

    action: Action {
        // Not one of Kode's shortcuts: Plugins.reserveShortcuts() passes it by.
        objectName: "kode.pluginCommand"
        onTriggered: Plugins.run(item.model.command, item.target)
    }
}
