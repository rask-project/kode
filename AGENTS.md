# AGENTS.md

Guidance for AI agents working in this repository.

## Project

- Kode ("code" in Norwegian) — a native macOS text and code editor built in
  QML (Qt Quick), with native AppKit code where Qt falls short.
- Toolchain: C++23, Qt 6.12, CMake ≥ 3.21 + Ninja.
- Target platform: macOS 14.4+ (Apple Silicon).
- Part of the rask-project family with Konsoll (`../konsoll`) and Metronom
  (`../metronom`): same toolchain, rules and look. Native features those apps
  already have (translucent/blurred window, Liquid Glass, tab strip, native
  dialogs, Sparkle) are reused, not rewritten — they are being moved to the
  shared `rask` library (`../rask`, QML modules `Rask.*`; its `AGENTS.md`
  has the library's rules).
- **`docs/ROADMAP.md` is the plan**: the stages in order and what each one
  delivers. Work on the current stage; don't pull features from later ones.

## Structure

- `CMakeLists.txt` — app target `kode` (bundle `Kode.app`), QML module
  `Kode`, version from the git tag, the `rask` libraries embedded
  (`rask_embed_libraries()`) and ad hoc signing after the build.
- `external/extra-cmake-modules`, `external/syntax-highlighting` — KDE's
  ECM and KSyntaxHighlighting (submodules, pinned to a KF6 tag), built once
  at configure time into `build/…/deps` by `cmake/KSyntaxHighlighting.cmake`
  and embedded as `libKF6SyntaxHighlighting.6.dylib`; bump both tags
  together.
- `external/monocypher` — Monocypher (submodule, a release tag), its
  Ed25519 (`optional/monocypher-ed25519`) built as the `monocypher` library:
  the plugins' index's signature.
- `external/rask` — the shared `Rask.*` modules, a git submodule
  (`git submodule update --init`). Kode uses `Rask.Window` (`NativeWindow`),
  `Rask.Platform` (`Appearance`, `SystemColors`), `Rask.Controls`
  (`BarButton` for the bars' buttons, `SearchBar`, `FilledTextField` for ⌘L's field, `HelpTag` for tooltips, `SegmentedControl` for Apply Fixes' scope, `Sheet` for the dialogs, `OverlayScrollBar` for the editor's
  and the sidebar's scroll bars, the Settings controls), `Rask.Dialogs`
  (`Alert`, `TextPrompt` for ssh's prompts (`multiline`, `firstLineLimit`: the Git plugin's commit message), `AboutDialog`, `AboutQtDialog`) and `Rask.Application`
  (`QuitGuard`, `FileOpenHandler` with the "Open in Kode" Service,
  `RecentDocuments`, `DefaultApplication`, `CommandLineTool`, `DockMenu` (the Dock's menu), `Notifications`
  (the plugins' `Workspace.notify()`), `ContextMenus`:
  `systemItems` off in `Main.qml`, the context menus without macOS's AutoFill,
  Services and Writing Tools) and
  `Rask.Updater` (Sparkle: "Check for Updates…" in the app menu, started
  by `Main.qml`; the feed and key in `Info.plist` from
  `KODE_UPDATE_FEED_URL`/`KODE_UPDATE_PUBLIC_KEY`, off in Debug). Changes to those go to the `rask` repository first, then
  the submodule is bumped here.
- `main.cpp` — `QGuiApplication` + `QQmlApplicationEngine`; passes the file
  from the command line (`initialFile`) to `Kode.Main`.
- `Main.qml` — the app root (no window of its own): the window list, each
  window with its own documents (`WindowDocuments`; `OpenDocuments` owns
  them, one per file: a file open in two windows is one document, closed
  when no window has it — `release()`, `onlyHere()` for the unsaved ones
  to ask about), opening files and folders (a folder goes to a window's sidebar: from
  outside the app the window already on it, else the last active one
  without a folder, else a new one; files in the active
  split; from the Finder or the Dock a file already in view is shown
  there; each split moves off a closing document itself, to the start
  page when none is left: the windows stay), document errors and changes on disk (alerts
  on the last active window), each folder's session (`Session`: the
  documents a folder's window had open with its geometry and splits,
  saved when the window closes, its folder changes and on quit; reopened
  when the folder opens, in a new window replacing an unused one; a folder
  opened in a window replaces its documents, unsaved ones asked about, and
  its splits by one: `replaceFolder()`; a folder never opened starts on
  the start page; launched without a folder, one window without one on the start
  page, nothing restored; New Window, ⇧⌘N and the Dock's, starts on the start page), the Dock's menu (`DockMenu`: New Window, then Open Recent's folders on a host — the system lists the local ones), ⌘Q (`quitWindow()`, the menus' "Quit Kode", which Qt moves into the app
  menu): the active window alone while others are open, else the quit review (`QuitGuard`, the Dock's Quit too; `restart()`, Settings >
  Plugins' Restart Now: the same review, then `Session.relaunch()` with the windows' folders, which the
  new instance reopens, `takeRelaunch()`) and the
  app-wide Settings and About windows (Settings made when shown, gone
  when closed: `settingsLoader`).
- `EditorWindow.qml` — a window without a title (its splits at least 240
  wide, 200 for each side by side — `SplitNode.columns`, `PaneLayout.minimumWidth`:
  the sidebar gives way first, the right panel gets what is left; the
  window's minimum width fits splits, panel and sidebar, none under another): the `Sidebar` with the
  window's `folder` (hidden without one; the sidebar button after the
  window buttons, ⌃⌘S; View > Bottom Panel Pages, ⌘1…⌘9, Right Panel
  Pages, ⌥⌘1…⌥⌘9, and Sidebar Pages, ⌃⌘1…⌃⌘9, each by its place's order: a page's shortcut shows
  it, or hides the sidebar or its panel when it is the one shown; holding the modifiers alone for
  500 ms, the page buttons show those numbers in place of their icons: `HeldModifiers`, a QML
  singleton watching the app's key events, and `SegmentedControl`'s `numbered`), its splits reach the top
  (the bars of the splits there fill the title bar, the top-left one after
  the window buttons), Ctrl+Tab for the active split's switcher, its splits (`Splits` + `PaneLayout`), the menus
  (actions go to the active split; Cut, Copy, Paste and Select All to text
  with the focus elsewhere, `textElsewhere`), the editor's right-click menu (the
  same `Action`s, so their shortcuts show; `Popup.Native`; then the plugins'
  `editor/context` commands), the file dialogs and the "Save
  changes?" sheet (`review()` asks about each modified document in turn);
  File > Save All (⌥⌘S, `saveAll()`: each modified document in turn, a new
  one asking where; enabled by its `documents`' `anyModified`).
  Its documents (`documents`, a `WindowDocuments`, given to each split by
  `Splits.viewProperties`): the pop-up, Ctrl+Tab, Close Document/All and
  Save All are the window's; closing the window closes them unless another
  window has them. `showDocument()` (not `show()`: that is the window's) puts a document in a
  split and closes the untouched new document it replaces.
- `EditorPane.qml` — one split: a bar as in Qt Creator with Back and
  Forward, the documents pop-up (the window's documents, by name, a
  plugin's letter for each from `FileDecorations` — a native menu has no
  colors; `Popup.Native`), close document and the split buttons (`topInset`/
  `leadingInset` when it sits in the title bar; the window stays put while
  the pointer is on a button), then `SearchBar`, `GoToLine`, `TextEditor` and
  `StatusBar`; a comparison (`comparing`) shows `DiffView.qml` instead: two
  read-only `TextEditor`s side by side over `Comparison` (`src/Comparison`:
  the sides aligned with blank lines on a worker, `format::lineDiff()`,
  each numbered by its own lines, removed and added lines tinted, the words changed in a pair of them
  more (`Decorations::Span`); or inline (`unified`, the bar's button,
  `Preferences.unifiedDiff`: one text, removed lines before added ones,
  numbered by the after side; only the documents shown hold text); scrolled
  together; Navigate > Next/Previous Change, `goToChange()`), a `Document`
  of its own (`OpenDocuments::compare()`, a `kode-compare:` URL, viewed:
  no language server, linter or plugin sees it; opened by a plugin's
  `Workspace.compare()`, `PluginHost::showRequested`); a review
  (`Comparison::reviewing`, `OpenDocuments::review()`, a `kode-review:` URL,
  a plugin's `Workspace.review()`): Accept and Reject above each change on
  both sides, Accept All, Reject All, Done (`complete()`: `before` with the
  changes accepted, `reviewed()`, → `Workspace.reviewCompleted()`); a merge (`merging`)
  shows `MergeView.qml`: a file's conflicts from its markers (`src/Merge`:
  incoming and current read-only, lines facing lines, an Accept action above
  each conflict; the result editable, each conflict's state read from its
  text and tinted; Show Base with diff3's; Accept All; Complete Merge gives
  the result back, `Merge::completed` → `Workspace.mergeCompleted()`), a
  `Document` of its own (`OpenDocuments::merge()`, a `kode-merge:` URL,
  `Workspace.merge()`). Shows one `Document` (`document`); other splits may show the
  same one, each with its own caret and scroll. Its `DocumentHistory` feeds
  Back and Forward (through places, not only documents: where it edited,
  where a click on another line or a jump (⌘click, F2, ⌘L) left from, the
  document left — `EditorView::navigationPoint`,
  `addLeft()` from the place the document keeps) and the Ctrl+Tab switcher;
  when its document closes it goes back to the previous one. Quick Fix (⌥Return, Edit > Quick Fix…, the editor's right-click
  menu): the server's fixes and refactorings at the caret or selection in
  a native menu ("No Quick Fixes" when none). Go to Definition (F2, the editor's ⌘click: `definitionRequested`)
  and Switch Header/Source (F4) ask `OpenDocuments` and wait for their
  ticket's `locationsFound`: one place opens in the split (the caret there
  once the document has loaded), several in a native menu. Icons are SF
  Symbols by name (`icon.name`, `IconImage`): Qt asks
  the system for them, nothing is drawn or bundled.
- `TitleBarDrag.qml` — a bar in the title bar moves the window when dragged
  from its empty space (`startSystemMove()`); the window is not movable by
  AppKit (`NativeWindow.movable` off), which would start moving on a press
  over a bar's button too, keep the release and leave the button pressed.
  The bars' buttons are `Rask.Controls`' `BarButton` (flat, an SF Symbol).
- `Sidebar.qml` — the window's sidebar, as Xcode's navigator: under the
  title bar, the folder as a `TreeView` over `FileTree`, as VS Code's
  explorer (a click selects, ⌘-click adds or removes an entry, ⇧-click the
  rows from the last one clicked, a drag from the empty space under the rows
  the rows it covers, a click there none — `FileTree`'s selection; a double
  click opens a folder in place, as its arrow does, or a file in the active
  split),
  the system's icons, the file in view revealed while syncing with the
  editor (`FileTree::indexOf()`, `expandToIndex()`, again as entries
  arrive); beside the folder's name, as Qt Creator's, Enclosing Folder,
  the filter menu (hidden files) and Synchronize with Editor; a folder's
  right-click menu makes it the root, as Neovim's file trees (both change
  the window's folder); Collapse All (View, ⌥⌘-, and the right-click menus
  of a folder and of the folder's name); the right-click menu's file
  operations on the selection (Duplicate, Move to Trash, Cut/Copy, Copy Path and a drag on all of
  it; Open and Rename on the one chosen last), else the folder (New File/Folder, named in
  place — the folder opened first, the name field keeping the focus the
  TreeView takes as entries arrive; a name may be a path, its folders made
  as mkdir -p, a trailing '/' a folder —, Open ⌘↓, Rename in place F2, Duplicate, Move to Trash ⌘Delete or
  Delete, confirmed, Cut/Copy/Paste — the Edit menu's, acting on the tree
  while it has the focus —, Copy Path ⌥⌘C, Reveal in Finder ⌥⌘R, then the plugins' `sidebar/context` commands, run on the entry; shortcuts
  only while the tree has the focus); its rows dragged out as file URLs (as
  the Finder's: onto the Finder, a terminal, the Agents plugin's
  conversation); a plugin's letter and color per file
  (git's status: `FileDecorations`, a QML singleton the SDK's
  `Files::decorate()` fills by folder; `at(url)` again when `revision`
  moves; a folder above one gets a dot, an ignored file is dimmed); text, icon
  and row sizes from `Preferences.sidebarSize`; the plugins' pages
  (`Plugins.sidebarPages`, those the folder shows: `src/plugins/FolderPlaces`,
  a page's `folderContains` found in the folder or above it, as git finds
  a repository) in place of the tree, a `SegmentedControl` (Files
  first; a plugin's count on its page: `Plugins.badge()`) under the title
  bar while there are any (`page`);
- `src/FileTree.{h,cpp}` — `FileTree`: a `QSortFilterProxyModel` over a
  `QFileSystemModel` (a `remote::RemoteTree` for an ssh:// folder: `remote`,
  its operations made on the host after showing) (folders read in its thread, changes on disk
  followed): the name column, folders first, names by `QCollator`
  (numeric), hidden files on request, a package a plugin's viewer shows
  (`packages`, from `Plugins.viewedExtensions`: an .icon) as a file, as the
  Finder; no icon nor type asked of the system per entry (`NoFileIcons`, its icon provider: the
  default reads each file, which a cloud folder's — Google Drive's — downloads, the window
  waiting), each icon by kind (`iconSource()`: a folder, a code file's language, else its
  extension's; a package's own, `packageIconSource()`); `rootIndex` for the view and the
  roles `iconSource`, `isFolder`, `fileUrl`, `isSelected`, `parentFolder`; the selection
  (`selection`, `selected`: `select()`, `toggleSelected()`, `selectThrough()`/`selectRows()` over the
  TreeView's rows by its QML methods) and its operations on several entries (`duplicateAll()`,
  `trashAll()`, `copyAllInto()`/`moveAllInto()`, `copy()`, `copyPath()`); the folder is
  kept without a trailing slash (the Finder sends one); `indexOf()` finds a file among the rows listed, reading
  its folders in the background (TreeView reads a folder only while it has no entries;
  `QFileSystemModel::index(path)` would add rows in the middle of a drop and the TreeView's go astray).
- `src/FileOperations.{h,cpp}` — `kode::files`: creating, renaming,
  copying (folders entry by entry, `QDirIterator`), moving and trashing
  files as the Finder does (a taken name gets " 2", a duplicate " copy"),
  each returning the new path or the error (`std::expected`). `FileTree`
  exposes them to QML with the clipboard (file URLs, so the Finder pastes
  them; a cut moves when pasted here) and emits `moved()`, which
  `OpenDocuments::fileMoved()` follows (`Document::followMove()`).
- `src/FileIcons.{h,cpp}` — `FileIcons`, the `image://fileicon/<path>`
  provider (registered in `main.cpp`): the system's icon for a file or
  folder (`QAbstractFileIconProvider`, the platform theme's, i.e. the
  Finder's), `:folder`, `:file`, or `:type/<extension>`'s by type alone
  (`src/TypeIcons.mm`, `typeIcon()`: `UTType` and `NSWorkspace`, the file
  never read); `CodeIcons`, `image://codeicon/<key>`: a code file's icon,
  the system's document icon with a badge of its language's label and
  color (the system has none by language; one per language, cached by
  URL).
- `src/FileKinds.{h,cpp}` — `fileKind()`: a code file's language by
  extension or whole name (CMakeLists.txt, Makefile…), a table of labels
  and colors (Linguist's).
- `PaneLayout.qml` — a window's split tree as nested `SplitView`s; each
  leaf is a slot its view is reparented into, so rebuilding keeps views.
  Each node knows whether it touches the window's top and left edges, for
  the insets of the bars in the title bar.
- `StartPage.qml` — what a split without a document shows, as in Qt
  Creator: "Open a document" and how (closing the last document leaves
  the windows open on it; its buttons in a row, two columns or one as the
  split narrows; scrolled when shorter than it); beside it (under it when narrow) Open Recent's
  folders, all of them (scrolled past the page's height), a host's too (`OpenDocuments.entryName()`/`recentLocation()`):
  a click opens one in the window, one on a host connecting first (its row
  busy with the host's status) and added to Settings > Remote; × (on hover)
  takes one off the list (`RecentDocuments.remove()`), without asking.
- `Sheet` (`Rask.Controls`) — the frame of every dialog drawn in QML
  (Connect to Server; new ones too; each in a `Loader` of its window, made
  when opened and gone when closed: `EditorWindow.sheet()`): near the top,
  centered, as wide as the window allows up to `maximumWidth`, over a blur
  of the window's content (`behind`) as ⌘K's; its lists as tall as their
  rows up to `roomHeight`, then scrolled (`OverlayScrollBar`); buttons at
  the bottom right, Cancel then the default one.
- `Panel.qml` — one of the window's two panels (the place for tools and
  the plugins' pages), as Xcode's inspectors at the right (the whole
  height, into the title bar) and its debug area at the bottom (under the
  splits, not the sidebar nor the right panel); each shows one of the pages
  placed on its side (`pages`, `pageKey`): Apply Fixes ("kode/fixes"), then
  the plugins' `Plugins.panelPages`, those the folder shows: `FolderPlaces`, as the sidebar's; Search ("kode/search", at the
  bottom). A page's side is the user's
  (`Preferences.panelPlaces`, by key: a right click on its segment or title,
  "Move to Bottom/Right Panel", `EditorWindow.movePanelPage()`, for every
  window) else the manifest's `at`; its title above it (`header`) unless a plugin's manifest says `"titled": false`; `EditorWindow` filters `rightPages`/
  `bottomPages` and keeps the page each shows (`rightPageKey`,
  `bottomPageKey`; a page moved away: the side's first). At the right its
  pages are a `SegmentedControl` in the title bar before the panel button
  (icons alone, while it shows; a pop-up button when they do not fit); at
  the bottom the status bar has them. Each slides in and out
  (`workArea.rightReveal`/`bottomReveal`); its edge resizes it
  (`PanelEdge.qml`); the right one's width and the bottom one's height are
  the user's (`Preferences.panelWidth`, `panelHeight`, written when a drag
  ends); whether each shows and its page are saved with the folder's
  session. Shown and hidden by View > Show Right Panel (⌥⌘0, the button at
  the title bar's right, `panelButton`; the top-right split's bar ends
  before it: `trailingInset`) and Show Bottom Panel (⇧⌘Y, the status bar's
  page buttons); View > Bottom Panel Pages (⌘1…) and Right Panel Pages (⌥⌘1…); both hidden
  by Escape twice in the editor, as Qt Creator's (`EditorView::escapeRepeated`,
  `EditorPane.panelsDismissed`). Its page,
  `ApplyFixes.qml` (Apply Fixes…, Analyze Project; at the bottom its
  controls beside the list: `horizontal`), is made while it shows and gone
  when it hides; what must outlive it stays outside: Apply Fixes' `Fixes`
  is the window's, the analysis `Linters`', until its Clear.
- `WindowStatusBar.qml` — the window's status bar, under the splits and
  the panel (the sidebar goes to the bottom): at its right the language
  server of the document in view and what it is busy with (a spinner, a
  help tag; a remote folder's host instead while it is not online), its
  width bounded; before it the active plugins' `statusItems` and their
  `Notification` (`PluginHost.notification`), and the plugins' updates
  (`Plugins.updates`: a click opens Settings > Plugins, `Main.showPluginSettings()`); the bottom panel's pages
  from the left up to them (a right click: Move to Right Panel) (`SegmentedControl` with icons, icons alone
  when narrow); a page's button shows it, or hides the bottom panel when it is
  the one shown.
  Short of room the pages keep their icons (`iconsWidth`, never narrower):
  the plugins' items hide first (`pluginRow.fits`), then the server's text
  shortens.
- `FindFile.qml` — ⌘K (Navigate > Find File…, the sidebar's magnifying
  glass), as Qt Creator's Locate: a popup in the middle of the window over
  a blur of its content (`behind`, the window's SplitView — not its
  contentItem, which holds the overlay: a recursive capture; an opaque
  base under the blur, the editor's background being transparent), a
  field as Spotlight's (a magnifying glass, no frame) and `FileSearch`'s list: each file's name with the letters found
  marked, its path ("~"); ↑ ↓ choose, Return opens in the window's active
  split, Escape closes.
- `SearchPage.qml` — the Search panel page ("kode/search", at the bottom
  unless moved; `docs/SEARCH.md`): find and replace in the window's folder
  (Edit > Find > Find in Folder…, ⇧⌘F, `EditorWindow.findInFolder()`: the
  editor's selection searched for at once; Find All), case, whole words, regular expression, files to include and exclude (at
  the bottom beside the results: `horizontal`); the results by file (a
  `TreeView` over the window's `ProjectSearch`, made while shown; Expand
  and Collapse All); a click goes to a match (`Panel.locationChosen`), ×
  leaves one out; Replace All (confirmed) replaces the matches listed, not
  searched again, files left alone listed. Navigate >
  Find References to Symbol Under Cursor (⌃⇧U, the editor's right-click
  menu; `EditorWindow.findReferences()`: `OpenDocuments.findReferences()`,
  `referencesFound`) shows its results there too.
- `src/ProjectSearch.{h,cpp}` — `ProjectSearch` (one per window, in
  `EditorWindow`): the folder's files as `FileSearch::listFiles()` lists
  them, binary and over 8 MB aside, open documents' texts as they are
  (`OpenDocuments::textsUnder()`), searched line by line on a worker
  (`QPromise`, results every 100 ms, at most 20 000); a tree model (files,
  then their matches: the line around it, the match marked). `replaceAll()`:
  an open document's in one undo step, else written as read
  (`lint::sourceText()`/`sourceBytes()`), only while its text is the one
  searched (`qHash`). An ssh:// folder: listed by its agent
  (`search/files`), stat-ed and read through it a few at a time
  (`HostSearch`, `m_hostRun` drops a cancelled run's answers), searched
  here the same way; Replace All writes a closed file over the version read,
  only while its text is the one searched, else `notReplaced()`.
  `showLocations()`: a list of places (references) with
  their lines, under a title, not replaceable, those in build folders aside
  (`FileSearch::leftOut()`); `showReferences()` adds C++ used from QML:
  the QML files' uses by name (`src/QmlLinks`' `exposedAt()`: a header's
  Q_PROPERTY, Q_INVOKABLE, signal, slot or QML_ELEMENT class, its QML
  names and declaration lines) gathered, then each kept only where qmlls's
  definition is that declaration (`LanguageServers::requestAt()`: a request
  at places of files a server does not have open, opened meanwhile,
  `placesAnswered`); from QML, qmlls's definition at the caret
  (`cppAnchor()`: a Q_PROPERTY's READ member) gives clangd's references,
  then the same.
- `src/FileSearch.{h,cpp}` — `FileSearch`: a folder's files (listed on a
  worker thread while `active`, `QPromise`; .git, build, cmake-build-*,
  node_modules and links to folders left out, hidden ones with
  `showHidden`), filtered by `score()` (a name starting with the query,
  then holding it, then its letters in order, word starts preferred), the
  best 200 by score then path length.
- `DiagnosticTip.qml` — a problem's message where the pointer rests on it
  (500 ms), in a window of its own that takes the pointer but not the focus:
  it stays while the pointer is on the problem or on it (300 ms to cross the
  gap), its text selectable, a Copy button.
- `LabelTip.qml` — a plugin's tip over one of a document's labels (git's
  blame), as `DiagnosticTip`: on hover (500 ms) or a click in the label
  column, its content the view's `labelTip()` component made with the
  label's `line` and `key`, gone when it hides.
- `DocumentSwitcher.qml` — the Ctrl+Tab popup, as in Qt Creator: every open
  document, those the split showed first by recent use, each name in its
  `FileDecorations` color with its letter (dimmed when ignored); Tab moves on while Control is held, releasing
  it shows the one selected, Escape cancels.
- `src/OpenDocuments.{h,cpp}` — `OpenDocuments` (QML singleton): every
  open `Document`, owned (`deleteLater`), most recently shown first, by
  name for the menu; one document per file; untitled ones numbered; a
  binary file (a NUL in its first 8000 bytes, as git tells, or a type the
  system knows as not text — `src/FileTypes.mm`, `UTType` — and not UTF-8)
  goes to the system's app for it (`QDesktopServices`; one still in the
  cloud, `Document::isDataless()`, told on the worker reading it:
  `Document::notText()`). A
  file a plugin's viewer claims (`setViewers()`, `Plugins::viewerFor()`:
  by UTType or extension, here or on a host) opens as a viewed `Document`
  (`view()`: a `viewer`, no text; modified while one of its views says so,
  `viewSaveRequested()`/`viewSaved()`), shown by `EditorPane`'s viewer
  `Loader`; one a plugin previews (`Plugins::previewFor()`, asked first: an
  SVG) is text with a `preview`, its split showing the component until
  View > Show Source (⌥⌘↩, `EditorPane.showingSource`), which reads and
  edits the text through `ViewerRef.document`. Such a package is a file, not a folder
  (`isFolder()`; the Finder's trailing slash dropped). A
  `kode:///path` URL (from the `kode` command, for a file that does not
  exist yet: `open` refuses those) opens empty (`Document::startFile()`;
  saving writes it, making its folders).
- `src/DocumentHistory.{h,cpp}` — `DocumentHistory`: a split's navigation
  history, as Qt Creator's (`EditorView::addCurrentPositionToNavigationHistory`):
  places (a document, line, column), at most 100, inserted at the current
  position (a repeat of the one before it, same line, skipped); `back()`
  and `forward()` store the caret's place first (forward comes back to
  it) and skip closed documents. Also the documents by recent use
  (`recent`; `recentAmong()` orders the open documents for Ctrl+Tab);
  closed documents are forgotten.
- `src/WindowDocuments.{h,cpp}` — `WindowDocuments`: one window's
  documents (not owned: `QPointer`s into `OpenDocuments`), most recently
  shown first, by name for the menu; a split adds what it shows; `remove()`
  emits `removed()`, which its splits move off; `files()` for the session.
- `src/Splits.{h,cpp}` — `Splits` (one per window) and `SplitNode`: the
  binary split tree (each node's `columns`, views side by side); leaves own their view (`deleteLater`: a view may go
  from its own signal); split, remove a split (the last view stays),
  activate; `state()`/`restore()` save the tree with each view's file
  (post-order, no recursion); `viewProperties` given to every view made. Views are `Kode.EditorPane`, made from the
  module in the engine's root context (an inline `Component` is bound to
  its file's context under `ComponentBehavior: Bound`).
- `src/lsp/` — the Language Server Protocol client (`kode::lsp`):
  - `Protocol` — `frame()` and `MessageReader` (Content-Length framing over
    a stream that arrives in pieces); `positionIn()` (a protocol Position
    into a buffer's characters).
  - `SemanticTokens` — `SemanticLegend` (a server's token types and
    modifiers into Kode's styles, as Qt Creator maps clangd's and qmlls's:
    a variable by its scope, virtual, a static field, a constructor; as
    Qt Creator shows them, static functions plain and enumerators as
    static members; Declaration,
    FunctionDefinition and OutputArgument mixins; keywords, strings and
    operators left to the highlighting), `decodeTokens()` (the relative
    encoding, by line), `applyTokenEdits()` (a delta's edits) and
    `refineQmlTokens()` (qmlls's coarse tokens as Qt Creator shows QML, by
    their text and the braces around them: types green but value types
    plain, ids in italics, a property's name starting a statement in a QML
    object a Binding, the rest plain — Plain is a style of its own, over
    the highlighting's).
  - `Completion` (a list model, one per `TextEditor.qml`, which draws it
    under the caret; keys before the view: ↑↓, PageUp/Down, Return/Tab,
    Escape) — asks the document's server (`requestCompletion()`, ticket,
    `completionsFound`) when a word starts (`EditorView::textTyped`), after
    one of the server's trigger characters, or on ⌃Space (Edit > Show
    Completions); filters by what is typed since the word's start (prefix
    first, then the characters in order; sortText), asking again while the
    server says the list was cut short; leaves on a move out of the word,
    a selection or losing focus. Accepting replaces the server's range (or
    the word) and makes its additionalTextEdits in one undo step
    (`EditorView::applyChanges()`); snippets lose their tab stops (plain
    text is asked for).
  - `Fixes` (a list model, `ApplyFixes.qml`'s: Edit > Apply Fixes…, ⌥⇧↩,
    and the status bar's list) — a document's fixes by check (clangd's from
    its diagnostics, else asked of the server), each chosen or not, those
    overlapping one before them counted, each check collapsed until opened; `apply()` makes the rest in one
    undo step (`docs/FORMAT-AND-LINT.md`, section 5).
  - `LanguageServer` — one server's process (`QProcess`, stderr dropped,
    PATH given): `initialize` (UTF-16 positions, versioned diagnostics),
    messages held until it answers, requests with handlers, requests from
    the server answered empty, `shutdown`/`exit` on the way out (300 ms,
    then killed); `diagnosticsPublished()`; its `activity()` ("Starting"
    until initialized, then the latest `$/progress`: clangd's indexing)
    and clangd's per-file status (`textDocument/clangd.fileStatus`).
  - `LanguageServers` (owned by `OpenDocuments`, which adds and removes
    each document) — a table of syntaxes (KSyntaxHighlighting's names) to
    language ids and servers (clangd, pyright, pylsp,
    rust-analyzer, gopls, typescript-language-server, qmlls,
    sourcekit-lsp, bash-language-server, lua-language-server,
    jdtls, kotlin-lsp (then kotlin-language-server), yaml-language-server,
    vscode-json/html/css-language-server, marksman,
    neocmakelsp, docker-langserver, terraform-ls, taplo; each group with
    its install command, copied from Settings), found on
    the login shell's PATH (`$SHELL -ilc`, read once at start); one server per program and root (the
    nearest folder with a .git); a document is opened on it once its
    loading, name and syntax settle (a zero timer), each edit sent as a
    range (`didChange`, else the whole text), closed when it goes; files
    over 8 MB are not sent. Published diagnostics of an older version are
    dropped; the rest go to `TextDocument::setDiagnostics()`. Each document
    learns its server and what it is busy with ("Analyzing" while clangd
    works on that file, else the server's activity:
    `TextDocument::setLanguageServer()`). clangd gets the compilation
    database it would miss (a build folder per configuration under the root
    or `build/`, the newest: `compilationDatabasePath`), `-j` from
    Settings (1–2) and a low background-index priority. Settings, bound
    from `Main.qml` to `Preferences`: `enabled`, `searchFolders` (before
    the shell's PATH), `clangdThreads`; a change restarts the servers;
    qmlls gets the project's build folder (`-b`, the newest with a
    CMakeCache.txt) and `--no-cmake-calls`;
    servers are looked for only in `searchFolders` then the shell's PATH
    (`shellPath`; nothing else added), `servers` lists each language
    group's server found, `detect()` reads the PATH again. `customServers`
    (the user's: a syntax, a command split as a shell would, a language
    id) come before the table; `custom` tells each one's program found.
    `findDefinition()` (`textDocument/definition`) and
    A remote document's server runs on its host (`bindRemote()`: found with
    `process/which`, its root by `.git`; a `LanguageServer` over a
    `RemoteProcess`), its `file://` URIs turned into `ssh://` ones where
    they come back (definitions, edits, Switch Header/Source).
    `requestFixes()` (every quick fix and "fix all" over a whole document,
    for a server that does not send them with its diagnostics) and
    `applyEditFor()`;
    `switchHeaderSource()` (the file beside it, else clangd's
    `textDocument/switchSourceHeader`) answer with `locationsFound(ticket)`,
    `requestCompletion()` with `completionsFound(ticket)`,
    `requestCodeActions()` (the problems on those lines sent along) with
    `codeActionsFound(ticket)` and `applyCodeAction()` (its edit, then its
    command: `workspace/executeCommand`; a server's `workspace/applyEdit`
    is made too: `applyEdit()`, each file's edits as one undo step, a file
    not open opened through `OpenDocuments`); clangd's "(fix available)"
    gains ": ⌥↩"; semantic tokens
    asked 200 ms after the last edit (and on the server's refresh), only
    what changed when it offers deltas (the raw data and result id kept per
    document), dropped when the document was edited meanwhile, then decoded
    into `TextDocument::setSemanticTokens()`;
    through `OpenDocuments` (which exposes `languageServers`).
- `src/format/` — formatting (`docs/FORMAT-AND-LINT.md`): `Formatters`
  (owned by `OpenDocuments`, exposed as `formatters`): a table of each
  language's formatter by syntax (clang-format, qmlformat, ruff/black,
  prettier/biome, swift-format, shfmt, stylua, taplo, gersemi, rustfmt,
  gofmt, terraform, google-java-format, ktfmt), found on
  `LanguageServers::searchPath()` (then Xcode's toolchain); where a syntax
  has two, the one whose configuration file is nearest the document; the
  placeholders `{file}`, `{first}`/`{last}` (a range), `{config}`,
  `{edition}` (Cargo.toml's), `{temp}` (a temporary copy, for qmlformat; on a host, written there);
  `format()` (Edit > Format Document / Selection, ⌃⇧I; Settings >
  Formatters): the user's command for the syntax (`customFormatters`, from
  `Preferences.customFormatters`), else the table's, else the document's
  language server (`LanguageServers::format()`; the only way for a host's
  documents for now; `TextDocument::languageServerFormats`);
  `formatEdited()` (the edited lines, as each formatter takes ranges) and
  `prepareSave()` (`Preferences.formatOnSave`: `EditorWindow.qml`'s
  `save()` writes on `savable()`, at most 2 s later); a host's documents by
  the formatters found there (`detectOnHost()`, `hostSyntaxes`, `hostTools`
  for Settings > Remote), the project's configuration looked up there
  (`fs/stat`, `fs/read`), run through `RemoteProcess`. `Formatter`: one run (text and diff on workers, the command,
  one undo step; dropped when the text changes meanwhile; stdout ignored on
  a nonzero exit). `TextDiff`: `textDiff()`, the changes from one text to
  another (Myers by lines, bounded, narrowed to characters); `lineDiff()`,
  the line runs that changed (the SDK's `Diff::lines()`).
- `src/lint/` — linting the project (`docs/FORMAT-AND-LINT.md`, section
  5b): `Linters` (owned by `OpenDocuments`, exposed as `linters`): a table
  of each language's linter (clang-tidy, qmllint, ruff, shellcheck, eslint —
  the project's `node_modules/.bin/eslint` first) found
  on `LanguageServers::searchPath()` (then Homebrew's LLVM, Xcode's
  toolchain), the user's `customLinters` (`Preferences.customLinters`,
  compiler-style output) replacing it for their syntax; `analyze()` (Edit >
  Analyze Project…, ⇧⌘B — showing the folder's analysis when it has one —,
  Apply Fixes…' Project scope; `clear()` drops it): the project's files
  (not the build folder nor the git submodules: others' code)
  (clang-tidy: `compile_commands.json`'s; qmllint: each QML file with its
  module's options from the build, CMake's `.rcc/qmllint/<target>.rsp`, as
  `all_qmllint` runs it) linted several at a time, each
  output parsed on a worker into findings (`LintOutput`: `Finding`,
  `Sources`, a parser per linter), each once; `apply()` makes fixes in open
  documents (one undo step) or on disk, only in files as the analysis read
  them; `lintFile()` lints one file alone (as it opens and after each
  save, `Preferences.lintFiles`), its findings shown in its document
  (`diagnosticsFor()`, `filesLinted()`; `TextDocument::setLintDiagnostics()`,
  merged with the server's) and offered by Quick Fix. Settings > Linters.
  `LintProject` — what both sides share: the table, .gitmodules and
  compile_commands.json read from bytes, `parse()` (a host's file's bytes
  given). `LintersHost.cpp` — a host's projects (ssh:// folders and
  documents): linters found there (`process/which`; `hostTools` for
  Settings > Remote with install commands), the project's build, submodules,
  database and qmllint options read there, files listed with
  `search/files`, run through `RemoteProcess` (4 at a time), outputs and
  files read with `fs/read`, fixes written over the version read; a host's
  file named by its URL (`fileKey()`, also `OpenDocuments`' and `Fixes`').
- `remote/` — `kode-remote`, the agent Kode runs on a host over SSH
  (`docs/REMOTE.md`: the plan, its stages marked as done). C++23, POSIX and
  yyjson (`external/yyjson`, a submodule), no Qt, `-fno-exceptions`;
  static on Linux.
  - `protocol/` — shared with Kode: `Frame` and `FrameReader` (length,
    type, channel; a frame larger than its type allows fails the stream
    before anything is allocated), `Methods.h` (method names, error codes,
    the protocol version).
  - `agent/` — `EventLoop` (`poll(2)`, timers; runs while it has any),
    `Session` (one client's frames, non-blocking), `Agent` (sessions,
    services, the handshake: protocol version, a random session id,
    platform, capabilities), `Service`/`Reply` (a feature's methods,
    `<name>/<method>`; a reply answered now or later, with an error's data),
    `Channel.h` (`Source`/`Sink`: a channel's bytes either way, by credit),
    `Sha256`, `services/` (`System`: `system/ping`; `Fs`: `fs/stat`,
    `fs/list`, `fs/read` on a channel, `fs/write` from one — atomic, checked
    against the expected version, mode, owner and links kept —, `fs/create`,
    `fs/rename` (both making the missing folders, as mkdir -p), `fs/copy`, `fs/remove`, `fs/trash`; `Watch`: `watch/set`,
    `watch/changed` pushed, inotify/kqueue; `Search`: `search/files` on a
    channel; `Process`: `process/which` in the folders given, then on the login shell's PATH (told back),
    `process/spawn` with stdin/stdout on channels (stderr's last 4 KB on request, with `process/exited`), `process/signal`,
    `process/exited`), `Hooks` (a service's way to the loop, timers and
    notifications), `Runtime` (the runtime folder — `$XDG_RUNTIME_DIR/kode`,
    else `/tmp/kode-<uid>`, refused unless the user's only —, the socket, a
    peer's uid), `Bridge` (stdio ↔ the daemon's socket, starting it). Commands:
    `serve` (one session on stdio: the tests), `daemon [--idle s]`, `bridge`.
  - `askpass/` — `kode-askpass`, ssh's `SSH_ASKPASS` and, for a plugin's
    programs, git's `GIT_ASKPASS` too (`Hosts::addAskpass()`; bundled in
    `Contents/MacOS`): asks the running Kode through `KODE_ASKPASS_SOCKET`
    with `KODE_ASKPASS_TOKEN`, prints the answer.
  - `fuzz/` — `fuzz-frames` (libFuzzer, `KODE_REMOTE_FUZZ`, in CI).
  - Also a project of its own (`cmake -S remote`): CI builds the Linux
    agents with `tools/build-remote.sh` in Alpine (static, musl), checked by
    `tools/remote-smoke.py`; `.github/workflows/remote-agents.yml`.
- `src/remote/` — Kode's side: `Connection` (the process reaching the
  agent, JSON-RPC over its frames, requests by id with handlers, channels
  with credit; anything broken from the agent ends it), `Files`
  (`remote::files`: read, write with the expected version, stat, list),
  `RemoteFolder` (a host's folder as a list model, for Connect to Server's
  picker), `RemoteTree` (a host's folder as a tree for `FileTree`: listed
  as expanded, watched, operations shown at once), `RemoteProcess` (a
  program on a host, for `LanguageServer` and `Formatter`; its exit code and
  stderr kept on request), `Ssh` (ssh's arguments: ControlMaster in
  `~/.ssh/kode`, no forwarding; the probe, install and bridge commands for
  `sh -c`; `~/.ssh/config`'s hosts), `Host` (probe, install by SHA-256,
  bridge; states, retried with backoff once online; `whenOnline()`;
  Disconnect closes its master connection: connecting again signs in again),
  `Hosts` (QML singleton, `shared()` for C++: a `Host` per destination or
  ssh:// URL, the askpass socket and its prompts,
  one at a time, a queued one whose ssh went dropped; `identities`, each
  host's key, offered as `IdentityFile`), `SshKey` (signing in with one of
  this Mac's keys in `~/.ssh`, chosen per host: checked with only that key,
  or made and added to the host's `authorized_keys`). `Main.qml` shows ssh's
  prompts on the window in use (Settings when it is active). `ConnectToServer.qml` —
  File > Connect to Server… (⇧⌘K, and the start page's button): Settings > Remote's hosts then
  `~/.ssh/config`'s, in the combo box and, until one is online, as a list with their state (the
  one already online chosen); connecting adds the host to Settings > Remote.
  `Kode.app` bundles the agents in `Contents/Resources/remote/<os>-<arch>`
  (this Mac's, and those in `KODE_REMOTE_AGENTS_DIR`).
- `sdk/` — the plugins' SDK (`docs/PLUGINS.md`): `libKodeSdk.<major>.dylib`
  backing the QML module `Kode.Sdk` (built into `sdk/qml`), versioned on
  its own (`KODE_SDK_VERSION_*`), hidden symbols with `KODE_SDK_EXPORT`,
  embedded by `rask_embed_libraries()`; for plugins' builds the `sdk` install
  component (headers, the library, `Kode.Sdk`'s and `Rask.*`'s QML types,
  `KodeSdkConfig.cmake` and `sdk/cmake/KodePlugin.cmake`'s
  `kode_add_plugin()`, whose `package-plugin` makes a plugin's zip:
  `KodePluginPackage.cmake`), tarred by `package-sdk` (`release.yml`
  publishes it), a build tree's `sdk/` usable as `KodeSdk_DIR` too;
  `tools/check-sdk-abi.sh` (CI) compares its exported symbols with the last
  released SDK's. `Host` (what plugins may ask, by
  document ids; Kode implements it; not part of the SDK's compatibility),
  `Workspace` (the documents, the active one and folder, opening),
  `DocumentRef` (a document's text, edits by version in one undo step,
  saving), `Files` (read, write, stat, list by URL, here or on a host),
  `Plugin` (attached: the plugin's id, folder, service, settings),
  `Command` (a manifest's command's handler), `PluginService` (the root of
  a plugin's service), `ViewRef` (a split's view for a toolbar: selection,
  edits in one undo step, `presenting`), `Presenter` and `LineLook` (how a
  document's lines look: SDK 1.1; `linesChanged()`, only some lines: SDK 1.4), `Suggester` (suggestions after the caret:
  `request()` by ticket, `answer()`; SDK 1.2, with `DocumentRef.lineAt()`/
  `lineStart()`), `ViewerRef` (a viewer's file and Kode's saving:
  `modified`, `saveRequested()`, `saveFinished()`; SDK 1.3), `Http`/`HttpReply` (HTTP and HTTPS through NSURLSession,
  `Http.mm`: the session's callbacks forwarded to the reply's thread,
  streamed by lines; SDK 1.3), `Process` (a program where a folder is, run
  by Kode through `Host::startProcess()`, a `ProcessRun`), `JsonRpc` (over a
  `Process`' stdio, Content-Length or lines), `Secrets` (the Keychain,
  `Secrets.mm`; `Plugin.secret()`), `Notification` (a message in the status
  bars: the last active one, `Host::post()`/`withdraw()`) — SDK 1.5;
  `DocumentRef.setMarks()`/`setLabels()`/`setBands()`/`setActions()`/`labelColumn`
  (`LineMark`, `LineLabel`, `LabelRun`, `LineBand`, `LineAction` — buttons
  above a line's text, each in its `color`, a click `actionTriggered(line, key)`: the editor's
  `Decorations`; colors as strings, the SDK has no QtGui; a mark's tip
  component), `Files::decorate()` (`FileDecoration`: the tree's letters),
  `Diff::lines()` (`LineChange`, on a worker), `Files::trash()` (the Trash
  here, `fs/trash` on a host), `Workspace.compare()` (two texts of a file in
  Kode's `DiffView`), `Workspace.merge()` (a file's conflicts in Kode's
  `MergeView`; `mergeCompleted()`), `Workspace.openFolder()` (a folder in its window, or
  the active one: `PluginHost::folderOpenRequested`, `Main.openFolder()`),
  `Workspace.closeFolder()` (its windows and documents closed, the last
  window kept without a folder; unsaved ones reviewed, `review()`'s
  `cancelled`; `folderCloseRequested`, `Main.closeFolder()`,
  `finishFolderClose()` → `folderClosed()`), `Workspace.followMove()` (a
  folder a plugin moved: `OpenDocuments::fileMoved()`, the windows on it
  and Open Recent follow: `PluginHost::folderMoved`), `Workspace.openText()`
  (a file's text as it was, read-only, a `kode-text:` URL:
  `Document::showText()`; no server, linter or plugin sees it),
  `Workspace.activeView` (the active split's `PluginView`, bound from
  `Main.qml`), `Plugin.showPage()` (`PluginHost::pageRequested`,
  `EditorWindow.showPage()`: a sidebar page, else a panel page),
  `Plugin.setBadge()` (a count on a sidebar page's
  button, by folder: `Plugins::badge()`), `FileWatch` (changes to files and folders:
  `PluginHost::watch()`, a `QFileSystemWatcher` here, a file replaced by
  renaming watched again, the agent's `watch/set` on a host) — SDK 1.6;
  `Plugin.setContext()` (a value its commands' `when` reads as
  `<id>.<key>`: `Host::setContext()`, `Plugins::setContext()`),
  `ViewRef.escapePressed()` (`EditorView::escapePressed`),
  `LineMark::Conflict` — SDK 1.7; `Diagnostics` (a plugin's problems in a
  file by its source, `Problem`: `Host::setProblems()`, kept by
  `PluginHost` by source and file and shown as each document opens or gets
  new text, `TextDocument::setSourceDiagnostics()`) — SDK 1.8;
  `Workspace.setBuildFolder()`, `Builds.h` (`BuildExtension`,
  `BuildExtensions` — a singleton of the SDK's library, no `Host` —,
  `Platform`, `BuildProject`: one plugin adding to another's builds, the
  Qt plugin to the CMake plugin's) — SDK 1.10; `DocumentRef.problems()` (the
  document's diagnostics, `Host::problems()`, `documentProblemsChanged`) —
  SDK 1.11; `Workspace.preview()` (a file at a line in the active split, the
  focus left alone, the document a preview opened closed by the next unless
  edited: `PluginHost::previewRequested`, `EditorWindow.previewFile()`,
  `EditorPane.showLine()`; the Agents plugin's Follow) — SDK 1.12;
  `Files::find()` (a folder's files by name: `PluginHost`'s `FileSearch`,
  dropped a minute after the last find; the Agents plugin's `@`) — SDK 1.13;
  `Workspace.review()` (a comparison accepted or rejected change by change,
  `reviewCompleted()` with the text and the rejected changes: the Agents
  plugin's review of a write) — SDK 1.14; `Workspace.notify()` (the system's
  notification: `PluginHost::notificationRequested`, posted by `Main.qml`
  through `Rask.Application`'s `Notifications`, whose `activated(tag)` goes
  back as `PluginHost.activateNotification()` → `notificationActivated()`;
  the Agents plugin's turn's end) — SDK 1.15; `Workspace.openNew()` (a new
  untitled document holding a text, unsaved: `PluginHost::openNew()`,
  `showRequested`; the Agents plugin's export) — SDK 1.16; `Workspace.shellCommand()` (a login shell in an
  ssh:// folder on its host through Kode's master connection: `Hosts::loginShellCommand()`,
  `remote::ssh::loginShellCommand()`), `Workspace.editorFontFamily`/`editorFontSize` (`PluginHost`'s,
  bound from `Main.qml` to `Preferences`), the `sidebar/context` menu (`Sidebar.qml`'s right-click
  menu, `PluginMenuItem.target` → `Plugins::run(command, target)` → `Command.target`; the Konsoll
  plugin's terminal), `Plugin.hidePage(page, folder)` (`PluginHost::pageHideRequested`,
  `EditorWindow.hidePage()` in the windows on that folder: the terminal's last tab closed) —
  SDK 1.17; `Workspace.runCommand()` (another plugin's command run on a target, activating
  it; false when none has it: `Host::runCommand()` → `Plugins::run()`; the Agents' sign-in in
  the Konsoll plugin's tab) — SDK 1.18; `BuildEnvironment` (`Builds.h`: a
  configuration's commands run in a container through `wrap()`, given to
  `BuildExtensions::addEnvironment()`; the Docker plugin's, `docs/DOCKER.md`),
  `Workspace.setToolCommand()` (what a folder's language servers run through:
  `LanguageServers::setToolCommand()`, each server's program looked up there
  with `command -v` once, else run here; `LanguageServer`'s `launcher`, its
  stderr dropped there; the CMake plugin's container) — SDK 1.19; `Plugin.setActivity()` (work in progress
  quitting would end: `PluginHost.activities`, asked about by `Main.askAboutActivities()` before
  quitting, restarting or closing the last window) — SDK 1.20. Plugins see only these: nothing of the
  `Kode` module.
- `src/plugins/` — Kode's side of plugins: `PluginArchive` (a plugin's zip
  installed: listed by `zipinfo`, one folder and no `..`, unpacked by
  `ditto --noqtn` beside the plugins, no links, its manifest checked, renamed
  over the old one; `Plugins.install()`, Settings > Plugins' Install…, in
  Downloads, after a warning; or an index's release downloaded first through
  `sdk::Http`, its size and SHA-256 checked, its manifest of that id and
  version: `Plugins.installListed()`, Install and Update), `PluginIndex`
  (`rask-project/kode-plugins`' `index.json`, its Ed25519 signature
  `index.json.sig` checked with `KODE_PLUGINS_PUBLIC_KEY` — Monocypher,
  `external/monocypher` —, each plugin's newest release for this SDK;
  `KODE_PLUGINS_INDEX_URL`; read by `Plugins.readIndex()` each time Settings >
  Plugins shows: `available`, the rows' `update`; `Plugins.remove()`, at once
  or, loaded, the next time Kode opens: `plugins/removed`), `PluginHost` (QML singleton,
  the SDK's `Host` over `OpenDocuments`, `Document` and `remote::files`;
  edits followed only once a plugin is active: `followEdits()`;
  `Main.qml` binds the active document and folder, and opens what a plugin
  asks: `openRequested`; it owns `Plugins`), `Manifest` (`kode-plugin.json`
  read and checked), `Plugins` (QML singleton: the plugins found — the
  installed folder, `AppDataLocation/Plugins`, then `--plugin-folder`/
  `KODE_PLUGIN_PATH` —, turned off (`plugins/disabled`), activated on a
  command, a syntax or a folder's file, loaded by `loadFromModule()`; the
  crash guard `plugins/loading`, until a plugin's library has loaded; safe mode `--safe-mode` or ⌥ held; each
  plugin's settings in `plugins/<id>/settings`; `PluginCommands`, a menu's
  commands from the manifests whose `when` holds (`syntax`, `scheme`, the
  plugin's own context keys: `Manifest::holds()`, another plugin's key
  refused when read), Kode's shortcuts taken
  away: `reserveShortcuts()`; `toolbarFor()` and `presenterFor()`, the
  manifests' toolbars and presenters by syntax, a presenter per document;
  `panelPages`, `sidebarPages`, `statusItems` (the window's places, each
  signal only when its list changed: making a page activates its plugin) and
  `placeComponent()` (only a manifest's places), `settingsPageOf()`;
  `suggesterFor()`, a manifest's suggester (`"*"`: any syntax), made once,
  an adapter per document; `settings`, the manifests' settings, for
  a plugin's page in Settings > Plugins (a sub-page: back and forward in the title), its row's chevron;
  `detailsOf()` heads that page: loaded or not, what loads it, what it adds, its repository and folder;
  `updates`, the index's newer versions — read by `Main.qml` at launch and daily while Sparkle's automatic
  checks are on, shown in the status bars until Settings > Plugins shows: `dismissUpdates()`;
  `restartNeeded`, a loaded plugin updated — its row's `pending` version — or removed: Restart Now),
  `PluginProcess` (a plugin's `Process`: a `QProcess` here, the program
  found in `LanguageServers::searchPath()` — started before the login
  shell's PATH is read, a `WaitingRun` keeps its input until then; a `RemoteProcess` on an ssh://
  folder's host), `PluginViews` (`PluginPresenter`, a plugin's `Presenter` as the editor's
  `LinePresenter`; `PluginSuggester`, its `Suggester` as the editor's
  `InlineSuggester`, its tickets told apart by a serial; `PluginView`, the
  `ViewRef` over a split's editor; `PluginViewer`, the `ViewerRef` a
  viewer gets: its document's file and saving, its changes counted in the
  document's `modified`).
  `PluginMenuItem.qml` — one in the menus
  (`EditorWindow.qml`: File, Edit, View, Navigate, and a Tools menu made
  when it has any); Settings > Plugins lists them.
- `src/Session.{h,cpp}` — `Session` (QML singleton): each folder's state,
  in QSettings `session/folders` (JSON by canonical folder URL:
  `OpenDocuments::cleanFolder()` resolves links, as the Finder does).
- `src/Document.{h,cpp}` — `Document` (QML type): an open file; owns its
  text (`textDocument`, a `TextDocument`), loads it (from 2 MB on, read,
  decoded and indexed into a `TextBuffer` on `QThreadPool::globalInstance()`
  through a `QPromise`, `loading` meanwhile, the result dropped if a later
  read or the document's end came first; the view says "Opening…"; a file
  still in the cloud, `SF_DATALESS`, there whatever its size: reading it
  downloads it) and saves it back through `QSaveFile`, keeping its encoding,
  byte order mark and line ending (changing them marks it modified);
  `reopen()` reads it again in another encoding. A `QFileSystemWatcher` on
  the file and its folder (a file replaced by renaming comes back there)
  reloads a change made elsewhere when nothing is unsaved (keeping the
  caret), else emits `changedOnDisk()`; its own saves are told apart by the
  modification time and size. Every save ends with `saved()` or
  `saveFailed()` (QML waits for it). An `ssh://` file is on a host
  (`docs/REMOTE.md`): read and written through its agent
  (`remote::files`), always asynchronously, the save checked there against
  the version read (a conflict: `changedOnDisk()`, then `keepMine()`), the
  host asked every 5 s whether it changed.
- `src/TextCodec.{h,cpp}` — detecting, decoding and encoding a file's
  bytes: Qt for UTF-8/16 and Latin-1 (no ICU in this Qt), CoreFoundation
  (`CFStringCreateWithBytes`/`CFStringGetBytes`) for the rest. Each
  encoding is tried by decoding once (not checked, then decoded);
  `readFile()` decodes UTF-8 as it reads, 4 MB at a time, so a large
  file's bytes are never all in memory.
- `GoToLine.qml` — the ⌘L popup ("line" or "line:column", parsed by
  `EditorView::goToLine()`).
- `SettingsWindow.qml` — the Settings window (⌘,), with a menu bar of its own (as Konsoll's: while it is key, ⌘W closes it and ⌘M minimizes it, not an editor window's): `Rask.Controls`'
  `SidebarLayout`, `FormGroup`, `FormRow`, bound to `Preferences`; section
  icons in `assets/settings/`. Files also has Make Default
  (`DefaultApplication`, the "Code" document type: macOS confirms each type another app opens, so it stays short) and Install for the
  `kode` command (`CommandLineTool`), read again when the window shows.
  Language Servers: on/off, clangd's threads, the search path in order
  (your folders: Add Folder…, a typed path, Remove; then the shell's PATH,
  a disclosure group), custom servers (a syntax from `Syntaxes.all`, a
  command, a language id; Remove), each language's server found or its
  install command (press and hold to copy; Detect Again). Remote: the hosts
  (`Preferences.remoteHosts`), the one selected's connection, agent and
  sign-in (`SshKey`: the key, from
  `~/.ssh`, kept in `Preferences.remoteIdentities` and bound to
  `Hosts.identities`; Install Key), its folders searched for language
  servers before its PATH (`Preferences.remoteServerFolders`, bound to
  `LanguageServers.hostFolders`; then `/usr/lib/qt6/bin`,
  `/usr/lib64/qt6/bin`, where distributions put qmlls) and the servers found
  there (`detectOnHost()`, automatic once it is online), a missing one's
  install command for that host (press and hold to copy): its distribution
  read from `/etc/os-release` (`src/lsp/HostInstall`: apt, dnf, pacman,
  zypper, apk by ID, else ID_LIKE; the distribution's package, else npm,
  pipx, cargo, go, rustup or a release's download), Homebrew on a Mac.
- `bin/kode` — the `kode` command, as VS Code's `code` (bundled in
  `Contents/Resources/bin`, linked into `/usr/local/bin` from Settings):
  `open -a` for existing paths (the running Kode, no second instance), a
  `kode:` URL for a missing file (encoded by `osascript -l JavaScript`).
- `src/Preferences.{h,cpp}` — `Preferences` (QML singleton): the user's
  preferences in QSettings (the only copy), shared by every window; the
  editor binds its font, theme, wrapping, invisibles and default
  indentation to it, and its background: transparent (the window's blur
  shows) or the window's color (`transparentEditor`; the bars stay
  translucent either way). `monospacedFamilies` asks CoreText alone
  (`src/FontFamilies.mm`): Qt's font database would load every family.
- `StatusBar.qml` — line and column, and the syntax with a native menu
  (`Popup.Native`) of `Syntaxes` (C++ singleton, `src/Syntaxes.*`: the
  definitions by section); the document's errors and warnings when it has
  any: a help tag, and a click lists them (`diagnosticList()`,
  native menu, the first 100) to go to one; those long menus (syntaxes,
  encodings, problems) made when opened, gone when closed (`loaded()`). The language server itself
  shows once per window, in `WindowStatusBar.qml`.
- `TextEditor.qml` — the editing area: a `Flickable` around the
  `EditorView`, scroll bars, colors from `SystemColors`. It scrolls to the
  caret on `caretMoved` (navigation, edits) and to `scrollRequested` after a
  relayout (width, font, wrapping), which keeps the top line in place —
  not on `cursorChanged`, which a relayout emits too.
- `src/editor/` — the editing surface:
  - `TextBuffer` — piece table: original + append-only added buffer, each
    with a newline index; pieces carry their newline count; consecutive
    typing grows one piece. Lines use '\n' only.
  - `TextDocument` — what views share: the buffer, undo history,
    highlighter and indentation style. Every change goes through
    `replace()`/`replaceEach()` (several carets: one undo step, typing
    extends it; or a text per range)/`undo()`/`redo()`/`setText()` and reaches each view with
    `replaced()`/`reset()`; a view moves its caret over another view's
    edit. It keeps the place (caret, scroll) the last view left, for the
    next one, and the lines edited since the text was set or saved
    (`editedLines()`, ranges moved by each edit). Its semantic tokens, by
    line (moved on their line by an edit, gone where it touches them,
    lines split or joined followed; cleared by new text). `readOnly` (a
    comparison's sides: no edit but `setText()`, never folded) and
    `setLineNumbers()` (the gutter's numbers, 0: none; a comparison's own
    lines). Its diagnostics (from a
    language server, the linter and each plugin source: positions moved by
    each edit, cleared by new text; `errorCount`/`warningCount` for the
    status bar).
  - `EditorView` (`QQuickItem`) — a view of a `TextDocument` (`document`;
    its own when none): caret, selection, scroll, wrapping and layout.
    `selectBlock()` (⌘U, as Qt Creator's Select Block Up) grows the
    selection by the folding blocks (the lines inside, then the whole
    block, then the one around it, at last all the text);
    `unselectBlock()` (⇧⌘U) steps back while that selection stands.
    `moveLines()` (⌥⌘↑/↓, Edit > Move Line Up/Down, as Qt Creator's) moves
    the selected lines (or the caret's) past the line above or below, in one
    edit, caret and selection along; `duplicateLines()` (⌘⌃↑/↓, Edit >
    Duplicate Line Up/Down, as VS Code's) copies them above or below, the
    caret and selection landing on the copy.
    `selectNextOccurrence()` (⌃D, as in VS Code) adds carets
    (`m_others`) at the next occurrences of the selection (whole words when
    it started from a caret); ⌥↑/↓ (`addCaretVertically()`) add one on the
    row above/below at the same column (⌥⇧: with the selection's columns, a
    block); typing, deleting, pasting, ←/→ (with ⌥, ⌘, ⇧) and Home/End act at each,
    any other move or Escape leaves one (an Escape nothing used emits
    `escapePressed()`, for a plugin's `ViewRef`; another right after it,
    no key nor click between, `escapeRepeated()`: the window hides its panels). A right click (⌃click) moves
    the caret there unless it lands on the selection and emits
    `contextMenuRequested()`, queued (a native menu runs its own loop). It
    sits in a `Flickable` (`contentX/Y`, `contentWidth/Height`); its edits
    go through `replace()`, which records undo in the document. `updatePolish()` (GUI thread) lays out the lines in view
    (`QTextLayout`), reusing rows by their *text* (an edit above a line moves
    it without laying it out again) and line numbers by line, and computes
    the selection rectangles and the caret, relative to the first line laid
    out. `updatePaintNode()` only syncs: two transforms carry the scroll
    (text area and gutter); each row is a `QSGTextNode` (`NativeRendering`)
    keyed by the row's id, filled once and then only moved by its matrix;
    the selection is `QSGRectangleNode`s behind the text. Scrolling within
    the lines laid out does not polish at all. Nothing per frame scales with
    the file size; a keystroke lays out one line.
    The caret blinks at the system's rate (`cursorFlashTime()`) while the
    view has focus, shown solid again whenever it moves (a timer only
    repaints; nothing is laid out).
  - `EditorAccessible` — the view's `QAccessibleInterface` (text, editable
    text), installed as a factory by the first `EditorView` (after Qt
    Quick's, so it is asked first); a friend of `EditorView`. The view
    reports text, caret and selection changes to it while accessibility is
    active; `TextEditor.qml` gives it its `Accessible.role`/`name` so it
    joins the tree.
  - `SyntaxHighlighter` — a KSyntaxHighlighting `AbstractHighlighter` over
    the `TextBuffer`: each line's end state, computed from the top by
    `advance()` (bounded by a deadline: 4 ms in a layout, 3 ms slices
    from a zero timer ahead of the view); `linesReplaced()` after an edit
    keeps the old states aligned so highlighting stops at the first line
    that ends as before. Where the view is far past the highlighted lines,
    `guess()` highlights its lines from a guessed state (none, `guessLead`
    lines above; `EditorView::m_guess`, dropped from an edited line on),
    shown as `Guessed` rows until the exact states get there; not on a
    worker: KSyntaxHighlighting's definitions cache states while
    highlighting (`DefinitionData::unify`). `EditorView` rows are reused only with the same
    start state; `syntax`/`detectSyntax()`/`syntaxTheme` drive it. Only themes
    with a light and a dark version ("X Light"/"X Dark") are offered, by
    family (`themeFamilies()`); the appearance picks the version (`themeName()`).
  - `TextSearch` — find over the `TextBuffer`, line by line in slices
    (`advance()` with a deadline, from a zero timer in the view), matches
    sorted and capped at 100 000; the view binds `searchPattern`/
    `searchCaseSensitive`/`searchRegularExpression`, marks the matches in
    view and offers `findNext()`/`findPrevious()`/`replaceCurrent()`/
    `replaceAll()` (one edit over the matches' span: one undo).
  - `WrapIndex` — visual rows per line when lines wrap, in chunks of
    ~1024 lines with their sums (a line's first row and the line at a row
    without walking every line); estimated from `TextBuffer::lineLengths()`
    and set exactly for the lines laid out. `EditorView` goes through
    `rowOfLine()`/`lineAtRow()`/`positionRect()`/`positionAtRow()` (the
    identity without wrapping or folds); each `Row` carries its `top`.
  - `Folding` — `FoldIndex`, a view's folds (hidden line ranges, sorted
    and disjoint; few, so walked), which `rowOfLine()`/`lineAtRow()`/
    `totalRows()` map rows past, over the wrapping's; edits open the folds
    they touch and move the rest. Blocks come from KSyntaxHighlighting's
    folding regions (`SyntaxHighlighter::regionEnd()`/`regionAbove()`,
    highlighting from a known state without touching the stored ones; a
    row keeps how many regions its line opens, from its `formats()`), or
    from indentation where the definition folds that way (Python, YAML).
    The line that closes a region stays shown. `EditorView::fold()`/
    `unfold()`/`unfoldAll()` (View > Code Folding, ⌥⌘← / ⌥⌘→ as in
    Xcode), markers in the gutter (▾/▸, click to toggle) and a ⋯
    placeholder after a folded line (click to unfold). A caret never sits
    in hidden lines: moving there (go to line, find, undo) unfolds, ←/→
    go past them.
  - ⌘ over a word (with a language server): a link — the pointing hand
    and an underline (in the diagnostics' node); ⌘click asks for its
    definition (`definitionRequested`).
  - Presenting (`presenter`, a `LinePresenter` from `Plugins.presenterFor()`,
    `presenting`): each row asks its line's `sdk::LineLook` and is reused
    only with the same look; the presenter's `linesChanged()` counts only
    those lines again (`m_lookLines`, in `updatePolish()`), `changed()`
    every line; the look's formats replace the highlighting
    (kept in code blocks), a hidden span takes no room (letter spacing of
    minus its advance), pads add room, a heading is larger over
    `headingSpan()` rows (counted in the `WrapIndex`, used then even without
    wrapping); lines with a caret show their text, syntax faint, and so do
    the lines joined to them (`Joined`, a drawn block's: `joinedLines()`,
    `m_editedLines`); a collapsed line takes no room nor a fold marker. Shapes
    (code and highlight bands, strikeouts — Qt Quick leaves a layout's out —,
    rules, table lines, bullets, checkboxes, quote bars) in one
    vertex-colored node (key caps too); images under a row's text (in its
    place when none of it shows), flowed and at most the view's width, read
    on a worker (`QImageReader`, scaled to the view), their pixels kept while
    in view (`QSGImageNode`s), a click puts the caret on their syntax;
    super- and subscripts in layouts of their own,
    raised and lowered (glyph runs ignore vertical alignment). A click on a
    checkbox puts its replacement; ⌘click on a target emits `linkActivated`
    (`EditorPane.openLink()`, `OpenDocuments::linkedFile()`).
  - Suggestions (`suggester`, an `InlineSuggester` from
    `Plugins.suggesterFor()`; Edit > Suggest, ⌃G): asked 100 ms after the
    caret last moved (one caret, no selection, no composition), the answer
    dropped unless its ticket is the last and the caret still there (queued:
    a cache answers before `request()` returns); shown in the caret's row
    (`Row::ghost`: inserted into its text, faint, its line breaks as U+2028
    so the layout breaks there; the row's columns past it mapped by
    `Row::shown()`/`unshown()`; its extra rows counted by `m_ghostRows`
    without the wrap index, which measures them); Tab takes it, ⇧Tab its
    first line, ⌥→ a word (`takeSuggestion()`, the rest kept), typing what
    it shows keeps the rest, Escape, a move, focus out or new text dismiss
    it (its row dropped: `dropGhostRow()`).
  - Semantic highlighting: a row keeps the tokens it was laid out with
    and is laid out again when they change; their formats
    (`SyntaxHighlighter::semanticFormat()`: the theme's "semantic-styles",
    Qt Creator's categories by name in `SemanticStyle.h`, else the nearest
    text styles; its rules: a category sets weight and slant, a mixin's
    color wins, its bold and italic only add) replace the highlighting's
    where the tokens are. As Qt Creator's C++ editor, a `Q_PROPERTY(…)`'s
    words (READ, NOTIFY…) are keywords (`appendPropertyKeywords()`).
  - Diagnostics: a wave under each one's range on the rows laid out (one
    vertex-colored geometry node, `errorColor`… by severity), and
    `diagnosticAreas` (content coordinates) for `TextEditor.qml`'s
    `DiagnosticTip` with the message and its linter's check, a link to the
    check's page (as Qt Creator's: it stays while the pointer moves onto it;
    selectable text, a Copy button and, where the server has a fix, Fix:
    Quick Fix's menu there; a key hides it). A diagnostic keeps its `source`,
    `code`, `link` and clangd's inline fixes (`TextDocument::Fix`, moved by
    edits; `codeActionsInline`).
  - `Decorations` — a plugin's lines (SDK 1.6), the document's
    (`TextDocument::decorations()`, `decorationsChanged()`; moved by
    edits, cleared by new text): marks per line (added, changed, removed
    above or below, a conflict: the gutter's left edge, `markColor()`; a click shows the plugin's tip
    component, `markAt()`, `markTip()`, `markActivated()` for
    `LabelTip.qml`; Navigate > Next/Previous Change, ⌥F5/⌥⇧F5:
    `goToChange()`, round the end), spans (characters of a line tinted under the text: a comparison's
    changed words), labels (a list and each line's index;
    an edited line gets the `editedLabel`; the label column, shown on
    request, widens the gutter: a color bar and the text on a run's first
    row; the caret line's annotation after its text, one caret and no
    selection), bands (a line range's background), actions (buttons in a
    row above their line — `Row::above`, counted in `m_wrapIndex` —,
    capsules as the Git page's section titles; gone from an edited line; a click: `actionAt()`,
    `TextDocument::actionActivated()`). `EditorView` draws them
    for the rows in view only (`layoutLineDecorations()`); `labelAt()`,
    `labelTip()` and `labelActivated()` for `LabelTip.qml`.
  - Indent guides (`showIndentGuides`, as Neovim's indent-blankline): a
    1 px line per indentation level of each row in view (a blank line takes
    its neighbours' lesser indentation), the one of the indented block at
    the caret (`caretBlock()`, a 2 ms bounded scan) in the caret's color;
    two geometry nodes, refilled only when they change.
  - Invisibles are drawn by the view (one `QSGGeometryNode`): Qt's
    `QTextOption::ShowTabsAndSpaces` only affects `QPainter` drawing, not
    `glyphRuns()`.
  - `Indentation` — free functions: the style (tabs/spaces, width),
    what Tab inserts, block indent/outdent and detecting the style from
    the first lines; `EditorView` applies them (`indent()`, `outdent()`,
    auto-indent on Return) as single edits. Indenting without knowing the
    language: `brackets()` (what a line's brackets do, those in comments
    and strings aside — `SyntaxHighlighter::nonCode()` by the formats'
    text styles) and `indentAfter()` (a level in after a bracket left
    open, out for closing ones; a ':' too where indentation is the
    syntax). Return indents so (between brackets, the closing one on a
    line of its own; after an opening bracket left open at a line's end
    with no deeper-indented line under it, its closing one is added two
    lines down: `closerToAdd()`); a closing bracket typed on an empty line goes under
    the line of its opening one; `reindent()` (Edit > Re-Indent, ⌃I, as
    in Xcode) and `reindentEdited()` (before saving, with
    `Preferences.reindentOnSave`: the lines edited since the last save,
    each span from the line above it; only the indentation that moves is
    replaced, one undo step, the caret stays on its text) indent lines
    again, comment and string lines moving with the line before; only
    lines with brackets are highlighted again to skip those in comments and
    strings (`SyntaxHighlighter::startsInNonCode()` tells the rest, once per
    state); not for indentation-based languages, nor when highlighting
    cannot be ready in 2 s.
  - Pairs (`typePair()`, with a syntax, one caret, no selection): an
    opening bracket or quote typed before a space, the line's end or
    `)]};,.` gets its closing one after the caret (a quote not after a
    word, the same quote or `\`, never in Markdown); a closing one typed
    before the same steps over it; Backspace in an empty pair takes both.
  - `Commenting` — free functions: the selected lines commented out (or
    back in when all are) with the language's line marker at their least
    indentation (column 0 where the definition asks), each line between
    the block markers without one (HTML); a selection between the block
    markers or out of them. The markers come from the KSyntaxHighlighting
    definition; `EditorView::toggleLineComment()` (⌘/) and
    `toggleBlockComment()` (⌥⌘/, line comments without block ones) apply
    them as one edit (`changeSelectedLines()`, as indenting).
  - `Minimap` (`QQuickItem`, a friend of `EditorView`, beside it in
    `TextEditor.qml`; View > Show Minimap, `Preferences.showMinimap`) — the
    view's text at 2 px a line, each run of characters a block in its
    highlighting color, the part in view under a slider (click a line to
    center it, drag the slider); past its height it scrolls at the view's
    fraction. Keeps only the lines it shows (each highlighted once, again
    when its start state changes; highlighting is the view's, lines it has
    not reached drawn plain until `highlightingAdvanced()`), drawn in chunks of 64 lines (one
    vertex-colored geometry node each) that scrolling only moves; each
    line's plugin mark (`Decorations`, `readMarks()` on
    `decorationsChanged()`) a bar at its left edge, in the gutter's color.
  - `Matching` — free functions for the marks drawn behind the text: the
    bracket pairing with the one at the caret (bounded line scan), the
    word at the caret and its whole-word occurrences in the rows in view.
  - Keep scene coordinates small: positions are relative to the first line
    laid out, never `line × lineHeight` (float vertices lose precision past
    a few million pixels).
- `tools/editor-bench/` — `kode-editor-bench` (TextEdit vs. EditorView on
  one file, in a real window) and `run.sh` (1/10/100 MB, Markdown table for
  `docs/editor-bench.md`); `kode-work-bench` and `run-work.sh`: the work
  that grows with the file (opening, highlighting, find, Replace All,
  re-indenting, saving), offscreen. Benchmark Release builds only.
- `tests/` — QtTest (`tst_document`, `tst_textbuffer` with randomized edits
  against a `QString`, `tst_editorview`, `tst_syntaxhighlighter` with
  randomized edits against highlighting from scratch, `tst_matching`, `tst_textsearch`, `tst_indentation`, `tst_commenting`, `tst_wrapindex`, `tst_folding`,
  `tst_preferences`, `tst_filetree`, `tst_projectsearch` (Find in Folder: options, files left out, open documents' text, Replace All on disk and in open documents, a file changed since left alone), `tst_lint` (each linter's output read, Analyze Project with stand-in
  linters and the real ones installed), `tst_format` (`TextDiff` randomized,
  `Formatters` with stand-in formatters, the project's configuration
  choosing, clang-format's style and range when installed), `tst_lsp` (framing, diagnostics
  following edits, semantic tokens (clangd's legend, decoding, deltas,
  moving with edits), and with clangd installed real round trips: an
  error, a member completed, a type styled, a missing ';' fixed),
  `tst_remote` (frames; Kode and a locally built `kode-remote` over stdio,
  and through the bridge and daemon; a host's project linted and fixed; `worksOnARealHost` against a real host
  named by `KODE_TEST_HOST`…, skipped without one), `tst_splits` with stand-in views, `OpenDocuments` and `DocumentHistory`, `tst_sdk` (the SDK over `PluginHost`: documents, edits, files, from QML), `tst_plugins` (manifests, activation, the crash guard, menus and shortcuts, settings, with `tests/plugins/hello` loaded from its build folder)), run offscreen with
  `ctest`; the sources under test are compiled into each test.
- `cmake/` — `Info.plist.in`, `FinderKeys.plist.in` (the document types
  — the "Code" (Make Default) and "Text" lists and imported types shared with Konsoll's Neovim, so both
  give an extension one type — and the "Open in Kode" Service; in the plist
  only with `KODE_FINDER_INTEGRATION`, off in Debug: Launch Services lists
  every copy it sees), `PruneBundle.cmake` (after Qt's deploy script in
  `package-macos`: removes what Kode never loads, signs again),
  `AppIcons.cmake` (compiles `assets/kode.icon`
  with actool; falls back to `assets/kode.icns`).
- `assets/` — app icon: `kode.icon` (Icon Composer document), `kode.svg`,
  `kode.png`, `kode.icns`. All generated by `tools/make-app-icons.py`
  (palette "Natt"); never edit them by hand — change the script and rerun it.
  `assets/themes/` — the highlighting themes Kode Light and Kode Dark
  (KSyntaxHighlighting JSON, in the app's resources under `:/kode/syntax`),
  generated by `tools/make-syntax-themes.py` from Qt Creator's Light/Dark
  (2024) color schemes with Qt Creator's own defaults and style mapping,
  and its semantic categories in "semantic-styles" (KSyntaxHighlighting
  ignores the key; Kode reads it);
  never edit them by hand either.
- `tools/` — `format-code.sh`, `make-app-icons.py`, `render-icon.swift`,
  `make-syntax-themes.py`, `update-appcast.py` (from Konsoll's), `site-assets.sh`/`site-serve.sh` (the site's
  images and a local preview) and `screenshots/` (`docshot.sh`, which drives
  an isolated copy of the app over a demo project, `demo/aurora`, to take the
  README and site images; kept out of `format-code.sh`).
- `.github/workflows/` — `ci.yml` (formatting, Release build, tests, the
  Linux agents and fuzzing through `remote-agents.yml`),
  `release.yml` (a `v*` tag: tests, `package-macos`, the ad-hoc-signed
  `.dmg`/`.zip` on a GitHub Release, notes from `docs/releases/<tag>.md`,
  then the Sparkle appcast on the `appcast` branch, signed with the
  `SPARKLE_ED_PRIVATE_KEY` secret: `tools/update-appcast.py`)
  and `pages.yml` (the site).
- `docs/` — `ROADMAP.md`, `SEARCH.md` (Find in Folder and Find References: the stages), `FORMAT-AND-LINT.md` (formatting and linting:
  the plan, its stages marked as done), `PLUGINS.md` (plugins: the SDK,
  what they access and contribute, packaging, the stages), `GIT.md` (the
  Git plugin: what editors do, blame first, the stages), `CMAKE.md` (the CMake
  plugin's running, deploying and testing: devices, presets' `vendor` maps, the stages), `AGENTS.md` (the Agents plugin over the ACP: the stages, how Qt Creator lists its agents), `DOCKER.md` (the Docker plugin: a CMake configuration built, tested and run in a container, here or on a host; SDK 1.19's `BuildEnvironment`; the stages), `RELEASE.md` (releasing; the bundle; Developer
  ID), `releases/` (each release's notes), `editor-bench.md`, `SCREENSHOTS.md` (how each
  image in `docs/images/` is taken; retake them when the UI they show
  changes).
- `examples/` — example plugins, loaded with `--plugin-folder`:
  `example-tools` is a data-only plugin (a manifest alone contributing a
  language server, a formatter and a linter, `docs/PLUGINS.md` section 6);
  `tst_plugins`' `readsTheExamplePlugin` keeps it loading.
- `site/` — the website (Jekyll, from Konsoll's), published to GitHub Pages
  at <https://rask-project.github.io/kode/> by `.github/workflows/pages.yml`;
  its images come from `docs/images/` and `assets/` (`tools/site-assets.sh`),
  never copied into git. `site/README.md` has the layout.

## Build and run

Build to validate changes (the macOS Debug build below); also run it when the
user asks.

```sh
git submodule update --init                    # once, and after pulling a bump
cmake -B build/Qt_6_12_0_for_macOS_Debug -G Ninja \
  -DCMAKE_PREFIX_PATH=/opt/Qt/6.12.0/macos -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build/Qt_6_12_0_for_macOS_Debug
ctest --test-dir build/Qt_6_12_0_for_macOS_Debug --output-on-failure
open build/Qt_6_12_0_for_macOS_Debug/Kode.app
```

`tools/format-code.sh` and clang-tidy cover Kode's own files; `external/rask`
follows its own `AGENTS.md`. Lint QML with the build's target, which lints
every QML module (Kode's, the benchmark's, rask's) with their import paths
and resources: `cmake --build build/Qt_6_12_0_for_macOS_Debug --target
all_qmllint` — keep it free of warnings. Running `qmllint` on a file by hand
misses the `Kode` module's context (its C++ types show as "not found").

Qt Creator opens the project directly with the matching kit.

## Conventions

- **Language:** respond in Portuguese. Code, comments and commit messages in
  English.
- **Comments:** minimal — names speak for themselves; at most one short line
  when the "why" is not obvious.
- **Work order:** get the code compiling/working first; review tests later.
- **Intentionally commented-out code** for testing parts in isolation is not
  a bug — confirm it's intentional before "fixing" it.
- **Hot paths (typing, layout, rendering, highlighting):** no allocation per
  keystroke or frame where avoidable, no locks, no logging.
- **Memory:** Kode must run in small machines. What is not shown is not
  made: dialogs, sheets and long menus go in a `Loader`, made when opened
  and gone when closed. Measure with the Release build (`footprint`,
  `MallocStackLogging=1` and `malloc_history -callTree`).
- **Design:** minimal solutions, no speculative fields or options.
- No debug logging (`qDebug`) left in committed code.
- **Commits and PRs:** never add `Co-authored-by` (or any other AI
  attribution trailer, e.g. "Generated with") to commit messages or pull
  request descriptions. The author is the repository owner.

## C++ rules

- **C++23** is required (enforced in `CMakeLists.txt`).
- **Qt 6.12.**
- **Ownership:** every owned object has exactly one owner, a
  `std::unique_ptr` (or a plain value member). Ownership moves with
  `std::move`; code that only uses an object gets a non-owning `const T *`
  (or a reference) and never keeps it past the owner's lifetime. QObject
  children owned by their Qt parent are fine.
- **`std::shared_ptr` is forbidden** (and with it `std::make_shared`,
  `std::weak_ptr`, `QSharedPointer`). Shared ownership is never the answer:
  if the logic seems to need it, rethink it so one object owns the thing and
  the others borrow it (look it up by id when they need it, hand the owner
  the callback, keep the state in the owner).
- **Raw pointers are forbidden** — no `new`/`delete`, no owning raw pointers.
  Exceptions: the non-owning `const T *` above, and non-owning pointers
  required by C/POSIX/Qt/AppKit APIs. Wrap C handles in `std::unique_ptr`
  with a custom deleter. Qt Quick scene-graph nodes (`updatePaintNode`) are
  the one ownership hand-off: create them with `std::make_unique` and pass
  `release()` to the parent node, which owns them.
- **Exceptions are forbidden** — no `throw`, `try` or `catch` anywhere; Kode
  is built with `-fno-exceptions`, as Qt itself (errors are returned).
- **Error handling:** fallible operations return `std::expected<T, E>` with a
  concrete error type (or `bool`/`std::optional` when there is nothing to
  report).
- **Types:** use Qt's typedefs, never the `<cstdint>` ones: `qint8`…`qint64`
  / `quint8`…`quint64` for fixed width, `qsizetype` for sizes and indices
  (not `std::size_t`), `qreal` for geometry. Integers are `qint32` instead of
  `int`, `Q_PROPERTY` and `QList<qint32>` included (QML still sees `int`);
  only `main(int argc, …)` keeps `int`. Lists are `QList`, not `std::vector`.
  Platform API types (`CGFloat`, `NSInteger`, …) stay at the API boundary.
  Exception: `remote/` has no Qt, so it uses the standard library's
  (`std::int32_t`, `std::size_t`, `std::vector`, `std::string`) and POSIX's
  (`int` descriptors) types; Kode's code converts at `remote/protocol`'s
  boundary.
- **Initialization:** brace-initialize every variable — data members,
  constants, locals and `for` counters (`bool m_modified{false};`,
  `for (qsizetype i{0}; ...)`): braces reject narrowing conversions. `=` only
  where the grammar requires it (default arguments, enumerators). Exception:
  a container constructor that takes a size or other non-element arguments
  keeps parentheses (`QList<qint32> offsets(n);`), since braces would pick
  the `std::initializer_list` constructor.
- **Algorithms:** always use `std::ranges` / `<algorithm>` instead of
  hand-rolled loops.
- **Control flow:** early return over nesting; flatten `if`/`else` chains
  with guard clauses.
- **Performance:** `emplace_back` over `push_back`, move over copy, no
  needless temporaries; mark `noexcept` where it holds.
- **Member ordering / alignment:** order class data members from largest
  alignment requirement to smallest (16-byte types, then 8-byte — pointers,
  `std::unique_ptr`, `qint64`, `double` — then 4-byte, then 1-byte: `bool`,
  small enums) so the compiler inserts the least padding. Booleans/flags that
  fit in a byte should be packed, not given a full field each. Debug builds
  enable `-Wpadded` to flag any layout that still wastes padding — keep it
  clean.

## Editor core

- The editing surface is C++ (`EditorView`, a `QQuickItem` drawing into the
  scene graph), the rest of the UI QML. No QWidgets anywhere: Qt Creator's
  useful parts (`QTextLayout`, KSyntaxHighlighting) are QtGui-only.
- Work per keystroke and per frame is bounded by what is visible: lay out
  and draw only the lines in view, never walk or copy the whole text on the
  GUI thread. Text layout happens in `updatePolish()`, not in
  `updatePaintNode()` (render thread).
- Scene-graph nodes are owned by their parent node: create with
  `std::make_unique` / the window's `create*Node()`, hand over with
  `release()`, take back into a `unique_ptr` when removing.

## Qt / QML

- Follow Qt idioms: signals/slots, `Q_PROPERTY`, `QML_ELEMENT`, and Qt's
  model classes for list data.
- QML stays declarative. Business logic (documents, encodings, file I/O,
  search) belongs in C++ — a QML file that grows imperative logic is a bug in
  the layering, not a style preference.
- C++ types exposed to QML live in `namespace kode` and register with
  `QML_ELEMENT` / `QML_NAMED_ELEMENT` / `QML_SINGLETON`.
- New user-visible strings use `qsTr()`.
- Check <https://doc.qt.io> for component and API behaviour rather than
  guessing.
  - QML best practices: <https://doc.qt.io/qt-6/qtquick-bestpractices.html>
  - QML coding conventions: <https://doc.qt.io/qt-6/qml-codingconventions.html>

## Native macOS interop

- Native AppKit behaviour is written in **Objective-C++** (`src/*.mm`,
  compiled with ARC; `CMakeLists.txt` sets `LANGUAGES CXX OBJCXX`). Anything
  another rask-project app could use goes to `rask`, not here.
- The `.mm` file exposes plain C++ functions in a C++-only header; the QML
  type calls them.
- On macOS `QWindow::winId()` is the window's `contentView` (`NSView *`), not
  the `NSWindow` — get the window via `[nsView window]`.
- **Configurable native behaviour is exposed to QML as a C++ QML type**
  (`QML_ELEMENT`), and QML binds its properties. Don't reach into native code
  from QML directly; add a property to such a type instead.
- The app menu is a QML `MenuBar`. Qt moves items into the macOS app menu by
  matching their text ("About…", "Settings…", "Quit…"), so those texts stay
  in English; any other item of that menu must be added natively.
- AppKit colors expect **0.0–1.0** components: use `QColor::redF()`/
  `greenF()`/`blueF()`, not `red()`/`green()`/`blue()`.

## Formatting

- **Run `tools/format-code.sh` after every change**, before building or
  committing. It formats C++ and Objective-C++ (`.cpp`, `.h`, `.mm`) with
  clang-format (`.clang-format`: LLVM-based, 120 columns, 4 spaces, never
  tabs; the version pinned in the script, CI's too: the one on PATH when it
  matches, else installed once into `build/tools/`) and QML with qmlformat (`.qmlformat.ini`).
- `tools/format-code.sh --check` changes nothing and exits 1 listing the
  files that need formatting; `--changed` limits it to files changed against
  HEAD.
- QML follows qmlformat's defaults (the QML Coding Conventions, as Qt Creator
  formats it): 4-space indent, no line wrapping, attribute order kept. Don't
  hand-wrap long bindings — qmlformat joins them back.

## clang-tidy

- **Follow the clang-tidy rules proactively.** Before writing or changing
  C++, read `.clang-tidy` and write code that already conforms to its checks.
  The config is the source of truth — `WarningsAsErrors: "*"` makes every
  enabled check an error.
- Key enforced rules:
  - `readability-function-cognitive-complexity` — threshold 25; keep
    functions under it (extract helpers, table-drive, early-return).
  - `misc-no-recursion` — no recursion; rewrite iteratively with an explicit
    stack.
  - `misc-const-correctness` — also a pointer's pointee: written as its fix
    writes it, `Type const *const name` (the pointee, then the pointer).
  - `cppcoreguidelines-avoid-do-while` — no `do { … } while (…)`.
  - `readability-implicit-bool-conversion`, `misc-const-correctness`,
    `cppcoreguidelines-init-variables`.
  - No `NOLINT` to suppress findings — refactor the code to fix the finding.
  - Flag/mask types: `inline constexpr unsigned int` constants in a
    namespace, unsigned literals with the `u` suffix.
- Verify per file (uses the build's `compile_commands.json`; with Homebrew's
  clang-tidy pass the SDK):
  `clang-tidy -p build/Qt_6_12_0_for_macOS_Debug --config-file=.clang-tidy --extra-arg=-isysroot$(xcrun --show-sdk-path) <file>`.
- **`.mm` caveat:** clang-tidy 19 segfaults on `.mm` files while running
  `cppcoreguidelines-avoid-const-or-ref-data-members` (AST-matcher bug, not a
  code issue). Run `.mm` files with that single check disabled
  (`--checks=-cppcoreguidelines-avoid-const-or-ref-data-members`); all other
  checks still apply.
