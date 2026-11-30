# README and site screenshots

The README and the site (`site/`, through `tools/site-assets.sh`) show the
images in `docs/images/`. This file lists what each one shows and how it was
taken, so they can be retaken when the UI changes.

## Prerequisites

- **Permissions** for the terminal that runs the script, in **System
  Settings ▸ Privacy & Security**: *Screen & System Audio Recording*
  (`screencapture`) and *Accessibility* (keys and clicks). Restart the
  terminal after granting them.
- Xcode command-line tools (`swiftc`), `ffmpeg` (`brew install ffmpeg`) and a
  configured build directory of the app.

## The `docshot.sh` script

`tools/screenshots/docshot.sh` (from Konsoll's) builds an isolated copy of
Kode, opens it on a demo project, drives it, and captures and converts the
images. Run it without arguments for the full command list.

| Command | What it does |
| --- | --- |
| `setup [BUILD_DIR]` | Builds the copy (default build dir `build/Qt_6_12_0_for_macOS_Debug`), the Swift helpers, the demo project, the settings and the backdrop |
| `session [dark\|light]` | Writes the demo session (the project in the sidebar, `Forecast.cpp` beside `ForecastView.qml`) and the appearance; the app must be stopped |
| `ssh-config` | Writes the copy's own `~/.ssh` again (sample hosts, one linked key; see *Remote images*) |
| `demo-build [BUILD_DIR]` | Configures and builds the demo project in its `build/` with that build's Qt, so clangd has its compilation database and Analyze Project its qmllint options (after `setup`, which copies the project anew) |
| `launch` / `stop` | Starts the copy (window at 60,90, 1560×880 pt) / quits it with the backdrop and the HUD |
| `backdrop on [IMAGE\|wallpaper]` / `backdrop off` | A click-through full-screen background behind the app: the gradient `setup` made, an image, or the wallpaper from `wallpaper` |
| `hud show X Y` / `hud say TEXT` / `hud off` | A caption pill for GIFs (the key being pressed) |
| `windows` / `place WINDOW X Y W H` / `front` | The app's windows (`ID X Y W H LAYER TITLE`), move or resize one (index or title), bring the app forward |
| `open FILE` | Opens a file in the running copy (the active split) |
| `click X Y [COUNT]`, `rclick X Y`, `move X Y`, `drag X1 Y1 X2 Y2 [HOLD_MS]` | Mouse input |
| `type [--enter] TEXT`, `key KEY [MODIFIERS]` | Keyboard input, e.g. `key d control`, `key left option,command` |
| `shot NAME [MARGIN]`, `shot-rect NAME X Y W H` | A PNG of the front window plus a margin of backdrop, or of any rectangle |
| `record NAME SECONDS [MARGIN \| X Y W H]`, `record-wait` | A screen recording in the background while the script acts |
| `gif IN OUT START DURATION [WIDTH]`, `png IN OUT [MAX_WIDTH]` | Optimized GIF (12 fps, 128 colors) and PNG (≤1600 px, 256 colors) |

Coordinates are points with (0,0) at the top-left of the built-in display;
read them off `windows` and a `shot`. Files go to `$KODE_DOCS_DIR` (default
`/tmp/kode-docs`), shots and recordings to its `shots/` folder.

### What it takes care of

- **Settings.** The copy is built with the organization domain
  `rask-project-docs.github.com`, so it reads and writes
  `com.github.rask-project-docs.Kode` (preferences, session, recent
  documents) instead of yours; its bundle id is
  `com.github.rask-project.kode.docs`. `setup` patches `main.cpp`, builds,
  copies the app and restores `main.cpp` (it refuses to run when `main.cpp`
  has local changes), then rebuilds the build directory from the clean
  sources. It takes your editor font; the rest is fixed (13 pt, theme Kode,
  transparent code area, large sidebar).
- **The demo project.** `tools/screenshots/demo/aurora` (a small weather
  station in C++, QML and Python, kept out of `tools/format-code.sh`) is
  copied to `$KODE_DOCS_DIR/home/aurora`, so no path of yours shows. Its
  `.clang-format` and `.clang-tidy` give Format Document and Analyze
  Project something to work with (five clang-tidy findings, one ruff's).
  Run `demo-build` after `setup`, or clangd marks every Qt include.
- **The see-through window.** Whatever is behind it shows through, so keep
  the backdrop on: `backdrop on` puts a neutral gradient behind the app (no
  personal wallpaper or windows), and `shot` captures a screen rectangle, so
  menus and popups are included.

### Example: a screenshot and a GIF

```sh
D=tools/screenshots/docshot.sh
$D setup                       # once, or after changing the app
$D launch
$D backdrop on

# The overview: the caret on a word, its occurrences marked
$D click 590 606               # "readings" on line 26 of Forecast.cpp
$D move 1400 1000              # the pointer out of the way
$D shot overview
$D png /tmp/kode-docs/shots/overview.png docs/images/overview.png

# Multiple carets, the keys in the HUD, cropped to the left split
$D click 743 444               # "readings" on line 17
$D hud show 640 800
$D record carets 14 300 340 680 470
$D hud say '⌃D   select the word'; $D key d control; sleep 1.2
for i in 1 2 3; do $D hud say '⌃D   add the next occurrence'; $D key d control; sleep 0.9; done
$D hud say 'type once, edit every caret'; $D type 'samples'; sleep 1.5
$D hud say 'esc   back to one caret'; $D key escape; sleep 1.5
$D hud say ''
$D record-wait
$D gif /tmp/kode-docs/shots/carets.mov docs/images/multiple-carets.gif 1 12.5 900

$D stop
```

In the 1560×880 window, line *N* of the left split is at y ≈ 372 + (*N* −
13) × 18 pt, its text from x ≈ 380 and its fold markers at x = 358.

## Shot list

| File | What it shows | How |
| --- | --- | --- |
| `overview.png` | Dark: the project in the sidebar, `Forecast.cpp` beside `ForecastView.qml`, the caret on `readings` (its occurrences marked, the loop's indent guide in the accent color) | `session dark`, click line 26 |
| `overview-light.png` | The same in light mode | `session light` |
| `multiple-carets.gif` | ⌃D on `readings` four times, `samples` typed, Escape | Above; `key z command` undoes it |
| `code-folding.gif` | ⌥⌘← on the `for` loop, ⌥⌘→, then the gutter marker of `pressureSlope` twice | Caret on line 25; markers at 358,462 |
| `select-block.gif` | Light: ⌘U four times from line 28, ⇧⌘U twice | Recorded after `overview-light` |
| `search.png` | ⌘F `sum` from line 23: 1 of 14, the matches marked | Caret clicked at 383,372 |
| `find-file.png` | ⌘K, `fore` typed: `Forecast.h`, `Forecast.cpp`, `ForecastView.qml` with their paths | Click the editor first |
| `completion.png` | `m_readings.la` typed on a new line after line 74: the list under the caret | Cropped to the left 940×936 px; Escape, `key z command` three times |
| `quick-fix.gif` | The `;` of line 28 deleted, the pointer on the wave (its message), ⌥↩, ↓, ↩ | `record quickfix 19 250 340 640 640`; `gif … 1 17.5 640` |
| `navigation.gif` | ⌘L 75, ⌘ held over `pressureSlope`, ⌘-click, ⌘-click on `Reading`, Back ×3, Forward | `record navigation 26 250 90 640 880`; `gif … 1 24.5 560`; Back at 332,115 |
| `format-document.gif` | `int  clamped( int v ){return v<0?0:v;}` typed on line 15, Escape, ⌃⇧I: one line as the demo's `.clang-format` writes it | Caret at 700,408; `hud show 640 640`; `record format 11 311 300 660 380`; `gif … 0.5 10 660`; ⌘Z until clean |
| `apply-fixes.png` | ⇧⌘B with the panel at the bottom: the findings by check, `modernize-use-nodiscard` opened on its three fixes | After `overview`; wait ~25 s; open the check's arrow at 648,780 |
| `settings-formatters.png` | Settings ▸ Formatters: the first three formatters | ⌘,; the editor `place`d by its title out of the way, Settings at 400,200; `shot NAME 40`; cropped to the top 592 px (the rows below show tools under your home folder) |
| `settings-linters.png` | Settings ▸ Linters: four linters found, eslint with its install command | As above, not cropped |
| `settings-lsp.png` | Settings ▸ Language Servers, scrolled to Custom servers and Servers | `shot NAME 40` |
| `document-switcher.png` | ⌃Tab over `fetch_readings.py`, seven documents listed | `open` `Forecast.h`, `main.cpp`, `stations.json`, `fetch_readings.py`; hold Control with `osascript -e 'tell application "System Events"' -e 'key down control' -e 'key code 48' -e 'delay 3' -e 'key up control' -e 'end tell' &`, `shot` after 1.6 s |
| `sidebar.png` | The right-click menu on `Forecast.h` | `rclick 160 309`, cropped to the left 1500×1380 px |
| `remote-servers.png` | Connect to Server before connecting: the copy's sample hosts | ⇧⌘K; cropped to the panel (`sips -c 1120 1200 … --cropOffset 250 1040`) |
| `remote-connect.png` | Connected to `devbox`, browsing `aurora` | Connect, double-click `aurora`; cropped as above |
| `remote-editing.png` | `aurora` on the host in the sidebar, its `Forecast.cpp` and `ForecastView.qml` open from there, clangd running on the host | Open Folder, open both from the sidebar, the host's Qt folders added in Settings ▸ Remote |
| `settings-remote.png` | Settings ▸ Remote scrolled to the host's folders and servers; Go missing with its `apt` command | `shot NAME 40` |
| `settings.png` | Settings' Appearance, Editor and Files sections side by side | ⌘,; the editor window `place`d out of the way; `shot NAME 40` per section, each scaled to 800 px, `hstack` |

### Remote images

They need a real host and keep yours out of sight: the copy runs with
`HOME=$KODE_DOCS_DIR/home`, whose `.ssh` (`setup`, or `ssh-config` alone) has
only sample hosts (`KODE_DOCS_SSH_HOSTS`, default `devbox staging
build-server`) and one key linked from yours (`KODE_DOCS_SSH_KEY`, default
`id_ed25519`). ssh still reads your `~/.ssh/config`, so the host used must be
an alias there (a temporary `Host devbox` block, removed afterwards); copy
`demo/aurora` to the host and configure it with CMake
(`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`) so clangd has its compilation
database. Capture only inside `aurora`: the host's home folder lists its own
files.

Before committing, check every image for anything personal: paths under
your home folder, host and key names, recent folders, other apps' windows or
notifications, and the menu-bar clock.
