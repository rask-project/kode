pragma ComponentBehavior: Bound

import QtQuick

import Rask.Application
import Rask.Dialogs
import Rask.Updater

import Kode

// The app: its windows (EditorWindow), each with its own documents
// (WindowDocuments; OpenDocuments owns them, one per file), opening files,
// each folder's session (saved when its window closes or takes another
// folder, reopened with the folder) and the review of unsaved documents
// before quitting. One Settings window for all of them.
Item {
    id: app

    // A file given on the command line, opened at start.
    required property url initialFile

    property list<EditorWindow> windows: []
    property EditorWindow lastActiveWindow: null
    readonly property SettingsWindow settingsWindow: settingsLoader.item as SettingsWindow
    // Open Recent's folders on a host, for the Dock's menu.
    readonly property list<url> remoteFolders: RecentDocuments.files.filter(file => OpenDocuments.isRemote(file) && OpenDocuments.isFolder(file))

    // A window with the folder and splits of `state` (see
    // EditorWindow.state()), else one split with a new document (none in a
    // window opened on a folder: the start page); `documents` its own, oldest first.
    function openWindow(state: var, documents: var): EditorWindow {
        // A host's folder cannot be checked from here: kept.
        const folder = state && (OpenDocuments.isFolder(state.folder ?? "") || OpenDocuments.isRemote(state.folder ?? "")) ? state.folder : "";
        const window = windowComponent.createObject(app, {
            folder: folder,
            sidebarVisible: folder !== "" && (state.sidebar ?? true),
            sidebarWidth: state && state.sidebarWidth > 0 ? state.sidebarWidth : 240,
            panelVisible: state?.panel ?? false,
            bottomPanelVisible: state?.bottomPanel ?? false,
            rightPageKey: state?.panelPage ?? "",
            bottomPageKey: state?.bottomPanelPage ?? ""
        }) as EditorWindow;
        app.windows.push(window);
        for (const document of documents)
            window.documents.add(document as Document);
        if (state && state.width > 0) {
            window.x = state.x;
            window.y = state.y;
            window.width = state.width;
            window.height = state.height;
        }
        // A folder's window, or one asked so (`startPage`), starts on the start page; else on a new document.
        const startEmpty = folder !== "" || (state?.startPage ?? false);
        if (!state || !window.splits.restore(state.splits ?? []))
            window.splits.addView({
                document: startEmpty ? null : OpenDocuments.create(),
                startEmpty: startEmpty
            });
        if (state && state.visibility === "fullscreen")
            window.showFullScreen();
        else if (state && state.visibility === "maximized")
            window.showMaximized();
        else
            window.show();
        window.raise();
        window.requestActivate();
        app.lastActiveWindow = window;
        // Once a window's menu bar exists: it adds "Check for Updates…" to the app menu.
        Updater.start();
        return window;
    }

    // File > New Window and the Dock's: a window on the start page.
    function newWindow() {
        app.openWindow({
            startPage: true
        }, []);
    }

    // The splits showing `document`, in every window.
    function viewsOf(document: Document): list<EditorPane> {
        const views = [];
        for (const window of app.windows) {
            for (const view of window.splits.views) {
                if ((view as EditorPane).document === document)
                    views.push(view as EditorPane);
            }
        }
        return views;
    }

    function isShown(document: Document): bool {
        return app.viewsOf(document).length > 0;
    }

    // Each file in the active split of `window`. From outside the app
    // (`window` null: the Finder, the Dock) a file already in view is shown
    // where it is, else in the last active window. A folder goes to the sidebar.
    function openFiles(files: list<url>, window: EditorWindow) {
        for (const file of files) {
            if (OpenDocuments.isFolder(file)) {
                app.openFolder(file, window);
                continue;
            }
            const document = OpenDocuments.open(file);
            if (!document)
                continue;
            RecentDocuments.add(document.fileUrl);
            const shown = window ? [] : app.viewsOf(document);
            if (shown.length > 0) {
                const owner = app.windows.find(candidate => candidate.splits.views.includes(shown[0]));
                owner.splits.activate(shown[0]);
                owner.raise();
                owner.requestActivate();
                continue;
            }
            const target = window ?? app.lastActiveWindow ?? app.openWindow(null, []);
            target.showDocument(document, null);
            target.raise();
            target.requestActivate();
        }
    }

    // `folder` in a window's sidebar, with the documents it had open when
    // its window last closed (none the first time). From outside the app
    // (`window` null) a window already on it comes forward, else a new one
    // opens with its splits, replacing a window nobody used yet. In `window`
    // (Open Folder, the sidebar), it takes the folder, saving the one it had
    // and closing its documents (unsaved ones asked about) for the folder's.
    function openFolder(given: url, window: EditorWindow) {
        const folder = OpenDocuments.cleanFolder(given);
        RecentDocuments.add(OpenDocuments.recentFolder(folder));
        const state = Session.folderState(folder);
        if (window) {
            window.review(app.onlyHere(window, window.documents.modifiedDocuments()), () => app.replaceFolder(window, folder, state));
            return;
        }
        const owner = app.windows.find(candidate => candidate.folder.toString() === folder.toString());
        if (owner) {
            owner.raise();
            owner.requestActivate();
            return;
        }
        const idle = app.windows.filter(candidate => app.isUnused(candidate));
        app.openWindow(Object.assign({}, state, {
            folder: folder,
            sidebar: true
        }), OpenDocuments.restore(state.documents ?? []));
        for (const unused of idle)
            unused.close();
    }

    // `window` on `folder` (its session `state`): its documents out, one split, the folder's documents in.
    function replaceFolder(window: EditorWindow, folder: url, state: var) {
        app.saveFolder(window);
        app.releaseAll(window);
        while (window.splits.count > 1)
            window.splits.remove(window.splits.views[window.splits.count - 1]);
        window.folder = folder;
        window.sidebarVisible = true;
        for (const document of OpenDocuments.restore(state.documents ?? []))
            window.documents.add(document as Document);
        const shown = (state.splits ?? []).find(node => node.file);
        const document = shown ? OpenDocuments.find(shown.file) : null;
        if (document)
            window.showDocument(document, null);
    }

    // Those of `documents` (a list from C++ too: `var`, a list<Document> would take it empty) no other window has:
    // closing them in `window` closes them.
    function onlyHere(window: EditorWindow, documents: var): list<Document> {
        return documents.filter(document => !app.windows.some(other => other !== window && other.documents.contains(document as Document)));
    }

    // `documents` out of `window`; closed when no other window has them.
    function release(window: EditorWindow, documents: var) {
        const closing = app.onlyHere(window, documents);
        for (const document of documents)
            window.documents.remove(document as Document);
        for (const document of closing)
            OpenDocuments.close(document);
    }

    // All of `window`'s, its splits on the start page first (not through each other document).
    function releaseAll(window: EditorWindow) {
        for (const view of window.splits.views)
            (view as EditorPane).document = null;
        app.release(window, window.documents.documents);
    }

    // The windows on `given` closed (the last one kept, without a folder)
    // and its documents, unsaved ones asked about first; a plugin told how it
    // ended (a worktree about to be removed).
    function closeFolder(given: url) {
        const folder = OpenDocuments.cleanFolder(given);
        const owners = app.windows.filter(candidate => candidate.folder.toString() === folder.toString());
        const documents = OpenDocuments.documentsIn([folder]);
        const reviewer = owners[0] ?? app.lastActiveWindow;
        if (!reviewer) {
            PluginHost.finishFolderClose(given, true);
            return;
        }
        reviewer.review(documents, () => {
            for (const document of documents)
                OpenDocuments.close(document as Document);
            for (const window of owners) {
                if (app.windows.length > 1) {
                    window.close();
                    continue;
                }
                app.saveFolder(window);
                window.folder = "";
                window.sidebarVisible = false;
            }
            PluginHost.finishFolderClose(given, true);
        }, () => PluginHost.finishFolderClose(given, false));
    }

    // No folder, and nothing but the start page or a new untouched document.
    function isUnused(window: EditorWindow): bool {
        return window.folder.toString() === "" && window.splits.views.every(view => !(view as EditorPane).document || (view as EditorPane).untouched);
    }

    // What `window` has open in its folder, for the next time the folder opens.
    function saveFolder(window: EditorWindow) {
        if (window.folder.toString() === "")
            return;
        Session.saveFolder(window.folder, Object.assign(window.state(), {
            documents: window.documents.files()
        }));
    }

    // The next (1) or previous (-1) document by name, in `window`'s active split.
    function showAdjacentDocument(window: EditorWindow, step: int) {
        const documents = window.documents.sortedDocuments;
        const index = documents.indexOf(window.activeDocument);
        window.showDocument(documents[(index + step + documents.length) % documents.length] as Document, null);
    }

    function noteActiveWindow(window: EditorWindow) {
        app.lastActiveWindow = window;
    }

    function windowClosed(window: EditorWindow) {
        // Quitting saved them all before closing anything.
        if (!QuitGuard.quitting)
            app.saveFolder(window);
        const index = app.windows.indexOf(window);
        if (index >= 0)
            app.windows.splice(index, 1);
        if (app.lastActiveWindow === window)
            app.lastActiveWindow = app.windows.length > 0 ? app.windows[app.windows.length - 1] : null;
        app.release(window, window.documents.documents);
        // Settings would otherwise keep the app running without an editor.
        if (app.windows.length === 0)
            app.settingsWindow?.close();
        Qt.callLater(() => window.destroy());
    }

    // Reviews every unsaved document in the last active window, then quits.
    function quit() {
        app.leave(false);
    }

    // ⌘Q: the window alone while others are open (its unsaved documents asked about as it closes), else quit().
    function quitWindow(window: EditorWindow) {
        if (app.windows.length > 1)
            window.close();
        else
            app.quit();
    }

    // As quit(), then Kode opens again on the windows' folders (Settings > Plugins' Restart Now).
    function restart() {
        app.leave(true);
    }

    // Quitting ends the plugins' work in progress (an agent's turn, a build): asked about first.
    function askAboutActivities(then, relaunch: bool) {
        const activities = PluginHost.activities;
        if (activities.length === 0) {
            then();
            return;
        }
        activityAlert.then = then;
        activityAlert.relaunch = relaunch;
        activityAlert.informativeText = activities.join("\n");
        activityAlert.open();
    }

    function leave(relaunch: bool) {
        app.askAboutActivities(() => app.reviewAndLeave(relaunch), relaunch);
    }

    function reviewAndLeave(relaunch: bool) {
        const finish = () => {
            for (const open of app.windows)
                app.saveFolder(open);
            if (relaunch)
                Session.relaunch(app.windows.map(open => open.folder).filter(folder => folder.toString() !== ""));
            QuitGuard.quit();
        };
        const window = app.lastActiveWindow ?? app.windows[0];
        if (window)
            window.review(OpenDocuments.modifiedDocuments(), finish);
        else
            finish();
    }

    function showSettings() {
        settingsLoader.active = true;
        const settings = app.settingsWindow;
        settings.show();
        settings.raise();
        settings.requestActivate();
    }

    function showPluginSettings() {
        settingsLoader.active = true;
        const settings = app.settingsWindow;
        settings.showPlugins();
        settings.show();
        settings.raise();
        settings.requestActivate();
    }

    function showAbout() {
        aboutDialog.open();
    }

    function showAboutQt() {
        aboutQtDialog.open();
    }

    Component {
        id: windowComponent

        EditorWindow {
            app: app
        }
    }

    // Made when shown, gone when closed: its pages and the fonts it lists are not kept.
    Loader {
        id: settingsLoader

        active: false
        sourceComponent: SettingsWindow {
            onAboutRequested: app.showAbout()
            onAboutQtRequested: app.showAboutQt()
            onRestartRequested: app.restart()
            onClosing: Qt.callLater(() => settingsLoader.active = false)
        }
    }

    AboutDialog {
        id: aboutDialog

        version: qsTr("Version %1").arg(Qt.application.version)
    }

    AboutQtDialog {
        id: aboutQtDialog
    }

    // ssh's prompts while connecting to a host (kode-askpass), and those of
    // a plugin's programs (git's push), one at a time, on the window in use:
    // Settings when connecting from there.
    TextPrompt {
        id: sshPrompt

        property int promptId: -1

        window: app.settingsWindow?.active ? app.settingsWindow : app.lastActiveWindow
        onFinished: (button, value) => Hosts.answer(sshPrompt.promptId, button === 0, value)
    }

    Alert {
        id: sshQuestion

        property int promptId: -1

        window: app.settingsWindow?.active ? app.settingsWindow : app.lastActiveWindow
        style: Alert.Warning
        buttons: [qsTr("Connect"), qsTr("Cancel")]
        onFinished: button => Hosts.answer(sshQuestion.promptId, button === 0, "yes")
    }

    Connections {
        target: Hosts

        function onPromptRequested(id: int, host: string, text: string, kind: int) {
            if (kind === Hosts.Confirm) {
                sshQuestion.promptId = id;
                sshQuestion.text = host === "" ? qsTr("Continue connecting?") : qsTr("Connect to “%1”?").arg(host);
                sshQuestion.informativeText = text.trim();
                sshQuestion.open();
                return;
            }
            sshPrompt.promptId = id;
            sshPrompt.informativeText = host === "" ? qsTr("A program a plugin runs asks for it (git, to reach a remote).") : qsTr("Kode is connecting to this host over SSH.");
            sshPrompt.text = text.trim();
            sshPrompt.secure = kind === Hosts.Secret;
            sshPrompt.open();
        }
    }

    Alert {
        id: activityAlert

        property var then: null
        property bool relaunch: false

        window: app.lastActiveWindow
        style: Alert.Warning
        text: activityAlert.relaunch ? qsTr("Restart Kode while work is in progress?") : qsTr("Quit Kode while work is in progress?")
        buttons: [activityAlert.relaunch ? qsTr("Restart") : qsTr("Quit"), qsTr("Cancel")]
        onFinished: button => {
            const then = activityAlert.then;
            activityAlert.then = null;
            if (button === 0 && then)
                then();
        }
    }

    Alert {
        id: errorAlert

        window: app.lastActiveWindow
        style: Alert.Critical
        text: qsTr("The document could not be opened or saved.")
    }

    Alert {
        id: formatAlert

        window: app.lastActiveWindow
        style: Alert.Warning
        text: qsTr("The document could not be formatted.")
    }

    Connections {
        target: OpenDocuments.formatters

        function onFormatFailed(document: Document, message: string) {
            formatAlert.informativeText = message;
            formatAlert.open();
        }
    }

    Alert {
        id: changedAlert

        property Document document: null

        window: app.lastActiveWindow
        style: Alert.Warning
        text: qsTr("“%1” changed on disk.").arg(document ? document.fileName : "")
        informativeText: qsTr("Reload it and lose your changes here, or keep editing your version?")
        buttons: [qsTr("Reload"), qsTr("Keep Mine")]
        onFinished: button => {
            if (button === 0 && changedAlert.document)
                changedAlert.document.reload();
            else if (changedAlert.document)
                changedAlert.document.keepMine();
            changedAlert.document = null;
        }
    }

    Connections {
        target: OpenDocuments

        function onErrorOccurred(message: string) {
            errorAlert.informativeText = message;
            errorAlert.open();
        }
        function onChangedOnDisk(document: Document) {
            changedAlert.document = document;
            changedAlert.open();
        }
    }

    // What plugins see as active, and what they open.
    // The context menus hold Kode's items only: no AutoFill, Services or Writing Tools from macOS.
    Binding {
        target: ContextMenus
        property: "systemItems"
        value: false
    }
    Binding {
        target: PluginHost
        property: "activeDocument"
        value: app.lastActiveWindow ? app.lastActiveWindow.activeDocument : null
    }
    Binding {
        target: PluginHost
        property: "activeView"
        value: app.lastActiveWindow && app.lastActiveWindow.editor ? app.lastActiveWindow.activeView.pluginView : null
    }
    Binding {
        target: PluginHost
        property: "activeFolder"
        value: app.lastActiveWindow ? app.lastActiveWindow.folder : ""
    }
    // The editor's font, which plugins' text can follow (a terminal's).
    Binding {
        target: PluginHost
        property: "editorFontFamily"
        value: Preferences.fontFamily
    }
    Binding {
        target: PluginHost
        property: "editorFontSize"
        value: Preferences.fontSize
    }
    Connections {
        function onFolderMoved(from: url, to: url) {
            const folder = OpenDocuments.cleanFolder(to);
            const followed = app.windows.filter(window => window.folder.toString() === from.toString());
            for (const window of followed)
                window.folder = folder;
            // Open Recent names it where it is now.
            RecentDocuments.remove(OpenDocuments.recentFolder(from));
            if (followed.length > 0)
                RecentDocuments.add(OpenDocuments.recentFolder(folder));
        }

        function onFolderCloseRequested(folder: url) {
            app.closeFolder(folder);
        }

        function onFolderOpenRequested(folder: url, here: bool) {
            app.openFolder(folder, here ? app.lastActiveWindow : null);
        }

        function onOpenRequested(file: url, line: int, column: int) {
            const view = app.lastActiveWindow?.activeView ?? null;
            if (!view) {
                app.openFiles([file], null);
                return;
            }
            view.goToLocation({
                file: file,
                line: line,
                column: Math.max(0, column)
            });
        }

        function onPreviewRequested(file: url, line: int) {
            if (app.lastActiveWindow)
                app.lastActiveWindow.previewFile(file, line);
            else
                app.openFiles([file], null);
        }

        function onPageRequested(place: string) {
            if (app.lastActiveWindow)
                app.lastActiveWindow.showPage(place);
        }

        function onPageHideRequested(place: string, folder: url) {
            for (const window of app.windows.filter(candidate => candidate.folder.toString() === folder.toString()))
                window.hidePage(place);
        }

        function onShowRequested(document: Document) {
            const window = app.lastActiveWindow;
            if (window)
                window.showDocument(document, null);
        }

        function onNotificationRequested(title: string, body: string, tag: string) {
            Notifications.post(title, body, tag);
        }

        target: PluginHost
    }
    // A plugin's notification clicked: Kode is forward, the plugin is told.
    Connections {
        function onActivated(tag: string) {
            app.lastActiveWindow?.raise();
            PluginHost.activateNotification(tag);
        }

        target: Notifications
    }

    // The plugins' updates, checked as Kode's are (Sparkle's automatic checks): once a day; the status bars tell them.
    Timer {
        interval: 24 * 60 * 60 * 1000
        repeat: true
        triggeredOnStart: true
        running: Updater.automaticChecks && Plugins.count > 0 && !Plugins.safeMode
        onTriggered: Plugins.readIndex()
    }

    // The language servers follow Settings.
    Binding {
        target: OpenDocuments.languageServers
        property: "enabled"
        value: Preferences.languageServers
    }
    Binding {
        target: OpenDocuments.languageServers
        property: "searchFolders"
        value: Preferences.languageServerFolders
    }
    Binding {
        target: OpenDocuments.languageServers
        property: "clangdThreads"
        value: Preferences.clangdThreads
    }
    Binding {
        target: OpenDocuments.languageServers
        property: "customServers"
        value: Preferences.customLanguageServers
    }
    Binding {
        target: OpenDocuments.formatters
        property: "customFormatters"
        value: Preferences.customFormatters
    }
    Binding {
        target: OpenDocuments.linters
        property: "customLinters"
        value: Preferences.customLinters
    }
    Binding {
        target: OpenDocuments.linters
        property: "lintFiles"
        value: Preferences.lintFiles
    }
    Binding {
        target: OpenDocuments.languageServers
        property: "hostFolders"
        value: Preferences.remoteServerFolders
    }
    Binding {
        target: Hosts
        property: "identities"
        value: Preferences.remoteIdentities
    }

    // The Dock's menu: New Window, then the hosts' folders of Open Recent (the system lists the local ones).
    Binding {
        target: DockMenu
        property: "items"
        value: [qsTr("New Window")].concat(app.remoteFolders.length > 0 ? [""] : [], app.remoteFolders.map(folder => OpenDocuments.recentName(folder)))
    }
    Connections {
        target: DockMenu

        function onTriggered(index: int) {
            if (index === 0)
                app.newWindow();
            else
                app.openFiles([app.remoteFolders[index - 2]], null);
        }
    }

    Connections {
        target: FileOpenHandler

        function onFilesOpened(files: list<url>) {
            app.openFiles(files, null);
        }
    }

    Connections {
        target: QuitGuard

        function onQuitRequested() {
            app.quit();
        }
    }

    // Launched to open a folder or files (the Finder, `kode`), they arrive
    // just after launching; launched alone, a window on the start page.
    Timer {
        id: launchTimer

        interval: 300
        onTriggered: {
            if (app.windows.length === 0)
                app.openWindow({
                    startPage: true
                }, []);
        }
    }

    // A plugin Kode ended while loading, turned off: told once a window is there.
    Alert {
        id: crashedAlert

        window: app.lastActiveWindow
        style: Alert.Warning
        text: qsTr("The plugin “%1” was turned off").arg(Plugins.crashed)
        informativeText: qsTr("Kode quit while loading it. You can turn it on again in Settings > Plugins.")
    }
    Timer {
        interval: 600
        running: Plugins.crashed !== "" && app.lastActiveWindow !== null
        onTriggered: crashedAlert.open()
    }

    Component.onCompleted: {
        // Restart Now: the folders open when Kode quit.
        for (const folder of Session.takeRelaunch())
            app.openFolder(folder, null);
        if (app.initialFile.toString() !== "")
            app.openFiles([app.initialFile], null);
        else
            launchTimer.start();
    }
}
