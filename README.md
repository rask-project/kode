<p align="center"><img src="assets/kode.png" width="128" alt="Kode icon"></p>

# Kode

A native text and code editor for macOS, built in QML (Qt Quick) and C++23.

**Website: [rask-project.github.io/kode](https://rask-project.github.io/kode/)**

Kode is a fast, native Mac editor. It has syntax highlighting for more than
300 languages, splits, multiple carets, code folding and a file sidebar, all
in a see-through window. Its editing surface is a C++ item that draws
straight into Qt Quick's scene graph and lays out only the lines in view, so
typing and scrolling cost the same in a 1 KB file and in a 100 MB one.

> Kode is Norwegian for "code".

![Kode: the project's folder in the sidebar, C++ and QML side by side](docs/images/overview.png)

Part of the [rask-project](https://github.com/rask-project) family with
[Konsoll](https://github.com/rask-project/Konsoll) and Metronom, sharing
their native macOS parts through the [Rask](https://github.com/rask-project/rask)
modules.

## Features

- **Syntax highlighting** for more than 300 languages with KDE's
  [KSyntaxHighlighting](https://invent.kde.org/frameworks/syntax-highlighting),
  detected by name and shebang, in themes that come as a light and a dark
  pair (Kode, Atom One, ayu, Breeze, GitHub, gruvbox, Solarized).
- **Language servers** (clangd, qmlls, pyright, rust-analyzer, gopls and
  more, found on your shell's PATH): problems as you type, quick fixes
  (<kbd>⌥↩</kbd>), completion, Go to Definition (<kbd>F2</kbd>,
  <kbd>⌘</kbd>-click), Switch Header/Source (<kbd>F4</kbd>) and semantic
  colors in Qt Creator's palette.
- **Formatting and linting**: each language's formatter on <kbd>⌃⇧I</kbd>
  or on save (clang-format, qmlformat, ruff, prettier, rustfmt, gofmt and
  more), and **Analyze Project** (<kbd>⇧⌘B</kbd>) with clang-tidy, qmllint,
  ruff, shellcheck and eslint, every fix chosen and applied in one undo step.
- **Remote folders over SSH** (<kbd>⇧⌘K</kbd>): a folder on a Linux server or
  another Mac in the sidebar, its files and language servers on the host,
  Kode's agent installed there by itself.
- **Find File** (<kbd>⌘K</kbd>), as Qt Creator's Locate, and **Back and
  Forward through places**: where you edited, clicked or jumped from.
- **Splits, not tabs**, as in Qt Creator: split side by side or top and
  bottom, show the same document in two splits, go back and forward through
  what a split showed, and switch documents with <kbd>⌃Tab</kbd>.
- **Multiple carets**: <kbd>⌃D</kbd> adds the next occurrence, <kbd>⌥↑</kbd>
  <kbd>⌥↓</kbd> a caret above or below.
- **Code folding** by the language's regions or by indentation, and
  **Select Block** (<kbd>⌘U</kbd>), which grows the selection block by block.
- **A file sidebar** as Xcode's navigator: the Finder's icons and order, the
  file in view revealed, file operations in place.
- **Find and replace** with regular expressions, every match marked, and
  Replace All as one undo step.
- **Comments, indentation and re-indenting** by the language and the brackets.
- **Encodings and line endings** detected and kept, with 20 encodings to
  reopen or save with.
- **A Mac document app**: Open Recent, Open With and Open in Kode from the
  Finder, a sheet for unsaved changes, changes on disk reloaded, and the
  files each folder had open reopened with it; it can be the default editor.
- **A `kode` command** for the Terminal, as VS Code's `code`: `kode .`,
  `kode file`, even a file that doesn't exist yet.
- **Native look**: a translucent, blurred window, the system's accent and
  selection colors, SF Symbols, and light or dark.

### Language servers

Kode starts the language server of each file it opens. A wave marks each
problem, its message shows where the pointer rests, and <kbd>⌥↩</kbd> offers
the server's fixes, applied in one undo step. Completion comes as you type
or on <kbd>⌃Space</kbd>.

![A missing semicolon gets a wave; Option-Return inserts it](docs/images/quick-fix.gif)

![Completions for m_readings.la](docs/images/completion.png)

### Formatting and linting

<kbd>⌃⇧I</kbd> formats the document, or the selection, with its language's
formatter, chosen by the project's configuration file (`.clang-format`,
`pyproject.toml`, `.prettierrc`…); Settings ▸ Editor formats on save, only
the lines you edited where the formatter allows. Your own command, or the
language server, where none is found.

![Control-Shift-I formats a careless line with the project's .clang-format](docs/images/format-document.gif)

**Analyze Project** (<kbd>⇧⌘B</kbd>) runs each language's linter over the
project — clang-tidy with the compilation database, qmllint with each
module's options from the build, ruff, shellcheck, eslint — leaving out the
build folders and git submodules. Its findings go to **Apply Fixes**, in the
window's panel: grouped by check, each fix chosen or not, all applied in one
undo step (clang-tidy's formatted as `clang-tidy -fix` does). Files are also
linted as they open and save, their problems in the editor beside the
language server's. Drag the panel's header to put it at the right or at the
bottom; it works on remote folders too, with the host's tools.

![Analyze Project: clang-tidy's and ruff's findings by check in Apply Fixes, at the bottom of the window](docs/images/apply-fixes.png)

### Remote folders

File ▸ Connect to Server… (<kbd>⇧⌘K</kbd>) reaches a host over SSH — one from
your `~/.ssh/config`, or `user@host` — with your keys and config; a password
or passphrase is asked in a native dialog. Browse its folders and open one in
the sidebar: files open, save (checked against the version you opened) and
follow changes on the host, and the language servers run there, next to the
code and its build. Kode copies a small agent to the host on the first
connection (`~/.cache/kode/remote`) and replaces it when Kode is updated.
Settings ▸ Remote lists the hosts, signs in with one of your keys, says where
to look for language servers and which are missing, with the command to
install them for that host's distribution.

![A folder on a host in the sidebar, its C++ and QML open, clangd running there](docs/images/remote-editing.png)

<p align="center"><img src="docs/images/remote-connect.png" width="600" alt="Connect to Server, browsing a folder on devbox"></p>

### Navigation

<kbd>F2</kbd> or <kbd>⌘</kbd>-click goes to a definition, <kbd>F4</kbd>
between a header and its source, and each split's Back and Forward
(<kbd>⌃⌘←</kbd> <kbd>⌃⌘→</kbd>) go through the places it went through.
<kbd>⌘K</kbd> finds a file of the folder by name.

![Go to Definition with Command-click, then Back and Forward](docs/images/navigation.gif)

![Find File listing the files that match "fore"](docs/images/find-file.png)

### Multiple carets

Put the caret on a word and press <kbd>⌃D</kbd>: Kode selects it, then adds
each next whole-word occurrence with a caret of its own. Typing, deleting,
pasting and moving by word happen at every caret, as one undo step.
<kbd>⌥↑</kbd> / <kbd>⌥↓</kbd> add a caret on the line above or below
(<kbd>⌥⇧</kbd> for a block selection); <kbd>esc</kbd> goes back to one.

![Control-D adds the occurrences of a word, and typing renames them all](docs/images/multiple-carets.gif)

### Code folding

<kbd>⌥⌘←</kbd> folds the block at the caret and <kbd>⌥⌘→</kbd> opens it, as
in Xcode. You can also click the markers in the gutter. Blocks come from the
language's folding regions, or from indentation for Python and YAML. Going
to a hidden line opens its fold.

![Folding a loop with the keyboard and a function from the gutter](docs/images/code-folding.gif)

### Select Block

<kbd>⌘U</kbd> selects the lines inside the block at the caret, then the whole
block, then the one around it, as Qt Creator's Select Block Up.
<kbd>⇧⌘U</kbd> steps back.

![Command-U grows the selection block by block, Shift-Command-U steps back](docs/images/select-block.gif)

### Find and replace

<kbd>⌘F</kbd> opens the find bar under the split's bar and <kbd>⌘R</kbd>
opens it with replace. It can match case and use regular expressions, with
`$0`…`$9` in the replacement. <kbd>⌘G</kbd> / <kbd>⇧⌘G</kbd> move between
matches, and <kbd>⌘L</kbd> goes to a line (`42` or `42:7`).

![The find bar searching "sum", every match marked](docs/images/search.png)

### Sidebar

Open a folder and it fills the window's sidebar (<kbd>⌃⌘S</kbd> hides it).
The right-click menu has New File, New Folder, Rename, Duplicate, Move to
Trash, Cut, Copy and Paste (with the Finder too), Copy Path and Reveal in
Finder. Documents that are open follow the files you rename or move.

<p align="center"><img src="docs/images/sidebar.png" width="600" alt="The sidebar's right-click menu"></p>

### Switching documents

<kbd>⌃Tab</kbd> lists every open document, the split's most recent first.
Keep <kbd>⌃</kbd> held and press <kbd>Tab</kbd> to move down the list;
releasing <kbd>⌃</kbd> shows the selected document.

![The Control-Tab switcher over a Python file](docs/images/document-switcher.png)

### Light and dark

The window follows the app's appearance (light, dark or as the system), and
so does the theme's version.

![Kode in light mode](docs/images/overview-light.png)

### Settings

<kbd>⌘,</kbd> opens Settings:

- **Appearance**: the appearance, the window's blur and opacity, and a
  transparent code area.
- **Editor**: the font, the theme, wrapping, invisibles, indent guides,
  indentation for new documents, and re-indenting and formatting on save.
- **Files**: hidden files, the sidebar's size and syncing it with the editor.
- **Language Servers**: on or off, where to look for them, clangd's threads,
  your own servers, and each language's server found or how to install it.
- **Formatters** and **Linters**: each language's tool found or how to
  install it, your own commands, and linting files as they open and save.
- **Remote**: the hosts, signing in with a key, where each host's language
  servers are, and which it has or how to install them there.

![The Appearance, Editor and Files sections of Settings](docs/images/settings.png)

![Settings, Language Servers](docs/images/settings-lsp.png)

![Settings, Formatters: clang-format, qmlformat and ruff found](docs/images/settings-formatters.png)

![Settings, Linters: clang-tidy, qmllint, ruff and shellcheck found, eslint with its install command](docs/images/settings-linters.png)

![Settings, Remote: a host's language servers, a missing one with its apt command](docs/images/settings-remote.png)

## Keyboard

| Keys                                                          | Action                                             |
| ------------------------------------------------------------- | -------------------------------------------------- |
| <kbd>⌘N</kbd> / <kbd>⇧⌘N</kbd>                                | New document / new window                          |
| <kbd>⌘W</kbd> / <kbd>⇧⌘W</kbd> / <kbd>⌥⌘W</kbd>               | Close document / all documents / the window        |
| <kbd>⌘D</kbd> / <kbd>⇧⌘D</kbd> / <kbd>⌥⌘D</kbd>               | Split side by side / top and bottom / remove split |
| <kbd>⌃Tab</kbd>                                               | Switch documents                                   |
| <kbd>⌃⌘←</kbd> / <kbd>⌃⌘→</kbd>                               | Back / forward                                     |
| <kbd>⌃⌘S</kbd>                                                | Show or hide the sidebar                           |
| <kbd>⌘F</kbd> / <kbd>⌘R</kbd> / <kbd>⌘G</kbd> / <kbd>⌘E</kbd> | Find / replace / next match / use selection        |
| <kbd>⌘K</kbd>                                                 | Find file                                          |
| <kbd>⌘L</kbd>                                                 | Go to line                                         |
| <kbd>F2</kbd> / <kbd>⌘</kbd>-click, <kbd>F4</kbd>             | Go to definition, switch header/source             |
| <kbd>⌥↩</kbd> / <kbd>⌃Space</kbd>                             | Quick fix / completions                            |
| <kbd>⌃⇧I</kbd> / <kbd>⇧⌘B</kbd> / <kbd>⌥⇧↩</kbd>              | Format / analyze project / apply fixes             |
| <kbd>⌥⌘0</kbd> / <kbd>⇧⌘Y</kbd>                               | Show or hide the right / bottom panel              |
| <kbd>⌘1</kbd>… / <kbd>⌥⌘1</kbd>… / <kbd>⌃⌘1</kbd>…           | A bottom panel / right panel / sidebar page        |
| <kbd>⌥⌘S</kbd>                                                | Save all                                           |
| <kbd>⌃D</kbd>, <kbd>⌥↑</kbd> / <kbd>⌥↓</kbd>                  | Add a caret                                        |
| <kbd>⌘U</kbd> / <kbd>⇧⌘U</kbd>                                | Select block / step back                           |
| <kbd>⌘/</kbd> / <kbd>⌥⌘/</kbd>                                | Line / block comment                               |
| <kbd>⌥⌘←</kbd> / <kbd>⌥⌘→</kbd>                               | Fold / unfold                                      |
| <kbd>⌘[</kbd> / <kbd>⌘]</kbd> / <kbd>⌃I</kbd>                 | Outdent / indent / re-indent                       |
| <kbd>⌘+</kbd> / <kbd>⌘-</kbd> / <kbd>⌘0</kbd>                 | Bigger / smaller / actual size                     |

Holding <kbd>⌘</kbd>, <kbd>⌥⌘</kbd> or <kbd>⌃⌘</kbd> for a moment shows each page's number on its button.

## Performance

Kode's `EditorView` was measured against Qt Quick's `TextEdit` (Release
build, Apple M1):

|                     |     1 MB |   10 MB |   100 MB |
| ------------------- | -------: | ------: | -------: |
| Open to first frame |    32 ms |   33 ms |    83 ms |
| Worst keystroke     |  13.4 ms | 13.2 ms |  12.9 ms |
| Memory              |     3 MB |    9 MB |    32 MB |
| _TextEdit, open_    | _483 ms_ | _4.9 s_ | _19.6 s_ |

The method and every number are in [docs/editor-bench.md](docs/editor-bench.md).

## Install

Download `Kode-VERSION-arm64.dmg` (or `.zip`) from the
[Releases](https://github.com/rask-project/kode/releases) page and move
**Kode** to `/Applications`. Requires macOS 14.4+ on Apple Silicon.

The app is ad-hoc signed but not notarized by Apple, so Gatekeeper blocks the
first launch. Clear the quarantine flag once:

```sh
xattr -dr com.apple.quarantine /Applications/Kode.app
```

or open it, then choose **System Settings → Privacy & Security → Open
Anyway**.

### Updates

Kode updates itself: once a day it looks for a newer release, downloads it
in the background and installs it when you quit. **Kode ▸ Check for
Updates…** checks right away. **Settings ▸ Updates** turns the automatic
checks and downloads off and picks the channel: **Stable only** (the
default) or **Stable and beta**. Updates are signed, and they open without
the quarantine step above. (1.0.0 predates the updater: install the next
release by hand once.)

### The `kode` command

As VS Code's `code`: **Settings ▸ Files ▸ Command line tool ▸ Install**
links `/usr/local/bin/kode` to the script inside the app (macOS asks for
your password once). Then, in the Terminal:

```sh
kode .              # the current folder in the sidebar
kode src/main.cpp   # a file, in the running Kode
kode notes/new.md   # a file that does not exist yet: written when you save
```

### The Finder

Release builds offer Kode in **Open With** for text and code files and
folders, and add **Open in Kode** to the Finder's right-click menu (under
Quick Actions or Services). **Settings ▸ Files ▸ Default editor ▸ Make
Default** makes Kode open text and code files on a double click. Debug
builds leave all this out, so a development copy doesn't show up twice
next to the installed app (`-DKODE_FINDER_INTEGRATION=ON` turns it on).

## Building

Requires Qt 6.12, CMake 3.21+, Ninja and the Xcode command-line tools (a
C++23 compiler). KDE's Extra CMake Modules and KSyntaxHighlighting are
submodules, built once when the project is configured.

```sh
git clone --recurse-submodules https://github.com/rask-project/kode.git   # or: git submodule update --init
cd kode
cmake -B build/Qt_6_12_0_for_macOS_Debug -G Ninja \
  -DCMAKE_PREFIX_PATH=/opt/Qt/6.12.0/macos -DCMAKE_BUILD_TYPE=Debug
cmake --build build/Qt_6_12_0_for_macOS_Debug
ctest --test-dir build/Qt_6_12_0_for_macOS_Debug --output-on-failure
open build/Qt_6_12_0_for_macOS_Debug/Kode.app
```

`--target package-macos` makes the self-contained bundle in
`build/…/dist/Kode.app`; [docs/RELEASE.md](docs/RELEASE.md) covers releases.
[docs/ROADMAP.md](docs/ROADMAP.md) has the plan, and [AGENTS.md](AGENTS.md)
has the project's layout and rules. [docs/SCREENSHOTS.md](docs/SCREENSHOTS.md)
explains how the images above are taken. The website lives in [site/](site/).

## License

MIT — see [LICENSE](LICENSE).
