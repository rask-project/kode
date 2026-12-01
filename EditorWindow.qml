pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

import Rask.Application
import Rask.Dialogs
import Rask.Platform
import Rask.Window

import Kode

// An editor window: the sidebar with its folder (hidden without one), its
// splits up to the top (the bars there fill the title bar, after the window
// buttons and the sidebar button), the editor splits (Splits, PaneLayout) each showing one of the open
// documents, the menus, and the file dialogs and "Save changes?" sheet.
// Main.qml keeps the window list and the documents shared by all windows.
ApplicationWindow {
    id: root

    required property Main app
    // Unsaved changes were reviewed: the window closes without asking.
    property bool closeApproved: false
    // Documents left to review before `reviewDone` runs (see review()).
    property list<Document> reviewQueue: []
    property var reviewDone: null
    // The save that runs `afterSaving` once it is done (a remote one answers later).
    property Document savingDocument: null
    property var afterSaving: null
    // Saves waiting for Format on Save: each {document, then}.
    property var formattingSaves: []
    // The folder the sidebar shows; none for a window of files alone.
    property url folder
    property bool sidebarVisible: false
    property real sidebarWidth: 240
    // The panel (Apply Fixes, for now): at the right, or at the bottom under the splits.
    property bool panelVisible: false
    // Where it is and its size are the user's, for every window (Preferences); while its edge is dragged, here only.
    property bool panelAtBottom: Preferences.panelAtBottom
    property real panelWidth: Preferences.panelWidth
    property real panelHeight: Preferences.panelHeight

    // The title bar's height: the sidebar, the splits and the panel at the right reach the window's top.
    readonly property real titleBarHeight: Math.max(root.SafeArea.margins.top, 34)
    readonly property Splits splits: windowSplits
    readonly property EditorPane activeView: windowSplits.activeView as EditorPane
    readonly property Document activeDocument: activeView ? activeView.document : null
    // Null on the start page.
    // A previewed document's text too (Undo, Save…), while its preview shows.
    readonly property EditorView editor: activeDocument && activeDocument.viewer === "" ? activeView.editor : null
    // The active split's plugin viewer (an image's, an SVG's preview): View's zoom goes to it.
    readonly property PluginViewer viewer: activeView ? activeView.viewer : null
    // A viewed file's (not a preview's, whose text Kode undoes): Undo and Redo go to it.
    readonly property PluginViewer fileViewer: viewer && activeDocument && activeDocument.viewer !== "" ? viewer : null

    // Shows `document` in `view` (the active split); an untouched new
    // document it replaces is closed when no other split shows it.
    function showDocument(document: Document, view: EditorPane) {
        const target = view ?? root.activeView;
        if (!target || !document)
            return;
        const replaced = target.untouched && target.document !== document ? target.document : null;
        target.document = document;
        OpenDocuments.touch(document);
        windowSplits.activate(target);
        target.focusEditor();
        if (replaced && !root.app.isShown(replaced))
            OpenDocuments.close(replaced);
    }

    // A sheet, made now: they are made when opened and gone when closed (a window keeps none it does not show).
    function sheet(loader: Loader): var {
        loader.active = true;
        return loader.item;
    }

    // Edit > Analyze Project: the panel on the project's findings; analyzed unless this folder has been (its Analyze runs it again).
    function analyzeProject() {
        windowFixes.project = true;
        panel.page = 0;
        root.panelVisible = true;
        const linters = OpenDocuments.linters;
        if (linters.folder.toString() !== root.folder.toString() && !linters.analyzing)
            linters.analyze(root.folder);
    }

    // Shown or hidden, it slides; moved, it slides out of one place and into the other.
    function movePanel(bottom: bool) {
        if (bottom === root.panelAtBottom)
            return;
        if (!root.panelVisible) {
            Preferences.panelAtBottom = bottom;
            return;
        }
        revealAnimation.stop();
        panelMove.toBottom = bottom;
        panelMove.restart();
    }

    function newDocument() {
        root.showDocument(OpenDocuments.create(), null);
    }

    // Saves `document`, asking for a file when it has none, then runs `then`.
    // With Format on Save, its formatter formats it first (written once that
    // is done); else with Re-indent on save, a split showing it re-indents
    // the lines edited since the last save (one shown nowhere is saved as it is).
    function save(document: Document, then) {
        if (document.fileUrl.toString() !== "" && OpenDocuments.formatters.prepareSave(document, Preferences.formatOnSave)) {
            root.formattingSaves.push({
                document: document,
                then: then
            });
            return;
        }
        if (Preferences.reindentOnSave) {
            const view = root.activeDocument === document ? root.activeView : root.app.viewsOf(document)[0] ?? null;
            view?.editor.reindentEdited();
        }
        if (document.fileUrl.toString() === "") {
            root.saveAs(document, then);
            return;
        }
        root.startSaving(document, then);
        document.save();
    }

    // File > Save All: every modified document, one after another (a new one asks where, in view; Cancel stops).
    function saveAll() {
        const documents = OpenDocuments.modifiedDocuments();
        const next = index => {
            const document = documents[index] as Document;
            if (!document)
                return;
            if (!document.modified) {
                next(index + 1);
                return;
            }
            if (document.fileUrl.toString() === "" && root.activeDocument !== document)
                root.showDocument(document, null);
            root.save(document, () => next(index + 1));
        };
        next(0);
    }

    function startSaving(document: Document, then) {
        root.savingDocument = then ? document : null;
        root.afterSaving = then;
    }

    function saveAs(document: Document, then) {
        saveDialog.document = document;
        saveDialog.then = then;
        saveDialog.selectedFile = document.fileUrl;
        saveDialog.open();
    }

    // Runs `then` once every modified document of `documents` is saved or
    // its changes discarded, asking about each in turn; Cancel stops.
    function review(documents: list<Document>, then) {
        root.reviewQueue = documents.filter(document => document.modified);
        root.reviewDone = then;
        root.reviewNext();
    }

    function reviewNext() {
        if (root.reviewQueue.length === 0) {
            const done = root.reviewDone;
            root.reviewDone = null;
            if (done)
                done();
            return;
        }
        const document = root.reviewQueue[0];
        // The sheet is about the document in view.
        if (root.activeDocument !== document)
            root.showDocument(document, null);
        saveAlert.document = document;
        saveAlert.open();
    }

    function cancelReview() {
        root.reviewQueue = [];
        root.reviewDone = null;
    }

    function closeDocument(document: Document) {
        root.review([document], () => OpenDocuments.close(document));
    }

    // Every open document, unsaved ones asked about first; the windows stay, on the start page.
    function closeAllDocuments() {
        // A copy: the property read stays bound to the list, which shrinks as they close.
        const documents = OpenDocuments.documents.slice();
        root.review(documents, () => {
            for (const document of documents)
                OpenDocuments.close(document as Document);
        });
    }

    // The saved geometry and splits, for the next launch.
    function state(): var {
        return {
            x: root.x,
            y: root.y,
            width: root.width,
            height: root.height,
            visibility: root.visibility === Window.FullScreen ? "fullscreen" : (root.visibility === Window.Maximized ? "maximized" : "normal"),
            splits: windowSplits.state(),
            folder: root.folder.toString(),
            sidebar: root.sidebarVisible,
            sidebarWidth: sidebar.SplitView.preferredWidth,
            panel: root.panelVisible
        };
    }

    width: 1024
    height: 768
    minimumWidth: 400
    minimumHeight: 240
    // Feeds the Window menu and the window switcher; the title bar shows none.
    title: activeDocument ? activeDocument.fileName : (folder.toString() !== "" ? decodeURIComponent(folder.toString().split("/").pop()) : "Kode")
    flags: Qt.Window | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint
    color: "transparent"
    // ApplicationWindow pads its content by the safe area; the title bar draws there itself.
    topPadding: 0

    onClosing: close => {
        // Other windows keep the documents open; the last one ends the app.
        if (root.closeApproved || QuitGuard.quitting || root.app.windows.length > 1 || OpenDocuments.modifiedDocuments().length === 0) {
            root.app.windowClosed(root);
            return;
        }
        close.accepted = false;
        root.review(OpenDocuments.modifiedDocuments(), () => {
            root.closeApproved = true;
            root.close();
        });
    }

    onPanelVisibleChanged: {
        panelMove.stop();
        revealAnimation.to = root.panelVisible ? 1 : 0;
        revealAnimation.restart();
    }
    Component.onCompleted: {
        workArea.reveal = root.panelVisible ? 1 : 0;
        // Kode's shortcuts: the plugins' commands give way to them.
        Plugins.reserveShortcuts(root);
    }

    onActiveChanged: {
        if (active)
            root.app.noteActiveWindow(root);
    }

    NativeWindow {
        id: windowStyle

        window: root
        color: Appearance.dark ? "#1e1e1e" : "#fbfbfb"
        alpha: Preferences.windowOpacity
        blur: Preferences.windowBlur
        unifiedToolbar: root.visibility !== Window.FullScreen
        // Not by the title bar while the pointer is on one of its buttons.
        movable: TitleBarButtons.hovered === 0
        representedFile: root.activeDocument ? root.activeDocument.fileUrl : ""
        documentEdited: root.activeDocument ? root.activeDocument.modified : false
    }

    Splits {
        id: windowSplits

        // The splits' own, not root.activeView: that binding may not have followed yet.
        onActiveViewChanged: {
            const view = windowSplits.activeView as EditorPane;
            if (!view)
                return;
            view.focusEditor();
            if (view.document)
                OpenDocuments.touch(view.document);
        }
    }

    // The editor's right-click menu: the menu bar's actions, with their shortcuts.
    Menu {
        id: editorMenu

        readonly property url file: root.activeDocument ? root.activeDocument.fileUrl : ""

        popupType: Popup.Native

        MenuItem {
            action: goToDefinitionAction
        }
        MenuItem {
            action: switchHeaderSourceAction
        }
        MenuItem {
            action: quickFixAction
        }
        MenuSeparator {}
        MenuItem {
            action: cutAction
        }
        MenuItem {
            action: copyAction
        }
        MenuItem {
            action: pasteAction
        }
        MenuSeparator {}
        MenuItem {
            action: selectNextOccurrenceAction
        }
        MenuItem {
            action: selectBlockAction
        }
        MenuItem {
            action: selectAllAction
        }
        MenuSeparator {}
        MenuItem {
            action: useSelectionForFindAction
        }
        MenuSeparator {}
        MenuItem {
            action: lineCommentAction
        }
        MenuItem {
            action: blockCommentAction
        }
        MenuItem {
            action: reindentAction
        }
        MenuItem {
            action: formatAction
        }
        MenuSeparator {}
        MenuItem {
            action: foldAction
        }
        MenuItem {
            action: unfoldAction
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Copy Path")
            enabled: editorMenu.file.toString() !== ""
            onTriggered: sidebar.copyPath(editorMenu.file)
        }
        MenuItem {
            text: qsTr("Reveal in Finder")
            enabled: editorMenu.file.toString() !== ""
            onTriggered: sidebar.revealInFinder(editorMenu.file)
        }
    }

    // Apply Fixes' list, kept by the window: its scope and what was chosen outlive the panel's page.
    Fixes {
        id: windowFixes

        document: root.activeDocument
        servers: OpenDocuments.languageServers
        linters: OpenDocuments.linters
        formatters: OpenDocuments.formatters
        folder: root.folder
        active: root.panelVisible
    }

    // ⌘K: a file of the window's folder, found by name.
    Loader {
        id: findFile

        active: false
        sourceComponent: FindFile {
            folder: root.folder
            behind: content
            onChosen: file => root.app.openFiles([file], root)
            onClosed: Qt.callLater(() => findFile.active = false)
        }
    }

    FileDialog {
        id: openDialog

        // Else the process's working directory: / from the Finder.
        currentFolder: StandardPaths.writableLocation(StandardPaths.HomeLocation)
        title: qsTr("Open")
        fileMode: FileDialog.OpenFiles
        onAccepted: root.app.openFiles(selectedFiles, root)
    }

    FolderDialog {
        id: folderDialog

        currentFolder: StandardPaths.writableLocation(StandardPaths.HomeLocation)
        title: qsTr("Open Folder")
        onAccepted: root.app.openFiles([selectedFolder], root)
    }

    Loader {
        id: connectToServer

        active: false
        sourceComponent: ConnectToServer {
            behind: content
            window: root
            onClosed: Qt.callLater(() => connectToServer.active = false)
        }
    }

    Connections {
        target: OpenDocuments.formatters

        function onSavable(document: Document) {
            const index = root.formattingSaves.findIndex(waiting => waiting.document === document);
            if (index < 0)
                return;
            const then = root.formattingSaves[index].then;
            root.formattingSaves.splice(index, 1);
            root.startSaving(document, then);
            document.save();
        }
    }

    Connections {
        target: root.savingDocument

        function onSaved() {
            const then = root.afterSaving;
            root.savingDocument = null;
            root.afterSaving = null;
            then();
        }

        function onSaveFailed() {
            root.savingDocument = null;
            root.afterSaving = null;
            root.cancelReview();
        }
    }

    FileDialog {
        id: saveDialog

        property Document document: null
        // Run after a successful save (closing, quitting…).
        property var then: null

        currentFolder: StandardPaths.writableLocation(StandardPaths.HomeLocation)
        title: qsTr("Save As")
        fileMode: FileDialog.SaveFile
        onAccepted: {
            const then = saveDialog.then;
            const document = saveDialog.document;
            saveDialog.then = null;
            saveDialog.document = null;
            if (!document)
                return;
            const file = selectedFile;
            root.startSaving(document, () => {
                RecentDocuments.add(file);
                // Named now, its formatter known: formatted (all of it is new) and saved again.
                if (Preferences.formatOnSave !== Formatters.Off && OpenDocuments.formatters.prepareSave(document, Formatters.WholeDocument)) {
                    root.formattingSaves.push({
                        document: document,
                        then: then
                    });
                    return;
                }
                if (then)
                    then();
            });
            document.saveAs(file);
        }
        onRejected: {
            saveDialog.then = null;
            saveDialog.document = null;
            root.cancelReview();
        }
    }

    Alert {
        id: saveAlert

        property Document document: null

        window: root
        style: Alert.Warning
        text: qsTr("Do you want to save the changes made to “%1”?").arg(document ? document.fileName : "")
        informativeText: qsTr("Your changes will be lost if you don’t save them.")
        buttons: [qsTr("Save"), qsTr("Don’t Save"), qsTr("Cancel")]
        onFinished: button => {
            const document = saveAlert.document;
            saveAlert.document = null;
            if (button === 2 || !document) {
                root.cancelReview();
                return;
            }
            const next = () => {
                root.reviewQueue = root.reviewQueue.filter(queued => queued !== document);
                root.reviewNext();
            };
            if (button === 0)
                root.save(document, next);
            else
                next();
        }
    }

    menuBar: MenuBar {
        Menu {
            id: fileMenu

            readonly property PluginCommands plugins: Plugins.commandsIn("File")

            title: qsTr("File")

            MenuItem {
                action: Action {
                    text: qsTr("New")
                    shortcut: StandardKey.New
                    onTriggered: root.newDocument()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("New Window")
                    shortcut: "Ctrl+Shift+N"
                    onTriggered: root.app.openWindow(null)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Open…")
                    shortcut: StandardKey.Open
                    onTriggered: openDialog.open()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Open Folder…")
                    shortcut: "Ctrl+Shift+O"
                    onTriggered: folderDialog.open()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Connect to Server…")
                    shortcut: "Ctrl+Shift+K"
                    onTriggered: (root.sheet(connectToServer) as ConnectToServer).open()
                }
            }
            Menu {
                id: recentMenu

                title: qsTr("Open Recent")

                Instantiator {
                    model: RecentDocuments.files

                    // Its own Action: Qt syncs a native item added after
                    // the menu was built only when its action changes.
                    delegate: MenuItem {
                        id: recentItem

                        required property url modelData

                        action: Action {
                            onTriggered: root.app.openFiles([recentItem.modelData], root)
                        }
                    }

                    onObjectAdded: (index, object) => {
                        recentMenu.insertItem(index, object);
                        const item = object as MenuItem;
                        item.action.text = Qt.binding(() => OpenDocuments.recentName(item.modelData));
                    }
                    onObjectRemoved: (index, object) => recentMenu.removeItem(object)
                }
                MenuSeparator {}
                MenuItem {
                    action: Action {
                        text: qsTr("Clear Menu")
                        enabled: RecentDocuments.files.length > 0
                        onTriggered: RecentDocuments.clear()
                    }
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Save")
                    shortcut: StandardKey.Save
                    enabled: root.activeDocument !== null
                    onTriggered: root.save(root.activeDocument, null)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Save As…")
                    shortcut: StandardKey.SaveAs
                    enabled: root.activeDocument !== null
                    onTriggered: root.saveAs(root.activeDocument, null)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Save All")
                    // ⌥⌘S, as Xcode's.
                    shortcut: "Ctrl+Alt+S"
                    enabled: OpenDocuments.anyModified
                    onTriggered: root.saveAll()
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Close Document")
                    shortcut: StandardKey.Close
                    enabled: root.activeDocument !== null
                    onTriggered: root.closeDocument(root.activeDocument)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Close All Documents")
                    shortcut: "Ctrl+Shift+W"
                    enabled: OpenDocuments.count > 0
                    onTriggered: root.closeAllDocuments()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Close Folder")
                    enabled: root.folder.toString() !== ""
                    onTriggered: {
                        root.app.saveFolder(root);
                        root.folder = "";
                        root.sidebarVisible = false;
                    }
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Close Window")
                    // ⇧⌘W closes all documents.
                    shortcut: "Ctrl+Alt+W"
                    onTriggered: root.close()
                }
            }
            MenuSeparator {
                visible: fileMenu.plugins.count > 0
            }

            // The plugins' commands for this menu (their manifests').
            Instantiator {
                model: fileMenu.plugins

                delegate: PluginMenuItem {}

                onObjectAdded: (index, object) => {
                    fileMenu.addItem(object);
                    (object as PluginMenuItem).added();
                }
                onObjectRemoved: (index, object) => fileMenu.removeItem(object)
            }
        }
        Menu {
            id: editMenu

            readonly property PluginCommands plugins: Plugins.commandsIn("Edit")

            title: qsTr("Edit")

            MenuItem {
                action: Action {
                    text: qsTr("Undo")
                    enabled: root.fileViewer ? root.fileViewer.canUndo : (root.editor?.canUndo ?? false)
                    shortcut: StandardKey.Undo
                    onTriggered: root.fileViewer ? root.fileViewer.undo() : root.editor.undo()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Redo")
                    enabled: root.fileViewer ? root.fileViewer.canRedo : (root.editor?.canRedo ?? false)
                    shortcut: StandardKey.Redo
                    onTriggered: root.fileViewer ? root.fileViewer.redo() : root.editor.redo()
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    id: cutAction

                    text: qsTr("Cut")
                    // The sidebar's file while its tree has the focus, as in the Finder.
                    enabled: sidebar.treeFocused ? sidebar.canCut : (root.editor?.hasSelection ?? false)
                    shortcut: StandardKey.Cut
                    onTriggered: sidebar.treeFocused ? sidebar.cutSelected(true) : root.editor.cut()
                }
            }
            MenuItem {
                action: Action {
                    id: copyAction

                    text: qsTr("Copy")
                    enabled: sidebar.treeFocused || (root.editor?.hasSelection ?? false)
                    shortcut: StandardKey.Copy
                    onTriggered: sidebar.treeFocused ? sidebar.cutSelected(false) : root.editor.copy()
                }
            }
            MenuItem {
                action: Action {
                    id: pasteAction

                    text: qsTr("Paste")
                    enabled: sidebar.treeFocused ? sidebar.canPaste : (root.editor?.canPaste ?? false)
                    shortcut: StandardKey.Paste
                    onTriggered: sidebar.treeFocused ? sidebar.pasteHere() : root.editor.paste()
                }
            }
            MenuItem {
                action: Action {
                    id: selectAllAction

                    text: qsTr("Select All")
                    enabled: root.editor !== null
                    shortcut: StandardKey.SelectAll
                    onTriggered: root.editor.selectAll()
                }
            }
            MenuItem {
                action: Action {
                    id: selectNextOccurrenceAction

                    // ⌃D: ⌘D splits. Typing then happens at every one.
                    text: qsTr("Select Next Occurrence")
                    enabled: root.editor !== null
                    shortcut: "Meta+D"
                    onTriggered: root.editor.selectNextOccurrence()
                }
            }
            MenuItem {
                // As Qt Creator's Select Block Up; again for the block around it.
                action: Action {
                    id: selectBlockAction

                    text: qsTr("Select Block")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+U"
                    onTriggered: root.editor.selectBlock()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Unselect Block")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+Shift+U"
                    onTriggered: root.editor.unselectBlock()
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Shift Right")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+]"
                    onTriggered: root.editor.indent()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Shift Left")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+["
                    onTriggered: root.editor.outdent()
                }
            }
            MenuItem {
                // ⌘/ as in Xcode, VS Code and Qt Creator.
                action: Action {
                    id: lineCommentAction

                    text: qsTr("Toggle Line Comment")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+/"
                    onTriggered: root.editor.toggleLineComment()
                }
            }
            MenuItem {
                action: Action {
                    id: blockCommentAction

                    text: qsTr("Toggle Block Comment")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+Alt+/"
                    onTriggered: root.editor.toggleBlockComment()
                }
            }
            MenuItem {
                // As in Xcode.
                action: Action {
                    id: reindentAction

                    text: qsTr("Re-Indent")
                    enabled: root.editor !== null
                    shortcut: "Meta+I"
                    onTriggered: root.editor.reindent()
                }
            }
            MenuItem {
                // ⌃⇧I, as Xcode's Format File: the language's formatter (clang-format, ruff, prettier…).
                action: Action {
                    id: formatAction

                    text: root.editor?.hasSelection ? qsTr("Format Selection") : qsTr("Format Document")
                    // A formatter for its syntax (here, or on its host: unknown until asked), else its language server's.
                    enabled: {
                        const document = root.activeDocument;
                        if (document === null)
                            return false;
                        const host = OpenDocuments.formatters.hostOf(document.fileUrl);
                        const syntaxes = host === "" ? OpenDocuments.formatters.syntaxes : OpenDocuments.formatters.hostSyntaxes[host];
                        return syntaxes === undefined || syntaxes.includes(document.textDocument.syntax) || document.textDocument.languageServerFormats;
                    }
                    shortcut: "Meta+Shift+I"
                    onTriggered: OpenDocuments.formatters.format(root.activeDocument, root.editor.selectionStart, root.editor.selectionEnd)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Show Completions")
                    enabled: (root.editor?.document?.languageServer ?? "") !== ""
                    // ⌃Space, as in Xcode and VS Code.
                    shortcut: "Meta+Space"
                    onTriggered: root.activeView.showCompletions()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Suggest")
                    enabled: (root.editor?.suggester ?? null) !== null
                    // ⌃G, as llama.cpp's plugins.
                    shortcut: "Meta+G"
                    onTriggered: root.activeView.suggest()
                }
            }
            MenuItem {
                action: Action {
                    id: quickFixAction

                    text: qsTr("Quick Fix…")
                    enabled: (root.editor?.document?.languageServer ?? "") !== ""
                    // ⌥Return, as Qt Creator's Alt+Return.
                    shortcut: "Alt+Return"
                    onTriggered: root.activeView.quickFix()
                }
            }
            MenuItem {
                action: Action {
                    id: applyFixesAction

                    text: qsTr("Apply Fixes…")
                    enabled: (root.editor?.document?.languageServer ?? "") !== ""
                    shortcut: "Alt+Shift+Return"
                    onTriggered: {
                        windowFixes.project = false;
                        panel.page = 0;
                        root.panelVisible = true;
                    }
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Analyze Project…")
                    // Its folder's files, by each language's linter (Settings > Linters; a host's: Settings > Remote).
                    enabled: root.folder.toString() !== ""
                    // ⇧⌘B, as Xcode's Analyze.
                    shortcut: "Ctrl+Shift+B"
                    onTriggered: root.analyzeProject()
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Go to Line…")
                    enabled: root.activeDocument !== null
                    shortcut: "Ctrl+L"
                    onTriggered: root.activeView.showGoToLine()
                }
            }
            Menu {
                title: qsTr("Find")

                MenuItem {
                    action: Action {
                        text: qsTr("Find…")
                        enabled: root.activeDocument !== null
                        shortcut: StandardKey.Find
                        onTriggered: root.activeView.showSearch(false)
                    }
                }
                MenuItem {
                    action: Action {
                        text: qsTr("Find and Replace…")
                        enabled: root.activeDocument !== null
                        shortcut: "Ctrl+R"
                        onTriggered: root.activeView.showSearch(true)
                    }
                }
                MenuItem {
                    action: Action {
                        text: qsTr("Find Next")
                        enabled: (root.editor?.searchMatchCount ?? 0) > 0
                        shortcut: StandardKey.FindNext
                        onTriggered: root.editor.findNext()
                    }
                }
                MenuItem {
                    action: Action {
                        text: qsTr("Find Previous")
                        enabled: (root.editor?.searchMatchCount ?? 0) > 0
                        shortcut: StandardKey.FindPrevious
                        onTriggered: root.editor.findPrevious()
                    }
                }
                MenuItem {
                    action: Action {
                        id: useSelectionForFindAction

                        text: qsTr("Use Selection for Find")
                        enabled: root.editor?.hasSelection ?? false
                        shortcut: "Ctrl+E"
                        onTriggered: root.activeView.useSelectionForFind()
                    }
                }
            }
            MenuSeparator {
                visible: editMenu.plugins.count > 0
            }

            // The plugins' commands for this menu (their manifests').
            Instantiator {
                model: editMenu.plugins

                delegate: PluginMenuItem {}

                onObjectAdded: (index, object) => {
                    editMenu.addItem(object);
                    (object as PluginMenuItem).added();
                }
                onObjectRemoved: (index, object) => editMenu.removeItem(object)
            }
        }
        Menu {
            id: viewMenu

            readonly property PluginCommands plugins: Plugins.commandsIn("View")

            title: qsTr("View")

            MenuItem {
                // ⌃⌘S as the system's apps (⌘0, Xcode's, is Actual Size here).
                action: Action {
                    text: root.sidebarVisible ? qsTr("Hide Sidebar") : qsTr("Show Sidebar")
                    shortcut: "Ctrl+Meta+S"
                    onTriggered: root.sidebarVisible = !root.sidebarVisible
                }
            }
            MenuItem {
                action: Action {
                    text: root.panelVisible ? qsTr("Hide Panel") : qsTr("Show Panel")
                    // ⌥⌘0, as Xcode's inspectors.
                    shortcut: "Ctrl+Alt+0"
                    onTriggered: root.panelVisible = !root.panelVisible
                }
            }
            MenuItem {
                // ⇧⌘. as in the Finder.
                action: Action {
                    text: qsTr("Show Hidden Files")
                    checkable: true
                    checked: Preferences.showHiddenFiles
                    shortcut: "Ctrl+Shift+."
                    onTriggered: Preferences.showHiddenFiles = checked
                }
            }
            MenuItem {
                action: Action {
                    id: collapseAllAction

                    text: qsTr("Collapse All Folders")
                    shortcut: "Ctrl+Alt+-"
                    enabled: root.sidebarVisible && root.folder.toString() !== ""
                    onTriggered: sidebar.collapseAll()
                }
            }
            MenuSeparator {}
            MenuItem {
                // ⌥⌘↩, as Xcode's canvas.
                action: Action {
                    text: qsTr("Show Source")
                    checkable: true
                    checked: root.activeView?.showingSource ?? false
                    enabled: root.activeView?.previewable ?? false
                    shortcut: "Ctrl+Alt+Return"
                    onTriggered: root.activeView.toggleSource()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Wrap Lines")
                    checkable: true
                    checked: Preferences.wrap
                    onTriggered: Preferences.wrap = checked
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Show Invisibles")
                    checkable: true
                    checked: Preferences.showInvisibles
                    onTriggered: Preferences.showInvisibles = checked
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Show Indent Guides")
                    checkable: true
                    checked: Preferences.showIndentGuides
                    onTriggered: Preferences.showIndentGuides = checked
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Show Minimap")
                    checkable: true
                    checked: Preferences.showMinimap
                    onTriggered: Preferences.showMinimap = checked
                }
            }
            // As in Xcode's Editor > Code Folding.
            Menu {
                title: qsTr("Code Folding")

                MenuItem {
                    action: Action {
                        id: foldAction

                        text: qsTr("Fold")
                        shortcut: "Ctrl+Alt+Left"
                        enabled: root.editor !== null
                        onTriggered: root.editor.fold()
                    }
                }
                MenuItem {
                    action: Action {
                        id: unfoldAction

                        text: qsTr("Unfold")
                        shortcut: "Ctrl+Alt+Right"
                        enabled: root.editor !== null
                        onTriggered: root.editor.unfold()
                    }
                }
                MenuItem {
                    action: Action {
                        text: qsTr("Unfold All")
                        shortcut: "Ctrl+Alt+Shift+Right"
                        enabled: root.editor !== null
                        onTriggered: root.editor.unfoldAll()
                    }
                }
            }
            MenuSeparator {}
            Menu {
                id: themeMenu

                title: qsTr("Theme")

                Instantiator {
                    model: Syntaxes.themes

                    delegate: MenuItem {
                        required property string modelData

                        text: modelData
                        checkable: true
                        checked: Syntaxes.themeFamily(Preferences.theme) === modelData
                        onTriggered: Preferences.theme = modelData
                    }

                    onObjectAdded: (index, object) => themeMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => themeMenu.removeItem(object)
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Bigger")
                    shortcut: StandardKey.ZoomIn
                    enabled: root.viewer !== null || Preferences.fontSize < Preferences.largestFontSize
                    onTriggered: root.viewer ? root.viewer.zoom(1) : Preferences.fontSize += 1
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Smaller")
                    shortcut: StandardKey.ZoomOut
                    enabled: root.viewer !== null || Preferences.fontSize > Preferences.smallestFontSize
                    onTriggered: root.viewer ? root.viewer.zoom(-1) : Preferences.fontSize -= 1
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Actual Size")
                    shortcut: "Ctrl+0"
                    enabled: root.viewer !== null || Preferences.fontSize !== Preferences.defaultFontSize
                    onTriggered: root.viewer ? root.viewer.zoom(0) : Preferences.fontSize = Preferences.defaultFontSize
                }
            }
            MenuSeparator {
                visible: viewMenu.plugins.count > 0
            }

            // The plugins' commands for this menu (their manifests').
            Instantiator {
                model: viewMenu.plugins

                delegate: PluginMenuItem {}

                onObjectAdded: (index, object) => {
                    viewMenu.addItem(object);
                    (object as PluginMenuItem).added();
                }
                onObjectRemoved: (index, object) => viewMenu.removeItem(object)
            }
        }
        Menu {
            id: navigateMenu

            readonly property PluginCommands plugins: Plugins.commandsIn("Navigate")

            title: qsTr("Navigate")

            MenuItem {
                action: Action {
                    text: qsTr("Find File…")
                    enabled: root.folder.toString() !== ""
                    // ⌘K, as Qt Creator's Locate.
                    shortcut: "Ctrl+K"
                    onTriggered: (root.sheet(findFile) as FindFile).open()
                }
            }
            MenuItem {
                action: Action {
                    id: goToDefinitionAction

                    text: qsTr("Go to Definition")
                    // F2 renames in the sidebar while it has the focus.
                    enabled: (root.editor?.document?.languageServer ?? "") !== "" && !sidebar.treeFocused
                    shortcut: "F2"
                    onTriggered: root.activeView.goToDefinition(root.editor.cursorPosition)
                }
            }
            MenuItem {
                action: Action {
                    id: switchHeaderSourceAction

                    text: qsTr("Switch Header/Source")
                    enabled: (root.activeDocument?.fileUrl.toString() ?? "") !== "" && ["C", "C++", "ISO C++", "Objective-C", "Objective-C++"].includes(root.editor?.syntax ?? "")
                    shortcut: "F4"
                    onTriggered: root.activeView.switchHeaderSource()
                }
            }
            MenuSeparator {}

            MenuItem {
                action: Action {
                    text: qsTr("Go Back")
                    enabled: root.activeView?.history.canGoBack ?? false
                    shortcut: "Meta+Ctrl+Left"
                    onTriggered: root.activeView.goBack()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Go Forward")
                    enabled: root.activeView?.history.canGoForward ?? false
                    shortcut: "Meta+Ctrl+Right"
                    onTriggered: root.activeView.goForward()
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Next Document")
                    enabled: OpenDocuments.count > 1
                    shortcut: "Ctrl+}"
                    onTriggered: root.app.showAdjacentDocument(root, 1)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Previous Document")
                    enabled: OpenDocuments.count > 1
                    shortcut: "Ctrl+{"
                    onTriggered: root.app.showAdjacentDocument(root, -1)
                }
            }
            MenuSeparator {
                visible: navigateMenu.plugins.count > 0
            }

            // The plugins' commands for this menu (their manifests').
            Instantiator {
                model: navigateMenu.plugins

                delegate: PluginMenuItem {}

                onObjectAdded: (index, object) => {
                    navigateMenu.addItem(object);
                    (object as PluginMenuItem).added();
                }
                onObjectRemoved: (index, object) => navigateMenu.removeItem(object)
            }
        }
        // Tools: the plugins' (before Window), shown while one puts a command there.
        Instantiator {
            model: Plugins.commandsIn("Tools").count > 0 ? 1 : 0

            delegate: Menu {
                id: toolsMenu

                title: qsTr("Tools")

                Instantiator {
                    model: Plugins.commandsIn("Tools")

                    delegate: PluginMenuItem {}

                    onObjectAdded: (index, object) => {
                        toolsMenu.insertItem(index, object);
                        (object as PluginMenuItem).added();
                    }
                    onObjectRemoved: (index, object) => toolsMenu.removeItem(object)
                }
            }

            onObjectAdded: (index, object) => root.menuBar.insertMenu(4, object)
            onObjectRemoved: (index, object) => root.menuBar.removeMenu(object)
        }
        Menu {
            id: windowMenu

            // Where the list of windows starts: after the items above it.
            readonly property int windowListOffset: 9

            title: qsTr("Window")

            MenuItem {
                action: Action {
                    text: qsTr("Minimize")
                    shortcut: "Ctrl+M"
                    onTriggered: root.showMinimized()
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Zoom")
                    onTriggered: root.visibility === Window.Maximized ? root.showNormal() : root.showMaximized()
                }
            }
            MenuSeparator {}
            MenuItem {
                action: Action {
                    text: qsTr("Split Side by Side")
                    enabled: root.activeView !== null
                    shortcut: "Ctrl+D"
                    onTriggered: windowSplits.split(root.activeView, Qt.Horizontal, {
                        document: root.activeDocument
                    })
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Split Top and Bottom")
                    enabled: root.activeView !== null
                    shortcut: "Ctrl+Shift+D"
                    onTriggered: windowSplits.split(root.activeView, Qt.Vertical, {
                        document: root.activeDocument
                    })
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Remove Split")
                    enabled: windowSplits.count > 1
                    shortcut: "Ctrl+Alt+D"
                    onTriggered: windowSplits.remove(root.activeView)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Next Split")
                    enabled: windowSplits.count > 1
                    shortcut: "Ctrl+Alt+]"
                    onTriggered: windowSplits.activateAdjacent(1)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Previous Split")
                    enabled: windowSplits.count > 1
                    shortcut: "Ctrl+Alt+["
                    onTriggered: windowSplits.activateAdjacent(-1)
                }
            }
            MenuSeparator {}

            // Every window by name, the active one checked.
            Instantiator {
                model: root.app.windows

                delegate: MenuItem {
                    id: windowEntry

                    required property EditorWindow modelData

                    text: modelData.title
                    checkable: true
                    checked: modelData === root
                    onTriggered: {
                        windowEntry.checked = Qt.binding(() => windowEntry.modelData === root);
                        windowEntry.modelData.raise();
                        windowEntry.modelData.requestActivate();
                    }
                }

                onObjectAdded: (index, object) => windowMenu.insertItem(windowMenu.windowListOffset + index, object)
                onObjectRemoved: (index, object) => windowMenu.removeItem(object)
            }
        }
        // English on purpose: Qt moves these into the app menu by matching
        // "Settings" and "About".
        Menu {
            title: qsTr("Help")

            MenuItem {
                action: Action {
                    text: "Settings…"
                    shortcut: StandardKey.Preferences
                    onTriggered: root.app.showSettings()
                }
            }
            MenuItem {
                text: "About Kode"
                onTriggered: root.app.showAbout()
            }
            MenuItem {
                text: "About Qt"
                onTriggered: root.app.showAboutQt()
            }
        }
    }

    // What the sheets blur: everything but the overlay.
    Item {
        id: content

        anchors.fill: parent

        SplitView {
            anchors.fill: parent
            orientation: Qt.Horizontal

            handle: DividerHandle {
                color: Qt.alpha(SystemColors.label, 0.12)
            }

            Sidebar {
                id: sidebar

                onFindFileRequested: (root.sheet(findFile) as FindFile).open()

                visible: root.sidebarVisible
                SplitView.preferredWidth: root.sidebarWidth
                SplitView.minimumWidth: 160
                SplitView.maximumWidth: 480
                folder: root.folder
                currentFile: root.activeDocument ? root.activeDocument.fileUrl : ""
                topInset: root.titleBarHeight
                nativeWindow: windowStyle
                cutAction: cutAction
                copyAction: copyAction
                pasteAction: pasteAction
                collapseAllAction: collapseAllAction
                onFileChosen: file => root.app.openFiles([file], root)
                onOpenFolderRequested: folderDialog.open()
                onFolderChosen: folder => root.app.openFolder(folder, root)
                // Its documents close first (unsaved ones asked about); Cancel keeps it all.
                onTrashRequested: url => {
                    const documents = OpenDocuments.documentsIn(url);
                    root.review(documents, () => {
                        if (!sidebar.trash(url))
                            return;
                        for (const document of documents)
                            OpenDocuments.close(document as Document);
                    });
                }
            }

            // Beside the sidebar: the splits and the panel, the status bar under them (the sidebar goes to the bottom).
            Item {
                SplitView.fillWidth: true
                // The sidebar gives way before the editor (and the panel beside it) gets too narrow.
                SplitView.minimumWidth: 240 + (root.panelVisible && !root.panelAtBottom ? 260 : 0)

                // The splits and the panel, at their right or under them.
                Item {
                    id: workArea

                    // 0 hidden … 1 shown: the panel slides in and out.
                    property real reveal: 0
                    // Where a dragged panel would go: "right", "bottom" or "" (stays).
                    property string dropTarget: ""
                    property bool dragging: false
                    readonly property real extent: root.panelAtBottom ? Math.max(0, Math.min(root.panelHeight, height - 120)) : Math.max(0, Math.min(root.panelWidth, width - 240))

                    function targetAt(position: point): string {
                        const local = workArea.mapFromItem(null, position.x, position.y);
                        if (local.x < 0 || local.y < 0 || local.x > workArea.width || local.y > workArea.height)
                            return "";
                        if (local.y > workArea.height * 0.6)
                            return "bottom";
                        return local.x > workArea.width * 0.6 ? "right" : "";
                    }

                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: statusBar.top

                    PaneLayout {
                        width: root.panelAtBottom ? workArea.width : panel.x
                        height: root.panelAtBottom ? panel.y : workArea.height
                        splits: windowSplits
                        // Those at the top fill the title bar; at its left, after the sidebar button.
                        topInset: root.titleBarHeight
                        leadingInset: root.sidebarVisible ? 0 : sidebarButton.x + sidebarButton.width - 6
                        // Before the panel button, unless the panel is under it (none with the panel at the bottom).
                        trailingInset: root.panelAtBottom || workArea.width - panel.x >= 40 ? 0 : root.width - panelButton.x - 6
                        nativeWindow: windowStyle
                        onDocumentChosen: (view, document) => root.showDocument(document, view)
                        onReviewRequested: (document, action) => root.review([document], action)
                        onCloseDocumentRequested: document => root.closeDocument(document)
                        onNewDocumentRequested: root.newDocument()
                        onOpenRequested: openDialog.open()
                        onOpenFolderRequested: folderDialog.open()
                        onConnectToServerRequested: (root.sheet(connectToServer) as ConnectToServer).open()
                        onRecentFolderChosen: folder => root.app.openFolder(folder, root)
                        onContextMenuRequested: editorMenu.popup()
                        onApplyFixesRequested: applyFixesAction.trigger()
                    }

                    Panel {
                        id: panel

                        x: root.panelAtBottom ? 0 : workArea.width - workArea.extent * workArea.reveal
                        y: root.panelAtBottom ? workArea.height - workArea.extent * workArea.reveal : 0
                        width: root.panelAtBottom ? workArea.width : workArea.extent
                        height: root.panelAtBottom ? workArea.extent : workArea.height
                        visible: workArea.reveal > 0
                        atBottom: root.panelAtBottom
                        fixes: windowFixes
                        document: root.activeDocument
                        folder: root.folder
                        topInset: root.titleBarHeight
                        nativeWindow: windowStyle
                        onPlaceChosen: (file, line, column, position) => {
                            if (root.activeDocument !== null && (file.toString() === "" || file === root.activeDocument.fileUrl))
                                root.activeView.showPosition(position);
                            else
                                root.activeView.goToLocation({
                                    file: file,
                                    line: line,
                                    column: column
                                });
                        }
                        onMoveDragged: position => {
                            workArea.dragging = true;
                            workArea.dropTarget = workArea.targetAt(position);
                        }
                        onMoveDropped: {
                            workArea.dragging = false;
                            if (workArea.dropTarget !== "")
                                root.movePanel(workArea.dropTarget === "bottom");
                            workArea.dropTarget = "";
                        }
                    }

                    // Its edge toward the splits, dragged: its width (height at the bottom).
                    Item {
                        visible: panel.visible && !panelMove.running
                        x: root.panelAtBottom ? 0 : panel.x - 4
                        y: root.panelAtBottom ? panel.y - 4 : 0
                        width: root.panelAtBottom ? workArea.width : 9
                        height: root.panelAtBottom ? 9 : workArea.height

                        HoverHandler {
                            cursorShape: root.panelAtBottom ? Qt.SplitVCursor : Qt.SplitHCursor
                        }
                        DragHandler {
                            id: resize

                            property real start: 0

                            target: null
                            xAxis.enabled: !root.panelAtBottom
                            yAxis.enabled: root.panelAtBottom
                            onActiveChanged: {
                                if (active) {
                                    resize.start = workArea.extent;
                                    return;
                                }
                                Preferences.panelWidth = Math.round(root.panelWidth);
                                Preferences.panelHeight = Math.round(root.panelHeight);
                                root.panelWidth = Qt.binding(() => Preferences.panelWidth);
                                root.panelHeight = Qt.binding(() => Preferences.panelHeight);
                            }
                            onTranslationChanged: {
                                if (!active)
                                    return;
                                if (root.panelAtBottom)
                                    root.panelHeight = Math.max(120, Math.min(resize.start - translation.y, workArea.height - 120));
                                else
                                    root.panelWidth = Math.max(260, Math.min(resize.start - translation.x, workArea.width - 240));
                            }
                        }
                    }

                    // While its header is dragged: where it would go.
                    Rectangle {
                        readonly property bool atBottom: workArea.dropTarget === "bottom"
                        readonly property real size: atBottom ? Math.min(root.panelHeight, workArea.height - 120) : Math.min(root.panelWidth, workArea.width - 240)

                        visible: workArea.dragging && workArea.dropTarget !== ""
                        x: (atBottom ? 0 : workArea.width - size) + 4
                        y: (atBottom ? workArea.height - size : root.titleBarHeight) + 4
                        width: (atBottom ? workArea.width : size) - 8
                        height: (atBottom ? size : workArea.height - root.titleBarHeight) - 8
                        radius: 8
                        color: Qt.alpha(SystemColors.controlAccent, 0.14)
                        border.width: 1
                        border.color: Qt.alpha(SystemColors.controlAccent, 0.6)

                        Behavior on x {
                            NumberAnimation {
                                duration: 150
                                easing.type: Easing.OutCubic
                            }
                        }
                        Behavior on y {
                            NumberAnimation {
                                duration: 150
                                easing.type: Easing.OutCubic
                            }
                        }
                        Behavior on width {
                            NumberAnimation {
                                duration: 150
                                easing.type: Easing.OutCubic
                            }
                        }
                        Behavior on height {
                            NumberAnimation {
                                duration: 150
                                easing.type: Easing.OutCubic
                            }
                        }
                    }

                    // Shown or hidden: it slides.
                    NumberAnimation {
                        id: revealAnimation

                        target: workArea
                        property: "reveal"
                        duration: 200
                        easing.type: Easing.OutCubic
                    }

                    // Moved: out of one place, into the other.
                    SequentialAnimation {
                        id: panelMove

                        property bool toBottom: false

                        NumberAnimation {
                            target: workArea
                            property: "reveal"
                            to: 0
                            duration: 140
                            easing.type: Easing.InCubic
                        }
                        ScriptAction {
                            script: Preferences.panelAtBottom = panelMove.toBottom
                        }
                        NumberAnimation {
                            target: workArea
                            property: "reveal"
                            to: 1
                            duration: 220
                            easing.type: Easing.OutCubic
                        }
                    }
                }

                // The language server at its right; with the panel at the bottom, its pages.
                WindowStatusBar {
                    id: statusBar

                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    currentText: root.activeDocument ? root.activeDocument.textDocument : null
                    folder: root.folder
                    pages: panel.pages
                    pageIcons: panel.icons
                    pagesShown: root.panelAtBottom
                    currentPage: root.panelVisible ? panel.page : -1
                    onPageActivated: index => {
                        if (root.panelVisible && panel.page === index) {
                            root.panelVisible = false;
                            return;
                        }
                        panel.page = index;
                        root.panelVisible = true;
                    }
                }
            }
        }
    }

    // After the window buttons, as Xcode's: it stays there with the sidebar hidden.
    TitleBarButton {
        id: sidebarButton

        x: 8 + (root.visibility === Window.FullScreen ? 0 : windowStyle.leadingInset)
        y: (root.titleBarHeight - height) / 2
        icon.name: "sidebar.left"
        Accessible.name: root.sidebarVisible ? qsTr("Hide sidebar") : qsTr("Show sidebar")
        toolTip: root.sidebarVisible ? qsTr("Hide Sidebar") : qsTr("Show Sidebar")
        onClicked: root.sidebarVisible = !root.sidebarVisible
    }

    // At the title bar's right, as Xcode's inspectors' button: it stays there with the panel hidden.
    // With the panel at the bottom, its pages' buttons in the status bar do this.
    TitleBarButton {
        id: panelButton

        visible: !root.panelAtBottom
        x: root.width - width - 8
        y: (root.titleBarHeight - height) / 2
        icon.name: "sidebar.right"
        Accessible.name: root.panelVisible ? qsTr("Hide panel") : qsTr("Show panel")
        toolTip: root.panelVisible ? qsTr("Hide Panel") : qsTr("Show Panel")
        onClicked: root.panelVisible = !root.panelVisible
    }

    // Ctrl+Tab, Ctrl+Shift+Tab: the active split's switcher (Meta is Control on macOS).
    Shortcut {
        sequences: ["Meta+Tab"]
        enabled: root.activeView !== null
        onActivated: root.activeView.switchDocuments(1)
    }
    Shortcut {
        sequences: ["Meta+Shift+Tab", "Meta+Backtab", "Meta+Shift+Backtab"]
        enabled: root.activeView !== null
        onActivated: root.activeView.switchDocuments(-1)
    }

    // Files dropped on the window open in the split they were dropped on.
    DropArea {
        id: dropArea

        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: drop => {
            if (!drop.hasUrls)
                return;
            const target = windowSplits.views.find(view => {
                const pane = view as EditorPane;
                return pane.contains(pane.mapFromItem(dropArea, drop.x, drop.y));
            });
            if (target)
                windowSplits.activate(target);
            root.app.openFiles(drop.urls, root);
            drop.acceptProposedAction();
        }
    }
}
