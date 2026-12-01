import QtQuick
import QtQuick.Controls

// A plugin's command in a menu, from its manifest: running it activates the plugin.
MenuItem {
    id: item

    // Its row of a PluginCommands: command, title, icon, shortcut.
    required property var model

    // Once in its menu: Qt syncs a native item added after the menu was
    // built only when its action changes (as Open Recent's).
    function added() {
        item.action.text = Qt.binding(() => item.model.title);
        item.action.icon.name = Qt.binding(() => item.model.icon);
        item.action.shortcut = Qt.binding(() => item.model.shortcut);
    }

    action: Action {
        onTriggered: Plugins.run(item.model.command)
    }
}
