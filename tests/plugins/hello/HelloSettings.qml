import QtQuick
import QtQuick.Controls
import Kode.Sdk

// The tests' HelloSettings: given the window's folder; the service counts it made.
Label {
    id: page

    property url folder
    readonly property Service service: page.Plugin.service as Service

    text: "HelloSettings " + folder
    Component.onCompleted: page.service.made = page.service.made.concat(["HelloSettings"])
}
