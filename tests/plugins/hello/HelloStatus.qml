import QtQuick
import QtQuick.Controls
import Kode.Sdk

// The tests' HelloStatus: given the window's folder; the service counts it made.
Label {
    id: page

    property url folder
    readonly property Service service: page.Plugin.service as Service

    text: "HelloStatus " + folder
    Component.onCompleted: page.service.made = page.service.made.concat(["HelloStatus"])
}
