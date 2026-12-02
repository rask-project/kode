import QtQml
import Kode.Sdk
import KodePlugins.Hello

PluginService {
    id: service

    property int greeted: 0
    property string lastGreeting
    // The places' components made so far.
    property list<string> made
    readonly property string pluginId: Plugin.id

    Greeter {
        id: greeter
    }

    Command {
        name: "hello.greet"
        onTriggered: {
            service.greeted += 1;
            service.lastGreeting = greeter.greet(service.Plugin.setting("greeting"), Workspace.activeDocument?.name ?? "Kode");

            console.debug(this, service.lastGreeting);
        }
    }
}
