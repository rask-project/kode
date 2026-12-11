pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Dialogs
import QtQuick.Layouts

import Rask.Application
import Rask.Controls
import Rask.Dialogs
import Rask.Platform
import Rask.Updater
import Rask.Window

import Kode

// The Settings window (⌘,), like macOS System Settings: a blurred sidebar of
// sections and forms bound to Preferences, applied as they change.
Window {
    id: root

    width: 1024
    height: 768
    minimumWidth: 1024
    maximumWidth: 1024
    minimumHeight: 768
    maximumHeight: 768
    // Feeds the Window menu and the window switcher; the section title is drawn by QML.
    title: settings.currentTitle
    // Close and minimize only (no zoom), content under a transparent title bar.
    flags: Qt.Window | Qt.CustomizeWindowHint | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowMinimizeButtonHint | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint
    color: "transparent"

    // Settings > Plugins' index in the sections.
    readonly property int pluginsSection: 7

    signal aboutRequested
    signal aboutQtRequested
    signal restartRequested

    // Settings > Plugins (the status bar's updates).
    function showPlugins() {
        settings.currentIndex = root.pluginsSection;
    }

    // Its own: while it is the key window AppKit uses it, so ⌘W and ⌘M act
    // on Settings instead of an editor window's document.
    MenuBar {
        Menu {
            title: qsTr("File")

            MenuItem {
                action: Action {
                    text: qsTr("Close")
                    shortcut: StandardKey.Close
                    onTriggered: root.close()
                }
            }
        }
        Menu {
            title: qsTr("Window")

            MenuItem {
                action: Action {
                    text: qsTr("Minimize")
                    shortcut: "Ctrl+M"
                    onTriggered: root.showMinimized()
                }
            }
        }
        // English on purpose: Qt moves these into the app menu by matching "About" and "Quit".
        Menu {
            title: qsTr("Help")

            MenuItem {
                text: "About Kode"
                onTriggered: root.aboutRequested()
            }
            MenuItem {
                text: "About Qt"
                onTriggered: root.aboutQtRequested()
            }
            // ⌘Q closes Settings alone, as an editor window's closes that window.
            MenuItem {
                action: Action {
                    text: "Quit Kode"
                    shortcut: StandardKey.Quit
                    onTriggered: root.close()
                }
            }
        }
    }

    NativeWindow {
        id: native

        window: root
        color: Appearance.dark ? "#1e1e1e" : "#e8e8e8"
        alpha: 0.9
    }

    SidebarLayout {
        id: settings

        anchors.fill: parent
        titleBarHeight: Math.max(root.SafeArea.margins.top, 28)
        navigation: true
        nativeWindow: native
        sections: [
            {
                title: qsTr("Appearance"),
                iconSource: Qt.resolvedUrl("assets/settings/appearance.svg")
            },
            {
                title: qsTr("Editor"),
                iconSource: Qt.resolvedUrl("assets/settings/editor.svg")
            },
            {
                title: qsTr("Files"),
                iconSource: Qt.resolvedUrl("assets/settings/files.svg")
            },
            {
                title: qsTr("Language Servers"),
                iconSource: Qt.resolvedUrl("assets/settings/languageservers.svg")
            },
            {
                title: qsTr("Formatters"),
                iconSource: Qt.resolvedUrl("assets/settings/formatters.svg")
            },
            {
                title: qsTr("Linters"),
                iconSource: Qt.resolvedUrl("assets/settings/linters.svg")
            },
            {
                title: qsTr("Remote"),
                iconSource: Qt.resolvedUrl("assets/settings/remote.svg")
            },
            {
                title: qsTr("Plugins"),
                iconSource: Qt.resolvedUrl("assets/settings/plugins.svg")
            },
            {
                title: qsTr("Updates"),
                iconSource: Qt.resolvedUrl("assets/settings/updates.svg")
            }
        ]

        // Appearance
        ColumnLayout {
            spacing: 6

            FormGroup {
                FormRow {
                    label: qsTr("Appearance")
                    detail: qsTr("Light, dark, or as the system")
                    showSeparator: false

                    ComboBox {
                        // Like an NSPopUpButton: no focus (and focus ring) from a click.
                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 150
                        model: [qsTr("System"), qsTr("Light"), qsTr("Dark")]
                        currentIndex: Appearance.colorScheme
                        onActivated: index => Appearance.colorScheme = index
                    }
                }
            }

            FormGroup {
                FormRow {
                    label: qsTr("Background blur")
                    detail: qsTr("The desktop shows through the window")
                    showSeparator: false

                    Switch {
                        checked: Preferences.windowBlur
                        onToggled: Preferences.windowBlur = checked
                    }
                }
                FormRow {
                    label: qsTr("Background opacity")

                    Slider {
                        Layout.preferredWidth: 180
                        from: 0.5
                        to: 1.0
                        value: Preferences.windowOpacity
                        onMoved: Preferences.windowOpacity = value
                    }
                }
                FormRow {
                    label: qsTr("Transparent code area")
                    detail: qsTr("Off: the code on a solid background; the bars stay translucent")

                    Switch {
                        checked: Preferences.transparentEditor
                        onToggled: Preferences.transparentEditor = checked
                    }
                }
            }

            Item {
                Layout.fillHeight: true
            }
        }

        // Editor
        ColumnLayout {
            spacing: 6

            FormGroup {
                FormRow {
                    label: qsTr("Font")
                    showSeparator: false

                    ComboBox {
                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 180
                        model: Preferences.monospacedFamilies
                        currentIndex: Preferences.monospacedFamilies.indexOf(Preferences.fontFamily)
                        onActivated: index => Preferences.fontFamily = Preferences.monospacedFamilies[index]
                    }
                    SpinBox {
                        from: Preferences.smallestFontSize
                        to: Preferences.largestFontSize
                        value: Preferences.fontSize
                        onValueModified: Preferences.fontSize = value
                    }
                }
                FormRow {
                    label: qsTr("Theme")
                    detail: qsTr("Light or dark as the appearance")

                    ComboBox {
                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 180
                        model: Syntaxes.themes
                        currentIndex: Syntaxes.themes.indexOf(Syntaxes.themeFamily(Preferences.theme))
                        onActivated: index => Preferences.theme = Syntaxes.themes[index]
                    }
                }
                FormRow {
                    label: qsTr("Wrap lines")

                    Switch {
                        checked: Preferences.wrap
                        onToggled: Preferences.wrap = checked
                    }
                }
                FormRow {
                    label: qsTr("Show invisibles")
                    detail: qsTr("Spaces and tabs")

                    Switch {
                        checked: Preferences.showInvisibles
                        onToggled: Preferences.showInvisibles = checked
                    }
                }
                FormRow {
                    label: qsTr("Show indent guides")
                    detail: qsTr("A line per indentation level; the block at the caret's stands out")

                    Switch {
                        checked: Preferences.showIndentGuides
                        onToggled: Preferences.showIndentGuides = checked
                    }
                }
                FormRow {
                    label: qsTr("Show minimap")
                    detail: qsTr("The text at a small scale beside it; click or drag to scroll")

                    Switch {
                        checked: Preferences.showMinimap
                        onToggled: Preferences.showMinimap = checked
                    }
                }
            }

            FormGroup {
                FormRow {
                    label: qsTr("Indent using")
                    detail: qsTr("For new documents and files without indentation")
                    showSeparator: false

                    ComboBox {
                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 120
                        model: [qsTr("Spaces"), qsTr("Tabs")]
                        currentIndex: Preferences.indentWithTabs ? 1 : 0
                        onActivated: index => Preferences.indentWithTabs = index === 1
                    }
                }
                FormRow {
                    label: qsTr("Indent width")

                    SpinBox {
                        from: 1
                        to: 16
                        value: Preferences.indentWidth
                        onValueModified: Preferences.indentWidth = value
                    }
                }
                FormRow {
                    label: qsTr("Format on save")
                    detail: qsTr("With the language's formatter (Settings > Formatters), else its language server")

                    ComboBox {
                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 150
                        model: [qsTr("Off"), qsTr("Edited Lines"), qsTr("Whole Document")]
                        currentIndex: Preferences.formatOnSave
                        onActivated: index => Preferences.formatOnSave = index
                    }
                }
                FormRow {
                    label: qsTr("Re-indent on save")
                    detail: qsTr("Where nothing formats: the lines edited since the last save, by the brackets, as Edit > Re-Indent (not for Python and the like)")

                    Switch {
                        checked: Preferences.reindentOnSave
                        onToggled: Preferences.reindentOnSave = checked
                    }
                }
            }

            Item {
                Layout.fillHeight: true
            }
        }

        // Files
        ColumnLayout {
            spacing: 6

            FormGroup {
                FormRow {
                    label: qsTr("Show hidden files")
                    detail: qsTr("In the sidebar's folder: dotfiles and those the Finder hides")
                    showSeparator: false

                    Switch {
                        checked: Preferences.showHiddenFiles
                        onToggled: Preferences.showHiddenFiles = checked
                    }
                }
                FormRow {
                    label: qsTr("Sidebar size")
                    detail: qsTr("The text and icons of the sidebar's files")

                    ComboBox {
                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 120
                        model: [qsTr("Small"), qsTr("Medium"), qsTr("Large")]
                        currentIndex: Preferences.sidebarSize
                        onActivated: index => Preferences.sidebarSize = index
                    }
                }
                FormRow {
                    label: qsTr("Synchronize with editor")
                    detail: qsTr("The sidebar opens the folders down to the document in view")

                    Switch {
                        checked: Preferences.syncWithEditor
                        onToggled: Preferences.syncWithEditor = checked
                    }
                }
            }

            // Read again each time the window shows: the Finder can change them too.
            FormGroup {
                id: integration

                property bool isDefault: false
                property bool commandInstalled: false

                function refresh() {
                    integration.isDefault = DefaultApplication.isDefault("Code");
                    integration.commandInstalled = CommandLineTool.isInstalled("kode");
                }

                Component.onCompleted: refresh()

                Connections {
                    target: root

                    function onVisibleChanged() {
                        if (root.visible)
                            integration.refresh();
                    }
                }

                FormRow {
                    label: qsTr("Default editor")
                    detail: integration.isDefault ? qsTr("Text and code files open with Kode") : qsTr("Open text and code files with Kode on a double click")
                    showSeparator: false

                    Button {
                        focusPolicy: Qt.TabFocus
                        enabled: !integration.isDefault
                        text: integration.isDefault ? qsTr("Default") : qsTr("Make Default")
                        // Launch Services applies it a few seconds later.
                        onClicked: integration.isDefault = DefaultApplication.makeDefault("Code")
                    }
                }
                FormRow {
                    label: qsTr("Command line tool")
                    detail: qsTr("“kode .” or “kode FILE” in the Terminal, as VS Code’s “code”")

                    Button {
                        focusPolicy: Qt.TabFocus
                        enabled: !integration.commandInstalled
                        text: integration.commandInstalled ? qsTr("Installed") : qsTr("Install")
                        onClicked: integration.commandInstalled = CommandLineTool.install("kode")
                    }
                }
            }

            Item {
                Layout.fillHeight: true
            }
        }
        // Language Servers: on or off, where to find them, clangd's threads,
        // and what was found for each language.
        ColumnLayout {
            spacing: 6

            FormGroup {
                FormRow {
                    label: qsTr("Use language servers")
                    detail: qsTr("Problems as you type, Go to Definition (F2 or ⌘-click)")
                    showSeparator: false

                    Switch {
                        checked: Preferences.languageServers
                        onToggled: Preferences.languageServers = checked
                    }
                }
                FormRow {
                    label: qsTr("clangd threads")
                    detail: qsTr("For analyzing and indexing C and C++; fewer use less CPU")
                    enabled: Preferences.languageServers

                    SpinBox {
                        from: 1
                        to: 2
                        value: Preferences.clangdThreads
                        onValueModified: Preferences.clangdThreads = value
                    }
                }
            }

            FormGroup {
                enabled: Preferences.languageServers

                FormRow {
                    label: qsTr("Search path")
                    detail: qsTr("In order: your folders, then the shell's PATH")
                    showSeparator: false

                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Add Folder…")
                        onClicked: serverFolderDialog.open()
                    }
                }

                // Typing a path (the file dialog hides /opt and the like: ⇧⌘G there).
                FormRow {
                    id: pathRow

                    property bool invalid: false

                    label: qsTr("Add a path")
                    detail: invalid ? qsTr("Not a folder") : qsTr("Type a folder, e.g. /opt/Qt/6.12.0/macos/bin")

                    FilledTextField {
                        id: pathField

                        Layout.preferredWidth: 220
                        placeholderText: "/opt/…/bin"
                        onTextEdited: pathRow.invalid = false
                        onAccepted: pathRow.add()
                    }
                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Add")
                        enabled: pathField.text.trim() !== ""
                        onClicked: pathRow.add()
                    }

                    function add() {
                        pathRow.invalid = !Preferences.addLanguageServerPath(pathField.text);
                        if (!pathRow.invalid)
                            pathField.clear();
                    }
                }

                Repeater {
                    model: Preferences.languageServerFolders

                    delegate: FormRow {
                        id: folderRow

                        required property string modelData
                        required property int index

                        label: modelData
                        detail: qsTr("Your folder")

                        Button {
                            focusPolicy: Qt.TabFocus
                            text: qsTr("Remove")
                            onClicked: Preferences.removeLanguageServerFolder(folderRow.index)
                        }
                    }
                }

                // The shell's PATH, folded as a disclosure group of System Settings.
                FormRow {
                    id: shellPathRow

                    property bool expanded: false

                    label: qsTr("The shell's PATH")
                    detail: qsTr("%1 folders").arg(OpenDocuments.languageServers.shellPath.length)
                    selectable: true
                    onClicked: expanded = !expanded
                    leading: IconImage {
                        name: "chevron.right"
                        sourceSize.width: 10
                        sourceSize.height: 10
                        color: SystemColors.secondaryLabel
                        rotation: shellPathRow.expanded ? 90 : 0

                        Behavior on rotation {
                            NumberAnimation {
                                duration: 150
                            }
                        }
                    }
                }

                Repeater {
                    model: shellPathRow.expanded ? OpenDocuments.languageServers.shellPath : []

                    delegate: FormRow {
                        required property string modelData

                        label: modelData
                        // Under the group's title, past its chevron.
                        leading: Item {
                            implicitWidth: 10
                        }
                    }
                }
            }

            // Any server for any syntax, before the built-in one.
            FormGroup {
                enabled: Preferences.languageServers

                FormRow {
                    label: qsTr("Custom servers")
                    detail: qsTr("Your own server for a language, used instead of the built-in one")
                    showSeparator: false
                }

                Repeater {
                    model: OpenDocuments.languageServers.custom

                    delegate: FormRow {
                        id: customRow

                        required property var modelData
                        required property int index
                        readonly property bool found: modelData.path !== ""

                        label: qsTr("%1: %2").arg(modelData.syntax).arg(modelData.command)
                        detail: found ? modelData.path : qsTr("Not found in the search path")
                        monospaceDetail: found
                        leading: IconImage {
                            name: customRow.found ? "checkmark.circle.fill" : "xmark.circle"
                            sourceSize.width: 14
                            sourceSize.height: 14
                            color: customRow.found ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                        }

                        Button {
                            focusPolicy: Qt.TabFocus
                            text: qsTr("Remove")
                            onClicked: Preferences.removeCustomLanguageServer(customRow.index)
                        }
                    }
                }

                FormRow {
                    label: qsTr("Language")
                    detail: qsTr("Its files as Kode highlights them; language id for the server")

                    ComboBox {
                        id: customSyntax

                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 160
                        model: Syntaxes.all
                    }
                    FilledTextField {
                        id: customLanguageId

                        Layout.preferredWidth: 90
                        placeholderText: customSyntax.currentText.toLowerCase()
                    }
                }
                FormRow {
                    id: customCommandRow

                    label: qsTr("Command")
                    detail: qsTr("The program and its arguments, e.g. jdtls -data ~/.cache/jdtls")

                    FilledTextField {
                        id: customCommand

                        Layout.preferredWidth: 220
                        placeholderText: "server --stdio"
                        onAccepted: customCommandRow.add()
                    }
                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Add")
                        enabled: customCommand.text.trim() !== ""
                        onClicked: customCommandRow.add()
                    }

                    function add() {
                        if (Preferences.addCustomLanguageServer(customSyntax.currentText, customCommand.text, customLanguageId.text)) {
                            customCommand.clear();
                            customLanguageId.clear();
                        }
                    }
                }
            }

            FormGroup {
                enabled: Preferences.languageServers

                FormRow {
                    label: qsTr("Servers")
                    detail: qsTr("Each language's first one found in the search path")
                    showSeparator: false

                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Detect Again")
                        onClicked: OpenDocuments.languageServers.detect()
                    }
                }

                Repeater {
                    model: OpenDocuments.languageServers.servers

                    // A FormRow's children go to its controls: the handlers sit over it instead.
                    delegate: Item {
                        id: serverRow

                        required property var modelData
                        required property int index
                        readonly property bool found: modelData.path !== ""
                        // Just copied: the row says so for a moment.
                        property bool copied: false

                        Layout.fillWidth: true
                        implicitHeight: serverForm.implicitHeight

                        FormRow {
                            id: serverForm

                            anchors.fill: parent
                            label: serverRow.modelData.languages
                            detail: serverRow.found ? serverRow.modelData.path : serverRow.copied ? qsTr("Copied: paste it in a terminal and run it") : qsTr("Not found. To install: %1").arg(serverRow.modelData.install)
                            monospaceDetail: serverRow.found
                            highlighted: serverRow.copied
                            leading: IconImage {
                                name: serverRow.copied ? "doc.on.clipboard" : serverRow.found ? "checkmark.circle.fill" : "xmark.circle"
                                sourceSize.width: 14
                                sourceSize.height: 14
                                color: serverRow.found ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                            }
                        }

                        // Press and hold a missing one: its install command on the clipboard.
                        TapHandler {
                            enabled: !serverRow.found
                            onLongPressed: {
                                OpenDocuments.languageServers.copyInstallCommand(serverRow.index);
                                serverRow.copied = true;
                                copiedTimer.restart();
                            }
                        }

                        Timer {
                            id: copiedTimer

                            interval: 2500
                            onTriggered: serverRow.copied = false
                        }

                        HelpTag {
                            text: serverRow.found ? "" : qsTr("Press and hold to copy “%1”").arg(serverRow.modelData.install)
                            delay: 500
                        }
                    }
                }
            }

            FolderDialog {
                id: serverFolderDialog

                title: qsTr("Search Folder for Language Servers")
                onAccepted: Preferences.addLanguageServerFolder(selectedFolder)
            }

            Item {
                Layout.fillHeight: true
            }
        }
        // Formatters: each language's, found in the language servers' search path or how to install it.
        ColumnLayout {
            spacing: 6

            FormGroup {
                FormRow {
                    label: qsTr("Formatters")
                    detail: qsTr("Edit > Format Document (⌃⇧I) runs the language's formatter with the project's settings (.clang-format, pyproject.toml, .prettierrc…). Where a language has two, the one the project configures.")
                    showSeparator: false

                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Detect Again")
                        onClicked: OpenDocuments.formatters.detect()
                    }
                }

                Repeater {
                    model: OpenDocuments.formatters.tools

                    // A FormRow's children go to its controls: the handlers sit over it instead.
                    delegate: Item {
                        id: formatterRow

                        required property var modelData
                        required property int index
                        readonly property bool found: modelData.path !== ""
                        readonly property bool installable: modelData.install !== ""
                        // Just copied: the row says so for a moment.
                        property bool copied: false

                        Layout.fillWidth: true
                        implicitHeight: formatterForm.implicitHeight

                        FormRow {
                            id: formatterForm

                            anchors.fill: parent
                            label: qsTr("%1 (%2)").arg(formatterRow.modelData.name).arg(formatterRow.modelData.languages)
                            detail: formatterRow.found ? formatterRow.modelData.path : formatterRow.copied ? qsTr("Copied: paste it in a terminal and run it") : formatterRow.installable ? qsTr("Not found. To install: %1").arg(formatterRow.modelData.install) : formatterRow.modelData.note
                            monospaceDetail: formatterRow.found
                            highlighted: formatterRow.copied
                            leading: IconImage {
                                name: formatterRow.copied ? "doc.on.clipboard" : formatterRow.found ? "checkmark.circle.fill" : "xmark.circle"
                                sourceSize.width: 14
                                sourceSize.height: 14
                                color: formatterRow.found ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                            }
                        }

                        // Press and hold a missing one: its install command on the clipboard.
                        TapHandler {
                            enabled: !formatterRow.found && formatterRow.installable
                            onLongPressed: {
                                OpenDocuments.formatters.copyInstallCommand(formatterRow.index);
                                formatterRow.copied = true;
                                formatterCopiedTimer.restart();
                            }
                        }

                        Timer {
                            id: formatterCopiedTimer

                            interval: 2500
                            onTriggered: formatterRow.copied = false
                        }

                        HelpTag {
                            text: formatterRow.found || !formatterRow.installable ? "" : qsTr("Press and hold to copy “%1”").arg(formatterRow.modelData.install)
                            delay: 500
                        }
                    }
                }
            }

            FormGroup {
                FormRow {
                    label: qsTr("Custom formatters")
                    detail: qsTr("Your own command for a language, used instead of the one above: the text on its input, the formatted text on its output; {file} is the document's path")
                    showSeparator: false
                }

                Repeater {
                    model: OpenDocuments.formatters.custom

                    delegate: FormRow {
                        id: customFormatterRow

                        required property var modelData
                        required property int index
                        readonly property bool found: modelData.path !== ""

                        label: qsTr("%1: %2").arg(modelData.syntax).arg(modelData.command)
                        detail: found ? modelData.path : qsTr("Not found in the search path")
                        monospaceDetail: found
                        leading: IconImage {
                            name: customFormatterRow.found ? "checkmark.circle.fill" : "xmark.circle"
                            sourceSize.width: 14
                            sourceSize.height: 14
                            color: customFormatterRow.found ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                        }

                        Button {
                            focusPolicy: Qt.TabFocus
                            text: qsTr("Remove")
                            onClicked: Preferences.removeCustomFormatter(customFormatterRow.index)
                        }
                    }
                }

                FormRow {
                    label: qsTr("Language")
                    detail: qsTr("Its files as Kode highlights them")

                    ComboBox {
                        id: customFormatterSyntax

                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 160
                        model: Syntaxes.all
                    }
                }
                FormRow {
                    id: customFormatterCommandRow

                    label: qsTr("Command")
                    detail: qsTr("The program and its arguments, e.g. clang-format-19 --assume-filename={file}")

                    FilledTextField {
                        id: customFormatterCommand

                        Layout.preferredWidth: 220
                        placeholderText: "formatter -"
                        onAccepted: customFormatterCommandRow.add()
                    }
                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Add")
                        enabled: customFormatterCommand.text.trim() !== ""
                        onClicked: customFormatterCommandRow.add()
                    }

                    function add() {
                        if (Preferences.addCustomFormatter(customFormatterSyntax.currentText, customFormatterCommand.text))
                            customFormatterCommand.clear();
                    }
                }
            }

            Item {
                Layout.fillHeight: true
            }
        }
        // Linters: each language's, found in the language servers' search path or how to install it.
        ColumnLayout {
            spacing: 6

            FormGroup {
                FormRow {
                    label: qsTr("Linters")
                    detail: qsTr("Edit > Analyze Project runs the language's linter on every file of the window's folder, with the project's settings (.clang-tidy, ruff.toml, .qmllint.ini, .shellcheckrc); its findings and fixes are in Apply Fixes…")
                    showSeparator: false

                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Detect Again")
                        onClicked: OpenDocuments.linters.detect()
                    }
                }

                FormRow {
                    label: qsTr("Lint files as they open and save")
                    detail: qsTr("Each file by its language's linter, in the background: its problems shown in the editor as the project's analysis finds them")

                    Switch {
                        checked: Preferences.lintFiles
                        onToggled: Preferences.lintFiles = checked
                    }
                }

                Repeater {
                    model: OpenDocuments.linters.tools

                    // A FormRow's children go to its controls: the handlers sit over it instead.
                    delegate: Item {
                        id: linterRow

                        required property var modelData
                        required property int index
                        readonly property bool found: modelData.path !== ""
                        readonly property bool installable: modelData.install !== ""
                        // Just copied: the row says so for a moment.
                        property bool copied: false

                        Layout.fillWidth: true
                        implicitHeight: linterForm.implicitHeight

                        FormRow {
                            id: linterForm

                            anchors.fill: parent
                            label: qsTr("%1 (%2)").arg(linterRow.modelData.name).arg(linterRow.modelData.languages)
                            detail: linterRow.found ? linterRow.modelData.path : linterRow.copied ? qsTr("Copied: paste it in a terminal and run it") : linterRow.installable ? qsTr("Not found. To install: %1").arg(linterRow.modelData.install) : linterRow.modelData.note
                            monospaceDetail: linterRow.found
                            highlighted: linterRow.copied
                            leading: IconImage {
                                name: linterRow.copied ? "doc.on.clipboard" : linterRow.found ? "checkmark.circle.fill" : "xmark.circle"
                                sourceSize.width: 14
                                sourceSize.height: 14
                                color: linterRow.found ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                            }
                        }

                        // Press and hold a missing one: its install command on the clipboard.
                        TapHandler {
                            enabled: !linterRow.found && linterRow.installable
                            onLongPressed: {
                                OpenDocuments.linters.copyInstallCommand(linterRow.index);
                                linterRow.copied = true;
                                linterCopiedTimer.restart();
                            }
                        }

                        Timer {
                            id: linterCopiedTimer

                            interval: 2500
                            onTriggered: linterRow.copied = false
                        }

                        HelpTag {
                            text: linterRow.found || !linterRow.installable ? "" : qsTr("Press and hold to copy “%1”").arg(linterRow.modelData.install)
                            delay: 500
                        }
                    }
                }
            }

            FormGroup {
                FormRow {
                    label: qsTr("Custom linters")
                    detail: qsTr("Your own command for a language, used instead of the one above, run on each of its files ({file}); its output read as compilers write: file:line:column: warning: message [check]")
                    showSeparator: false
                }

                Repeater {
                    model: OpenDocuments.linters.custom

                    delegate: FormRow {
                        id: customLinterRow

                        required property var modelData
                        required property int index
                        readonly property bool found: modelData.path !== ""

                        label: qsTr("%1: %2").arg(modelData.syntax).arg(modelData.command)
                        detail: found ? modelData.path : qsTr("Not found in the search path")
                        monospaceDetail: found
                        leading: IconImage {
                            name: customLinterRow.found ? "checkmark.circle.fill" : "xmark.circle"
                            sourceSize.width: 14
                            sourceSize.height: 14
                            color: customLinterRow.found ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                        }

                        Button {
                            focusPolicy: Qt.TabFocus
                            text: qsTr("Remove")
                            onClicked: Preferences.removeCustomLinter(customLinterRow.index)
                        }
                    }
                }

                FormRow {
                    label: qsTr("Language")
                    detail: qsTr("Its files as Kode highlights them")

                    ComboBox {
                        id: customLinterSyntax

                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 160
                        model: Syntaxes.all
                    }
                }
                FormRow {
                    id: customLinterCommandRow

                    label: qsTr("Command")
                    detail: qsTr("The program and its arguments, e.g. mylint --format=gcc {file}")

                    FilledTextField {
                        id: customLinterCommand

                        Layout.preferredWidth: 220
                        placeholderText: "linter {file}"
                        onAccepted: customLinterCommandRow.add()
                    }
                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Add")
                        enabled: customLinterCommand.text.trim() !== ""
                        onClicked: customLinterCommandRow.add()
                    }

                    function add() {
                        if (Preferences.addCustomLinter(customLinterSyntax.currentText, customLinterCommand.text))
                            customLinterCommand.clear();
                    }
                }
            }

            Item {
                Layout.fillHeight: true
            }
        }
        // Remote: the hosts reached over SSH; for the one selected, its
        // connection, the agent, signing in with a key, and its language
        // servers (folders searched before its PATH, what was found).
        ColumnLayout {
            id: remotePage

            // The host clicked last; the first one until then.
            property string selected: ""
            readonly property string current: Preferences.remoteHosts.indexOf(selected) >= 0 ? selected : (Preferences.remoteHosts[0] ?? "")
            readonly property Host host: current !== "" ? Hosts.host(current) : null
            readonly property bool online: host !== null && host.state === Host.Online
            readonly property bool detected: OpenDocuments.languageServers.hostServersDestination === current

            spacing: 6

            SshKey {
                id: sshKey

                destination: remotePage.current
                key: Preferences.remoteIdentities[remotePage.current] ?? ""
                onDestinationChanged: check()
                // Offered from now on, whichever ssh would try.
                onInstalled: key => Preferences.setRemoteIdentity(remotePage.current, key)
            }

            FormGroup {
                FormRow {
                    id: addHostRow

                    property bool invalid: false

                    label: qsTr("Add a host")
                    detail: invalid ? qsTr("Not a host ssh takes") : qsTr("user@host, or a name from ~/.ssh/config")
                    showSeparator: false

                    ComboBox {
                        id: hostName

                        Layout.preferredWidth: 220
                        editable: true
                        model: Hosts.configuredHosts()
                        onEditTextChanged: addHostRow.invalid = false
                        onAccepted: addHostRow.add()
                    }
                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Add")
                        enabled: hostName.editText.trim() !== ""
                        onClicked: addHostRow.add()
                    }

                    function add() {
                        const name = hostName.editText.trim();
                        addHostRow.invalid = !Preferences.addRemoteHost(name);
                        if (!addHostRow.invalid) {
                            remotePage.selected = name;
                            hostName.editText = "";
                        }
                    }
                }

                Repeater {
                    model: Preferences.remoteHosts

                    delegate: FormRow {
                        id: hostRow

                        required property string modelData
                        readonly property Host rowHost: Hosts.host(modelData)

                        label: modelData
                        detail: rowHost.status
                        selectable: true
                        highlighted: remotePage.current === modelData
                        onClicked: remotePage.selected = modelData
                        leading: IconImage {
                            name: hostRow.rowHost.state === Host.Online ? "circle.fill" : "circle"
                            sourceSize.width: 10
                            sourceSize.height: 10
                            color: hostRow.rowHost.state === Host.Online ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                        }
                    }
                }
            }

            FormGroup {
                visible: remotePage.host !== null

                FormRow {
                    label: remotePage.current
                    detail: remotePage.online ? qsTr("Online: %1, %2").arg(remotePage.host.user).arg(remotePage.host.platform) : remotePage.host?.status ?? ""
                    showSeparator: false

                    Button {
                        readonly property bool connected: remotePage.host !== null && remotePage.host.state !== Host.Disconnected && remotePage.host.state !== Host.Failed

                        focusPolicy: Qt.TabFocus
                        text: connected ? qsTr("Disconnect") : qsTr("Connect")
                        onClicked: connected ? remotePage.host.disconnectFromHost() : remotePage.host.connectToHost()
                    }
                }
                FormRow {
                    label: qsTr("Kode’s agent")
                    detail: qsTr("Installed on the host when Kode connects (in ~/.cache/kode/remote), and again when Kode is updated")
                }
                FormRow {
                    label: qsTr("Sign-in")
                    detail: sshKey.message !== "" ? sshKey.message : qsTr("A password, or one of this Mac’s keys")
                    leading: IconImage {
                        name: sshKey.state === SshKey.Works ? "key.fill" : "key"
                        sourceSize.width: 14
                        sourceSize.height: 14
                        color: sshKey.state === SshKey.Works ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.secondaryLabel
                    }

                    // This Mac's keys in ~/.ssh, by name.
                    ComboBox {
                        Layout.preferredWidth: 150
                        visible: sshKey.keys.length > 0
                        enabled: sshKey.state !== SshKey.Installing
                        model: sshKey.keys.map(path => path.split("/").pop())
                        // The one chosen, else the first (SshKey's default).
                        currentIndex: Math.max(0, sshKey.keys.indexOf(Preferences.remoteIdentities[remotePage.current] ?? ""))
                        Accessible.name: qsTr("Key")
                        onActivated: index => Preferences.setRemoteIdentity(remotePage.current, sshKey.keys[index])
                    }
                    Button {
                        focusPolicy: Qt.TabFocus
                        text: sshKey.keys.length > 0 ? qsTr("Install Key") : qsTr("Make and Install Key")
                        visible: sshKey.state !== SshKey.Works
                        enabled: sshKey.state !== SshKey.Checking && sshKey.state !== SshKey.Installing
                        onClicked: sshKey.install()
                    }
                    BusyIndicator {
                        Layout.preferredWidth: 16
                        Layout.preferredHeight: 16
                        visible: running
                        running: sshKey.state === SshKey.Checking || sshKey.state === SshKey.Installing
                    }
                }
                FormRow {
                    label: qsTr("Remove this host")
                    detail: qsTr("From this list; its files stay in Open Recent")

                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Remove")
                        onClicked: {
                            remotePage.host.disconnectFromHost();
                            Preferences.removeRemoteHost(remotePage.current);
                        }
                    }
                }
            }

            // As Language Servers' search path, on the host.
            FormGroup {
                visible: remotePage.host !== null
                enabled: Preferences.languageServers

                FormRow {
                    id: hostPathRow

                    property bool invalid: false

                    label: qsTr("Language servers on the host")
                    detail: invalid ? qsTr("Not an absolute path on the host") : qsTr("Folders searched before its shell’s PATH, e.g. /opt/Qt/6.11.2/gcc_64/bin")
                    showSeparator: false

                    FilledTextField {
                        id: hostPathField

                        Layout.preferredWidth: 200
                        placeholderText: "/opt/…/bin or ~/…"
                        onTextEdited: hostPathRow.invalid = false
                        onAccepted: hostPathRow.add()
                    }
                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Add")
                        enabled: hostPathField.text.trim() !== ""
                        onClicked: hostPathRow.add()
                    }

                    function add() {
                        hostPathRow.invalid = !Preferences.addRemoteServerFolder(remotePage.current, hostPathField.text);
                        if (hostPathRow.invalid)
                            return;
                        hostPathField.clear();
                        if (remotePage.online)
                            OpenDocuments.languageServers.detectOnHost(remotePage.current);
                    }
                }

                Repeater {
                    model: Preferences.remoteServerFolders[remotePage.current] ?? []

                    delegate: FormRow {
                        id: hostFolderRow

                        required property string modelData
                        required property int index

                        label: modelData
                        detail: qsTr("Your folder")

                        Button {
                            focusPolicy: Qt.TabFocus
                            text: qsTr("Remove")
                            onClicked: {
                                Preferences.removeRemoteServerFolder(remotePage.current, hostFolderRow.index);
                                if (remotePage.online)
                                    OpenDocuments.languageServers.detectOnHost(remotePage.current);
                            }
                        }
                    }
                }

                FormRow {
                    id: hostShellPathRow

                    property bool expanded: false

                    visible: remotePage.detected && OpenDocuments.languageServers.hostPath.length > 0
                    label: qsTr("The host’s shell PATH")
                    detail: qsTr("%1 folders").arg(OpenDocuments.languageServers.hostPath.length)
                    selectable: true
                    onClicked: expanded = !expanded
                    leading: IconImage {
                        name: "chevron.right"
                        sourceSize.width: 10
                        sourceSize.height: 10
                        color: SystemColors.secondaryLabel
                        rotation: hostShellPathRow.expanded ? 90 : 0
                    }
                }

                Repeater {
                    model: hostShellPathRow.visible && hostShellPathRow.expanded ? OpenDocuments.languageServers.hostPath : []

                    delegate: FormRow {
                        required property string modelData

                        label: modelData
                        leading: Item {
                            implicitWidth: 10
                        }
                    }
                }
            }

            FormGroup {
                visible: remotePage.host !== null
                enabled: Preferences.languageServers

                FormRow {
                    label: qsTr("Servers on the host")
                    detail: remotePage.detected && OpenDocuments.languageServers.detectingOnHost ? qsTr("Looking on %1…").arg(remotePage.current) : remotePage.detected ? (OpenDocuments.languageServers.hostDistro !== "" ? qsTr("Each language’s first one found; to install one there, for %1, press and hold it").arg(OpenDocuments.languageServers.hostDistro) : qsTr("Each language’s first one found")) : qsTr("Connects to the host and looks for each language’s server")
                    showSeparator: false

                    Button {
                        focusPolicy: Qt.TabFocus
                        text: remotePage.detected ? qsTr("Detect Again") : qsTr("Detect")
                        enabled: !OpenDocuments.languageServers.detectingOnHost
                        onClicked: OpenDocuments.languageServers.detectOnHost(remotePage.current)
                    }
                }

                Repeater {
                    model: remotePage.detected ? OpenDocuments.languageServers.hostServers : []

                    // As the Mac's: press and hold a missing one for its command there.
                    delegate: Item {
                        id: hostServerRow

                        required property var modelData
                        required property int index
                        readonly property bool found: modelData.path !== ""
                        readonly property bool installable: !found && modelData.install !== ""
                        property bool copied: false

                        Layout.fillWidth: true
                        implicitHeight: hostServerForm.implicitHeight

                        FormRow {
                            id: hostServerForm

                            anchors.fill: parent
                            label: hostServerRow.modelData.languages
                            detail: hostServerRow.found ? hostServerRow.modelData.path : hostServerRow.copied ? qsTr("Copied: paste it in the host’s terminal and run it") : hostServerRow.installable ? qsTr("Not found. To install: %1").arg(hostServerRow.modelData.install) : qsTr("Not found (looked for %1)").arg(hostServerRow.modelData.servers)
                            monospaceDetail: hostServerRow.found
                            highlighted: hostServerRow.copied
                            leading: IconImage {
                                name: hostServerRow.copied ? "doc.on.clipboard" : hostServerRow.found ? "checkmark.circle.fill" : "xmark.circle"
                                sourceSize.width: 14
                                sourceSize.height: 14
                                color: hostServerRow.found ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                            }
                        }

                        TapHandler {
                            enabled: hostServerRow.installable
                            onLongPressed: {
                                OpenDocuments.languageServers.copyHostInstallCommand(hostServerRow.index);
                                hostServerRow.copied = true;
                                hostCopiedTimer.restart();
                            }
                        }

                        Timer {
                            id: hostCopiedTimer

                            interval: 2500
                            onTriggered: hostServerRow.copied = false
                        }

                        HelpTag {
                            text: hostServerRow.installable ? qsTr("Press and hold to copy “%1”").arg(hostServerRow.modelData.install) : ""
                            delay: 500
                        }
                    }
                }
            }

            // The table's formatters on the host, found with its servers (Detect above).
            FormGroup {
                visible: OpenDocuments.formatters.hostToolsDestination === remotePage.current

                FormRow {
                    label: qsTr("Formatters")
                    detail: qsTr("Edit > Format Document runs them on the host, with the project's settings there")
                    showSeparator: false
                }

                Repeater {
                    model: OpenDocuments.formatters.hostToolsDestination === remotePage.current ? OpenDocuments.formatters.hostTools : []

                    delegate: Item {
                        id: hostFormatterRow

                        required property var modelData
                        required property int index
                        readonly property bool found: modelData.path !== ""
                        readonly property bool installable: !found && modelData.install !== ""
                        property bool copied: false

                        Layout.fillWidth: true
                        implicitHeight: hostFormatterForm.implicitHeight

                        FormRow {
                            id: hostFormatterForm

                            anchors.fill: parent
                            label: qsTr("%1 (%2)").arg(hostFormatterRow.modelData.name).arg(hostFormatterRow.modelData.languages)
                            detail: hostFormatterRow.found ? hostFormatterRow.modelData.path : hostFormatterRow.copied ? qsTr("Copied: paste it in the host’s terminal and run it") : hostFormatterRow.installable ? qsTr("Not found. To install: %1").arg(hostFormatterRow.modelData.install) : qsTr("Not found")
                            monospaceDetail: hostFormatterRow.found
                            highlighted: hostFormatterRow.copied
                            leading: IconImage {
                                name: hostFormatterRow.copied ? "doc.on.clipboard" : hostFormatterRow.found ? "checkmark.circle.fill" : "xmark.circle"
                                sourceSize.width: 14
                                sourceSize.height: 14
                                color: hostFormatterRow.found ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                            }
                        }

                        TapHandler {
                            enabled: hostFormatterRow.installable
                            onLongPressed: {
                                OpenDocuments.formatters.copyHostInstallCommand(hostFormatterRow.index);
                                hostFormatterRow.copied = true;
                                hostFormatterCopiedTimer.restart();
                            }
                        }

                        Timer {
                            id: hostFormatterCopiedTimer

                            interval: 2500
                            onTriggered: hostFormatterRow.copied = false
                        }

                        HelpTag {
                            text: hostFormatterRow.installable ? qsTr("Press and hold to copy “%1”").arg(hostFormatterRow.modelData.install) : ""
                            delay: 500
                        }
                    }
                }
            }

            // The table's linters on the host, found with its servers (Detect above).
            FormGroup {
                visible: OpenDocuments.linters.hostToolsDestination === remotePage.current

                FormRow {
                    label: qsTr("Linters")
                    detail: qsTr("Edit > Analyze Project and the files you open run them on the host, with the project's build there")
                    showSeparator: false
                }

                Repeater {
                    model: OpenDocuments.linters.hostToolsDestination === remotePage.current ? OpenDocuments.linters.hostTools : []

                    delegate: Item {
                        id: hostLinterRow

                        required property var modelData
                        required property int index
                        readonly property bool found: modelData.path !== ""
                        readonly property bool installable: !found && modelData.install !== ""
                        property bool copied: false

                        Layout.fillWidth: true
                        implicitHeight: hostLinterForm.implicitHeight

                        FormRow {
                            id: hostLinterForm

                            anchors.fill: parent
                            label: qsTr("%1 (%2)").arg(hostLinterRow.modelData.name).arg(hostLinterRow.modelData.languages)
                            detail: hostLinterRow.found ? hostLinterRow.modelData.path : hostLinterRow.copied ? qsTr("Copied: paste it in the host’s terminal and run it") : hostLinterRow.installable ? qsTr("Not found. To install: %1").arg(hostLinterRow.modelData.install) : qsTr("Not found")
                            monospaceDetail: hostLinterRow.found
                            highlighted: hostLinterRow.copied
                            leading: IconImage {
                                name: hostLinterRow.copied ? "doc.on.clipboard" : hostLinterRow.found ? "checkmark.circle.fill" : "xmark.circle"
                                sourceSize.width: 14
                                sourceSize.height: 14
                                color: hostLinterRow.found ? (Appearance.dark ? "#30d158" : "#28cd41") : SystemColors.tertiaryLabel
                            }
                        }

                        TapHandler {
                            enabled: hostLinterRow.installable
                            onLongPressed: {
                                OpenDocuments.linters.copyHostInstallCommand(hostLinterRow.index);
                                hostLinterRow.copied = true;
                                hostLinterCopiedTimer.restart();
                            }
                        }

                        Timer {
                            id: hostLinterCopiedTimer

                            interval: 2500
                            onTriggered: hostLinterRow.copied = false
                        }

                        HelpTag {
                            text: hostLinterRow.installable ? qsTr("Press and hold to copy “%1”").arg(hostLinterRow.modelData.install) : ""
                            delay: 500
                        }
                    }
                }
            }

            // Online for the first time here: what it has.
            Connections {
                target: remotePage.host

                function onStateChanged() {
                    if (remotePage.online && !remotePage.detected)
                        OpenDocuments.languageServers.detectOnHost(remotePage.current);
                }
            }

            Item {
                Layout.fillHeight: true
            }
        }
        // Plugins: those found (installed, or being made: kode --plugin),
        // each on or off, or why it was refused; each opens a page of its own
        // (what it adds, what loads it, its manifest's settings), as System Settings'.
        ColumnLayout {
            id: pluginsPage

            // The plugin whose page shows (the layout's sub-page); empty: the list.
            readonly property string shown: settings.subpage
            readonly property var details: pluginsPage.shown !== "" ? Plugins.detailsOf(pluginsPage.shown) : ({})
            readonly property bool usable: pluginsPage.details.usable ?? false
            // What the last install, update or removal did.
            property string outcome

            function open(id: string, name: string) {
                settings.open(id, name);
            }

            spacing: 6
            // The index, each time the page shows: what can be installed or updated.
            onVisibleChanged: {
                if (!visible)
                    return;
                Plugins.readIndex();
                Plugins.dismissUpdates();
            }

            FormGroup {
                visible: pluginsPage.shown === ""

                FormRow {
                    label: Plugins.count > 0 ? qsTr("Plugins") : qsTr("No plugins installed")
                    detail: Plugins.safeMode ? qsTr("Safe mode: none is loaded until Kode opens normally") : Plugins.restartNeeded ? qsTr("Restart Kode to apply the changes: your folders and documents open again") : pluginsPage.outcome !== "" ? pluginsPage.outcome : qsTr("A plugin turned off is unloaded the next time Kode opens")
                    showSeparator: false

                    Button {
                        visible: Plugins.restartNeeded
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Restart Now")
                        enabled: !Plugins.installing
                        onClicked: root.restartRequested()
                    }
                }

                Repeater {
                    model: Plugins

                    delegate: FormRow {
                        id: pluginRow

                        required property string pluginId
                        required property string name
                        required property string version
                        required property string description
                        required property string symbol
                        required property string error
                        required property string unmet
                        required property bool on
                        required property bool development
                        required property list<string> conflicts
                        required property var settings
                        required property string update
                        required property bool removed
                        required property string pending
                        readonly property bool openable: pluginRow.error === "" && !pluginRow.removed

                        label: pluginRow.development ? qsTr("%1 %2 — being made").arg(pluginRow.name).arg(pluginRow.version) : qsTr("%1 %2").arg(pluginRow.name).arg(pluginRow.version)
                        detail: Plugins.installingId === pluginRow.pluginId ? qsTr("Updating to %1…").arg(pluginRow.update) : pluginRow.removed ? qsTr("Removed: it goes when Kode restarts") : pluginRow.pending !== "" ? qsTr("Updated to %1: it applies when Kode restarts").arg(pluginRow.pending) : pluginRow.error !== "" ? pluginRow.error : pluginRow.on && pluginRow.unmet !== "" ? pluginRow.unmet : pluginRow.conflicts.length > 0 ? qsTr("%1 Kode keeps its shortcut for: %2.").arg(pluginRow.description).arg(pluginRow.conflicts.join(", ")) : pluginRow.description
                        selectable: pluginRow.openable
                        onClicked: pluginsPage.open(pluginRow.pluginId, pluginRow.name)
                        leading: IconImage {
                            name: pluginRow.symbol !== "" ? pluginRow.symbol : "puzzlepiece.extension"
                            sourceSize.width: 16
                            sourceSize.height: 16
                            color: SystemColors.secondaryLabel
                        }

                        Button {
                            visible: pluginRow.update !== ""
                            focusPolicy: Qt.TabFocus
                            text: qsTr("Update to %1").arg(pluginRow.update)
                            enabled: !Plugins.installing
                            onClicked: Plugins.installListed(pluginRow.pluginId)
                        }
                        Switch {
                            enabled: pluginRow.error === "" && !pluginRow.removed
                            checked: pluginRow.on
                            onToggled: Plugins.setEnabled(pluginRow.pluginId, checked)
                        }
                        BarButton {
                            visible: !pluginRow.development && !pluginRow.removed
                            enabled: !Plugins.installing
                            icon.name: "trash"
                            toolTip: qsTr("Remove %1").arg(pluginRow.name)
                            onClicked: {
                                removeWarning.pluginId = pluginRow.pluginId;
                                removeWarning.text = qsTr("Remove %1?").arg(pluginRow.name);
                                removeWarning.open();
                            }
                        }
                        BarButton {
                            visible: pluginRow.openable
                            icon.name: "chevron.right"
                            toolTip: qsTr("About %1").arg(pluginRow.name)
                            onClicked: pluginsPage.open(pluginRow.pluginId, pluginRow.name)
                        }
                    }
                }
            }

            Alert {
                id: removeWarning

                property string pluginId

                window: root
                informativeText: qsTr("Its settings are kept, should you install it again.")
                buttons: [qsTr("Remove"), qsTr("Cancel")]
                onFinished: button => {
                    if (button === 0 && !Plugins.remove(removeWarning.pluginId))
                        pluginsPage.outcome = qsTr("Not removed: its folder cannot be deleted");
                }
            }

            // The index's plugins not installed (docs/PLUGINS.md, "The registry"): rask-project's, reviewed.
            FormGroup {
                visible: pluginsPage.shown === ""

                FormRow {
                    label: qsTr("Available")
                    detail: Plugins.readingIndex ? qsTr("Reading the plugins' list…") : Plugins.indexError !== "" ? Plugins.indexError : Plugins.available.length === 0 ? qsTr("Every plugin for this Kode is installed") : qsTr("Made by Kode's makers")
                    showSeparator: false
                }

                Repeater {
                    model: Plugins.available

                    delegate: FormRow {
                        id: availableRow

                        required property var modelData

                        label: qsTr("%1 %2").arg(availableRow.modelData.name).arg(availableRow.modelData.version)
                        detail: Plugins.installingId === availableRow.modelData.pluginId ? qsTr("Installing…") : availableRow.modelData.description
                        leading: IconImage {
                            name: availableRow.modelData.symbol !== "" ? availableRow.modelData.symbol : "puzzlepiece.extension"
                            sourceSize.width: 16
                            sourceSize.height: 16
                            color: SystemColors.secondaryLabel
                        }

                        Button {
                            focusPolicy: Qt.TabFocus
                            text: qsTr("Install")
                            enabled: !Plugins.installing
                            onClicked: Plugins.installListed(availableRow.modelData.pluginId)
                        }
                    }
                }
            }

            // Installing a plugin's zip (its release's), as the Finder would put it in the plugins' folder.
            FormGroup {
                id: installGroup

                visible: pluginsPage.shown === ""

                FormRow {
                    label: qsTr("Install from File")
                    detail: Plugins.installing && Plugins.installingId === "" ? qsTr("Installing…") : qsTr("From its zip, as its release offers it")
                    showSeparator: false

                    Button {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Install…")
                        enabled: !Plugins.installing
                        // Always in Downloads, where a release's zip lands.
                        onClicked: {
                            pluginZipDialog.currentFolder = StandardPaths.writableLocation(StandardPaths.DownloadLocation);
                            pluginZipDialog.open();
                        }
                    }
                }

                Connections {
                    target: Plugins

                    function onInstalled(name: string, restart: bool) {
                        pluginsPage.outcome = restart ? qsTr("%1 installed: it takes over the next time Kode opens").arg(name) : qsTr("%1 installed").arg(name);
                    }
                    function onInstallFailed(error: string) {
                        pluginsPage.outcome = qsTr("Not installed: %1").arg(error);
                    }
                }

                FileDialog {
                    id: pluginZipDialog

                    title: qsTr("Install Plugin")
                    nameFilters: [qsTr("Plugins (*.zip)")]
                    onAccepted: installWarning.open()
                }

                // As the plan's Trust section says: a zip from disk was not reviewed.
                Alert {
                    id: installWarning

                    window: root
                    style: Alert.Warning
                    text: qsTr("Install this plugin?")
                    informativeText: qsTr("A plugin runs inside Kode with your rights: it can read your files, run programs and reach the network. Install only plugins you trust.")
                    buttons: [qsTr("Install"), qsTr("Cancel")]
                    onFinished: button => {
                        if (button === 0)
                            Plugins.install(pluginZipDialog.selectedFile);
                    }
                }
            }

            // A plugin's page (back to the list: the title bar's back button): what it is and adds (the plan's
            // Trust section: nothing loads unseen), its manifest's settings, then its own component.
            FormGroup {
                visible: pluginsPage.shown !== ""

                FormRow {
                    label: !pluginsPage.usable ? qsTr("Off") : pluginsPage.details.loaded ? qsTr("Loaded") : qsTr("Not loaded yet")
                    detail: (pluginsPage.details.loads ?? []).length > 0 ? qsTr("Its code loads when %1.").arg((pluginsPage.details.loads ?? []).join(qsTr(", or "))) : qsTr("Nothing loads its code: Kode reads what it adds from its manifest.")
                    showSeparator: false
                }
                Repeater {
                    model: pluginsPage.details.contributes ?? []

                    delegate: FormRow {
                        required property var modelData

                        label: modelData.title
                        detail: modelData.detail
                    }
                }
                FormRow {
                    visible: (pluginsPage.details.repository ?? "") !== ""
                    label: qsTr("Repository")
                    detail: pluginsPage.details.license ? qsTr("%1 · %2").arg(pluginsPage.details.repository).arg(pluginsPage.details.license) : pluginsPage.details.repository ?? ""

                    BarButton {
                        icon.name: "arrow.up.forward.square"
                        toolTip: qsTr("Open in the browser")
                        onClicked: Qt.openUrlExternally(pluginsPage.details.repository)
                    }
                }
                FormRow {
                    label: qsTr("Folder")
                    detail: pluginsPage.details.folder ?? ""

                    BarButton {
                        icon.name: "folder"
                        toolTip: qsTr("Show in Finder")
                        onClicked: Qt.openUrlExternally(pluginsPage.details.folderUrl)
                    }
                }
            }

            FormGroup {
                visible: pluginsPage.shown !== "" && pluginsPage.usable && Plugins.settingsOf(pluginsPage.shown).length > 0

                Repeater {
                    model: pluginsPage.shown !== "" ? Plugins.settingsOf(pluginsPage.shown) : []

                    delegate: FormRow {
                        id: settingRow

                        required property var modelData
                        required property int index
                        readonly property string key: settingRow.modelData.key
                        readonly property string type: settingRow.modelData.type
                        readonly property var value: Plugins.setting(pluginsPage.shown, settingRow.key)

                        label: settingRow.modelData.title
                        showSeparator: settingRow.index > 0

                        Switch {
                            visible: settingRow.type === "bool"
                            checked: settingRow.value === true || settingRow.value === "true"
                            onToggled: Plugins.setSetting(pluginsPage.shown, settingRow.key, checked)
                        }
                        SpinBox {
                            visible: settingRow.type === "int"
                            editable: true
                            from: settingRow.modelData.minimum
                            to: settingRow.modelData.maximum
                            value: Number(settingRow.value)
                            onValueModified: Plugins.setSetting(pluginsPage.shown, settingRow.key, value)
                        }
                        ComboBox {
                            visible: settingRow.type === "choice"
                            model: settingRow.modelData.options
                            textRole: "title"
                            valueRole: "value"
                            currentIndex: settingRow.modelData.options.findIndex(option => option.value === String(settingRow.value))
                            onActivated: index => Plugins.setSetting(pluginsPage.shown, settingRow.key, settingRow.modelData.options[index].value)
                        }
                        FilledTextField {
                            visible: settingRow.type !== "bool" && settingRow.type !== "int" && settingRow.type !== "choice"
                            Layout.preferredWidth: 260
                            text: settingRow.value === undefined ? "" : String(settingRow.value)
                            echoMode: settingRow.type === "secret" ? TextInput.Password : TextInput.Normal
                            onEditingFinished: Plugins.setSetting(pluginsPage.shown, settingRow.key, text)
                        }
                    }
                }
            }

            Loader {
                id: pluginPage

                Layout.fillWidth: true
                // A page whose root fills the height gets what the window has left.
                Layout.fillHeight: (pluginPage.item as Item)?.Layout.fillHeight ?? false
                active: pluginsPage.shown !== "" && pluginsPage.usable
                sourceComponent: pluginsPage.shown !== "" && pluginsPage.usable ? Plugins.placeComponent(Plugins.settingsPageOf(pluginsPage.shown)) : null
            }
        }

        // Updates: Sparkle's schedule and the release channel.
        ColumnLayout {
            spacing: 6
            enabled: Updater.available

            FormGroup {
                FormRow {
                    label: qsTr("Check for updates automatically")
                    detail: Updater.lastCheck.getTime() ? qsTr("Last checked %1").arg(Updater.lastCheck.toLocaleString(Qt.locale(), Locale.ShortFormat)) : qsTr("Not checked yet")
                    showSeparator: false

                    Switch {
                        checked: Updater.automaticChecks
                        onToggled: Updater.automaticChecks = checked
                    }
                }
                FormRow {
                    label: qsTr("Download updates automatically")
                    detail: qsTr("Installed when you quit Kode")
                    enabled: Updater.automaticChecks
                    opacity: enabled ? 1 : 0.5

                    Switch {
                        checked: Updater.automaticDownloads
                        onToggled: Updater.automaticDownloads = checked
                    }
                }
                FormRow {
                    label: qsTr("Updates")
                    detail: qsTr("Beta versions bring new features earlier, for testing")

                    ComboBox {
                        focusPolicy: Qt.TabFocus
                        Layout.preferredWidth: 150
                        model: [qsTr("Stable only"), qsTr("Stable and beta")]
                        currentIndex: Updater.betaUpdates ? 1 : 0
                        onActivated: index => Updater.betaUpdates = index === 1
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 10
                Layout.rightMargin: 10
                Layout.topMargin: 6

                Label {
                    Layout.fillWidth: true
                    text: Updater.available ? qsTr("Kode %1").arg(Qt.application.version) : qsTr("This build does not update itself.")
                    font.pointSize: 11
                    color: SystemColors.secondaryLabel
                    wrapMode: Text.Wrap
                }

                Button {
                    focusPolicy: Qt.TabFocus
                    text: qsTr("Check Now")
                    onClicked: Updater.checkForUpdates()
                }
            }

            Item {
                Layout.fillHeight: true
            }
        }
    }
}
