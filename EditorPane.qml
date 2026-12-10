pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

import Rask.Controls
import Rask.Platform
import Rask.Window

import Kode

// One split of a window: a bar as in Qt Creator with Back and Forward, the
// open documents (pick the one shown), close document and the split buttons, then the find
// bar, the editor and the status bar. It shows one of OpenDocuments; other
// splits may show the same one, each with its own caret and scroll.
Item {
    id: pane

    // A restored split: the document of this file.
    property url initialFile
    // A new window's split on a folder: the start page, not another folder's document.
    property bool startEmpty: false
    property Document document: null
    // The window's documents: those this split picks from, and where what it shows joins.
    required property WindowDocuments windowDocuments
    property bool active: false
    // The window has more than one split.
    property bool removable: false
    // At the window's top the bar fills the title bar (this tall) and, at
    // its left too, starts after the window buttons (leadingInset).
    property real topInset: 0
    property real leadingInset: 0
    // At its right too, ends before the panel button.
    property real trailingInset: 0
    // For the title bar's double click.
    property NativeWindow nativeWindow: null

    readonly property EditorView editor: textEditor.editor
    // A plugin's viewer shows the document (an image, an SVG's preview); null: its text, or nothing.
    readonly property PluginViewer viewer: viewerLoader.item ? pluginViewer : null
    // The editor as plugins see it (a toolbar's, Workspace.activeView).
    readonly property PluginView pluginView: editorRef
    // The document is a comparison (DiffView), not text.
    readonly property bool comparing: (pane.document?.comparison ?? null) !== null
    // The document is a file's conflicts in the merge editor (MergeView).
    readonly property bool merging: (pane.document?.merge ?? null) !== null
    // A document a plugin previews (an SVG) shows its text instead (View > Show Source).
    property bool showingSource: false
    readonly property bool previewable: (pane.document?.preview ?? "") !== ""
    // The documents this split showed, for Back and Forward.
    readonly property DocumentHistory history: documentHistory
    readonly property url fileUrl: document ? document.fileUrl : ""
    readonly property string title: document ? document.fileName : ""
    readonly property bool modified: document ? document.modified : false
    // A new document nobody typed in: opening a file replaces it.
    readonly property bool untouched: document !== null && document.fileUrl.toString() === "" && !document.modified && document.textDocument.length === 0

    // The split wants focus (a click, the editor focused).
    signal activated
    signal documentChosen(Document document)
    // Run `action` once this document's unsaved changes are saved or discarded.
    signal reviewRequested(var action)
    signal closeDocumentRequested
    signal splitRequested(int orientation)
    signal removeRequested
    // From the start page.
    signal newDocumentRequested
    signal openRequested
    signal openFolderRequested
    signal connectToServerRequested
    signal recentFolderChosen(url folder)
    // A right click in the editor.
    signal contextMenuRequested
    signal applyFixesRequested
    signal panelsDismissed

    // Between a previewed document's preview and its text, focused.
    function toggleSource() {
        showingSource = !showingSource;
        focusEditor();
    }

    // A comparison's next or previous change (Navigate > Next/Previous Change).
    function goToChange(forward: bool) {
        if (diffLoader.item)
            (diffLoader.item as DiffView).goToChange(forward);
        else if (mergeLoader.item)
            (mergeLoader.item as MergeView).goToChange(forward);
    }

    function focusEditor() {
        if (diffLoader.item)
            (diffLoader.item as DiffView).focusEditor();
        else if (mergeLoader.item)
            (mergeLoader.item as MergeView).focusEditor();
        else if (viewerLoader.item)
            (viewerLoader.item as Item).forceActiveFocus();
        else
            textEditor.editor.forceActiveFocus();
    }

    // Shows the find bar (with the replace row when `replacing`), focused.
    function showSearch(replacing: bool) {
        searchBar.replacing = replacing;
        searchBar.visible = true;
        searchBar.focusFind();
    }

    function useSelectionForFind() {
        searchBar.text = textEditor.editor.selectedText();
    }

    // Ctrl+Tab: the switcher over the window's documents, this split's most
    // recent first; the order is taken when it opens.
    function switchDocuments(step: int) {
        if (!switcher.opened)
            switcher.documents = documentHistory.recentAmong(pane.windowDocuments.documents);
        switcher.step(step);
    }

    function showGoToLine() {
        goToLine.open();
    }

    // Back (forward) to the place before (after) the caret's in the navigation history.
    function goBack() {
        pane.goToPlace(documentHistory.back(pane.document, textEditor.editor.cursorLine, textEditor.editor.cursorColumn));
    }

    function goForward() {
        pane.goToPlace(documentHistory.forward(pane.document, textEditor.editor.cursorLine, textEditor.editor.cursorColumn));
    }

    // The caret at `position`, centered.
    function showPosition(position: int) {
        textEditor.editor.select(position, position);
        textEditor.center(textEditor.editor.cursorRectangle);
        pane.focusEditor();
    }

    // Shows a place of the history, recording nothing.
    function goToPlace(place: var) {
        if (!place.document)
            return;
        pane.navigating = true;
        if (place.document !== pane.document)
            pane.documentChosen(place.document);
        pane.navigating = false;
        pane.pendingPosition = {
            line: place.line,
            column: place.column,
            restore: true
        };
        pane.showPendingPosition();
    }

    // Changing documents for the history (going back or forward): the one left is not recorded.
    property bool navigating: false
    // The document shown, until the next one: where the split left it joins the history.
    property Document shownDocument: null

    // The language server's answer awaited (0: none).
    property int locationTicket: 0
    // A place to show once the document has loaded: {line, column}.
    property var pendingPosition: null

    // ⌘click on a presented link: a file opens here, the rest in the system's app.
    function openLink(target: string) {
        const file = OpenDocuments.linkedFile(pane.fileUrl, target);
        if (file.toString() !== "")
            pane.goToLocation({
                file: file,
                line: -1,
                column: 0
            });
        else
            Qt.openUrlExternally(target);
    }

    // F2, ⌘click: where the symbol at `position` is defined.
    function goToDefinition(position: int) {
        pane.locationTicket = pane.document ? OpenDocuments.findDefinition(pane.document, position) : 0;
    }

    // The code actions asked for (0: none).
    property int fixesTicket: 0

    // ⌥Return: the language server's fixes and refactorings at the caret (or the selection).
    function quickFix() {
        textEditor.hideTip();
        pane.fixesTicket = pane.document ? OpenDocuments.requestCodeActions(pane.document, textEditor.editor.selectionStart, textEditor.editor.selectionEnd) : 0;
    }

    // ⌃Space: the language server's completions at the caret.
    function showCompletions() {
        textEditor.completion.trigger();
    }

    // A plugin's suggestion after the caret, now.
    function suggest() {
        textEditor.editor.suggest();
    }

    // F4: the header of a source file, or its source.
    function switchHeaderSource() {
        pane.locationTicket = pane.document ? OpenDocuments.switchHeaderSource(pane.document) : 0;
    }

    // A jump (a definition, the header's source): where it leaves from joins the history.
    function goToLocation(location: var) {
        const document = OpenDocuments.open(location.file);
        if (!document)
            return;
        if (pane.document)
            documentHistory.add(pane.document, textEditor.editor.cursorLine, textEditor.editor.cursorColumn);
        pane.navigating = true;
        if (document !== pane.document)
            pane.documentChosen(document);
        pane.navigating = false;
        if (location.line < 0)
            return;
        pane.pendingPosition = {
            line: location.line,
            column: location.column,
            restore: false
        };
        pane.showPendingPosition();
    }

    function showPendingPosition() {
        if (!pane.pendingPosition || !pane.document || pane.document.loading)
            return;
        if (pane.pendingPosition.restore)
            textEditor.editor.restorePlace(pane.pendingPosition.line, pane.pendingPosition.column);
        else
            textEditor.editor.jumpTo(pane.pendingPosition.line, pane.pendingPosition.column);
        textEditor.center(textEditor.editor.cursorRectangle);
        const keepFocus = pane.pendingPosition.keepFocus === true;
        pane.pendingPosition = null;
        if (!keepFocus)
            pane.focusEditor();
    }

    // A plugin's preview: its document at `line`, the focus left where it is.
    function showLine(line: int) {
        pane.pendingPosition = {
            line: line,
            column: 0,
            restore: false,
            keepFocus: true
        };
        pane.showPendingPosition();
    }

    onDocumentChanged: {
        if (!pane.navigating && pane.shownDocument)
            documentHistory.addLeft(pane.shownDocument);
        pane.shownDocument = pane.document;
        // Null while the split is being made: Component.onCompleted adds it then.
        pane.windowDocuments?.add(pane.document);
        pane.showingSource = false;
        documentHistory.visit(pane.document);
        if (!pane.document)
            searchBar.visible = false;
    }

    DocumentHistory {
        id: documentHistory
    }

    DocumentSwitcher {
        id: switcher

        x: (pane.width - width) / 2
        y: bar.height + 40
        onChosen: document => pane.documentChosen(document)
        onClosed: pane.focusEditor()
    }

    Connections {
        target: OpenDocuments

        function onCodeActionsFound(ticket: int, titles: list<string>) {
            if (ticket !== pane.fixesTicket)
                return;
            fixesMenu.ticket = ticket;
            fixesMenu.titles = titles;
            fixesMenu.popup(textEditor, textEditor.editor.cursorRectangle.x - textEditor.contentX, textEditor.editor.cursorRectangle.y + textEditor.editor.cursorRectangle.height - textEditor.contentY);
        }

        function onLocationsFound(ticket: int, locations: var) {
            if (ticket !== pane.locationTicket)
                return;
            pane.locationTicket = 0;
            if (locations.length === 1) {
                pane.goToLocation(locations[0]);
            } else if (locations.length > 1) {
                locationsMenu.locations = locations;
                locationsMenu.popup(textEditor, textEditor.editor.cursorRectangle.x - textEditor.contentX, textEditor.editor.cursorRectangle.y + textEditor.editor.cursorRectangle.height - textEditor.contentY);
            }
        }
    }

    Connections {
        target: pane.document

        function onLoadingChanged() {
            pane.showPendingPosition();
        }
    }

    // The fixes and refactorings found; choosing one makes it.
    Menu {
        id: fixesMenu

        property int ticket: 0
        property list<string> titles

        popupType: Popup.Native

        // A native menu does not follow a change of `visible`: the item is made only when there are none.
        Instantiator {
            model: fixesMenu.titles.length === 0 ? 1 : 0

            delegate: MenuItem {
                text: qsTr("No Quick Fixes")
                enabled: false
            }

            onObjectAdded: (index, object) => fixesMenu.insertItem(0, object)
            onObjectRemoved: (index, object) => fixesMenu.removeItem(object)
        }

        Instantiator {
            model: fixesMenu.titles

            delegate: MenuItem {
                required property string modelData
                required property int index

                text: modelData
                onTriggered: OpenDocuments.applyCodeAction(fixesMenu.ticket, index)
            }

            onObjectAdded: (index, object) => fixesMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => fixesMenu.removeItem(object)
        }
    }

    // Several definitions (declaration and definition, overloads): which one.
    Menu {
        id: locationsMenu

        property var locations: []

        popupType: Popup.Native

        Instantiator {
            model: locationsMenu.locations

            delegate: MenuItem {
                required property var modelData

                text: modelData.label
                onTriggered: pane.goToLocation(modelData)
            }

            onObjectAdded: (index, object) => locationsMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => locationsMenu.removeItem(object)
        }
    }

    Connections {
        target: pane.windowDocuments

        // Gone from the window: showing it, the split goes back to the one before (none: another one).
        function onRemoved(document: Document) {
            documentHistory.forget(document);
            if (pane.shownDocument === document)
                pane.shownDocument = null;
            if (pane.document === document)
                pane.document = documentHistory.current() ?? pane.windowDocuments.other(document);
        }
    }

    Component.onCompleted: {
        if (!pane.document && pane.initialFile.toString() !== "")
            pane.document = OpenDocuments.open(pane.initialFile);
        // None open: the start page.
        if (!pane.document && !pane.startEmpty)
            pane.document = pane.windowDocuments.other(null);
        // Given at creation: no change was signaled.
        pane.windowDocuments.add(pane.document);
    }

    // The bar, as in Qt Creator: Back and Forward, which document (from
    // every open one), close it, and the split buttons.
    Item {
        id: bar

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: Math.max(pane.topInset, 34)

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: Qt.alpha(SystemColors.label, 0.1)
        }

        TapHandler {
            onTapped: {
                pane.activated();
                pane.focusEditor();
            }
            // In the title bar, empty space does the system's double click.
            onDoubleTapped: {
                if (pane.topInset > 0 && pane.nativeWindow)
                    pane.nativeWindow.titleBarDoubleClicked();
            }
        }
        TitleBarDrag {
            enabled: pane.topInset > 0
        }

        BarButton {
            id: backButton

            anchors.left: parent.left
            anchors.leftMargin: 8 + pane.leadingInset
            anchors.verticalCenter: parent.verticalCenter
            icon.name: "chevron.backward"
            available: documentHistory.canGoBack
            Accessible.name: qsTr("Back")
            toolTip: qsTr("Go Back")
            onClicked: pane.goBack()
        }

        BarButton {
            id: forwardButton

            anchors.left: backButton.right
            anchors.verticalCenter: parent.verticalCenter
            icon.name: "chevron.forward"
            available: documentHistory.canGoForward
            Accessible.name: qsTr("Forward")
            toolTip: qsTr("Go Forward")
            onClicked: pane.goForward()
        }

        // A pop-up button: the document's icon and name, the menu's arrows at its end.
        BarButton {
            id: documentButton

            // Room left by the other buttons.
            readonly property real room: splitButtons.x - x - closeButton.width - 16

            // Hidden with nothing to pick.
            // The window's list goes first when it closes.
            visible: (pane.windowDocuments?.count ?? 0) > 0
            anchors.left: forwardButton.right
            anchors.leftMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            // The title's own width plus the icon, the arrows, spacing and padding.
            width: Math.max(80, Math.min(Math.max(240, titleLabel.implicitWidth + 54), room))
            leftPadding: 8
            rightPadding: 8
            Accessible.name: qsTr("Open documents")
            // The file's path.
            toolTip: pane.fileUrl.toString().startsWith("file://") ? decodeURIComponent(pane.fileUrl.toString().slice(7)) : ""
            onClicked: documentsMenu.popup(documentButton, 0, documentButton.height)

            contentItem: Item {
                Row {
                    id: documentRow

                    anchors.left: parent.left
                    anchors.right: arrows.left
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    IconImage {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "doc.text"
                        sourceSize.width: 15
                        sourceSize.height: 15
                        fillMode: Image.Pad
                        color: SystemColors.secondaryLabel
                    }

                    Label {
                        id: titleLabel

                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, documentRow.width - 21)
                        text: !pane.document ? qsTr("No Document") : (pane.modified ? pane.title + " •" : pane.title)
                        color: pane.active ? SystemColors.label : SystemColors.secondaryLabel
                        font.pixelSize: 13
                        elide: Text.ElideMiddle
                    }
                }

                IconImage {
                    id: arrows

                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    name: "chevron.up.chevron.down"
                    sourceSize.width: 11
                    sourceSize.height: 11
                    fillMode: Image.Pad
                    color: SystemColors.secondaryLabel
                }
            }
        }

        Menu {
            id: documentsMenu

            popupType: Popup.Native

            Instantiator {
                model: pane.windowDocuments?.sortedDocuments ?? []

                delegate: MenuItem {
                    required property Document modelData
                    // A plugin's letter for its file (git's M, !), after its name: a native menu has no colors.
                    readonly property string letter: FileDecorations.revision >= 0 ? FileDecorations.at(modelData.fileUrl).letter ?? "" : ""

                    text: (modelData.modified ? modelData.fileName + " •" : modelData.fileName) + (letter !== "" ? "   " + letter : "")
                    checkable: true
                    checked: modelData === pane.document
                    onTriggered: pane.documentChosen(modelData)
                }

                onObjectAdded: (index, object) => documentsMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => documentsMenu.removeItem(object)
            }
        }

        BarButton {
            id: closeButton

            visible: pane.document !== null
            anchors.left: documentButton.right
            anchors.leftMargin: 2
            anchors.verticalCenter: parent.verticalCenter
            icon.name: "xmark"
            icon.width: 12
            icon.height: 12
            Accessible.name: qsTr("Close document")
            toolTip: qsTr("Close Document")
            onClicked: pane.closeDocumentRequested()
        }

        Row {
            id: splitButtons

            anchors.right: parent.right
            anchors.rightMargin: 8 + pane.trailingInset
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            BarButton {
                visible: pane.previewable
                icon.name: "chevron.left.forwardslash.chevron.right"
                checked: pane.showingSource
                Accessible.name: pane.showingSource ? qsTr("Show preview") : qsTr("Show source")
                toolTip: pane.showingSource ? qsTr("Show Preview") : qsTr("Show Source")
                onClicked: pane.toggleSource()
            }
            BarButton {
                icon.name: "square.split.2x1"
                Accessible.name: qsTr("Split side by side")
                toolTip: qsTr("Split Side by Side")
                onClicked: pane.splitRequested(Qt.Horizontal)
            }
            BarButton {
                icon.name: "square.split.1x2"
                Accessible.name: qsTr("Split top and bottom")
                toolTip: qsTr("Split Top and Bottom")
                onClicked: pane.splitRequested(Qt.Vertical)
            }
            BarButton {
                visible: pane.removable
                icon.name: "rectangle.split.2x1.slash"
                Accessible.name: qsTr("Remove split")
                toolTip: qsTr("Remove Split")
                onClicked: pane.removeRequested()
            }
        }
    }

    // The editor as a plugin's toolbar sees it.
    PluginView {
        id: editorRef

        editor: textEditor.editor
        target: pane.document
    }

    // A plugin's toolbar for the document's syntax (Markdown's formatting),
    // under the bar.
    Loader {
        id: pluginToolbar

        anchors.top: bar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: item ? (item as Item).implicitHeight : 0
        sourceComponent: pane.document && !pane.document.loading ? Plugins.toolbarFor(pane.document.textDocument.syntax) : null
    }
    Binding {
        target: pluginToolbar.item
        property: "view"
        value: editorRef
        when: pluginToolbar.item !== null
    }

    SearchBar {
        id: searchBar

        anchors.top: pluginToolbar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: visible ? implicitHeight : 0
        visible: false
        matchCount: textEditor.editor.searchMatchCount
        currentMatch: textEditor.editor.searchCurrent
        complete: textEditor.editor.searchComplete
        error: textEditor.editor.searchError
        onNext: textEditor.editor.findNext()
        onPrevious: textEditor.editor.findPrevious()
        onReplace: textEditor.editor.replaceCurrent(replacementText)
        onReplaceAll: textEditor.editor.replaceAll(replacementText)
        onDone: {
            visible = false;
            pane.focusEditor();
        }
    }

    GoToLine {
        id: goToLine

        x: (pane.width - width) / 2
        y: searchBar.y + searchBar.height + 8
        onAccepted: target => {
            if (textEditor.editor.goToLine(target)) {
                goToLine.close();
                textEditor.center(textEditor.editor.cursorRectangle);
            }
        }
        onClosed: pane.focusEditor()
    }

    // The editor searches for what the bar holds while it shows.
    Binding {
        target: textEditor.editor
        property: "searchPattern"
        value: searchBar.visible ? searchBar.text : ""
    }
    Binding {
        target: textEditor.editor
        property: "searchCaseSensitive"
        value: searchBar.caseSensitive
    }
    Binding {
        target: textEditor.editor
        property: "searchRegularExpression"
        value: searchBar.regularExpression
    }

    StartPage {
        anchors.top: bar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        visible: pane.document === null
        onNewRequested: pane.newDocumentRequested()
        onOpenRequested: pane.openRequested()
        onOpenFolderRequested: pane.openFolderRequested()
        onConnectToServerRequested: pane.connectToServerRequested()
        onRecentFolderChosen: folder => pane.recentFolderChosen(folder)
    }

    TextEditor {
        id: textEditor

        editor.onEscapeRepeated: pane.panelsDismissed()
        onFixRequested: position => {
            textEditor.editor.select(position, position);
            pane.quickFix();
        }

        visible: pane.document !== null && viewerLoader.kind === "" && !pane.comparing && !pane.merging
        // A large file still being read: nothing to edit yet.
        enabled: !(pane.document?.loading ?? false)
        anchors.top: searchBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: statusBar.top
        // Opaque (Settings > Appearance): the window's color, without its transparency.
        backgroundColor: Preferences.transparentEditor || !pane.nativeWindow ? "transparent" : pane.nativeWindow.color
        editor.document: pane.document ? pane.document.textDocument : null
        document: pane.document
        editor.syntaxTheme: Syntaxes.themeName(Preferences.theme, Appearance.dark)
        editor.wrap: Preferences.wrap
        editor.showInvisibles: Preferences.showInvisibles
        editor.showIndentGuides: Preferences.showIndentGuides
        showMinimap: Preferences.showMinimap
        editor.font: Preferences.font
        editor.defaultIndentWithTabs: Preferences.indentWithTabs
        editor.defaultIndentWidth: Preferences.indentWidth
        // A plugin's look for the document's lines (Markdown's live preview).
        editor.presenter: pane.document ? Plugins.presenterFor(pane.document, pane.document.textDocument.syntax) : null
        // A plugin's suggestions after the caret (Sufflør's).
        editor.suggester: pane.document && !pane.document.loading ? Plugins.suggesterFor(pane.document, pane.document.textDocument.syntax) : null
        editor.accentColor: SystemColors.controlAccent
        editor.codeColor: Qt.alpha(SystemColors.text, 0.06)
        editor.onLinkActivated: target => pane.openLink(target)
        editor.onActiveFocusChanged: {
            if (textEditor.editor.activeFocus)
                pane.activated();
        }
        editor.onContextMenuRequested: pane.contextMenuRequested()
        editor.onDefinitionRequested: position => pane.goToDefinition(position)
        editor.onNavigationPoint: (line, column) => documentHistory.add(pane.document, line, column)
    }

    // What the viewer sees of the document (its file, Kode's saving).
    PluginViewer {
        id: pluginViewer

        target: viewerLoader.kind !== "" ? pane.document : null
    }

    // A plugin shows the document instead (an image: docs/PLUGINS.md, section 8); it gets `viewer`.
    Loader {
        id: viewerLoader

        readonly property string kind: !pane.document || pane.comparing || pane.merging ? "" : pane.document.viewer !== "" ? pane.document.viewer : pane.showingSource || pane.document.loading ? "" : pane.document.preview

        anchors.top: bar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        active: kind !== ""
        sourceComponent: kind !== "" ? Plugins.viewerComponent(kind) : null
        onLoaded: {
            if (pane.active)
                pane.focusEditor();
        }

        // A click in it makes this split the active one, as the editor's focus does. Only while it shows
        // one: over the editor it would keep presses from the minimap.
        TapHandler {
            enabled: viewerLoader.active
            gesturePolicy: TapHandler.DragThreshold
            onTapped: pane.activated()
        }
    }
    Binding {
        target: viewerLoader.item
        property: "viewer"
        value: pluginViewer
        when: viewerLoader.item !== null
    }

    // A comparison's two sides (a file against git's index or HEAD).
    Loader {
        id: diffLoader

        anchors.top: bar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        active: pane.comparing
        sourceComponent: DiffView {
            comparison: pane.document.comparison
            backgroundColor: textEditor.backgroundColor
            onFinished: pane.closeDocumentRequested()
        }
        onLoaded: {
            if (pane.active)
                pane.focusEditor();
        }

        TapHandler {
            enabled: diffLoader.active
            gesturePolicy: TapHandler.DragThreshold
            onTapped: pane.activated()
        }
    }

    // A file's conflicts in the merge editor.
    Loader {
        id: mergeLoader

        anchors.top: bar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        active: pane.merging
        sourceComponent: MergeView {
            merge: pane.document.merge
            backgroundColor: textEditor.backgroundColor
            onFinished: pane.closeDocumentRequested()
        }
        onLoaded: {
            if (pane.active)
                pane.focusEditor();
        }

        TapHandler {
            enabled: mergeLoader.active
            gesturePolicy: TapHandler.DragThreshold
            onTapped: pane.activated()
        }
    }

    Label {
        anchors.centerIn: viewerLoader
        visible: viewerLoader.kind !== "" && viewerLoader.status !== Loader.Ready && viewerLoader.status !== Loader.Loading
        text: qsTr("“%1” cannot be shown: its plugin did not load.").arg(pane.title)
        color: SystemColors.secondaryLabel
    }

    Label {
        anchors.centerIn: textEditor
        visible: pane.document?.loading ?? false
        text: qsTr("Opening “%1”…").arg(pane.title)
        color: SystemColors.secondaryLabel
    }

    Loader {
        id: statusBar

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 26
        active: pane.document !== null && !pane.document.loading && viewerLoader.kind === "" && !pane.comparing && !pane.merging

        sourceComponent: StatusBar {
            editor: textEditor.editor
            document: pane.document
            onReopenRequested: encoding => pane.reviewRequested(() => pane.document.reopen(encoding))
            onDiagnosticChosen: position => pane.showPosition(position)
            onApplyFixesRequested: pane.applyFixesRequested()
        }
    }
}
