# Kode — Plugins

A way to extend Kode from outside its core: each plugin a repository of its
own under `rask-project/`, released as a zip that Kode installs, and loaded
only when something it offers is used.

Status: P0–P11 **done** (P11's Konsoll 0.1.0, a terminal, in the index). Stages are marked ✅ done · 🟡 in part · ⬜ not
started (section 12).

---

## 1. The plugins in view

What drives the design: what each planned plugin needs from Kode.

| Plugin       | Repository           | Gives                                                                                                                                                                       | Needs from Kode                                                                                                                             |
| ------------ | -------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------- |
| Markdown     | `kode-markdown`      | Markdown formatted as it is written, in the editor itself (only the caret's line shows its syntax), and a formatting bar (bold, italic, lists, quotes, tables, code, math…) | a **presenter** (how each line looks) and a **toolbar** under a split's bar, for a syntax; the view's selection and edits in one undo step  |
| Images       | `kode-images`        | images in a split instead of the system's app (zoom, crop, resize, adjust, markup, export), SVGs drawn beside their text, Icon Composer icons                               | a **viewer** for file types, a **preview** for SVG; a file's bytes (here or on a host); saving through Kode                                 |
| Git          | `kode-git`           | the changes in the sidebar, stage/commit, the branch in the status bar, changed lines in the gutter, the tree's files colored, a diff                                       | processes (`git`), here or on the host; **sidebar pages**, **status items**, **gutter marks**, **file decorations**, a **diff view**        |
| CMake        | `kode-cmake`         | configure, build, run, presets and targets; errors in the documents                                                                                                         | processes with streamed output; a **panel page**; **diagnostics** of its own; telling the language servers the build folder                 |
| Agents (ACP) | `kode-agents`        | a panel talking to an agent through the Agent Client Protocol (claude-code-acp, gemini-cli…)                                                                                | processes with JSON-RPC on stdio; documents' text as edited (unsaved), edits as one undo step, a diff to review them, prompts; a panel page |
| Sufflør      | `kode-sufflor`       | suggestions after the caret as one types (ghost text) from a local model: llama.cpp's server (fill-in-the-middle, `/infill`); its model and speed in the status bar         | a **suggester** in the editor; HTTP (local first; TLS with P6); the API key in the Keychain; settings; a **status item** (model, tokens/s)  |
| Konsoll      | `kode-konsoll`       | a terminal in the panel: Konsoll's own (its `terminal/` library embedded), tabs per folder, in the window's folder or on its host; the editor's font; files ⌘clicked opened in Kode            | a **panel page**; the window's folder; a login shell on a host through Kode's connection; the editor's font; the **sidebar's right-click menu** with its entry |

Later ones fit the same points: tasks for other build systems, more
viewers (PDF, hex).

---

## 2. Principles

- **In process, as Qt Creator's.** A plugin is a QML module (with C++ when
  it needs it) loaded into Kode. No extension host process: it would double
  the memory Kode tries to save and put every call behind IPC. The cost is
  that a plugin can crash Kode; the crash guard (section 7) keeps one from
  doing it twice.
- **One format.** Every plugin is a QML module built by
  `kode_add_plugin()`: a `qmldir` and one dylib holding its compiled QML
  and its C++, if any. One way to load, `qmlcachegen` and `qmllint` for
  all. A plugin with no C++ still ships a (small) dylib.
- **Lazy.** What is not shown is not made (`AGENTS.md`). Kode reads the
  manifests at launch (a few KB of JSON) and shows what they contribute —
  menu items, panel buttons, settings — without loading any plugin. Its
  code loads when one of its activation events happens (section 7); its
  views are made when shown and gone when hidden, as Kode's own.
- **The SDK and nothing else.** A plugin talks to Kode only through
  `Kode.Sdk` (QML) and `KodeSdk` (C++, `libKodeSdk.dylib`), versioned and
  kept compatible (section 4). It never imports `Kode` (the app's own
  module, which changes freely) nor links `rask`'s C++; it may use
  `Rask.*`'s QML (controls, colors, dialogs) for Kode's look.
- **Local or on a host, alike.** Files and processes go through the SDK,
  which takes URLs: a `ssh://` folder's are read, written and run on the
  host through its agent (`docs/REMOTE.md`), as Kode's own. A plugin that
  uses `QFile` or `QProcess` on a project's files breaks on a host: only
  the SDK's calls. Plugins themselves always run on the Mac.
- **Business logic in C++** (`AGENTS.md`): a plugin's QML stays
  declarative; parsing git's output, a build's errors or ACP's messages is
  C++ in the plugin.
- **Kode places, plugins offer.** A plugin says what it offers (a command,
  a panel page, a viewer) and Kode decides where it goes, with its own
  shortcuts winning. No plugin draws over Kode's UI or reaches its items.
- **Plugins rarely depend on others.** What many need (highlighting, a diff
  view) goes into the SDK; a plugin may use another's QML components through
  its manifest's `depends` (the Agents' chat through Markdown's).

---

## 3. A plugin

### Its repository

```
kode-markdown/
  CMakeLists.txt          find_package(KodeSdk 1.1) + kode_add_plugin()
  kode-plugin.json        the manifest
  qml/                    Preview.qml, Settings.qml…
  src/                    its C++ (QML_ELEMENT types in namespace kode::plugins::markdown)
  icons/                  SF Symbol names in the manifest; images only when none fits
  tests/                  QtTest for its C++
  .github/workflows/      ci.yml (build, qmllint, tests), release.yml (a v* tag: the zip)
  LICENSE                 MIT
```

`rask-project/kode-plugin-template` is the start of every one.

### Its zip

`kode-plugin-markdown-1.0.0-macos-arm64.zip`:

```
markdown/
  kode-plugin.json
  qml/KodePlugins/Markdown/
    qmldir
    libkodeplugin_markdown.dylib     compiled QML + C++, stripped, signed ad hoc
  LICENSE
```

Made by `cmake --build build --target package-plugin` (`kode_add_plugin()`,
`sdk/cmake/KodePluginPackage.cmake`): the build's rpaths taken out (Kode
resolves `@rpath` through its own), linked with `-dead_strip_dylibs` (only
the Qt libraries it uses: Kode bundles some of Qt's, not all), zipped by
`ditto` without extended attributes.

### Its manifest

```json
{
  "id": "markdown",
  "name": "Markdown",
  "version": "1.0.0",
  "description": "A live preview of Markdown documents.",
  "repository": "https://github.com/rask-project/kode-markdown",
  "license": "MIT",
  "sdk": "1.0",
  "module": "KodePlugins.Markdown",
  "icon": "text.document",

  "activation": {
    "syntaxes": ["Markdown"],
    "commands": ["markdown.preview"]
  },

  "contributes": {
    "commands": [
      {
        "id": "markdown.preview",
        "title": "Show Preview",
        "icon": "eye",
        "menu": "View",
        "shortcut": "Ctrl+Shift+M",
        "when": "syntax == Markdown"
      }
    ],
    "previews": [
      {
        "id": "markdown.preview",
        "syntaxes": ["Markdown"],
        "component": "Preview",
        "title": "Preview"
      }
    ],
    "settings": [
      {
        "key": "fontSize",
        "title": "Font size",
        "type": "int",
        "default": 15,
        "min": 9,
        "max": 32
      },
      {
        "key": "syncScroll",
        "title": "Scroll with the editor",
        "type": "bool",
        "default": true
      },
      {
        "key": "theme",
        "title": "Theme",
        "type": "choice",
        "default": "github",
        "options": [{ "value": "github", "title": "GitHub" }, "plain"]
      }
    ]
  }
}
```

- `id`: lowercase, `[a-z0-9-]`, unique in the registry; the folder, the
  settings group (`plugins/<id>/`) and the prefix of its commands.
- `module`: `KodePlugins.<Name>`, unique; Kode adds the plugin's `qml/` to
  the engine's import path and makes components with
  `QQmlComponent::loadFromModule(module, component)`.
- `sdk`: the SDK's major.minor it was built against: loaded by a Kode whose
  SDK has the same major and the same or a later minor.
- `contributes`: section 6. `when` is a small expression Kode evaluates
  (`syntax`, `scheme` — `file`/`ssh` —, `folderContains`), never the
  plugin's code.
- `depends` (optional): the ids of plugins whose QML modules it imports. It
  stays off — Settings > Plugins says why — while one is not installed or
  is off (theirs too); activated, their `qml/` folders join the import
  path.
- `service` (optional): a component made once per app on activation, for
  state that outlives a window (git's status of each repository, the
  agents' processes, the completion client); every contribution sees it
  as `Plugin.service`.

---

## 4. The SDK

### Where it lives

In Kode's repository, `sdk/`, a library of its own as `rask`'s are:

```
sdk/
  CMakeLists.txt
  src/Kode/Sdk/           public headers (<Kode/Sdk/Documents.h>…) and sources
  src/Kode/Sdk/*_p.h      private
  cmake/KodePlugin.cmake  kode_add_plugin()
  cmake/KodeSdkConfig.cmake.in
```

- `qt_add_library(kode_sdk SHARED)` + `qt_add_qml_module(URI Kode.Sdk)`,
  hidden symbols, `KODE_SDK_EXPORT` (`generate_export_header`),
  `VERSION`/`SOVERSION` from the SDK's own version (not Kode's), embedded in
  `Kode.app/Contents/Frameworks` by `rask_embed_libraries()` with rask's.
- **It does not know Kode.** It declares `kode::sdk::Host`, an interface of
  what plugins may ask (documents, files, processes, the UI's places), and
  forwards to it; Kode (the executable) implements it in `src/plugins/Host`
  over `OpenDocuments`, `Document`, `remote::files`, `RemoteProcess`… and
  hands it over at start. Kode keeps owning everything; the SDK borrows.
- **Plugins hold ids, not objects.** A `DocumentRef` is a document's id;
  each call asks the host, and a closed document answers nothing (as
  `Splits` and `DocumentHistory` do now). A plugin never keeps a pointer to
  something of Kode's.

### Compatibility

- QML: `Kode.Sdk 1.x` only adds; removing or changing is SDK 2.
- C++: exported classes with a private implementation (`std::unique_ptr`
  to their `Private`), no inline code touching members, no data members in
  public headers; what a plugin implements (providers) are QObjects called
  through their meta-object (`Q_INVOKABLE`, signals), so a new method is
  not a vtable change. CI checks the exported symbols against the last
  released SDK of the same major (`tools/check-sdk-abi.sh`: libabigail
  reads ELF, not Mach-O), so a layout or meaning change still needs review.
- Qt: a plugin built with Qt 6.N loads in a Kode on Qt 6.M, M ≥ N (Qt's
  binary compatibility; the dylib links Kode's Qt frameworks by their
  `@rpath` names, already loaded). Plugins build with the Qt of the oldest
  Kode they support: 6.12 for SDK 1.
- What Qt a plugin may link: the modules Kode bundles — Core, Gui, Qml,
  Quick, QuickControls2, QuickDialogs2, Svg, Network **without TLS** (the
  bundle has no TLS backend: `PruneBundle`) — so HTTPS goes through the
  SDK's `Http` (NSURLSession, as Sparkle). KSyntaxHighlighting is not theirs
  (Kode highlights a plugin's documents; a `Highlighting` service waits for a
  plugin that needs it: section 13).

### Getting it

Kode's release workflow publishes
`KodeSdk-<sdk version>-macos-arm64.tar.xz` (`cmake --build <build> --target
package-sdk`: the `sdk` install component): `include/Kode/Sdk/` (the public
headers), `lib/libKodeSdk.dylib`, `qml/` (`Kode.Sdk`'s and `Rask.*`'s
`qmldir`, `.qmltypes` and QML files, for qmllint and qmlcachegen) and
`lib/cmake/KodeSdk/` (`KodeSdkConfig.cmake`, `KodePlugin.cmake`). A plugin's
CI downloads it with Qt 6.12 (`install-qt-action`; Markdown's
`tools/fetch-sdk.sh`: the newest Kode release whose SDK fits the manifest);
locally, `-DKodeSdk_DIR=` a Kode build tree's `sdk/` works as well.

`kode_add_plugin(kodeplugin_markdown MANIFEST kode-plugin.json QML_FILES …
SOURCES …)`: the manifest's `module` as a `qt_add_qml_module` plugin
library linked to `KodeSdk::Sdk`, laid out in `<build>/plugin` as Kode
loads it (`--plugin-folder <build>/plugin`), the manifest checked at
configure time (id, name, version, module, an SDK this one serves), and a
`package-plugin` target making the zip.

---

## 5. What a plugin can access

Every service in `Kode.Sdk` (QML singletons or attached) and its C++ class.
Asynchronous calls answer with a callback in QML and a ticket + signal in
C++, as `LanguageServers` does; none blocks the GUI thread.

| Service                 | What                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     | Over                                                                                          |
| ----------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ | --------------------------------------------------------------------------------------------- |
| `Plugin`                | its id, version, folder, `service`; `settings` (its own group of QSettings, the manifest's keys with their defaults); `activated()`; ✅ SDK 1.7: `setContext(key, value)`, a value its commands' `when` reads as `<id>.<key>` (empty: unset); ✅ SDK 1.17: `hidePage(page, folder)`, one of its pages hidden in the windows on `folder` that show it; ✅ SDK 1.20: `setActivity(key, text)`, work in progress quitting would end (an agent's turn, a build): Kode asks before quitting (⌘Q, the Dock, Restart Now, the last window closed), listing each text; empty: done                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            | —                                                                                             |
| `Workspace`             | per window (`WindowRef`): its folder (`file://` or `ssh://`), the active document and view, the open documents; `documentOpened/Closed/Saved`, `activeDocumentChanged`; `open(url, line, column)`, `compare(url, before, after, titles)` (✅ SDK 1.6: two texts of a file side by side in a split, read-only: Kode's `DiffView`); ✅ SDK 1.10: `setBuildFolder(folder, build)`/`buildFolder(folder)`, `buildFolderChanged(folder)`: the build folder of a project chosen by a plugin (section 6); ✅ SDK 1.12: `preview(url, line)` (in the active split, the focus left alone, as a preview tab: the document it opened closed when the next shows another, unless edited); ✅ SDK 1.16: `openNew(text, syntax)` (a new untitled document holding `text`, unsaved); ✅ SDK 1.17: `shellCommand(folder)` (sh's command line of a login shell in an `ssh://` folder on its host, through Kode's master connection: a terminal's; empty for a folder here) and `editorFontFamily`/`editorFontSize` (the editor's font, `editorFontChanged()`); ✅ SDK 1.18: `runCommand(command, target)` (another plugin's command — a manifest's, its activation's too — run on `target`, that plugin activated; false when no plugin installed and on has it: an optional use of another plugin, without `depends`; the Agents' sign-in in Konsoll's `konsoll.run`); ✅ SDK 1.15: `notify(title, body, tag)` (the system's notification, Rask's `Notifications`; a click `notificationActivated(tag)`); ✅ SDK 1.14: `review(url, before, after, titles)` (a comparison accepted or rejected change by change, `reviewCompleted(url, text, rejected)`: `before` with the changes accepted)                                                                                                                                                                                                                                                                                                                                                                                                                 | `OpenDocuments`, `EditorWindow`                                                               |
| `DocumentRef`           | url, name, syntax, modified, version (a counter of edits), `text()` (a copy: for a preview, after `changed()` settles), `textRange(position, count)`, `line(line)`, ✅ SDK 1.2: `lineAt(position)`/`lineStart(line)` (what a suggester reads around the caret), `applyEdits([{range, text}], version)` (one undo step, refused when the version moved), `save()`; ✅ SDK 1.11: `problems()` (its problems as Kode shows them — its server's, linter's, plugins' —, by line and column) and `problemsChanged()` | `Document`, `TextDocument`                                                                    |
| `ViewRef`               | a split's view (a toolbar's `view`): its document, caret and selection, `presenting`; `select()`, `edit(edits, selection)` (one undo step), `focus()`; ✅ SDK 1.7: `escapePressed()`, Escape the editor left unused (no completion, suggestion, carets or search to dismiss)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                             | `EditorView` (`PluginView`)                                                                   |
| `Presenter`, `LineLook` | how a document's lines look (a manifest's presenter, C++): spans hidden, concealed, styled; marks (bullets, checkboxes, quote bars, table edges), pads, link targets, images (local files, under the line's text or in its place), a heading's level, a line's block (code, rule, table row, centered, collapsed: no room unless the caret is on it; joined, SDK 1.9: shown as typed with the line above, a block written over several lines); the caret's lines shown as typed. `linesChanged(first, last)` (SDK 1.4): only those lines counted and laid out again; `changed()`: all of them                                                                                                                                                                                                                            | `EditorView` (`LinePresenter`)                                                                |
| `Files`                 | `read`, `write` (with the version read), `stat`, `list`, `watch`/`unwatch` (✅ SDK 1.6: `FileWatch`, its `urls` and `changed(url)`: a folder's entries, a file's bytes or the file replaced; Kode's `QFileSystemWatcher` here, the agent's `watch/set` on a host), `create`, `rename`, `trash` (✅ SDK 1.6), `find(folder, query, limit, context, done)` (✅ SDK 1.13: a folder's files by name, as ⌘K finds them) — by URL, here or on a host; a file open in Kode is read as edited (unsaved) when asked so                                                                                                                                                                                                                                                                                                                                                                                                                   | `QFile`/`QSaveFile`, `remote::files`, `Fs`/`Watch`                                            |
| `Process`               | ✅ SDK 1.5: `folder`, `program`, `arguments`, `environment` (this Mac's only), `start()`: on the folder's machine — here (file://, none: the home folder) the program found in `LanguageServers::searchPath()` (started before the login shell's PATH is read, it waits for it: its input kept), on a host (ssh://) on its login shell's PATH; stdout as bytes or lines (`readyRead()`, `readAll()`/`readLine()`, QML `text()`/`line()`), stderr's last 64 KB (a host's: its end, at exit), `write()`/`writeText()`, `closeWrite()`, `terminate()`, `started()`, `finished()` with `exitCode` and `error`; destroyed, it stops the program (TERM, KILL after 3 s); its prompts (git's credentials, ssh's passphrase: `GIT_ASKPASS`, `SSH_ASKPASS`) as Kode's sheets through `kode-askpass` (here; `Hosts::addAskpass()`) | `QProcess`, `RemoteProcess` (`src/plugins/PluginProcess`)                                     |
| `JsonRpc`               | ✅ SDK 1.5: a `Process`' stdio as JSON-RPC 2.0, `framing` by Content-Length (LSP) or by lines (ACP); `request()` answered by callback (C++: `std::expected`, a context), `notify()`, `notified()`, the other side's `requested()` answered by `respond()`/`respondError()`; those waiting fail when the program ends                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     | the SDK's own framing                                                                         |
| `Http`                  | requests with headers and a body, the response streamed (bytes, lines, server-sent events), cancel; the system's proxies and certificates. ✅ SDK 1.3: `Http::send()`/`Http.request()`, `HttpReply` (status, headers, `readAll()`/`readLine()`, `abort()`); plain HTTP to local hosts only (macOS's App Transport Security)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              | NSURLSession (`sdk/src/Kode/Sdk/Http.mm`)                                                     |
| `Badges`                | ✅ SDK 1.6: `Plugin.setBadge(page, folder, text)`, a short text (a count) on a sidebar page's button for the windows on `folder`; empty removes it                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       | `Plugins::setBadge()`/`badge()`, `badgeRevision`; rask's `SegmentedControl.badges`            |
| `Secrets`               | ✅ SDK 1.5: `Secrets::read/store/remove(plugin, key)`, QML `Plugin.secret(key)`/`Plugin.setSecret(key, value)`: the login Keychain, a generic password per plugin ("Kode plugin <id>") and key; a manifest's setting of type `secret` is kept there too (one an older Kode kept in QSettings moved on first read)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        | Security.framework (`sdk/src/Kode/Sdk/Secrets.mm`)                                            |
| `Diff`                  | ✅ SDK 1.6: `Diff::lines(a, b, context, done)`: the line runs that changed (`LineChange`: before, beforeCount, after, afterCount), on a worker                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           | `format::lineDiff()`                                                                          |
| `Diagnostics`           | ✅ SDK 1.8: `Diagnostics::set(source, file, [Problem])` (QML `Diagnostics.setProblems(source, url, [{line, column, endLine, endColumn, severity, message, code, link}])`): a plugin's problems in a file, by its `source` (`"cmake"`), replacing that source's last there; `clear(source)` every file's. Shown as the server's are (waves, the status bar's count and list, the tip with the source and code), beside the server's and the linter's; a file not open shows them once it opens, edits move them until set again, new text (a reload) gets them again from where they were set                                                                                                                                                                                                                             | `TextDocument::setSourceDiagnostics()`, `PluginHost::setProblems()` (kept by source and file) |
| `Builds`                | ✅ SDK 1.10: what one plugin adds to another's builds (`<Kode/Sdk/Builds.h>`; the Qt plugin to the CMake plugin's, which needs neither's types): a `BuildExtension` (QML-creatable: `configurationTitle`, `configurationSheet`, a `Sheet` component given `project` and `behind`; C++ `platforms()`) given to the `BuildExtensions` singleton (`add`/`remove`, `all`, `platforms()`, `changed`/`devicesChanged`: one in the SDK's library for every plugin); a `Platform` (C++: `id`, `apps(targets)` — a build is its when it names some —, `devices()` as `PlatformDevice`s, `findDevices(folder)`, `deploy`/`run`/`shownRun(device, PlatformRun)`: commands for `sh`, which the build plugin runs as its tasks; `takesEnvironment`); the build plugin's projects are `BuildProject`s (`folder`, `buildFolder(typed)`, `addConfiguration(name, preset)`: for CMake a configure preset in CMakeUserPresets.json); ✅ SDK 1.19: a `BuildEnvironment` (C++: `id`, `wrap(EnvironmentRun, command)`: a command run inside it, a container — `docs/DOCKER.md`), given to `BuildExtensions` (`addEnvironment()`/`removeEnvironment()`, `environments()`, `environment(id)`: on the singleton, not a virtual of `BuildExtension`, whose vtable plugins built against an older SDK have without it): a configuration naming one (CMake: the vendor map's `container.type`) runs every command through it, and Kode's language servers for its folder too (`Workspace.setToolCommand(folder, prefix)`: those found there with `command -v`) | — (the SDK's library alone) |
| `Notify`                | ✅ SDK 1.5: `Notification { text; busy; progress; active }`, a message in the windows' status bars (as the language server's activity), with a spinner (`busy`) and a bar (`progress`, 0–1; -1: none), shown while it exists and is `active`, the last shown on top; `Alert` and `TextPrompt` from `Rask.Dialogs` for questions                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          | `Host::post()`/`withdraw()`, `PluginHost.notification`, `WindowStatusBar`                     |
| UI                      | `Rask.Controls`, `Rask.Platform` (`SystemColors`, `Appearance`), `Rask.Dialogs` (`Sheet`, Kode's dialogs' frame, is `Rask.Controls`'); Kode's `DiffView` and `MergeView` through `Workspace.compare()`/`review()`/`merge()`; Markdown's `MarkdownView` from `kode-markdown` (a manifest's `depends`)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         | `rask`, the SDK                                                                               |

Not given: Kode's QML items, `Preferences` beyond the editor's font and
theme (read-only), other plugins' settings, the window itself.

---

## 6. What a plugin can contribute

Each point is declared in the manifest (Kode shows it without loading the
plugin) and, when used, made from the plugin's component. The core change
each needs is in the last column.

| Point                                      | Where                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 | Its component gets                                                                                  | Kode's change                                                                                                                                                                                                                                                               |
| ------------------------------------------ | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `commands`                                 | a menu (`File`, `Edit`, `View`, `Navigate`, `Tools` — a new menu, shown when a plugin puts something in it —, `editor/context` (✅ the editor's right-click menu, after Kode's items), `sidebar/context` (✅ SDK 1.17: the sidebar's right-click menu, after Kode's items; the handler's `Command.target` is the entry it was opened on — a file or folder, the folder where none)), a shortcut, `when` (`syntax`, `scheme` and, ✅ SDK 1.7, the plugin's own context keys, `<id>.<key> == value`: `Plugin.setContext()`; another plugin's keys are refused)                                                                                                                                                                                    | — (a `Command` handler in the service or the window's component)                                    | menus built from the plugins' commands (`Instantiator` of `Action`s); shortcut conflicts: Kode's win, listed in Settings > Plugins                                                                                                                                          |
| `toolbars`                                 | a bar under a split's bar while its document has one of the syntaxes                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  | `view: ViewRef`                                                                                     | `EditorPane`'s `Loader` (`Plugins.toolbarFor()`)                                                                                                                                                                                                                            |
| `presenters`                               | how the lines of a document of the syntaxes look in the editor (live preview)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         | `document: DocumentRef` (a `Presenter`, C++)                                                        | `EditorView`'s `presenter` (`Plugins.presenterFor()`, one per document): rows laid out with the look, headings over several rows, shapes drawn in one geometry node                                                                                                         |
| `previews`                                 | a text file shown another way in its split (SVG), its text a toggle away (View > Show Source, ⌥⌘↩, the split's button), by UTType or extension as `viewers`: `{types, extensions, component}`; another split shows the text beside it, following its edits                                                                                                                                                                                                                                                                                                            | `viewer` (`ViewerRef`: `document`, the text it reads and edits; Kode saves and undoes it)           | `OpenDocuments` reads it as text, `Document.preview` naming the component (asked before the viewers: an SVG is an image too); `EditorPane` shows it while not `showingSource`                                                                                               |
| `viewers`                                  | a split showing a file Kode does not edit as text, by UTType (conforming: `public.image`) or extension (images, PDF): `{types, extensions, component}`                                                                                                                                                                                                                                                                                                                                                                                                                | `viewer` (`ViewerRef`: `url`, `modified`, `saveRequested()`/`saveFinished()`), `Files`              | `OpenDocuments` asks the viewers before reading a file as text (here or on a host); a viewer's split saved in the session as its file                                                                                                                                       |
| `panelPages`                               | ✅ a page of the right or the bottom panel (as Apply Fixes): `{component, title, icon, at}`, an SF Symbol, `at` `"right"` (the default) or `"bottom"` where it starts; with `folderContains` only for a folder holding one of them or under one that does, as `sidebarPages`' (CMake's Build Output: `["CMakeLists.txt"]`); the user moves it (a right click on it: Move to Right/Bottom Panel); `"titled": false` (✅ Kode 1.5) leaves the page's title out from above it, for a page heading itself (the Konsoll plugin's tabs); its segment in the title bar before the panel button (icons alone) or in the status bar                                                                                                                                                                                                                                   | `folder`: the window's                                                                              | `Panel`'s `titles`/`pages`/`icons` and a `Loader` from Kode's pages plus the plugins' (`Plugins.panelPages`, `placeComponent()`), made while shown; View > Bottom/Right Panel Pages, ⌘1…/⌥⌘1…                                                                                             |
| `sidebarPages`                             | ✅ a page of the sidebar in place of the folder's tree (as Xcode's navigators), `{component, title, icon, folderContains}`: a `SegmentedControl` under the title bar (Files the first, icons alone when narrow; hidden while Files is the only one); with `folderContains` (`[".git"]`) only for a folder holding one of them or under one that does, looked for again when Kode comes back to the front; a count on its button (✅ SDK 1.6: `Plugin.setBadge(component, folder, text)`, for the windows on that folder; a dot by the icon when the icons show alone) | `folder`                                                                                            | `Sidebar`'s `page` and `Loader` (`Plugins.sidebarPages` filtered by `FolderPlaces`: the page shown kept by its key), made while chosen; View > Sidebar Pages, ⌃⌘1…                                                                                                         |
| `statusItems`                              | ✅ the window's status bar, left of the language server and the plugins' notification, `{component}`: only once its plugin is active (making it would load the plugin)                                                                                                                                                                                                                                                                                                                                                                                                | `folder`                                                                                            | `WindowStatusBar`'s `Repeater` over `Plugins.statusItems` (width bounded)                                                                                                                                                                                                   |
| `settings`, `settingsPage`                 | ✅ Settings > Plugins > the plugin's page: the manifest's `settings` as `FormRow`s (bool, int with `min`/`max`, string, choice — a pop-up of its `options`, each `{value, title}` or a value —, secret → `Secrets`), then `settingsPage`, a component of its own, made while the page shows                                                                                                                                                                                                                                                                           | `Plugin.setting()`/`setSetting()`                                                                   | `SettingsWindow`'s plugin page (`Plugins.settingsPageOf()`)                                                                                                                                                                                                                 |
| `diagnostics`                              | ✅ SDK 1.8: problems in documents (waves, the status bar's count and list, the tip) from a plugin's source (`cmake`), files not open included (shown once they open); no manifest entry: a plugin sets them when it has them                                                                                                                                                                                                                                                                                                                                          | `Diagnostics::set(source, url, [Problem])`                                                          | `TextDocument`'s diagnostics by source (`setSourceDiagnostics()`: the server's, the linter's, then each plugin source's set)                                                                                                                                                |
| `decorations`                              | marks in the gutter (added/changed/removed lines), a line's background, per document                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  | `DecorationSet.set(document, [...])`                                                                | `EditorView` draws them (one geometry node, the rows in view only, as the indent guides)                                                                                                                                                                                    |
| `fileDecorations`                          | ✅ SDK 1.6: the sidebar's tree: a color and a letter per file (git's M, A, U), dimmed ones (ignored), the folders above with a dot                                                                                                                                                                                                                                                                                                                                                                                                                                    | `Files::decorate(folder, [FileDecoration])` (the folder's set replaces the last)                    | `FileDecorations` (singleton, `at(url)`, `revision`), `Sidebar`'s delegate                                                                                                                                                                                                  |
| `suggesters`                               | ghost text after the caret (Tab accepts, ⇧Tab its first line, ⌥→ a word, Escape dismisses; typing what it shows keeps it; Edit > Suggest, ⌃G, asks now)                                                                                                                                                                                                                                                                                                                                                                                                               | `Suggester`: `request(ticket, document, position, asked)`, `cancel(ticket)`, `answer(ticket, text)` | `EditorView` lays the suggestion out in the caret's row (its line breaks as rows; the columns past it moved over); asked once typing pauses (100 ms, a timer, no allocation per key); `InlineSuggester`, a `PluginSuggester` per document over the plugin's one `Suggester` |
| `languageServers`, `formatters`, `linters` | ✅ entries as Settings' custom ones, from a plugin (no code: a data-only plugin)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         | —                                                                                                   | `LanguageServers`/`Formatters`/`Linters` take the plugins' tables after the user's                                                                                                                                                                                          |
| `buildFolder`                              | ✅ SDK 1.10: the folder whose `compile_commands.json` clangd and clang-tidy use and whose `CMakeCache.txt` qmlls and qmllint use, for the project at a folder (a root at it, above it or under it; the deepest set wins), here or on a host; set again after configuring, its servers start again                                                                                                                                                                                                                                                                                             | `Workspace.setBuildFolder(folder, build)`                                                           | `LanguageServers::setBuildFolder()`/`buildFolderFor()`: clangd's `compilationDatabasePath` and qmlls' `-b` from it, their servers restarted (`restartBuildServers()`); `Linters` reads it (`buildFolderChanged`: its contexts read again); else as before                      |

`examples/example-tools` in the repository is a data-only plugin: a manifest
alone contributing a language server, a formatter and a linter, loaded with
`--plugin-folder`.

---

## 7. Lifecycle

- **Found:** at launch, `Plugins` (C++, `src/plugins/`) reads every
  `~/Library/Application Support/rask-project/Kode/Plugins/<id>/kode-plugin.json`,
  checks it (schema, `sdk`, `id` matching its folder) and leaves out those
  turned off (`plugins/disabled` in QSettings: a new one is on). A refused
  one is listed in Settings > Plugins with why.
- **Shown:** its contributions appear (menu items, panel and sidebar
  buttons, settings) from the manifest alone.
- **Activated** on the first of: one of its commands, a document of one of
  its `syntaxes` shown, a file of one of its `viewers`' types opened, a
  folder holding one of `folderContains` (`.git`, `CMakeLists.txt`)
  opened, one of its pages shown. Then its import path is added, its module
  loaded and its `service` made. Once per launch: a plugin's dylib is never
  unloaded (Qt cannot unload a QML module safely); disabling one takes
  effect at the next launch, its contributions hidden at once.
- **Its items** are made when shown and gone when hidden (`Loader`s), as
  Kode's.
- **Crash guard:** before loading a plugin's dylib and making its
  `service`, Kode writes `plugins/loading = <id>` and clears it once done
  (only until its library has loaded: what loads more of its module is not
  written to disk); a launch that finds it set disables that plugin and
  says so. `kode
--safe-mode` (and launching with ⌥ held) loads none.
- **Development:** `kode --plugin-folder <path to its build>` (`--plugin`
  is Qt's own option; or
  `KODE_PLUGIN_PATH`) loads an unpacked plugin from its build folder, over
  an installed one of the same id. QML-only changes: Settings > Plugins >
  Reload makes its items again; a changed dylib needs a relaunch.

---

## 8. A split shows more than text

Today a split (`EditorPane`) shows one `Document` in a `TextEditor`, and
`Splits` saves each leaf's file. Previews and viewers need a split to show
something else:

- `EditorPane` keeps its bar (Back, Forward, the documents pop-up, close,
  the split buttons); under it, a `Loader` of either the `TextEditor` (as
  now) or a plugin's item. The documents pop-up and `DocumentHistory` list
  a preview as "README.md — Preview" and a viewed file by its name.
- A **preview** follows a document: it is opened beside (⌘D's split, or the
  split already there), closes when its document closes, and is not a
  document of its own (no "Save changes?").
- A **viewed file** is an entry of `OpenDocuments` without text (a
  `Document` of kind _viewed_: url, name, no `TextDocument`), so Back/
  Forward, Ctrl+Tab, Open Recent and the session treat it as any document.
- `Splits::state()` saves `{file, plugin, contribution}` per leaf; restoring
  without the plugin falls back to the file as text, or the start page.

✅ Viewers (P2b): a `Document` with a `viewer` ("plugin/Component", no
text, no language server or linter), chosen by `Plugins::viewerFor()` when
`OpenDocuments` opens a file; `EditorPane` loads the component instead of
the editor and gives its root `viewer`, a `PluginViewer` (`sdk::ViewerRef`)
per split: the plugin sets `modified`, which the document's `modified` (the
title, "Save changes?", the quit review) follows; Kode's Save emits
`saveRequested()` on the views with changes, the document saved once each
answered `saveFinished()`. The session keeps the file: reopened, the viewer
again; without the plugin, as before (text, or the system's app).

✅ Previews (P2b): a text `Document` with a `preview` ("plugin/Component",
`Plugins::previewFor()`, asked before the viewers), read, served and linted
as any text; its split shows the component until View > Show Source (⌥⌘↩,
the split's `</>` button, per split), with a `PluginViewer` whose
`document` is its `DocumentRef`: the component reads the text and edits it
(`applyEdits()`, one undo step), Kode's Undo, Redo and Save act on the text,
View's zoom on the preview. Two splits show the preview and its text side by
side.

---

## 9. Distribution

### The registry

`rask-project/kode-plugins`: an `index.json` published by GitHub Pages
(`https://rask-project.github.io/kode-plugins/index.json`):

```json
{
  "plugins": [
    {
      "id": "markdown",
      "name": "Markdown",
      "description": "…",
      "repository": "https://github.com/rask-project/kode-markdown",
      "icon": "text.document",
      "releases": [
        {
          "version": "1.0.0",
          "sdk": "1.0",
          "url": "https://github.com/rask-project/kode-markdown/releases/download/v1.0.0/kode-plugin-markdown-1.0.0-macos-arm64.zip",
          "sha256": "…",
          "size": 412345
        }
      ]
    }
  ]
}
```

Beside it `index.json.sig`: the index's Ed25519 signature (base64), which
Kode checks with the public key it is built with (`KODE_PLUGINS_PUBLIC_KEY`,
`index.pub` in the repository; the index's URL is `KODE_PLUGINS_INDEX_URL`).
An index that does not hold is refused whole.

A plugin's release workflow (a `v*` tag) builds, tests and uploads the zip
and its `SHA256SUMS.txt` to its GitHub Release. `kode-plugins`' Publish
workflow (on each push, every six hours, by hand) adds the new releases of
the plugins in its `sources.json` (`tools/sync.py`: the zip checked against
`SHA256SUMS.txt`, one folder named by the id, a manifest of that id, the
tag's version and an SDK), commits `index.json` (a release once listed never
changes), signs it (`tools/sign.sh`, the `INDEX_ED25519_PRIVATE_KEY` secret)
and publishes both with Pages.

### In Kode

Settings > Plugins (`PluginsPage.qml`, made when shown):

- **Installed:** each one's name, version, on/off, Update when the index has
  a newer one for this SDK, Remove (confirmed; its settings kept; one loaded
  goes the next time Kode opens: `plugins/removed`), why it was refused or
  disabled. ✅ Done. Each row opens the plugin's page (`Plugins.detailsOf()`):
  loaded or not and what loads its code (its activation), what it adds
  (commands, pages, status items, formatting bar, formatted text,
  suggestions, files it shows or previews, language servers, formatters,
  linters), its repository and license, its folder; then its settings.
- **Available:** the index's plugins not installed, Install. ✅ Done.
- **Install from File…:** a zip from disk, after an `Alert` saying it runs
  with Kode's rights and was not reviewed. ✅ Done: "Install a plugin",
  Install… (the dialog opens in Downloads; `Plugins.install()`,
  `src/plugins/PluginArchive`): the zip listed first (`zipinfo`: one
  folder, no absolute or `..` paths), unpacked by `ditto -x -k --noqtn`
  into a hidden folder beside the plugins, no links, its manifest checked
  (its id its folder's name, the SDK), then renamed into place over the old
  one; listed at once, unless the one it replaces is loaded (or being
  made): then from the next launch.
- The index is read each time the page shows (`Plugins.readIndex()`,
  `src/plugins/PluginIndex`: the signature checked with Monocypher's Ed25519,
  `external/monocypher`; each plugin's newest release for this SDK, HTTPS
  only). ✅ Updates told outside Settings: while Sparkle's automatic checks are
on (Settings > Updates), `Main.qml` reads the index at launch and once a day;
the status bars show "N plugin updates" (`Plugins.updates`, a help tag with
their names), a click opens Settings > Plugins, and showing that page
dismisses them until newer ones come (`Plugins.dismissUpdates()`).

Installing from the index (`Plugins.installListed()`, the same
`PluginArchive` as a file's): the release downloaded through `sdk::Http`
(NSURLSession: no quarantine) into the hidden staging folder beside the
plugins, its size and SHA-256 checked as the index gives them, then listed,
unpacked and checked as a file's, its manifest of the index's id and
version, moved into `Plugins/<id>/` in one rename (the old version removed
after); a loaded one is replaced from the next launch.

### Signing

Kode is signed ad hoc without the hardened runtime (`docs/RELEASE.md`), so
it has no library validation: it loads a plugin's dylib signed ad hoc (the
linker's own signature, renewed by `kode_add_plugin()` after stripping).
Should Kode ever take the hardened runtime, it needs
`com.apple.security.cs.disable-library-validation`.

A plugin unpacked by the Finder from a download keeps the quarantine:
loading its library brings Gatekeeper's prompt on the QML type loader's
thread, which stops Kode (and a failed answer leaves that path blocked
until `syspolicyd` restarts). Such a plugin is refused when found, its row
saying to use Install…, which unpacks without the quarantine. Every load of
a plugin's module (its service, or a component when it has none) is under
the crash guard.

---

## 10. Trust

A plugin is code in Kode's process with the user's rights: it can read what
the user can, run programs, reach the network. Kode does not pretend to
sandbox it. What it does:

- The registry lists rask-project's plugins only, each release's zip by its
  SHA-256, over HTTPS from GitHub.
- Anything else comes through Install from File… and its warning.
- Secrets go to the Keychain (`Secrets`), never to QSettings.
- Settings > Plugins says what each plugin contributes and what loads its
  code (its activation; its page, section 9), so nothing loads unseen.

---

## 11. The first plugins

### Markdown

`rask-project/kode-markdown` (SDK 1.1): no preview beside the text — the
editor shows Markdown formatted while it is written, as Typora and
Obsidian's live preview; only the lines with a caret show their syntax (and
View > the bar's eye shows all of it). A `presenter`, `MarkdownPresenter`
(C++): md4c (CommonMark; GitHub's tables, task lists, strikethrough and
alerts; footnotes, wiki links, ==highlights==, ^super^/~sub~scripts, `$`
math, autolinks; YAML/TOML front matter) parsed again after each edit, each
line's look from the source offsets md4c's text callbacks give (what they
do not cover is syntax). Kode lays it out (`EditorView`): syntax hidden
(no room) or concealed (its room kept, under a mark), headings larger over
several rows, emphasis, code and highlights on bands, tables' columns
aligned by pads and edged, bullets, checkboxes (a click toggles), quote
bars, rules, links in the accent color (⌘click opens: a file in Kode, the
rest in the system's app). A `toolbar` under the split's bar: paragraph
style, bold, italic, strikethrough, highlight, code, super/subscript,
lists, tasks, quote, link, image, table, code block, math, footnote, rule;
each one edit (`ViewRef.edit()`) from C++ (`Formatting`). Images in the
text (local files). Math and diagrams drawn (SDK 1.9): display math
(`$$…$$` alone on its lines, a ```math fence) by MathJax and ```mermaid
fences by Mermaid, in a hidden `WKWebView` (the system's WebKit; the
scripts pinned and in the plugin's resources) made when a drawing is
missing and closed 15 s after the last; each drawing a PNG at two pixels a
point, in the theme's colors, kept in the cache folder by what it draws, so
a document opened again needs no page; shown in the block's last line's
place, its other lines collapsed, all of them shown as typed (the image
under them) while a caret is on one (`LineLook::Joined`); a drawing that
fails stays text. Inline math stays styled text.

### Images

`viewers` for `public.image` (and `.ico`, `.webp`, `.heic`…), `previews`
for `.svg`. An image fit to the split, zoom (⌘+ / ⌘- / ⌘0, pinch,
⌥scroll), its size and format in the bar, animations played, a
checkerboard under transparency; rotate, flip, straighten, crop, resize,
margins and trim, adjustments (a `MultiEffect` live), sharpen, invert,
markup, parts pixelated or blacked out, a color picked, compare with
saved, each one undo step; export at a quality and scale (macOS and
Windows icons of every size); its metadata told, left out when saved. An
Icon Composer icon (`.icon`, a package: Kode shows it as a file) drawn by
Apple's renderer (`ictool`, with Xcode; else an approximation) in its six
appearances and three platforms; its background, groups' shadow,
translucency, specular and opacity, layers' glass, opacity and hiding
edited in `icon.json`, a layer's SVG opened in Kode and drawn again once
saved. An
SVG drawn at any zoom beside its text: a shape chosen by a click, its fill
and stroke and a color everywhere edited in the text, groups hidden while
looking. Read through `Files` (a host's image too).

### Git

`folderContains: [".git"]`. Its service runs `git` through `Process` (here
or on the host) and parses `status --porcelain=v2 -z`, `diff`, `log` in
C++. `sidebarPages`: Changes (staged and not, stage/unstage by file, commit
with a message field, amend), History later. `fileDecorations`: the tree's
files by status. `decorations`: each open document's lines against
`HEAD:path` (`git show`, `Diff.lines()`, again 300 ms after an edit).
`statusItems`: the branch (a menu to switch), ahead/behind. `previews`: a
document against HEAD in `DiffView`. Blame, stash and conflicts after.
(`ROADMAP.md` keeps git out of the core; this is where it lives.)
The full plan, blame first: `docs/GIT.md`.

### CMake

`folderContains: ["CMakeLists.txt"]`. Presets (`CMakePresets.json`,
`CMakeUserPresets.json`) or build folders found as Kode finds them for
clangd; `statusItems`: preset/configuration and target; `commands`:
Configure (⇧⌘C), Build (⌘B), Run (⇧⌘R: ⌘R is Replace), Deploy (⌥⇧⌘D), Clean (⌥⇧⌘C), Stop. A
`panelPages` Output page streaming the process' lines; errors parsed (GCC/Clang/MSVC/CMake formats) into
`diagnostics` with Quick Fix's "Go to". `Workspace.buildFolder` set to the
chosen build, so clangd, clang-tidy and qmlls follow it. A CMake Settings
page (right panel, Tools > CMake Settings…), as Qt Creator's: the build's
cache from the File API (`cache-v2`; INTERNAL and STATIC left out), each
variable edited by its type (BOOL a checkbox, a STRING with STRINGS its
values, PATH/FILEPATH a folder or file chosen here), advanced ones on
request, a filter; edits pending until Apply configures with them
(`-DNAME:TYPE=value`, `-UNAME`); a build not configured yet shows its
initial configuration instead (the first Configure's `-D`, kept per build
folder: `CMAKE_BUILD_TYPE=Debug` to start; a preset: its own). Where a
dependency is (Qt's `CMAKE_PREFIX_PATH`) is the project's presets' to say:
the plugin adds nothing of its own, and for now its tasks do not find Qt
through the system either (the PATH's Qt installations, Kode's language
servers' folders included, and `Qt6_DIR`/`Qt5_DIR`/`QT_DIR` left out). On a
host, all of it there.
Running with arguments and an environment, devices (ssh, Android), deploying
and running there, set from the presets' `vendor` maps: `docs/CMAKE.md`.

### Agents (ACP)

The Agent Client Protocol: JSON-RPC 2.0 by lines on an agent's stdio
(`JsonRpc`). Settings: the agents (a name, a command — `claude-code-acp`,
`gemini --experimental-acp`… —, environment; secrets in `Secrets`). A
`panelPages` Agent page: sessions (`session/new`, `session/prompt`,
`session/cancel`), the `session/update` stream as messages (`MarkdownView`),
plans and tool calls; the client's side answered by Kode's: `fs/read_text_file`
(an open document's text as edited), `fs/write_text_file` (into the open
document as one undo step, else written; shown in `DiffView` to accept or
reject first, per the setting), `session/request_permission` (the options
as buttons), `terminal/*` (a `Process` with its output). The agent runs
where the folder is (on a host, there). The current document, selection
and problems attachable to a prompt. All of it in `rask-project/kode-agents`,
with the rest of the protocol (`docs/AGENTS.md`).

### Konsoll

`rask-project/kode-konsoll` (SDK 1.17): a terminal in Kode, Konsoll's own —
Konsoll's `terminal/` library (`Konsoll.Terminal`: the VT emulator,
scrollback, PTY sessions, renderer, links, images, shell integration),
embeddable since Konsoll 3.8.1, built static and position independent from a
submodule at a release tag and linked into the plugin's library with its QML
plugin. A `panelPages` Terminal page at the bottom (movable as any page): the
window's folder's terminals as tabs (Kode's, as the Agent page's, × at
the left as macOS's; +; a shell that exits takes its tab; no title above
the page: `"titled": false`; the last one closed hides the panel,
`Plugin.hidePage()`, and showing the page again starts one), each a `TerminalSession` owned by the plugin (`Terminals`, by folder),
so they run while the page — made while shown — is hidden; only the tab
shown has a `TerminalView`. In the window's folder; on an `ssh://` folder on
its host, through Kode's master connection (`Workspace.shellCommand()`, SDK
1.17). The editor's font (`Workspace.editorFontFamily`/`editorFontSize`).
`commands`: Show Terminal (⌃`) and New Terminal (⌃⇧`) in View, Open in
Terminal in the sidebar's right-click menu (`sidebar/context`, SDK 1.17's
`Command.target`). Keys: what Kode's menus would take is the terminal's
(Qt's ShortcutOverride accepted for every key without ⌘: ⌃D, ⌃I, ⌃G, ⌥,
F-keys) but ⌃Tab and ⌃`; ⌘'s stay Kode's (⌘C, ⌘V, ⌘A reach the terminal
through the Edit menu's text elsewhere). A ⌘clicked file opens in Kode at
its line; a program's notification (OSC 9, 777) is posted while Kode is in
the background (`Workspace.notify()`). Settings: the cursor and its
blinking. `konsoll.run` (an activation command, in no menu): a script of
this Mac run by sh in a new tab, for another plugin's `Workspace.runCommand()`
(SDK 1.18; Agents 0.2.0's sign-in). Left out for now: splits inside the page, Konsoll's agent status
(its socket is the app's), drag-and-drop transfers over ssh (their askpass
is Konsoll's executable), sessions restored with the folder.

### Sufflør

`suggesters` for every syntax (`"*"`). llama.cpp's `/infill` as llama.vim and
llama.qtcreator ask it: the lines around the caret (256 before, 64 after),
`n_indent`, `cache_prompt`, the longest prompt and predict times; chunks of
other places in `input_extra` (the document left, this one far above and
below; those like the lines sent dropped; the newest that fit in a slot's
context, `/props`' `n_ctx`: the server refuses a request past it); answers cached by context; one
request at a time, a newer one replacing it; none while typing in the middle
of a line (more than 8 characters after the caret) unless asked. Settings:
the endpoint, API key, model, on as one types, the sizes and times. A
`statusItems` entry (SDK 1.5): the last answer's speed in tokens per second
(llama.cpp's `timings`; an empty answer, as after a suggestion taken, keeps
the last), dimmed while a request is on its way; its help tag
the model (the settings', else the server's `/props`: its file's name), the
tokens predicted and the prompt's, their times and the tokens cached; a
failure as a warning. A `settingsPage`: Test Connection (the server's
`/props`: connected and its model, or why not) and a field to try it in (a
suggestion after its text once typing pauses, faint; Tab takes it), with
its speed. Not planned for now (no way to test them here):
Ollama (`/api/generate` with `suffix`), Codestral (`/v1/fim/completions`),
OpenAI-compatible APIs with a FIM template.

---

## 12. Stages

Each ends with something usable and tested; none depends on a later one.

| Stage                                                                | Status |
| -------------------------------------------------------------------- | ------ |
| P0 — The SDK library and the host                                    | ✅     |
| P1 — Plugins found, enabled, loaded; commands                        | ✅     |
| P2 — Toolbars and presenters; Markdown                               | ✅     |
| P2b — Previews and viewers in a split; Images                        | ✅     |
| P3 — Packaging: `kode_add_plugin()`, the SDK's release, the template | ✅     |
| P4 — Installing: the registry, Settings > Plugins                    | ✅     |
| P5 — The window's places: panel, sidebar, status bar, settings       | ✅     |
| P6 — Processes, JSON-RPC, HTTP, secrets                              | ✅     |
| P7 — Decorations, diagnostics, the diff view; Git                    | ✅     |
| P8 — Inline completion; Sufflør                                      | ✅     |
| P9 — Building; CMake                                                 | ✅     |
| P10 — Agents (ACP)                                                  | ✅     |
| P11 — A terminal; Konsoll                                            | ✅     |

### P0 — The SDK library and the host ✅

Done: `sdk/` — `libKodeSdk.1.dylib` (SDK 1.0, its own version), the QML
module `Kode.Sdk` (built into `sdk/qml`, Kode's qmllint import path),
hidden symbols and `KODE_SDK_EXPORT`, embedded in `Kode.app` with rask's.
`Host` (`Kode/Sdk/Host.h`: what plugins may ask, by document ids; it owns
the `Workspace`; not part of the SDK's compatibility), `Workspace`
(singleton: the documents, most recent first, the active one and folder,
`document(url)`, `open(url, line, column)`, opened/closed/saved),
`DocumentRef` (url, name, syntax, modified, loading, remote, `version`,
length, lines; `text()`, `textRange()`, `line()`; `applyEdits()` — by
position, apart, for a version, one undo step —, `save()`; made and
deleted by the Workspace, a closed one gone after `closed()`), `Files`
(read, write — its folders made —, stat — a missing file an entry that
does not exist —, list; here on a worker, on a host through its agent; C++
callbacks by `std::expected`, QML's `(error, value)`; nothing called once
its context is gone). Kode's side: `src/plugins/PluginHost` (QML
singleton, the `Host` over `OpenDocuments`, `Document` and
`remote::files`); `Main.qml` binds the active window's document and folder
to it and opens what a plugin asks (`openRequested`).
Moved to P2, where a plugin first needs them: `ViewRef` (done there);
`Highlighting` and `Images`, which no plugin has needed (section 13). `Plugin` (a plugin's own id and settings) comes with P1.
Tests: `tst_sdk` (the documents followed, text, edits in one undo step, a
stale version and edits that do not fit refused, the active document and
folder, opening, files here, the same from QML), `tst_remote`'s
`reachesAHostsFilesForPlugins` (write, read, stat, list on the stand-in
host).

### P1 — Plugins found, enabled, loaded; commands ✅

Done: `src/plugins/Manifest` (`readManifest()`: id, version, module
`KodePlugins.<Name>`, the SDK's major and minor, commands prefixed by the
id, known menus, shortcuts that parse, `when` as `syntax`/`scheme` `==`/`!=`
joined by `&&`, setting types) and `Plugins` (QML singleton, PluginHost's):
the installed folder (`AppDataLocation/Plugins`), each subfolder named by
its id, then `--plugin-folder`/`KODE_PLUGIN_PATH` replacing an installed
one of the id; those turned off (`plugins/disabled`); activation by a
command, the active document's syntax and `folderContains` (stat'ed in the
active folder); the import path, `loadFromModule(module, service)`, the
service kept for the launch; the crash guard (`plugins/loading`), safe mode
(`--safe-mode`, ⌥ held). `PluginCommands` per menu, from the manifests
before any plugin loads, only those whose `when` holds (a native menu does
not follow hidden items), the shortcuts Kode's own menus use taken away
(`reserveShortcuts()`, the first window's; listed as conflicts);
`PluginMenuItem.qml` in File, Edit, View, Navigate and a Tools menu made
when it has any. `Kode.Sdk`: `Plugin` (attached: id, name, version, folder,
service, `setting()`/`setSetting()`), `Command` (`name`, `triggered()`),
`PluginService` (in QML, so a plugin may name its file `Service.qml`).
Settings > Plugins: each one found, on/off, why refused, being made, the
shortcuts it gave up. `tests/plugins/hello` (QML and C++), `tst_plugins`.

`src/plugins/Plugins` (QML singleton): manifests read and checked, the
enabled set, activation events, the import path, `loadFromModule()`, the
`service`, the crash guard, `--plugin-folder`/`KODE_PLUGIN_PATH`, `--safe-mode`.
`commands` in the menus (and the new Tools menu), with `when` and
shortcuts. A plugin built in Kode's tree for the tests,
`tests/plugins/hello` (a command, a service, its settings). Settings >
Plugins with the installed ones only (on/off, why refused).
Tests (`tst_plugins`): a manifest refused for each reason, activation by
command and by syntax, not before; the crash guard disabling the one that
was loading; the menu built from the manifest without loading the plugin.
**Done when:** `hello` loads from its build folder, its command runs from
the Tools menu, a broken manifest is listed with its reason.

### P2 — Toolbars and presenters; Markdown ✅

SDK 1.1: `LineLook`, `Presenter`, `ViewRef`; the manifest's `toolbars` and
`presenters` by syntax (`Plugins.toolbarFor()`, `presenterFor()`: made
on activation, one presenter per document, gone with it; their errors in
Settings > Plugins); `EditorPane` shows the toolbar under the bar
(`PluginView`, the `ViewRef` over its editor) and binds the presenter;
`EditorView` presents lines (section 11, Markdown), the caret's raw.
Markdown written in its repository (`../kode-markdown`), loaded with
`--plugin-folder ../kode-markdown/build`; its tests: each construct's
look, the toolbar's edits.
SDK 1.9: `LineLook::Joined`, a block's lines shown as typed together while
a caret is on one (`EditorView::joinedLines()`): Markdown's drawings.
SDK 1.4: `Presenter.linesChanged(first, last)`, so an edit costs what it
touches: the editor counts again and lays out only those lines (`changed()`
still lays out all of them). Markdown parses once the edits of an event
settle, on a worker past 256 KB, and tells only the lines that look
otherwise. Edits reach the SDK's documents only once a plugin is active
(`PluginHost::followEdits()`): without plugins typing costs nothing more.

### P2b — Previews and viewers in a split; Images ✅

Section 8 in Kode (`EditorPane`'s `Loader`, viewed documents in
`OpenDocuments`, the session). Images written in its repository, loaded
with `--plugin-folder`.
Tests: a viewer chosen before the system's app, the session restoring it
and falling back without the plugin.
**Done when:** a PNG in the sidebar opens in a split, on a host's folder
too.
**Status:** viewers done in Kode (tests: chosen by type and extension, a
host's file too; a viewed document's saving through its views; turned
off, no longer chosen); previews (chosen before a viewer of the type, the
text read and edited through `ViewerRef.document`); a package a viewer
shows (an `.icon`) a file in the sidebar and from the Finder. ✅ Images
(`rask-project/kode-images`, SDK 1.3) released as 0.1.0 with Kode 1.5.0
beta 4: images, SVG previews and Icon Composer icons (section 11).

### P3 — Packaging ✅

✅ `kode_add_plugin()` (the manifest checked in CMake, not by a JSON schema),
the zip; ✅ `KodeSdk-<version>-macos-arm64.tar.xz` from `release.yml`;
✅ the exported symbols against the last released SDK in `ci.yml`
(`tools/check-sdk-abi.sh`); ✅ Markdown (`rask-project/kode-markdown`) on it,
its CI and release workflows; ✅ `rask-project/kode-plugin-template` (a
GitHub template: Sort Lines, a command with a QML service and C++)
(CI: build against the SDK artifact, qmllint, tests; release: the zip).
Markdown and Images moved onto it, each releasing its zip from a tag
(Images 0.1.0); the workflows install Qt's image formats
(`qtimageformats`), as Kode bundles them.
**Done when:** a tag on `kode-markdown` publishes a zip that Kode
loads unpacked.

### P4 — Installing ✅

`rask-project/kode-plugins` and its signed index (Pages, the Publish
workflow); `PluginIndex` and `PluginArchive` (download, SHA-256, `ditto`,
the checks, the rename); Settings > Plugins' Available, Update, Remove, Install from
File….
Tests: a zip with `..`, a link out, a wrong SHA-256, a manifest of another
id, a newer SDK — each refused, nothing left behind; an update replacing
the old version.
**Done when:** Markdown and Images install from Settings on a Kode that
never had them.
**Status:** ✅ Install from File… (`PluginArchive`; tests: a zip
installed over an older version, in its place in the list; refused without
a manifest, with another id, without one folder at the top, not a zip —
nothing left behind). ✅ The signed index (`PluginIndex`), Available,
Update and Remove (tests: an index read, its newest release for this SDK, one
changed or signed by another key refused; installed and updated from a local
server; a download of another SHA-256, larger than listed, of another id or
version, or missing — refused, nothing left behind; removed at once, or when
Kode opens again for a loaded one). ✅ `rask-project/kode-plugins`.

### P5 — The window's places ✅

`panelPages`, `sidebarPages` (the sidebar's row of pages), `statusItems`,
`settingsPage` (a component under the manifest's settings), `Notification`
(SDK 1.5). Each place's component given the window's `folder`, made only
while shown (`Plugins.placeComponent()`, only a manifest's places; the
plugin activated then); the pages listed from the manifests, the status
items only for active plugins; each list's signal only when it changed
(making a page activates its plugin: no binding loop). Tests: `hello` with
one of each (`tst_plugins::placesPagesAndItems`), the manifests refused
(`refusesManifests`), `tst_sdk::showsTheLatestNotification`.
**Done when:** a plugin can place a page in the panel and the sidebar, an
item in the status bar and a section in Settings.

### P6 — Processes, JSON-RPC, HTTP, secrets ✅

`Process` (here and through `RemoteProcess`, the search paths), `JsonRpc`
(Content-Length and lines; `LanguageServer` keeps its own framing),
`Http` (NSURLSession, streaming, SSE), `Secrets` (Keychain).
Tests: a process' lines here and through the stand-in host, JSON-RPC both
framings against a stand-in, an HTTP stream from a local server, a secret
stored and read.
**Done when:** a plugin can run a program where the folder is, talk JSON-RPC
to it, stream an HTTP answer and keep a key.
**Status:** ✅ `Http` (SDK 1.3; tests: a chunked stream read by lines,
a POST's body and headers with an error status, a refused connection, an
abort, a reply destroyed while running — against a local server). ✅
`Process`, `JsonRpc`, `Secrets` (SDK 1.5; tests: a program's folder,
environment, lines, stderr and exit code; stdin; a missing program; one
stopped; on a stand-in host through the agent; one started before the
login shell's PATH is read, waiting for it with its input kept; JSON-RPC both framings
against `cat` — a request, an error, a notification, one failed when the
program ends —, from QML; secrets stored, replaced, removed; a secret
setting in the Keychain, an old one moved there).

### P7 — Decorations, diagnostics, the diff view; Git ✅

`decorations` in `EditorView`, `fileDecorations` in `FileTree`,
`diagnostics` by source in `TextDocument`, `Diff` and `DiffView`. The Git
plugin (section 11), in the stages of `docs/GIT.md`.
Tests: decorations moved by edits and drawn only in view; a plugin's
diagnostics beside the server's and the linter's, each replacing its own;
the tree's decorations by path.
**Done when:** on a git project (here and on a host) the changes show in
the sidebar, the gutter and the tree, and a commit can be made.
**Status:** ✅ SDK 1.6's lines (`DocumentRef.setMarks()`, `setLabels()`
with a tip component, `setBands()`, `setActions()` — buttons above a line's
text, each tinted by its `color`, a click `actionTriggered(line, key)` —, `labelColumn`; `LineMark`,
`LineLabel`, `LabelRun`, `LineBand`, `LineAction`): the editor's `Decorations` (tests: moved by
edits, an edited line's label, the annotation on the caret's line only, the
column widening the gutter; from a plugin through `PluginHost`). ✅ Git's
G1 (`kode-git`: blame, its tip, the branch item). ✅ `Files::decorate()`
(`FileDecorations`), `Diff::lines()`, a mark's tip (`setMarks(marks, tip)`,
`LineMark::RemovedBelow`; ✅ SDK 1.7 `LineMark::Conflict`, in the error color; the minimap shows each line's mark at its left edge), Next/Previous Change, `DiffView`
(`Workspace.compare()`: side by side, read-only, or inline; the changed
words inside lines), `Workspace.openFolder()` (a folder in its window), `closeFolder()` (its
windows and documents closed, unsaved ones asked about; `folderClosed()`),
`followMove()` (a folder the plugin moved: its documents and windows follow),
`openText()` (a file's text as it was, read-only: a revision),
`merge()` (a file's conflicts in Kode's merge editor; `mergeCompleted()`
gives the result back),
`activeView` (the active split's editor: its selection), `Plugin.showPage()`
(one of its pages shown in the active window). ✅ SDK 1.7: `Plugin.setContext()` (a
command's `when` on the plugin's own state: Accept Current/Incoming/Both in
the editor's right-click menu only inside a conflict), `ViewRef.escapePressed()`
(the blame column closed by Escape), `LineMark::Conflict` (the gutter and the
minimap); the documents pop-up and Ctrl+Tab show each file's decoration (its
letter, and its color in the switcher). ✅ SDK 1.8: diagnostics by source
(`Diagnostics`, `Problem`; `TextDocument::setSourceDiagnostics()`, kept by
`PluginHost` by source and file for documents not open yet; tests:
`tst_sdk::showsAPluginsProblems` — beside the server's, each source replacing
its own, past the text left out, moved by edits, back after new text, a file
opened after; `reachesTheSdkFromQml` from QML).

### P8 — Inline completion; Sufflør ✅

Ghost text in `EditorView` (a row's suggestion laid out with it; Tab, ⇧Tab,
⌥→, Escape), the provider's request on a pause and its cancelling. The
Sufflør plugin against llama.cpp's server with Qwen2.5-Coder.
Tests (`tst_editorview`): ghost text shown, accepted whole, by line or by
word, kept while typed over, gone on a move, late answers dropped; no
request while typing.
Status: ✅ SDK 1.2's `Suggester` (and `DocumentRef.lineAt()`/`lineStart()`),
the editor's side, Edit > Suggest, the manifest's settings in Settings >
Plugins (a slice of P5); ✅ `rask-project/kode-sufflor` with llama.cpp;
✅ the API key in the Keychain (a `secret` setting, P6); ✅ the status item
(tokens per second; the model and timings in its help tag: `Activity`); ✅
Settings' test (`ServerTest`: the connection, the model, a field to try); ✅ the
chunks of other places within a slot's context (`/props`' `n_ctx`); ✅ tests
against a stand-in server (`tst_infill`); ✅ `editor-bench` (`suggester`: a
suggestion shown costs 0.1–0.5 ms a keystroke, `docs/editor-bench.md`);
other providers not planned for now (none can be tested here). Released as
Sufflør 0.2.0 (SDK 1.5), in the index.
**Done when:** suggestions from a local Qwen appear as one pauses and Tab
takes them; typing costs nothing more than before (`editor-bench`).

### P9 — Building; CMake ✅

`Workspace.buildFolder` into `LanguageServers` and `Linters`. The CMake
plugin, its errors through `Diagnostics` (P7).
**Done when:** Kode's own project configures, builds and runs from Kode,
its errors in the documents, clangd on the chosen build.
**Status:** ✅ SDK 1.10's `Workspace.setBuildFolder()` (tests:
`tst_sdk::choosesABuildFolder`). ✅ `rask-project/kode-cmake`, released as
0.1.0 and validated (2026-12-08, tried on Kode's own project):
presets and build folders, Configure/Build/Run/Clean/Stop (Tools; ⇧⌘C, ⌘B, ⇧⌘R,
⌘.), the targets from CMake's File API, the status item, the Build Output
page, errors through `Diagnostics`, the CMake Settings page (the cache and
the initial configuration), running and deploying (`docs/CMAKE.md`:
run settings, build presets and targets, devices — SSH, Android —, Deploy;
all six stages), tests through ctest (the Tests page, Run Tests ⌥⌘U, Run
Failed Tests ⌥⇧⌘U, Run Test at Cursor ⌃⌥⌘U; GoogleTest's and QtTest's
failures in the documents: `docs/CMAKE.md`, T1); tests: `tst_cmake`, the
output's formats, presets, the codemodel, the cache and its edits, the
commands, an SSH device, ctest's list, progress and JUnit results. CMake
apart from Qt (`docs/CMAKE.md`, D7): the
CMake plugin generic (New Build Folder's generator, compilers, toolchain,
prefix paths, search folders and cache variables), the Qt support its own
plugin, `rask-project/kode-qt`, released as 0.1.0 (New Qt Configuration: this Mac,
Android; Qt for Android as a platform), joined through SDK 1.10's `Builds`
(tests: `tst_sdk::registersBuildExtensions`, `kode-qt`'s `tst_qt`).

### P10 — Agents (ACP) ✅

The Agents plugin (section 11), with the review of edits in `DiffView`.
**Done when:** a prompt to claude-code-acp edits an open document after the
change is accepted, on a local folder and on a host's.
**Status:** ✅ `rask-project/kode-agents`, in the stages of `docs/AGENTS.md`
(A0–A17), all done: the ACP's registry (fetched with consent, cached) and
the agents configured in Settings; the Agent page (sessions as tabs, the
stream as Markdown through `kode-markdown` — the manifest's `depends` —,
plans, tool calls, permissions, the session's settings, `/` commands);
Kode answering files, writes (reviewed in `DiffView`) and terminals, here
and on a host; the document, selection and problems attached (SDK 1.11's
`DocumentRef.problems()`); the agent's sessions listed, resumed, deleted,
renamed; sign-in; elicitation; images and audio; MCP servers; plans by id,
notices, compaction, subagents; Follow (SDK 1.12's `Workspace.preview()`);
Ask Agent, `@` files and files dropped (SDK 1.13's `Files::find()`, the
sidebar's drag); review by change and Undo Turn (SDK 1.14's
`Workspace.review()`); a turn's end told while the user is elsewhere (SDK
1.15's `Workspace.notify()`); queued prompts, find in the conversation
(Rask's `TextMarks`), export (SDK 1.16's `Workspace.openNew()`); binary
distributions downloaded here and on a host, the registry refreshed daily;
one selection across a message's text and drawings, copied as Markdown;
released (Agents 0.1.0, Markdown 0.5.0) and in the index.

### P11 — A terminal; Konsoll ✅

The Konsoll plugin (section 11): Konsoll's embeddable terminal in a panel
page. Kode's side, SDK 1.17: `Workspace.shellCommand()` (a login shell on
a folder's host through Kode's connection: `remote::ssh::loginShellCommand()`,
`Hosts::loginShellCommand()`), the editor's font for plugins
(`PluginHost`'s `editorFontFamily`/`editorFontSize`, bound from `Main.qml`
to `Preferences`), the sidebar's right-click menu for plugins'
commands (`sidebar/context`, `Command.target`, `Plugins::run(command,
target)`), `Plugin.hidePage(page, folder)` (the page hidden in the windows on
that folder: the terminal's last tab closed).
**Done when:** a terminal opens in the window's folder from View, the
sidebar and the page's +, here and on a host's folder, ⌃C/⌃D and the
editor's shortcuts reach the shell, and the plugin is in the index.
**Status:** ✅ SDK 1.17 (tests: `tst_sdk::givesTerminalsTheirShellAndFont`,
`tst_plugins`' `sidebar/context`). ✅ `rask-project/kode-konsoll` 0.1.0
(Konsoll 3.8.1 beta 2's `terminal/`): the Terminal page, its tabs, the
three commands, the keys, file links, notifications, settings; tests:
`tst_shellstart`, `tst_tabs` (real shells), `tst_page` (the page loaded as
Kode loads it; skipped with a released SDK, whose Rask modules are types
only). ✅ Tried in Kode by hand; released as 0.1.0 with Kode 1.5.0 beta 14
(SDK 1.17), in `kode-plugins`' index.

---

## 13. Open decisions

- Plugins for Linux hosts' sides (a plugin's part running in `kode-remote`):
  not needed by any plugin above, which run processes there instead.
- Plugins depending on others (Markdown's view for other plugins), or the
  SDK keeps growing what they share. Answered for the Agents: `kode-agents`
  renders its chat through `kode-markdown` — the manifest's `depends`, a
  plugin off while a dependency is off (`docs/AGENTS.md`, section 3);
  done: section 3's `depends`.

### Planned, not built: until a plugin asks

Parts of the SDK first planned here that none of the plugins above needed;
each comes as a minor SDK version when one does (`AGENTS.md`: minimal, no
speculative API):

- `Highlighting.formats(text, syntax)`: a text's format ranges in the theme
  (and a read-only highlighted `CodeView`). Markdown's code blocks keep
  Kode's highlighting of the document; the Agents' chat shows code through
  `MarkdownView`.
- `Images` (`image://kodeimage/<url>`, a host's image through `Files`):
  Images reads its files through `Files` itself.
- `Workspace.reveal(url)`: a file shown in the sidebar's tree.
- `DocumentRef.lines(first, last)` and `textAround()`: `textRange()`,
  `line()`, `lineAt()` and `lineStart()` serve instead.

(A `sidebar/context` menu for commands, planned here, came with SDK 1.17 for
the Konsoll plugin's Open in Terminal.)
