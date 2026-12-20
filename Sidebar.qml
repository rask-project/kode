pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

import Rask.Controls
import Rask.Dialogs
import Rask.Platform
import Rask.Window

import Kode

// The window's sidebar, as Xcode's navigator: under the title bar (the
// window buttons and the sidebar button sit over its top) the window's
// folder as a tree, as VS Code's explorer, with the system's icons; the
// file in view is revealed (its folders opened, scrolled to) while syncing
// with the editor, as Qt Creator's. A click selects (⌘-click adds or removes
// an entry, ⇧-click the rows to it, a drag from the empty space the rows it
// covers: FileTree's selection); a double click opens a file or opens or
// closes a folder, as its arrow does. As Neovim's file
// trees, the root can go up a folder or move to a folder in the tree. A
// right click offers what a file tree needs (new, rename in place,
// duplicate, trash, cut/copy/paste, copy path, reveal in Finder). The
// plugins' pages (Plugins.sidebarPages) beside the tree, as Xcode's
// navigators: a row of icons under the title bar while there are any, each
// page made by its plugin when chosen, given the `folder`.
Item {
    id: sidebar

    // 0: the folder's tree; then the plugins' pages.
    property int page: 0
    // Those the folder shows (git's only in a repository).
    readonly property var pluginPages: folderPlaces.shown

    property url folder
    // The file of the document in view, marked in the tree.
    property url currentFile
    // The title bar's height: the tree starts below it.
    property real topInset: 0
    property NativeWindow nativeWindow: null
    // The entry chosen last: what one-entry actions (open, rename) act on.
    readonly property url selectedFile: fileTree.selected
    // The file in view is not listed yet: reveal() runs again as entries arrive.
    property bool revealPending: false
    // An entry show() could not reach yet (a new one in a folder not read):
    // tried again as entries arrive.
    property url showPending
    readonly property bool syncing: Preferences.syncWithEditor
    // The entry being renamed in place; a new file opens once named.
    property url renaming
    property bool openAfterRename: false
    // A file dragged over the tree: the folder it would go into (the entry
    // under it, else the root), as the Finder's.
    property url dropTarget: ""
    // The entry being dragged within the tree (its drag is active).
    property url internalDrag: ""
    // Where the drag rests: opening a folder re-hovers that place.
    property real dragX: 0
    property real dragY: 0
    // What the file operations act on: the selection, else the folder.
    readonly property url target: selectedFile.toString() !== "" ? selectedFile : folder
    // What the operations on several entries (cut, copy, duplicate, trash, copy path) act on.
    readonly property var targets: fileTree.selection.length > 0 ? fileTree.selection : [folder]
    // A drag from the empty space: where it started and where it is (the tree's coordinates).
    property point bandStart
    property point bandEnd
    property bool banding: false
    readonly property bool targetIsRoot: selectedFile.toString() === ""
    readonly property bool targetIsFolder: targetIsRoot || fileTree.isFolder(selectedFile)
    // Keys go to the tree (not to a name being typed): its shortcuts apply.
    readonly property bool treeFocused: tree.contentItem.activeFocus && renaming.toString() === "" && folder.toString() !== ""
    readonly property bool canCut: !targetIsRoot
    readonly property bool canPaste: entryMenu.pasteAvailable
    // The window's Edit and View actions, for the right-click menu (their shortcuts show).
    property Action cutAction
    property Action copyAction
    property Action pasteAction
    property Action collapseAllAction
    // Settings > Files > Sidebar size: small, medium, large.
    readonly property int fontSize: [12, 13, 15][Preferences.sidebarSize]
    readonly property int iconSize: [14, 16, 20][Preferences.sidebarSize]
    readonly property int rowHeight: [22, 24, 30][Preferences.sidebarSize]
    readonly property int indentation: [12, 14, 17][Preferences.sidebarSize]
    // Bumped when the system's colors change: the icons load again (folders take the accent color).
    property int iconVersion: 0

    signal fileChosen(url file)
    // The magnifying glass: find a file of the folder (⌘K).
    signal findFileRequested
    signal openFolderRequested
    // The tree's root moves to `folder` (the window's folder).
    signal folderChosen(url folder)
    // Move `urls` to the Trash once their documents are closed (see trash()).
    signal trashRequested(var urls)

    // The row at `point` (the tree's coordinates); -1: none.
    function rowAt(point: point): int {
        return tree.cellAtPosition(tree.contentItem.mapFromItem(tree, point), false).y;
    }

    // A band's end as a row: past the last one under the rows, the first above them.
    function bandRow(point: point): int {
        const inContent = tree.contentItem.mapFromItem(tree, point);
        const row = tree.cellAtPosition(inContent, false).y;
        return row >= 0 ? row : (inContent.y < 0 ? 0 : tree.rows);
    }

    // A drag from the empty space: the rows between its ends.
    function selectBand() {
        fileTree.selectRows(tree, sidebar.bandRow(sidebar.bandStart), sidebar.bandRow(sidebar.bandEnd));
    }

    // Return on the selection, as a double click: opens a file, opens or closes a folder.
    function openSelected() {
        const url = sidebar.selectedFile;
        if (url.toString() === "")
            return;
        if (fileTree.isFolder(url)) {
            const row = tree.rowAtIndex(fileTree.indexOf(url));
            if (row >= 0)
                tree.toggleExpanded(row);
            return;
        }
        fileTree.select("");
        sidebar.fileChosen(url);
    }

    // Asks first; the window then closes their documents (trashRequested).
    function confirmTrash(urls: var) {
        if (sidebar.targetIsRoot)
            return;
        trashAlert.targets = urls;
        trashAlert.open();
    }

    function cutSelected(cut: bool) {
        fileTree.copy(sidebar.targets, cut);
        sidebar.refreshPaste();
    }

    function pasteHere() {
        const pasted = fileTree.paste(fileTree.folderFor(sidebar.target));
        if (pasted.toString() === "")
            return;
        fileTree.select(pasted);
        sidebar.show(pasted);
    }

    function refreshPaste() {
        entryMenu.pasteAvailable = fileTree.canPaste();
    }

    // A drag over the tree (`x`, `y` in the sidebar's coordinates): the entry
    // under it becomes the drop target (a file's folder, else the root);
    // resting on a closed folder opens it, as the Finder's. False when the
    // tree is not shown, so the window takes the drag elsewhere.
    // The folder under (`x`, `y` in the sidebar's coordinates): the entry's
    // own folder when it is one, else the one holding it; the root over
    // empty space.
    function folderUnder(x: real, y: real): url {
        const inContent = tree.contentItem.mapFromItem(sidebar, x, y);
        const cell = tree.cellAtPosition(inContent, false);
        if (cell.y < 0) {
            return sidebar.folder;
        }
        const url = fileTree.data(tree.index(cell.y, 0), FileTree.FileUrlRole);
        return fileTree.isFolder(url) ? url : fileTree.folderFor(url);
    }

    function dragOver(x: real, y: real): bool {
        if (!tree.visible) {
            sidebar.dragEnded();
            return false;
        }
        sidebar.dragX = x;
        sidebar.dragY = y;
        const target = sidebar.folderUnder(x, y);
        sidebar.dropTarget = target;
        dragDwell.stop();
        if (!fileTree.isFolder(target) || target.toString() === sidebar.folder.toString()) {
            return;
        }
        const row = tree.rowAtIndex(fileTree.indexOf(target));
        if (row < 0 || tree.isExpanded(row)) {
            return;
        }
        dragDwell.row = row;
        dragDwell.restart();
        return true;
    }

    function dragEnded() {
        sidebar.dropTarget = "";
        dragDwell.stop();
    }

    // The folder opened by resting on it: what moved under the pointer is
    // hovered again, so folders open down to where the file is dropped.
    function reevaluateDrag() {
        if (sidebar.dropTarget.toString() !== "") {
            sidebar.dragOver(sidebar.dragX, sidebar.dragY);
        }
    }

    // A file dropped on the tree (`x`, `y` in the sidebar's coordinates): one
    // dragged within it asks move or copy, as the Finder's; one from outside
    // is copied into the folder under it. False when the tree is not shown or
    // the point is outside the sidebar, and the window opens the files instead.
    function dropFiles(urls, x: real, y: real): bool {
        if (!tree.visible || x < 0 || x >= sidebar.width || y < 0 || y >= sidebar.height) {
            sidebar.dragEnded();
            return false;
        }
        // The folder under the drop, computed here: what the drag hovered
        // may be stale (a folder opened under it, the pointer not moved).
        const target = sidebar.folderUnder(x, y);
        sidebar.dragEnded();
        let nowhere = 0;
        // Dragged within the tree (with the rest of the selection, when selected).
        if (urls.some(url => url.toString() === sidebar.internalDrag.toString())) {
            if (target.toString() === fileTree.folderFor(sidebar.internalDrag).toString()) {
                sidebar.alreadyThere(sidebar.internalDrag);
                return true;
            }
            moveCopyMenu.sources = urls;
            moveCopyMenu.targetFolder = target;
            moveCopyMenu.popup(sidebar, x, y);
            return true;
        }
        for (let i = 0; i < urls.length; ++i) {
            // Already in the folder: nothing to do, as the Finder's.
            if (urls[i].toString() === sidebar.folder.toString() || fileTree.folderFor(urls[i]).toString() === target.toString()) {
                ++nowhere;
                continue;
            }
            fileTree.copyInto(urls[i], target);
        }
        if (nowhere === urls.length) {
            sidebar.alreadyThere(urls[0]);
        }
        return true;
    }

    // A file dropped where it already is: told, so the drop is not silent.
    function alreadyThere(url: url) {
        dropAlert.text = qsTr("“%1” is already in this folder.").arg(decodeURIComponent(url.toString().split("/").pop()));
        dropAlert.open();
    }

    onTreeFocusedChanged: {
        if (treeFocused)
            refreshPaste();
    }

    function renameSelected() {
        if (sidebar.selectedFile.toString() === "")
            return;
        sidebar.openAfterRename = false;
        sidebar.renaming = sidebar.selectedFile;
    }

    // Moves `urls` to the Trash; true when any went.
    function trash(urls: var): bool {
        return fileTree.trashAll(urls);
    }

    // Closes every folder, for a cleaner view; revealing a file opens its own again.
    function collapseAll() {
        // Each top-level row (subfolders too, even hidden ones), from the
        // bottom: rows above stay put. collapseRecursively() without a row
        // walks the model's root, not the rootIndex, and closes nothing.
        for (let row = tree.rows - 1; row >= 0; --row) {
            if (tree.depth(row) === 0)
                tree.collapseRecursively(row);
        }
        tree.contentY = tree.originY;
    }

    // For the editor's menu too: any file, in the folder or not.
    function copyPath(url: url) {
        fileTree.copyPath([url]);
    }

    function revealInFinder(url: url) {
        fileTree.revealInFinder(url);
    }

    // Keys to the tree (Return opens), ending a rename: the tree is a focus
    // scope, so focusing it alone would leave the name field focused inside.
    function focusTree() {
        tree.contentItem.forceActiveFocus();
    }

    // Opens the folders down to `url` and scrolls to it, once it is listed.
    function show(url: url) {
        sidebar.showPending = sidebar.reach(url) ? "" : url;
    }

    // Opens the folders down to `url` and scrolls to it; false while it is not listed.
    function reach(url: url): bool {
        const index = fileTree.indexOf(url);
        if (!fileTree.isValid(index))
            return false;
        tree.expandToIndex(index);
        tree.forceLayout();
        const row = tree.rowAtIndex(index);
        if (row < 0)
            return false;
        tree.positionViewAtRow(row, TableView.Contain);
        return true;
    }

    function showAgain() {
        if (sidebar.showPending.toString() !== "")
            sidebar.show(sidebar.showPending);
    }

    // A new file (folder) next to `url`, named in place.
    function createEntry(url: url, folder: bool) {
        const target = fileTree.folderFor(url);
        const made = folder ? fileTree.createFolder(target) : fileTree.createFile(target);
        if (made.toString() === "")
            return;
        fileTree.select(made);
        sidebar.renaming = made;
        sidebar.openAfterRename = !folder;
        sidebar.show(made);
    }

    // The name typed in place (`original` when unchanged or cancelled).
    function commitRename(url: url, name: string, original: string) {
        // Already done (Return, then the field losing focus as it goes). Not
        // compared with `url`: a typed url argument's text is percent-encoded.
        if (sidebar.renaming.toString() === "")
            return;
        sidebar.renaming = "";
        sidebar.focusTree();
        const renamed = name === original ? url : fileTree.rename(url, name);
        if (renamed.toString() === "")
            return;
        fileTree.select(renamed);
        // Typed as a path, it may be folders down.
        sidebar.show(renamed);
        if (sidebar.openAfterRename) {
            sidebar.openAfterRename = false;
            fileTree.select("");
            sidebar.fileChosen(renamed);
        }
    }

    // Opens the folders down to the file in view and scrolls to it. Its
    // entry may not be listed yet (folders are read in another thread):
    // then again as entries arrive.
    function reveal() {
        sidebar.revealPending = false;
        if (!Preferences.syncWithEditor || !sidebar.visible || !fileTree.contains(sidebar.currentFile))
            return;
        sidebar.revealPending = !sidebar.reach(sidebar.currentFile);
    }

    onCurrentFileChanged: Qt.callLater(sidebar.reveal)
    onSyncingChanged: Qt.callLater(sidebar.reveal)
    onFolderChanged: Qt.callLater(sidebar.reveal)
    onVisibleChanged: Qt.callLater(sidebar.reveal)
    Component.onCompleted: Qt.callLater(sidebar.reveal)

    Connections {
        target: SystemColors

        function onChanged() {
            sidebar.iconVersion += 1;
        }
    }

    FileTree {
        id: fileTree

        folder: sidebar.folder
        showHidden: Preferences.showHiddenFiles
        packages: Plugins.viewedExtensions
        // Entries arrive: they may shift the file's row, or list it at last.
        onFolderLoaded: url => {
            if (sidebar.revealPending || sidebar.currentFile.toString().startsWith(url.toString() + "/"))
                Qt.callLater(sidebar.reveal);
            Qt.callLater(sidebar.showAgain);
        }
        onRowsInserted: {
            if (sidebar.revealPending)
                Qt.callLater(sidebar.reveal);
            Qt.callLater(sidebar.showAgain);
        }
        onErrorOccurred: message => {
            errorAlert.informativeText = message;
            errorAlert.open();
        }
        onMoved: (from, to) => OpenDocuments.fileMoved(from, to)
    }

    Alert {
        id: errorAlert

        window: sidebar.Window.window
        style: Alert.Critical
        text: qsTr("The operation could not be completed.")
    }

    Alert {
        id: dropAlert

        window: sidebar.Window.window
        style: Alert.Informational
        text: ""
    }

    Alert {
        id: trashAlert

        property var targets: []

        window: sidebar.Window.window
        style: Alert.Warning
        text: trashAlert.targets.length === 1 ? qsTr("Move “%1” to the Trash?").arg(decodeURIComponent(trashAlert.targets[0].toString().split("/").pop())) : qsTr("Move %1 items to the Trash?").arg(trashAlert.targets.length)
        informativeText: trashAlert.targets.length === 1 ? qsTr("You can restore it from the Trash.") : qsTr("You can restore them from the Trash.")
        buttons: [qsTr("Move to Trash"), qsTr("Cancel")]
        onFinished: button => {
            if (button === 0)
                sidebar.trashRequested(trashAlert.targets);
        }
    }

    // Right click on an entry, or where none is (the root): its file operations.
    Menu {
        id: entryMenu

        property bool pasteAvailable: false
        readonly property PluginCommands plugins: Plugins.commandsIn("sidebar/context")

        function show() {
            sidebar.refreshPaste();
            entryMenu.popup();
        }

        popupType: Popup.Native

        MenuItem {
            text: qsTr("New File")
            onTriggered: sidebar.createEntry(sidebar.target, false)
        }
        MenuItem {
            text: qsTr("New Folder")
            onTriggered: sidebar.createEntry(sidebar.target, true)
        }
        MenuSeparator {}
        MenuItem {
            action: openAction
        }
        MenuItem {
            action: renameAction
        }
        MenuItem {
            text: qsTr("Duplicate")
            enabled: !sidebar.targetIsRoot
            onTriggered: {
                const copy = fileTree.duplicateAll(sidebar.targets);
                if (copy.toString() !== "") {
                    fileTree.select(copy);
                    sidebar.show(copy);
                }
            }
        }
        MenuItem {
            action: trashAction
        }
        MenuSeparator {}
        MenuItem {
            action: sidebar.cutAction
        }
        MenuItem {
            action: sidebar.copyAction
        }
        MenuItem {
            action: sidebar.pasteAction
        }
        MenuSeparator {}
        MenuItem {
            action: copyPathAction
        }
        MenuItem {
            action: revealAction
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Make Root")
            enabled: sidebar.targetIsFolder && !sidebar.targetIsRoot
            onTriggered: sidebar.folderChosen(sidebar.target)
        }
        MenuItem {
            action: sidebar.collapseAllAction
        }
        MenuSeparator {
            visible: entryMenu.plugins.count > 0
        }

        // The plugins' commands for this menu (their manifests' "sidebar/context"), run on the entry.
        Instantiator {
            model: entryMenu.plugins

            delegate: PluginMenuItem {
                target: sidebar.target
            }

            onObjectAdded: (index, object) => {
                entryMenu.addItem(object);
                (object as PluginMenuItem).added();
            }
            onObjectRemoved: (index, object) => entryMenu.removeItem(object)
        }
    }

    // An entry dropped within the tree: move or copy into the folder under it.
    Menu {
        id: moveCopyMenu

        property var sources: []
        property url targetFolder

        popupType: Popup.Native

        MenuItem {
            text: qsTr("Move Here")
            onTriggered: {
                const moved = fileTree.moveAllInto(moveCopyMenu.sources, moveCopyMenu.targetFolder);
                if (moved.toString() !== "") {
                    fileTree.select(moved);
                    sidebar.show(moved);
                }
            }
        }
        MenuItem {
            text: qsTr("Copy Here")
            onTriggered: {
                const copied = fileTree.copyAllInto(moveCopyMenu.sources, moveCopyMenu.targetFolder);
                if (copied.toString() !== "") {
                    fileTree.select(copied);
                    sidebar.show(copied);
                }
            }
        }
    }

    // Resting a drag on a closed folder opens it, as the Finder's.
    Timer {
        id: dragDwell

        property int row: -1

        interval: 800
        onTriggered: {
            tree.expand(dragDwell.row);
            tree.forceLayout();
            Qt.callLater(sidebar.reevaluateDrag);
        }
    }

    // Their shortcuts work while the tree has the focus, as the Finder's (⌘↓,
    // ⌘Delete, ⌥⌘C) and VS Code's (F2, ⌥⌘R).
    Action {
        id: openAction

        text: qsTr("Open")
        shortcut: "Ctrl+Down"
        enabled: sidebar.treeFocused && !sidebar.targetIsFolder
        onTriggered: sidebar.openSelected()
    }
    Action {
        id: renameAction

        text: qsTr("Rename")
        shortcut: "F2"
        enabled: sidebar.treeFocused && !sidebar.targetIsRoot
        onTriggered: sidebar.renameSelected()
    }
    Action {
        id: trashAction

        text: qsTr("Move to Trash")
        shortcut: "Ctrl+Backspace"
        enabled: sidebar.treeFocused && !sidebar.targetIsRoot
        onTriggered: sidebar.confirmTrash(sidebar.targets)
    }
    Action {
        id: copyPathAction

        text: qsTr("Copy Path")
        shortcut: "Ctrl+Alt+C"
        enabled: sidebar.treeFocused
        onTriggered: fileTree.copyPath(sidebar.targets)
    }
    Action {
        id: revealAction

        text: qsTr("Reveal in Finder")
        shortcut: "Ctrl+Alt+R"
        // A host's files are not in the Finder.
        enabled: sidebar.treeFocused && !fileTree.remote
        onTriggered: fileTree.revealInFinder(sidebar.target)
    }

    // The filter button's menu.
    Menu {
        id: filterMenu

        popupType: Popup.Native

        MenuItem {
            text: qsTr("Show Hidden Files")
            checkable: true
            checked: Preferences.showHiddenFiles
            onTriggered: Preferences.showHiddenFiles = checked
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(SystemColors.label, 0.035)
    }

    // The title bar: empty space does the system's double click.
    Item {
        id: titleBar

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: sidebar.topInset

        TapHandler {
            onDoubleTapped: {
                if (sidebar.nativeWindow)
                    sidebar.nativeWindow.titleBarDoubleClicked();
            }
        }
        TitleBarDrag {}
    }

    // The tree, then the plugins' pages: shown while there are any; icons alone when narrow.
    Item {
        id: pageRow

        anchors.top: titleBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: visible ? 38 : 0
        visible: sidebar.folder.toString() !== "" && sidebar.pluginPages.length > 0

        SegmentedControl {
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - 16)
            font.pixelSize: 12
            segments: [qsTr("Files")].concat(sidebar.pluginPages.map(page => page.title))
            icons: ["folder"].concat(sidebar.pluginPages.map(page => page.icon))
            // ⌃⌘ held: ⌃⌘1…⌃⌘9.
            numbered: Window.active && HeldModifiers.modifiers === (Qt.ControlModifier | Qt.MetaModifier)
            // A plugin's count on its page (git's changed files).
            badges: Plugins.badgeRevision, [""].concat(sidebar.pluginPages.map(page => Plugins.badge(page.key, sidebar.folder)))
            currentIndex: sidebar.page
            onActivated: index => sidebar.page = index
        }
    }

    FolderPlaces {
        id: folderPlaces

        // The page shown, kept by its key as the pages come and go.
        property string shownKey

        folder: sidebar.folder
        places: Plugins.sidebarPages
        onShownChanged: {
            const index = shown.findIndex(page => page.key === shownKey);
            sidebar.page = index < 0 ? 0 : index + 1;
        }
    }
    Binding {
        folderPlaces.shownKey: sidebar.page > 0 ? (sidebar.pluginPages[sidebar.page - 1]?.key ?? "") : ""
        delayed: true
    }

    // A plugin's page, in place of the tree.
    Loader {
        id: pluginPage

        anchors.top: pageRow.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        active: pageRow.visible && sidebar.page > 0
        sourceComponent: pageRow.visible && sidebar.page > 0 ? Plugins.placeComponent(sidebar.pluginPages[sidebar.page - 1]?.key ?? "") : null
    }
    Binding {
        target: pluginPage.item
        property: "folder"
        value: sidebar.folder
        when: pluginPage.item !== null
    }

    // The folder's name, then (as Qt Creator's) up a folder, the filter and sync with the editor.
    Item {
        id: header

        visible: sidebar.folder.toString() !== "" && !pluginPage.active
        anchors.top: pageRow.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: visible ? 32 : 0

        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: {
                fileTree.select("");
                sidebar.focusTree();
                entryMenu.show();
            }
        }

        Label {
            anchors.left: parent.left
            anchors.right: headerButtons.left
            anchors.leftMargin: 14
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            text: decodeURIComponent(sidebar.folder.toString().replace(/\/$/, "").split("/").pop())
            color: SystemColors.secondaryLabel
            font.pixelSize: sidebar.fontSize - 2
            font.weight: Font.DemiBold
            elide: Text.ElideMiddle
        }

        Row {
            id: headerButtons

            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            // SF Symbols are fitted to the icon's box: a wide one gets a larger
            // box so that every symbol looks the same size.
            BarButton {
                icon.name: "arrow.up"
                icon.width: 14
                icon.height: 14
                available: fileTree.parentFolder.toString() !== ""
                Accessible.name: qsTr("Enclosing folder")
                toolTip: qsTr("Enclosing Folder")
                onClicked: {
                    if (available)
                        sidebar.folderChosen(fileTree.parentFolder);
                }
            }
            BarButton {
                id: filterButton

                icon.name: "line.3.horizontal.decrease"
                icon.width: 18
                icon.height: 18
                Accessible.name: qsTr("Filter")
                toolTip: qsTr("Filter")
                onClicked: filterMenu.popup(filterButton, 0, filterButton.height)
            }
            BarButton {
                icon.name: "magnifyingglass"
                icon.width: 15
                icon.height: 15
                Accessible.name: qsTr("Find file")
                toolTip: qsTr("Find File (⌘K)")
                onClicked: sidebar.findFileRequested()
            }
            BarButton {
                icon.name: "link"
                icon.width: 15
                icon.height: 15
                checkable: true
                checked: Preferences.syncWithEditor
                Accessible.name: qsTr("Synchronize with editor")
                toolTip: qsTr("Synchronize with Editor")
                onToggled: Preferences.syncWithEditor = checked
            }
        }
    }

    TreeView {
        id: tree

        visible: sidebar.folder.toString() !== "" && !pluginPage.active
        anchors.top: header.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // Nothing to read without a folder (QFileSystemModel's top, the disks, would be).
        model: sidebar.folder.toString() !== "" ? fileTree : null
        rootIndex: fileTree.rootIndex
        // The widest entry laid out so far: names are not cut, the tree scrolls sideways.
        property real widest: 0

        columnWidthProvider: () => Math.max(tree.width, tree.widest)
        onWidthChanged: tree.forceLayout()
        onWidestChanged: Qt.callLater(tree.forceLayout)

        // Return opens, Delete trashes (⌘Delete too: trashAction); every
        // other key goes on (⇧⌘W and the like reach the menus).
        Keys.onPressed: event => {
            const plain = (event.modifiers & ~Qt.KeypadModifier) === Qt.NoModifier;
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && plain)
                sidebar.openSelected();
            else if ((event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete) && plain)
                sidebar.confirmTrash(sidebar.targets);
            else
                event.accepted = false;
        }

        ScrollBar.vertical: OverlayScrollBar {}
        ScrollBar.horizontal: OverlayScrollBar {}

        // A drag from the empty space under the rows selects those it covers, as the Finder's;
        // one from an entry is the entry's (dragged out or within the tree).
        DragHandler {
            id: band

            target: null
            enabled: sidebar.renaming.toString() === ""
            onActiveChanged: {
                sidebar.banding = band.active && sidebar.rowAt(band.centroid.pressPosition) < 0;
                if (!sidebar.banding)
                    return;
                sidebar.bandStart = band.centroid.pressPosition;
                sidebar.bandEnd = band.centroid.position;
                sidebar.focusTree();
                sidebar.selectBand();
            }
            onCentroidChanged: {
                if (!sidebar.banding)
                    return;
                sidebar.bandEnd = band.centroid.position;
                sidebar.selectBand();
            }
        }

        Rectangle {
            visible: sidebar.banding
            z: 10
            x: Math.min(sidebar.bandStart.x, sidebar.bandEnd.x)
            y: Math.min(sidebar.bandStart.y, sidebar.bandEnd.y)
            width: Math.abs(sidebar.bandEnd.x - sidebar.bandStart.x)
            height: Math.abs(sidebar.bandEnd.y - sidebar.bandStart.y)
            color: Qt.alpha(SystemColors.controlAccent, 0.15)
            border.color: Qt.alpha(SystemColors.controlAccent, 0.6)
        }

        Connections {
            target: sidebar

            function onFolderChanged() {
                tree.widest = 0;
            }
        }

        delegate: Item {
            id: entry

            required property TreeView treeView
            required property bool expanded
            required property int depth
            required property int row
            required property string fileName
            required property url fileUrl
            required property string iconSource
            required property bool isFolder
            required property bool isSelected

            readonly property bool current: entry.fileUrl.toString() === sidebar.currentFile.toString()
            readonly property bool selected: entry.isSelected
            // Selected rows next to each other make one block, as the Finder's: rounded at its ends, a line between.
            readonly property bool joinedAbove: entry.isSelected && fileTree.selection.length > 1 && entry.row > 0 && fileTree.isSelectedAt(tree.index(entry.row - 1, 0))
            readonly property bool joinedBelow: entry.isSelected && fileTree.selection.length > 1 && entry.row + 1 < tree.rows && fileTree.isSelectedAt(tree.index(entry.row + 1, 0))
            readonly property bool renaming: entry.fileUrl.toString() === sidebar.renaming.toString()
            // A plugin's (git's status): {letter, color, dimmed, folder}.
            readonly property var decoration: FileDecorations.revision >= 0 ? FileDecorations.at(entry.fileUrl) : ({})
            readonly property bool decorated: entry.decoration.color !== undefined
            readonly property bool dropTarget: sidebar.dropTarget.toString() !== "" && entry.fileUrl.toString() === sidebar.dropTarget.toString()

            implicitWidth: nameLabel.x + nameLabel.implicitWidth + decorationLabel.implicitWidth + 24
            implicitHeight: sidebar.rowHeight
            onImplicitWidthChanged: tree.widest = Math.max(tree.widest, implicitWidth)
            Component.onCompleted: tree.widest = Math.max(tree.widest, implicitWidth)

            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                topLeftRadius: entry.joinedAbove ? 0 : 5
                topRightRadius: entry.joinedAbove ? 0 : 5
                bottomLeftRadius: entry.joinedBelow ? 0 : 5
                bottomRightRadius: entry.joinedBelow ? 0 : 5
                // The accent color, as the editor's selection: the selection, then (lighter) the file in view,
                // then the drop target of a drag over the tree.
                color: entry.selected ? Qt.alpha(SystemColors.controlAccent, entry.Window.active ? 0.4 : 0.2) : (entry.dropTarget ? Qt.alpha(SystemColors.controlAccent, entry.Window.active ? 0.3 : 0.15) : (entry.current ? Qt.alpha(SystemColors.controlAccent, 0.14) : (hover.hovered ? Qt.alpha(SystemColors.label, 0.06) : "transparent")))

                Rectangle {
                    visible: entry.joinedAbove
                    width: parent.width
                    height: 1
                    color: Qt.rgba(1, 1, 1, 0.18)
                }
            }

            IconImage {
                id: disclosure

                x: 10 + entry.depth * sidebar.indentation
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.isFolder
                name: "chevron.right"
                sourceSize.width: 10
                sourceSize.height: 10
                fillMode: Image.Pad
                color: SystemColors.secondaryLabel
                rotation: entry.expanded ? 90 : 0

                // A wider target than the arrow itself.
                TapHandler {
                    margin: 5
                    onTapped: entry.treeView.toggleExpanded(entry.row)
                }
            }

            Image {
                id: icon

                x: disclosure.x + 14
                anchors.verticalCenter: parent.verticalCenter
                width: sidebar.iconSize
                height: sidebar.iconSize
                sourceSize.width: sidebar.iconSize * 2
                sourceSize.height: sidebar.iconSize * 2
                // The folder's icon (one, cached) on the GUI thread: AppKit tints it with the accent color,
                // and the loading thread draws with the old one after it changes. The rest off it.
                asynchronous: entry.iconSource !== "image://fileicon/:folder"
                source: entry.iconSource + "?v=" + sidebar.iconVersion
            }

            Label {
                id: nameLabel

                visible: !entry.renaming
                anchors.left: icon.right
                anchors.leftMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                text: entry.fileName
                color: entry.decorated && !entry.decoration.dimmed ? entry.decoration.color : SystemColors.label
                opacity: entry.decoration.dimmed ? 0.5 : 1
                font.pixelSize: sidebar.fontSize
            }

            // Its letter at the row's end, or a folder's dot.
            Label {
                id: decorationLabel

                visible: entry.decorated && !entry.decoration.dimmed && !entry.renaming
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: entry.decoration.folder ? "•" : (entry.decoration.letter ?? "")
                color: entry.decorated ? entry.decoration.color : "transparent"
                font.pixelSize: sidebar.fontSize - 1
                font.weight: Font.DemiBold
            }

            // Renaming in place: Return (or clicking away) renames, Escape keeps the name.
            Loader {
                active: entry.renaming
                anchors.left: icon.right
                anchors.leftMargin: 3
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(140, tree.width - x - 10)

                sourceComponent: TextField {
                    id: nameField

                    // The entry and its name when renaming began.
                    readonly property url target: entry.fileUrl
                    readonly property string original: entry.fileName
                    // Focus arrived: losing it now means a click elsewhere.
                    property bool editing: false

                    function begin() {
                        nameField.forceActiveFocus();
                        // The name without its extension, as the Finder selects it.
                        const dot = entry.isFolder ? -1 : nameField.text.lastIndexOf(".");
                        nameField.select(0, dot > 0 ? dot : nameField.text.length);
                    }

                    font.pixelSize: sidebar.fontSize
                    text: original
                    // Not onAccepted: TextField lets Return go on, to the tree, which would open the file.
                    Keys.onReturnPressed: sidebar.commitRename(nameField.target, nameField.text, nameField.original)
                    Keys.onEnterPressed: sidebar.commitRename(nameField.target, nameField.text, nameField.original)
                    onActiveFocusChanged: {
                        if (activeFocus) {
                            nameField.editing = true;
                            blurCommit.stop();
                        } else if (nameField.editing) {
                            blurCommit.field = nameField;
                            blurCommit.target = nameField.target;
                            blurCommit.text = nameField.text;
                            blurCommit.original = nameField.original;
                            blurCommit.restart();
                        }
                    }
                    Keys.onEscapePressed: sidebar.commitRename(nameField.target, nameField.original, nameField.original)
                    // Not while the Loader is still making it: focus moves would come back here.
                    Component.onCompleted: Qt.callLater(nameField.begin)
                }
            }

            // Dragged out as the Finder's files are (their URLs): to the Finder, Terminal, a plugin's page.
            Drag.dragType: Drag.Automatic
            Drag.supportedActions: Qt.CopyAction
            // A selected one takes the rest of the selection along.
            Drag.mimeData: ({
                    "text/uri-list": entry.isSelected ? fileTree.selection.map(url => url.toString()).join("\r\n") : entry.fileUrl.toString()
                })
            Drag.imageSource: entry.iconSource
            // Qt's Cocoa drag of several URLs puts the image at the hot spot in the window's coordinates.
            Drag.hotSpot: entry.isSelected && fileTree.selection.length > 1 ? entry.mapToItem(null, dragger.centroid.position) : Qt.point(0, 0)
            Drag.active: dragger.active

            DragHandler {
                id: dragger

                enabled: !entry.renaming
                target: null
                onActiveChanged: sidebar.internalDrag = dragger.active ? entry.fileUrl : ""
            }

            HoverHandler {
                id: hover
            }

            TapHandler {
                enabled: !entry.renaming
                acceptedButtons: Qt.RightButton
                onTapped: {
                    // On the selection, the menu acts on all of it, as the Finder's.
                    if (!entry.isSelected)
                        fileTree.select(entry.fileUrl);
                    sidebar.focusTree();
                    entryMenu.show();
                }
            }

            TapHandler {
                id: tapper

                enabled: !entry.renaming
                onTapped: {
                    // ⌘ is Qt's Control on macOS.
                    if (tapper.point.modifiers & Qt.ShiftModifier)
                        fileTree.selectThrough(tree, entry.fileUrl);
                    else if (tapper.point.modifiers & Qt.ControlModifier)
                        fileTree.toggleSelected(entry.fileUrl);
                    else
                        fileTree.select(entry.fileUrl);
                    sidebar.focusTree();
                }
                // On a folder TreeView itself opens or closes it.
                onDoubleTapped: {
                    if (entry.isFolder || tapper.point.modifiers !== Qt.NoModifier)
                        return;
                    // Once open it shows as the file in view, not selected.
                    fileTree.select("");
                    sidebar.fileChosen(entry.fileUrl);
                }
            }
        }
    }

    // A rename field that lost the focus renames, unless the TreeView took
    // it (a click gives it to its content): it does as a folder's entries
    // arrive, a new file in a folder just opened; the field gets it back.
    Timer {
        id: blurCommit

        property TextField field
        property url target
        property string text
        property string original

        interval: 150
        onTriggered: {
            const field = blurCommit.field;
            if (field !== null && field.Window.activeFocusItem === tree) {
                field.forceActiveFocus();
                // Nothing typed yet: the name selected again, to type over.
                if (field.text === blurCommit.original)
                    field.select(0, field.text.lastIndexOf(".") > 0 ? field.text.lastIndexOf(".") : field.text.length);
                return;
            }
            sidebar.commitRename(blurCommit.target, blurCommit.text, blurCommit.original);
        }
    }

    // A click where no entry is ends a rename and clears the selection, as the Finder's.
    TapHandler {
        enabled: tree.visible
        onTapped: eventPoint => {
            const inTree = tree.mapFromItem(sidebar, eventPoint.position);
            if (inTree.y < 0 || sidebar.rowAt(inTree) >= 0)
                return;
            fileTree.select("");
            sidebar.focusTree();
        }
    }

    // A right click where no entry is: the root's menu (the entries have their own).
    TapHandler {
        enabled: tree.visible
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => {
            const inTree = tree.mapFromItem(sidebar, eventPoint.position);
            if (inTree.y < 0 || inTree.y > tree.height)
                return;
            const inContent = tree.contentItem.mapFromItem(sidebar, eventPoint.position);
            if (tree.cellAtPosition(inContent, false).y >= 0)
                return;
            fileTree.select("");
            sidebar.focusTree();
            entryMenu.show();
        }
    }

    // No folder: how to open one.
    Column {
        visible: sidebar.folder.toString() === ""
        anchors.centerIn: parent
        width: parent.width - 32
        spacing: 10

        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("No Folder Open")
            color: SystemColors.secondaryLabel
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }

        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Open Folder…")
            focusPolicy: Qt.TabFocus
            onClicked: sidebar.openFolderRequested()
        }
    }
}
