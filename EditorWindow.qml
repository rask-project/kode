pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

import Rask.Application
import Rask.Dialogs
import Rask.Controls as Rask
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
    property var reviewCancelled: null
    // The save that runs `afterSaving` once it is done (a remote one answers later).
    property Document savingDocument: null
    property var afterSaving: null
    // Saves waiting for Format on Save: each {document, then}.
    property var formattingSaves: []
    // The folder the sidebar shows; none for a window of files alone.
    property url folder
    property bool sidebarVisible: false
    property real sidebarWidth: 240
    // The panels, as Xcode's inspectors (at the right, the whole height) and its debug area (at the bottom, under
    // the splits): each shows one of the pages placed on its side, shown or hidden on its own.
    property bool panelVisible: false
    property bool bottomPanelVisible: false
    // The page each shows (a key: "kode/fixes", "plugin/Component"); empty or moved away: its side's first.
    property string rightPageKey
    property string bottomPageKey
    // Their sizes are the user's, for every window (Preferences); while an edge is dragged, here only.
    property real panelWidth: Preferences.panelWidth
    property real panelHeight: Preferences.panelHeight
    // Every panel page, Kode's then the plugins', and each side's: where the user put it, else where it asks to be.
    readonly property var panelPages: [
        {
            key: "kode/search",
            title: qsTr("Search"),
            icon: "magnifyingglass",
            at: "bottom"
        },
        {
            key: "kode/fixes",
            title: qsTr("Apply Fixes"),
            icon: "wrench.and.screwdriver",
            at: "right"
        }
    ].concat(panelPlaces.shown)
    readonly property var rightPages: panelPages.filter(page => !root.isAtBottom(page))
    readonly property var bottomPages: panelPages.filter(page => root.isAtBottom(page))
    readonly property string rightPage: rightPages.some(page => page.key === rightPageKey) ? rightPageKey : (rightPages[0]?.key ?? "")
    readonly property string bottomPage: bottomPages.some(page => page.key === bottomPageKey) ? bottomPageKey : (bottomPages[0]?.key ?? "")
    readonly property bool rightShown: panelVisible && rightPages.length > 0
    readonly property bool bottomShown: bottomPanelVisible && bottomPages.length > 0

    // The title bar's height: the sidebar, the splits and the panel at the right reach the window's top.
    readonly property real titleBarHeight: Math.max(root.SafeArea.margins.top, 34)
    readonly property Splits splits: windowSplits
    // What this window has open; other windows have their own.
    readonly property WindowDocuments documents: windowDocuments
    readonly property EditorPane activeView: windowSplits.activeView as EditorPane
    readonly property Document activeDocument: activeView ? activeView.document : null
    // Null on the start page.
    // A previewed document's text too (Undo, Save…), while its preview shows.
    readonly property EditorView editor: activeDocument && activeDocument.viewer === "" ? activeView.editor : null
    // Text with the focus outside the editor (a field, a plugin's page): the clipboard's actions
    // left to it, their keys reaching it.
    readonly property bool textElsewhere: activeFocusItem !== null && activeFocusItem !== editor && "selectedText" in activeFocusItem
    readonly property EditorView clipboardEditor: textElsewhere ? null : editor
    // The active split's plugin viewer (an image's, an SVG's preview): View's zoom goes to it.
    readonly property PluginViewer viewer: activeView ? activeView.viewer : null
    // A viewed file's (not a preview's, whose text Kode undoes): Undo and Redo go to it.
    readonly property PluginViewer fileViewer: viewer && activeDocument && activeDocument.viewer !== "" ? viewer : null

    // The plugins' panel pages this folder shows (a page's folderContains: CMake's for a CMakeLists.txt).
    FolderPlaces {
        id: panelPlaces

        folder: root.folder
        places: Plugins.panelPages
    }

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
        if (replaced && !windowSplits.views.some(view => (view as EditorPane).document === replaced))
            root.app.release(root, [replaced]);
    }

    // The document the last preview opened (Workspace.preview()): closed when the next shows another, unless edited or in another split.
    property Document previewed: null

    function previewFile(file: url, line: int) {
        const target = root.activeView;
        if (!target)
            return;
        const known = OpenDocuments.find(file);
        const document = known ?? OpenDocuments.open(file);
        if (!document)
            return;
        const previous = root.previewed;
        const replaced = target.untouched && target.document !== document ? target.document : null;
        if (target.document !== document) {
            target.document = document;
            OpenDocuments.touch(document);
        }
        if (!known)
            root.previewed = document;
        else if (document !== previous)
            root.previewed = null;
        const left = [replaced, previous !== document ? previous : null].filter(old => old && !old.modified && !windowSplits.views.some(view => (view as EditorPane).document === old));
        if (left.length > 0)
            root.app.release(root, left);
        if (line >= 0)
            target.showLine(line);
    }

    // A sheet, made now: they are made when opened and gone when closed (a window keeps none it does not show).
    function sheet(loader: Loader): var {
        loader.active = true;
        return loader.item;
    }

    // Edit > Analyze Project: the panel on the project's findings; analyzed unless this folder has been (its Analyze runs it again).
    function analyzeProject() {
        windowFixes.project = true;
        root.showPanelPage("kode/fixes");
        const linters = OpenDocuments.linters;
        if (linters.folder.toString() !== root.folder.toString() && !linters.analyzing)
            linters.analyze(root.folder);
    }

    // Navigate > Find References: the language server's, on the sidebar's Search page.
    function findReferences() {
        const word = root.editor.wordAtCursor();
        root.referencesWord = word;
        root.referencesFile = root.activeDocument.fileUrl;
        root.referencesLine = root.editor.cursorLine;
        root.referencesColumn = root.editor.cursorColumn;
        root.referencesTitle = qsTr("References to %1").arg(word !== "" ? word : qsTr("symbol"));
        root.referencesTicket = OpenDocuments.findReferences(root.activeDocument, root.editor.cursorPosition);
        if (root.referencesTicket === 0)
            return;
        windowSearch.awaitLocations(root.referencesTitle);
        root.showPanelPage("kode/search");
    }

    // The Search panel page, its field holding the editor's selection (one line).
    function findInFolder() {
        root.showPanelPage("kode/search");
        const selected = root.editor?.selectedText() ?? "";
        const text = selected.includes("\n") ? "" : selected;
        const page = root.panelPages.find(page => page.key === "kode/search");
        (root.isAtBottom(page) ? bottomPanel : rightPanel).focusSearch(text);
    }

    // A page's shortcut: shows it, or hides the sidebar (the panel) when it is the one shown.
    function toggleSidebarPage(index: int) {
        if (root.sidebarVisible && sidebar.page === index) {
            root.sidebarVisible = false;
            return;
        }
        sidebar.page = index;
        root.sidebarVisible = true;
    }

    function isAtBottom(page: var): bool {
        return (Preferences.panelPlaces[page.key] ?? page.at) === "bottom";
    }

    function isPanelPageShown(key: string): bool {
        return (root.rightShown && root.rightPage === key) || (root.bottomShown && root.bottomPage === key);
    }

    // On its side, that panel shown.
    // A plugin's page (Plugin.showPage()): a sidebar page, else a panel page.
    function showPage(key: string) {
        const index = sidebar.pluginPages.findIndex(page => page.key === key);
        if (index >= 0) {
            sidebar.page = index + 1;
            root.sidebarVisible = true;
            return;
        }
        root.showPanelPage(key);
    }

    // A plugin's page hidden (Plugin.hidePage()): its panel, while it shows it; a sidebar page gives way to Files.
    function hidePage(key: string) {
        if (sidebar.pluginPages[sidebar.page - 1]?.key === key) {
            sidebar.page = 0;
            return;
        }
        if (root.rightShown && root.rightPage === key)
            root.panelVisible = false;
        if (root.bottomShown && root.bottomPage === key)
            root.bottomPanelVisible = false;
    }

    function showPanelPage(key: string) {
        const page = root.panelPages.find(page => page.key === key);
        if (!page)
            return;
        if (root.isAtBottom(page)) {
            root.bottomPageKey = key;
            root.bottomPanelVisible = true;
            return;
        }
        root.rightPageKey = key;
        root.panelVisible = true;
    }

    function togglePanelPage(key: string) {
        const page = root.panelPages.find(page => page.key === key);
        if (!page)
            return;
        if (!root.isPanelPageShown(page.key)) {
            root.showPanelPage(page.key);
            return;
        }
        if (root.isAtBottom(page))
            root.bottomPanelVisible = false;
        else
            root.panelVisible = false;
    }

    // To the other side, for every window; shown there when it was shown here.
    function movePanelPage(key: string) {
        const page = root.panelPages.find(page => page.key === key);
        if (!page)
            return;
        const toBottom = !root.isAtBottom(page);
        const shown = root.isPanelPageShown(key);
        Preferences.setPanelPlace(key, toBottom);
        if (!shown)
            return;
        if (toBottom)
            root.panelVisible = false;
        else
            root.bottomPanelVisible = false;
        root.showPanelPage(key);
    }

    // A panel page's right-click menu.
    function showPageMenu(key: string) {
        const page = root.panelPages.find(page => page.key === key);
        if (!page)
            return;
        pageMenu.key = key;
        pageMenu.atBottom = root.isAtBottom(page);
        pageMenu.popup();
    }

    // A place Apply Fixes chose: in the active split.
    function goToPlace(file: url, line: int, column: int, position: int) {
        if (root.activeDocument !== null && (file.toString() === "" || file === root.activeDocument.fileUrl))
            root.activeView.showPosition(position);
        else
            root.activeView.goToLocation({
                file: file,
                line: line,
                column: column
            });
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
        const documents = windowDocuments.modifiedDocuments();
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
    // its changes discarded, asking about each in turn; Cancel stops (and runs `cancelled`).
    function review(documents: list<Document>, then, cancelled) {
        root.reviewQueue = documents.filter(document => document.modified);
        root.reviewDone = then;
        root.reviewCancelled = cancelled ?? null;
        root.reviewNext();
    }

    function reviewNext() {
        if (root.reviewQueue.length === 0) {
            const done = root.reviewDone;
            root.reviewDone = null;
            root.reviewCancelled = null;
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
        const cancelled = root.reviewCancelled;
        root.reviewQueue = [];
        root.reviewDone = null;
        root.reviewCancelled = null;
        if (cancelled)
            cancelled();
    }

    // Out of this window; closed, unsaved changes asked about first, unless another window has it.
    function closeDocument(document: Document) {
        root.review(root.app.onlyHere(root, [document]), () => root.app.release(root, [document]));
    }

    // The window's documents; it stays, on the start page.
    function closeAllDocuments() {
        root.review(root.app.onlyHere(root, windowDocuments.documents), () => root.app.releaseAll(root));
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
            panel: root.panelVisible,
            bottomPanel: root.bottomPanelVisible,
            panelPage: root.rightPageKey,
            bottomPanelPage: root.bottomPageKey
        };
    }

    width: 1152
    height: 720
    // Room for the splits side by side, the right panel and the sidebar: none of them goes under another.
    minimumWidth: Math.max(640, editorColumn.SplitView.minimumWidth + (root.sidebarVisible ? sidebar.SplitView.minimumWidth + 1 : 0))
    minimumHeight: 400
    // Feeds the Window menu and the window switcher; the title bar shows none.
    title: activeDocument ? activeDocument.fileName : (folder.toString() !== "" ? decodeURIComponent(folder.toString().split("/").pop()) : "Kode")
    flags: Qt.Window | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint
    color: "transparent"
    // ApplicationWindow pads its content by the safe area; the title bar draws there itself.
    topPadding: 0

    onClosing: close => {
        // Its documents close with it, unless another window has them.
        const unsaved = root.app.onlyHere(root, windowDocuments.modifiedDocuments());
        // The last one: Kode quits with it, ending the plugins' work in progress.
        const working = root.app.windows.length === 1 && PluginHost.activities.length > 0;
        if (root.closeApproved || QuitGuard.quitting || (unsaved.length === 0 && !working)) {
            root.app.windowClosed(root);
            return;
        }
        close.accepted = false;
        const review = () => root.review(unsaved, () => {
                root.closeApproved = true;
                root.close();
            });
        if (working)
            root.app.askAboutActivities(review, false);
        else
            review();
    }

    // Shown or hidden, a panel slides.
    onRightShownChanged: {
        rightReveal.to = root.rightShown ? 1 : 0;
        rightReveal.restart();
    }
    onBottomShownChanged: {
        bottomReveal.to = root.bottomShown ? 1 : 0;
        bottomReveal.restart();
    }
    Component.onCompleted: {
        workArea.rightReveal = root.rightShown ? 1 : 0;
        workArea.bottomReveal = root.bottomShown ? 1 : 0;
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
        // Its bars move it (TitleBarDrag).
        movable: false
        representedFile: root.activeDocument ? root.activeDocument.fileUrl : ""
        documentEdited: root.activeDocument ? root.activeDocument.modified : false
    }

    WindowDocuments {
        id: windowDocuments
    }

    // Find in Folder and references: the Search panel page shows them (made while shown).
    property int referencesTicket: 0
    property string referencesTitle
    property string referencesWord
    property url referencesFile
    property int referencesLine
    property int referencesColumn

    Connections {
        target: OpenDocuments

        function onReferencesFound(ticket: int, locations: var) {
            if (ticket === root.referencesTicket)
                windowSearch.showReferences(root.referencesTitle, root.referencesWord, root.referencesFile, root.referencesLine, root.referencesColumn, locations);
        }
    }

    ProjectSearch {
        id: windowSearch

        folder: root.folder
        documents: OpenDocuments
        markColor: Qt.alpha(SystemColors.findHighlight, 0.55)
    }

    Connections {
        target: OpenDocuments

        function onDocumentClosing(document: Document) {
            windowDocuments.remove(document);
        }
    }

    Splits {
        id: windowSplits

        viewProperties: ({
                windowDocuments: windowDocuments
            })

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
        readonly property PluginCommands plugins: Plugins.commandsIn("editor/context")

        popupType: Popup.Native

        MenuItem {
            action: goToDefinitionAction
        }
        MenuItem {
            action: findReferencesAction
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
        MenuSeparator {
            visible: editorMenu.plugins.count > 0
        }

        // The plugins' commands for this menu (their manifests' "editor/context").
        Instantiator {
            model: editorMenu.plugins

            delegate: PluginMenuItem {}

            onObjectAdded: (index, object) => {
                editorMenu.addItem(object);
                (object as PluginMenuItem).added();
            }
            onObjectRemoved: (index, object) => editorMenu.removeItem(object)
        }
    }

    // A panel page's: to the other side.
    Menu {
        id: pageMenu

        property string key
        property bool atBottom: false

        popupType: Popup.Native

        MenuItem {
            text: pageMenu.atBottom ? qsTr("Move to Right Panel") : qsTr("Move to Bottom Panel")
            onTriggered: root.movePanelPage(pageMenu.key)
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
        active: root.isPanelPageShown("kode/fixes")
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
                    onTriggered: root.app.newWindow()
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
                    enabled: windowDocuments.anyModified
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
                    enabled: windowDocuments.count > 0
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
                    enabled: sidebar.treeFocused ? sidebar.canCut : (root.clipboardEditor?.hasSelection ?? false)
                    shortcut: StandardKey.Cut
                    onTriggered: sidebar.treeFocused ? sidebar.cutSelected(true) : root.clipboardEditor.cut()
                }
            }
            MenuItem {
                action: Action {
                    id: copyAction

                    text: qsTr("Copy")
                    enabled: sidebar.treeFocused || (root.clipboardEditor?.hasSelection ?? false)
                    shortcut: StandardKey.Copy
                    onTriggered: sidebar.treeFocused ? sidebar.cutSelected(false) : root.clipboardEditor.copy()
                }
            }
            MenuItem {
                action: Action {
                    id: pasteAction

                    text: qsTr("Paste")
                    enabled: sidebar.treeFocused ? sidebar.canPaste : (root.clipboardEditor?.canPaste ?? false)
                    shortcut: StandardKey.Paste
                    onTriggered: sidebar.treeFocused ? sidebar.pasteHere() : root.clipboardEditor.paste()
                }
            }
            MenuItem {
                action: Action {
                    id: selectAllAction

                    text: qsTr("Select All")
                    enabled: root.clipboardEditor !== null
                    shortcut: StandardKey.SelectAll
                    onTriggered: root.clipboardEditor.selectAll()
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
                // ⌥⌘↑ / ⌥⌘↓, as Qt Creator's Move Line Up/Down on macOS.
                action: Action {
                    text: qsTr("Move Line Up")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+Alt+Up"
                    onTriggered: root.editor.moveLines(false)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Move Line Down")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+Alt+Down"
                    onTriggered: root.editor.moveLines(true)
                }
            }
            MenuItem {
                // ⌘⌃↑ / ⌘⌃↓, as VS Code's Duplicate Selection.
                action: Action {
                    text: qsTr("Duplicate Line Up")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+Meta+Up"
                    onTriggered: root.editor.duplicateLines(false)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Duplicate Line Down")
                    enabled: root.editor !== null
                    shortcut: "Ctrl+Meta+Down"
                    onTriggered: root.editor.duplicateLines(true)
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
                        root.showPanelPage("kode/fixes");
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
                        text: qsTr("Find in Folder…")
                        enabled: root.folder.toString() !== ""
                        // ⇧⌘F, as Xcode's Find in Workspace.
                        shortcut: "Ctrl+Shift+F"
                        onTriggered: root.findInFolder()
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
                    text: root.rightShown ? qsTr("Hide Right Panel") : qsTr("Show Right Panel")
                    // ⌥⌘0, as Xcode's inspectors.
                    shortcut: "Ctrl+Alt+0"
                    enabled: root.rightPages.length > 0
                    onTriggered: root.panelVisible = !root.rightShown
                }
            }
            MenuItem {
                action: Action {
                    text: root.bottomShown ? qsTr("Hide Bottom Panel") : qsTr("Show Bottom Panel")
                    // ⇧⌘Y, as Xcode's debug area.
                    shortcut: "Ctrl+Shift+Y"
                    enabled: root.bottomPages.length > 0
                    onTriggered: root.bottomPanelVisible = !root.bottomShown
                }
            }
            // Each page by its place: the bottom panel's ⌘1…, the right one's ⌥⌘1…, the sidebar's ⌃⌘1…;
            // Kode's, then the plugins'.
            Menu {
                id: bottomPagesMenu

                title: qsTr("Bottom Panel Pages")

                Instantiator {
                    model: root.bottomPages

                    delegate: PageMenuItem {
                        required property var modelData

                        title: modelData.title
                        modifiers: "Ctrl"
                        shown: root.isPanelPageShown(modelData.key)
                        onChosen: root.togglePanelPage(modelData.key)
                    }

                    onObjectAdded: (index, object) => {
                        bottomPagesMenu.insertItem(index, object);
                        (object as PageMenuItem).added();
                    }
                    onObjectRemoved: (index, object) => bottomPagesMenu.removeItem(object)
                }
            }
            Menu {
                id: rightPagesMenu

                title: qsTr("Right Panel Pages")

                Instantiator {
                    model: root.rightPages

                    delegate: PageMenuItem {
                        required property var modelData

                        title: modelData.title
                        modifiers: "Ctrl+Alt"
                        shown: root.isPanelPageShown(modelData.key)
                        onChosen: root.togglePanelPage(modelData.key)
                    }

                    onObjectAdded: (index, object) => {
                        rightPagesMenu.insertItem(index, object);
                        (object as PageMenuItem).added();
                    }
                    onObjectRemoved: (index, object) => rightPagesMenu.removeItem(object)
                }
            }
            Menu {
                id: sidebarPagesMenu

                title: qsTr("Sidebar Pages")

                Instantiator {
                    model: [qsTr("Files")].concat(sidebar.pluginPages.map(page => page.title))

                    delegate: PageMenuItem {
                        required property string modelData

                        title: modelData
                        modifiers: "Ctrl+Meta"
                        shown: root.sidebarVisible && sidebar.page === index
                        available: index === 0 || root.folder.toString() !== ""
                        onChosen: root.toggleSidebarPage(index)
                    }

                    onObjectAdded: (index, object) => {
                        sidebarPagesMenu.insertItem(index, object);
                        (object as PageMenuItem).added();
                    }
                    onObjectRemoved: (index, object) => sidebarPagesMenu.removeItem(object)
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
                    id: findReferencesAction

                    text: qsTr("Find References to Symbol Under Cursor")
                    enabled: (root.editor?.document?.languageServer ?? "") !== ""
                    // Qt Creator's ⇧⌘U is Unselect Block here.
                    shortcut: "Meta+Shift+U"
                    onTriggered: root.findReferences()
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

            // A plugin's marked lines (git's changes), as VS Code's Alt+F5.
            MenuItem {
                action: Action {
                    text: qsTr("Next Change")
                    enabled: root.editor !== null || (root.activeView?.comparing ?? false)
                    shortcut: "Alt+F5"
                    onTriggered: root.activeView.comparing ? root.activeView.goToChange(true) : root.editor.goToChange(true)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Previous Change")
                    enabled: root.editor !== null || (root.activeView?.comparing ?? false)
                    shortcut: "Alt+Shift+F5"
                    onTriggered: root.activeView.comparing ? root.activeView.goToChange(false) : root.editor.goToChange(false)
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
                    enabled: windowDocuments.count > 1
                    shortcut: "Ctrl+}"
                    onTriggered: root.app.showAdjacentDocument(root, 1)
                }
            }
            MenuItem {
                action: Action {
                    text: qsTr("Previous Document")
                    enabled: windowDocuments.count > 1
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
        // "Settings", "About" and "Quit".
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
            // ⌘Q closes this window alone while others are open; the Dock's Quit still quits.
            MenuItem {
                action: Action {
                    text: "Quit Kode"
                    shortcut: StandardKey.Quit
                    onTriggered: root.app.quitWindow(root)
                }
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
                // Their documents close first (unsaved ones asked about); Cancel keeps it all.
                onTrashRequested: urls => {
                    const documents = OpenDocuments.documentsIn(urls);
                    root.review(documents, () => {
                        if (!sidebar.trash(urls))
                            return;
                        for (const document of documents)
                            OpenDocuments.close(document as Document);
                    });
                }
            }

            // Beside the sidebar: the splits and the panel, the status bar under them (the sidebar goes to the bottom).
            Item {
                id: editorColumn

                SplitView.fillWidth: true
                // The sidebar gives way before the editor (and the panel beside it) gets too narrow.
                SplitView.minimumWidth: paneLayout.minimumWidth + (root.rightShown ? 260 : 0)

                // The splits and the panels, one at their right, one under them.
                Item {
                    id: workArea

                    // 0 hidden … 1 shown: each panel slides in and out.
                    property real rightReveal: 0
                    property real bottomReveal: 0
                    readonly property real rightExtent: Math.max(0, Math.min(root.panelWidth, width - paneLayout.minimumWidth))
                    readonly property real bottomExtent: Math.max(0, Math.min(root.panelHeight, height - 120))

                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: statusBar.top

                    PaneLayout {
                        id: paneLayout

                        width: rightPanel.x
                        height: bottomPanel.y
                        splits: windowSplits
                        // Those at the top fill the title bar; at its left, after the sidebar button.
                        topInset: root.titleBarHeight
                        leadingInset: root.sidebarVisible ? 0 : sidebarButton.x + sidebarButton.width - 6
                        // Before the panel button, unless the right panel is under it.
                        trailingInset: !panelButton.visible || workArea.width - rightPanel.x >= 40 ? 0 : root.width - panelButton.x - 6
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
                        // Escape twice in the editor, as Qt Creator's.
                        onPanelsDismissed: {
                            root.panelVisible = false;
                            root.bottomPanelVisible = false;
                        }
                    }

                    // At the right, the whole height: its pages in the title bar, before the panel button.
                    Panel {
                        id: rightPanel

                        x: workArea.width - workArea.rightExtent * workArea.rightReveal
                        width: workArea.rightExtent
                        height: workArea.height
                        visible: workArea.rightReveal > 0
                        pages: root.rightPages
                        pageKey: root.rightPage
                        fixes: windowFixes
                        search: windowSearch
                        document: root.activeDocument
                        folder: root.folder
                        topInset: root.titleBarHeight
                        trailingRoom: root.width - panelButton.x + 4
                        nativeWindow: windowStyle
                        onPlaceChosen: (file, line, column, position) => root.goToPlace(file, line, column, position)
                        onLocationChosen: (file, line, column) => root.activeView.goToLocation({
                                file: file,
                                line: line,
                                column: column
                            })
                        onPageChosen: key => root.rightPageKey = key
                        onPageMenuRequested: key => root.showPageMenu(key)
                    }

                    // At the bottom, under the splits: its pages in the status bar.
                    Panel {
                        id: bottomPanel

                        y: workArea.height - workArea.bottomExtent * workArea.bottomReveal
                        width: rightPanel.visible ? rightPanel.x : workArea.width
                        height: workArea.bottomExtent
                        visible: workArea.bottomReveal > 0
                        atBottom: true
                        pages: root.bottomPages
                        pageKey: root.bottomPage
                        fixes: windowFixes
                        search: windowSearch
                        document: root.activeDocument
                        folder: root.folder
                        onPlaceChosen: (file, line, column, position) => root.goToPlace(file, line, column, position)
                        onLocationChosen: (file, line, column) => root.activeView.goToLocation({
                                file: file,
                                line: line,
                                column: column
                            })
                        onPageChosen: key => root.bottomPageKey = key
                        onPageMenuRequested: key => root.showPageMenu(key)
                    }

                    // Their edges toward the splits, dragged: the right one's width, the bottom one's height.
                    PanelEdge {
                        visible: rightPanel.visible && !rightReveal.running
                        x: rightPanel.x - 4
                        width: 9
                        height: workArea.height
                        vertical: false
                        extent: workArea.rightExtent
                        onResized: extent => root.panelWidth = Math.max(260, Math.min(extent, workArea.width - paneLayout.minimumWidth))
                        onFinished: {
                            Preferences.panelWidth = Math.round(root.panelWidth);
                            root.panelWidth = Qt.binding(() => Preferences.panelWidth);
                        }
                    }
                    PanelEdge {
                        visible: bottomPanel.visible && !bottomReveal.running
                        y: bottomPanel.y - 4
                        width: bottomPanel.width
                        height: 9
                        vertical: true
                        extent: workArea.bottomExtent
                        onResized: extent => root.panelHeight = Math.max(120, Math.min(extent, workArea.height - 120))
                        onFinished: {
                            Preferences.panelHeight = Math.round(root.panelHeight);
                            root.panelHeight = Qt.binding(() => Preferences.panelHeight);
                        }
                    }

                    NumberAnimation {
                        id: rightReveal

                        target: workArea
                        property: "rightReveal"
                        duration: 200
                        easing.type: Easing.OutCubic
                    }
                    NumberAnimation {
                        id: bottomReveal

                        target: workArea
                        property: "bottomReveal"
                        duration: 200
                        easing.type: Easing.OutCubic
                    }
                }

                // The language server at its right; the bottom panel's pages at its left.
                WindowStatusBar {
                    id: statusBar

                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    currentText: root.activeDocument ? root.activeDocument.textDocument : null
                    folder: root.folder
                    pages: root.bottomPages.map(page => page.title)
                    pageIcons: root.bottomPages.map(page => page.icon)
                    pagesShown: root.bottomPages.length > 0
                    currentPage: root.bottomShown ? root.bottomPages.findIndex(page => page.key === root.bottomPage) : -1
                    onPageActivated: index => {
                        const key = root.bottomPages[index].key;
                        if (root.bottomShown && root.bottomPage === key) {
                            root.bottomPanelVisible = false;
                            return;
                        }
                        root.bottomPageKey = key;
                        root.bottomPanelVisible = true;
                    }
                    onPageMenuRequested: index => root.showPageMenu(root.bottomPages[index].key)
                    onPluginUpdatesRequested: root.app.showPluginSettings()
                }
            }
        }
    }

    // After the window buttons, as Xcode's: it stays there with the sidebar hidden.
    Rask.BarButton {
        id: sidebarButton

        x: 8 + (root.visibility === Window.FullScreen ? 0 : windowStyle.leadingInset)
        y: (root.titleBarHeight - height) / 2
        icon.name: "sidebar.left"
        Accessible.name: root.sidebarVisible ? qsTr("Hide sidebar") : qsTr("Show sidebar")
        toolTip: root.sidebarVisible ? qsTr("Hide Sidebar") : qsTr("Show Sidebar")
        onClicked: root.sidebarVisible = !root.sidebarVisible
    }

    // At the title bar's right, as Xcode's inspectors' button: it stays there with the right panel hidden
    // (none while every page is at the bottom: the status bar's pages show that one).
    Rask.BarButton {
        id: panelButton

        visible: root.rightPages.length > 0
        x: root.width - width - 8
        y: (root.titleBarHeight - height) / 2
        icon.name: "sidebar.right"
        Accessible.name: root.rightShown ? qsTr("Hide right panel") : qsTr("Show right panel")
        toolTip: root.rightShown ? qsTr("Hide Right Panel (⌥⌘0)") : qsTr("Show Right Panel (⌥⌘0)")
        onClicked: root.panelVisible = !root.rightShown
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

    // Files dropped on the sidebar's tree go into it (copied, or asked about
    // when dragged within); elsewhere they open in the split they were dropped on.
    // Behind everything (z: -1): a drop target in front, as a plugin's page, takes
    // the files first; the editors take only text.
    DropArea {
        id: dropArea

        anchors.fill: parent
        z: -1
        keys: ["text/uri-list"]

        onPositionChanged: pos => {
            const p = sidebar.mapFromItem(dropArea, pos.x, pos.y);
            if (!sidebar.dragOver(p.x, p.y))
                sidebar.dragEnded();
        }
        onExited: sidebar.dragEnded()
        onDropped: drop => {
            if (!drop.hasUrls)
                return;
            const p = sidebar.mapFromItem(dropArea, drop.x, drop.y);
            if (sidebar.dropFiles(drop.urls, p.x, p.y)) {
                drop.acceptProposedAction();
                return;
            }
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
