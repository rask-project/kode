# Kode — Formatting and linting

A plan for formatting documents with each language's formatter, and for
showing and fixing a linter's findings, local and on a host over SSH
(`docs/REMOTE.md`).

Status: **proposal**, not yet a stage of `ROADMAP.md`. Stages are marked
✅ done · 🚧 in progress · ⬜ not started.

---

## 1. Where it starts

What Kode has today (Stage 11, A5–A6):

| Piece | State |
|---|---|
| Diagnostics | `textDocument/publishDiagnostics`, versioned; a wave, a help tag, the status bar's count and list |
| Quick fixes | `textDocument/codeAction` at the caret or selection (⌥↩), one at a time, a native menu; `applyEdit()` makes a `WorkspaceEdit` one undo step per file (`TextDocument::replaceEach()`) |
| Indentation | Re-Indent (⌃I) and re-indenting the edited lines on save (`Preferences.reindentOnSave`), by brackets, no language knowledge |
| Server settings | `workspace/configuration` answered empty |
| Finding programs | the servers' table, looked for in `searchFolders` then the login shell's PATH; on a host by `process/which`; install commands here (Homebrew) and per distribution (`HostInstall`) |
| Remote | the servers run on the host (`RemoteProcess`); `process/spawn` drops stderr |

Missing: formatting of any kind, the linter behind a diagnostic (`source`,
`code`), and fixing many findings at once.

---

## 2. Principles

- **Kode has a formatter of its own: a table of each language's formatter**
  (`clang-format`, `qmlformat`, `ruff`, `prettier`, `rustfmt`, `gofmt`…),
  found and installed as the language servers are. It runs the program
  itself; it does not need a language server.
- **Order:** the user's command for the syntax, if set; else the table's
  formatter, if installed; else the language server's formatting, if it
  has one; else Format is disabled. A command set by hand **replaces** the
  table's, in every project and on every host.
- **The project's configuration files are the configuration.** Kode adds no
  style settings: `clang-format` reads `.clang-format`, `qmlformat`
  `.qmlformat.ini`, ruff `pyproject.toml`/`ruff.toml`, prettier
  `.prettierrc`, rustfmt `rustfmt.toml`, clangd's clang-tidy `.clang-tidy`.
  The same file gives the same result in Kode, in CI and on the command
  line. Kode only says *which* tool runs and *when*.
- **One undo step, the caret kept.** A format or a batch of fixes is one
  edit through `replaceEach()`, never `setText()`: the caret, folds,
  diagnostics and semantic tokens move with the text.
- **Never stale.** A result computed for a version of the document is
  dropped if it changed meanwhile.
- **Nothing blocks typing.** Processes and requests are asynchronous; a
  formatter's output is diffed off the GUI thread; saving waits for
  formatting only up to a timeout.
- **Remote is the same table.** The formatter runs on the host (the agent's
  `process` service), so it finds the host's tools and the project's files
  where they are.

---

## 3. The formatters

Kode's table (`src/format/Formatters.cpp`), by syntax, as `LanguageServers`'
`languages` and `serverGroups`: candidates in order, each a program and its
arguments, text on stdin, the formatted text on stdout. Placeholders, each
replaced inside an argument (never through a shell):

- `{file}` — the document's path: formatters look for their configuration
  from it and pick the dialect by its extension.
- `{first}`, `{last}` — a line range, 1-based, inclusive, for Format
  Selection and the edited lines on save; only in the range column.
- `{config}` — the nearest of the formatter's configuration files, found
  by Kode from the document's folder up; the argument is left out when
  there is none.
- `{edition}` — rustfmt only: the nearest `Cargo.toml`'s `edition`, as
  `cargo fmt` passes it (the argument left out without one).
- `{temp}` — for a formatter that reads no stdin: the text written to a
  temporary file of Kode's (outside the project: no watcher sees it), its
  output still read from stdout.

Checked in F0 (section 7) by running each one; the versions are those run.

| Languages | Formatter | Command | Range | Config | Install (Mac) |
|---|---|---|---|---|---|
| C, C++, Objective-C(++) | clang-format 19 | `clang-format --assume-filename={file}` | `--lines={first}:{last}` | `.clang-format`, `_clang-format` | `brew install clang-format` |
| QML | qmlformat 6.12 | `qmlformat -s {config} {temp}` | — | `.qmlformat.ini` | with Qt (`searchFolders`) |
| Python | ruff 0.17 | `ruff format --stdin-filename {file} -` | `--range={first}-{last}` | `ruff.toml`, `.ruff.toml`, `pyproject.toml` `[tool.ruff]` | `brew install ruff` |
| Python | black 26 | `black -q --stdin-filename {file} -` | `--line-ranges={first}-{last}` | `pyproject.toml` `[tool.black]` | `pipx install black` |
| JavaScript, TypeScript, JSON, CSS, HTML, YAML, Markdown | prettier 3.10 | `prettier --stdin-filepath {file}` | — | `.prettierrc*`, `prettier.config.*`, `package.json` `"prettier"` | `brew install prettier` |
| JavaScript, TypeScript, JSON, CSS | biome 2.6 | `biome format --stdin-file-path={file}` | — | `biome.json`, `biome.jsonc` | `brew install biome` |
| Swift | swift-format 6.4 | `swift-format format --assume-filename {file} -` | `--lines {first}:{last}` | `.swift-format` | with Xcode (`xcrun --find swift-format`) or `brew install swift-format` |
| Bash | shfmt 3.14 | `shfmt -filename {file}` | — | `.editorconfig` | `brew install shfmt` |
| Zsh | shfmt 3.14 | `shfmt -ln zsh -filename {file}` | — | `.editorconfig` | `brew install shfmt` |
| Lua | stylua 2.6 | `stylua --stdin-filepath {file} -` | — | `stylua.toml`, `.stylua.toml` | `brew install stylua` |
| TOML | taplo 0.10 | `taplo fmt --stdin-filepath {file} -` | — | `taplo.toml`, `.taplo.toml` | `brew install taplo` |
| CMake | gersemi 0.29 | `gersemi --stdin-filepath {file} -` | `--line-ranges {first}-{last}` | `.gersemirc` | `pipx install gersemi` |
| Rust | rustfmt 1.11 | `rustfmt --edition {edition}` | — | `rustfmt.toml`, `.rustfmt.toml` | `brew install rust` or `rustup component add rustfmt` |
| Go | gofmt (Go 1.27) | `gofmt` | — | — | `brew install go` |
| Terraform | terraform 1.17 | `terraform fmt -no-color -` | — | — | `brew install hashicorp/tap/terraform` |
| Java | google-java-format | `google-java-format -` | `--lines {first}:{last}` | — | `brew install google-java-format` |
| Kotlin | ktfmt 0.65 | `ktfmt --kotlinlang-style --enable-editorconfig --stdin-name={file} -` | `--lines={first}:{last}` | `.editorconfig` | `brew install ktfmt` |

What the runs showed, and the rules that follow:

- **Trust the exit code, never stdout on failure.** black, on a syntax
  error, exits 123 *and* writes the input back on stdout; every other one
  exits nonzero (1 or 2; gersemi 123) with the reason on stderr.
- **stderr is not an error.** taplo logs `INFO … found configuration file`
  on stderr when it succeeds; swift-format warns there without a `-`. stderr
  is shown only when the exit code says it failed.
- **Some format broken code.** clang-format exits 0 on a syntax error and
  formats what it can; the result is applied as any other (one undo step).
- **A range may grow.** clang-format's `--lines` formats the whole
  statements the lines touch (here a whole function body for one line); the
  edits are whatever it changed.
- **A bad configuration fails.** clang-format with a broken `.clang-format`
  exits 1 naming the file and line: shown as is.
- **qmlformat reads no stdin** (`-` is taken as a file name). It has `-s
  <file>` (the settings file to use instead of its own lookup): Kode passes
  the nearest `.qmlformat.ini` and a temporary copy of the text.
- **prettier refuses an extension it does not know** (exit 2, "No parser
  could be inferred"): the table maps only the syntaxes it parses.
- **shfmt reads Zsh** with `-ln zsh` (v3.14), not by the file name.
- **rustfmt on stdin is Rust 2015** unless told: `async fn` fails to parse.
  It reads `rustfmt.toml` from its working folder, not `Cargo.toml`: hence
  `{edition}`.
- **terraform colors its errors** (ANSI escapes): `-no-color`.
- **ktfmt defaults to Meta's style** (2 spaces): `--kotlinlang-style` is
  Kotlin's own guidelines (4), and `.editorconfig` overrides it with
  `--enable-editorconfig` and `--stdin-name`.
- swift-format comes with Xcode: found by `xcrun --find swift-format` when
  it is not on the search path.

Where a language has two (ruff/black, prettier/biome), the project's
configuration chooses: the formatter whose configuration file (the Config
column) is nearest from the document's folder up; with none, the first in
the table that is installed. `pyproject.toml` counts only with its section.
The lookup is made when formatting (a few `stat`s up the folders, the file
read only for a `pyproject.toml` or `package.json`): nothing to keep in step.

Linux hosts get each formatter's package by distribution, as the servers do
(`HostInstall`'s `LinuxPackages`).

Languages without an entry (Dockerfile…) fall back to their server's
formatting. What the servers offer (their `initialize` answers in F0):

| Server | Formatting | Range | On type | Code actions |
|---|---|---|---|---|
| clangd 19 | yes | yes | `\n` | `quickfix`, `refactor`, `info` |
| qmlls 6.12 | yes | yes | — | yes (kinds unlisted) |
| taplo 0.10 (`lsp stdio`) | yes | — | — | — |

The others are surveyed as they are installed. The server's formatting and
the table's usually match (clangd formats with clang-format's library and
the same `.clang-format`); the table makes formatting work without a server,
for servers that do not format (pyright, marksman), and with the program
and version CI runs.

---

## 4. Formatting

### Running a formatter

- `format::Formatter` runs one command: a `QProcess` with the document's
  text on stdin (in its encoding as UTF-8; the line endings as `\n`), in
  the document's folder (an untitled one: the home folder, the arguments
  with `{file}` left out), with the search path Kode uses for servers and
  then the system's folders (`/usr/bin`…: a formatter may be a script using
  their tools) as its PATH. stdout is the
  result; a nonzero exit or more than 5 s fails, the first lines of stderr
  told in an alert on the window; nothing is changed.
- The command is split as a shell would (the custom servers' parser), then
  the placeholders of section 3 replaced in each argument. A nonzero exit
  discards stdout (black echoes the input); stderr is shown only then.
- Its output is the whole text: a **line diff** (`TextDiff`, Myers; inside a
  changed line, the common prefix and suffix kept) turns it into the edits
  for `replaceEach()`, on a worker (`QPromise`: the text copied once, the
  result dropped if the document changed). An unchanged output makes no
  edit and no undo step.
- A range: the command's range arguments added when the formatter takes
  one; else the whole document is formatted (Format Selection) or the save
  formats the whole document (Edited Lines).

### By the language server (fallback)

- Client capabilities `textDocument.formatting` and `rangeFormatting`;
  `LanguageServer` keeps `documentFormattingProvider` and
  `documentRangeFormattingProvider`.
- `LanguageServers::requestFormatting(document, range)`: `options` from the
  document's indentation (`tabSize`, `insertSpaces`). The `TextEdit[]` go
  through the per-file part of `applyEdit()`, factored out as
  `applyTextEdits(Document *, const QJsonArray &)`.

### Choosing

`format::Formatters` (owned by `OpenDocuments`, beside `LanguageServers`):
for a document, which formatter applies — the user's command, the table's
found, or the server — and runs it (`format(document, range)` → a ticket,
`formatted(ticket, ok, error)`). The table's programs are found with the
servers' search (`searchFolders`, then the shell's PATH) and again on Detect
Again.

### Settings > Formatters

- Each formatter of the table: found (its path), or its install command
  (press and hold to copy), as Language Servers shows the servers.
- **Custom formatters**: a syntax (from `Syntaxes.all`) and a command, as
  custom servers (split as Qt does: double quotes group, single quotes do
  not; `{file}` and `{temp}` as in the table); one set for a syntax
  replaces the table's there, even when its program is missing (Format
  then says so: the user chose it); Remove goes back to it. In
  `Preferences.customFormatters`.

### When

- **Edit > Format Document** (⌃⇧I, `Meta+Shift+I`: free today, and Xcode's
  Format File; Re-Indent stays ⌃I) and **Format Selection** (the same
  shortcut with a selection), enabled where a formatter found formats the
  document's syntax. Also in the editor's right-click menu, beside
  Re-Indent.
- **Format on save** (Settings > Editor): Off (the default, as
  `reindentOnSave`), Edited Lines, Whole Document. Edited Lines formats
  `TextDocument::editedLines()`' ranges where the formatter takes a range,
  else the whole document. Several ranges go as each formatter takes them:
  its range options repeated (clang-format, black, swift-format,
  google-java-format, ktfmt), one option with the ranges separated by commas
  (gersemi), or their span where only one is taken (ruff, and a language
  server's `rangeFormatting`). Saving waits for the result up to 2 s, then
  saves as it is, the formatter stopped (a language server's answer that
  comes later is dropped). With a formatter, re-indenting on save is
  skipped; without one, `reindentOnSave` works as today. An untitled
  document is formatted once the save panel names it (all of it), then
  saved again.

---

## 5. Linting

Linters come through the language servers: clangd runs clang-tidy, qmlls
qmllint, bash-language-server shellcheck, rust-analyzer `cargo check`.

### What a finding says

- A diagnostic keeps its `source`, `code` and `codeDescription.href`
  (`clang-tidy`, `readability-braces-around-statements`; `shellcheck`,
  `SC2086`). The problem's tip shows them under the message, the check a
  link to its page; the status bar's list shows the code. (A native menu
  does not tell a ⌥click: the page opens from the tip.)
- A finding with a fix is marked in the list.

### Its fixes

- clangd sends the fixes with each diagnostic when asked
  (`textDocument.publishDiagnostics.codeActionsInline`): kept with the
  diagnostic and moved with it by edits. Other servers: one
  `textDocument/codeAction` over the whole document with all its
  diagnostics, `only: ["quickfix"]`, when the panel shows them.
- `source.fixAll` (`source.fixAll.ts`, ruff's, ESLint's) asked for
  separately and offered as one item: "Fix all auto-fixable problems".

### Apply Fixes… (the panel)

Edit > Apply Fixes… (⌥⇧↩), and "Apply Fixes…" at the top of the status
bar's list when any finding has a fix. A page of the window's panel
(at the right or at the bottom, moved by dragging its header, resizable,
shown by its button, the status bar's page buttons or ⌥⌘0; first a sheet,
which covered the code a finding pointed at):

```
┌ Apply Fixes ──────────────────────────────── main.cpp ┐
│ ☑ readability-braces-around-statements (clang-tidy)  4 │
│     ☑ 12  if (ready) return;     → { return; }         │
│     ☑ 40  …                                            │
│ ☑ modernize-use-nullptr (clang-tidy)                 2 │
│ ☐ misc-const-correctness (clang-tidy)                9 │
│ ☑ Fix all auto-fixable problems (ruff)                 │
│                                                        │
│ 15 fixes · 2 overlap and wait for the next pass        │
│                              [Cancel]  [Apply 15 Fixes]│
└────────────────────────────────────────────────────────┘
```

- Grouped by `code` (a check), each group with its count and a checkbox for
  its fixes; each fix with its line, the message and its change on that
  line (before → after). A click on a row shows the place in the split.
- **Apply** makes the selected fixes in **one undo step per file**; a fix
  overlapping one already taken is left for the next pass and counted.
- Only fixes that are a `WorkspaceEdit` go in a batch; one that is a server
  `command` is left to Quick Fix (⌥↩), which makes it alone.
- A fix in another file (a header) goes through `applyEdit()`: opened if
  needed, one undo step there too.
- When the server publishes again (the document changed), the panel reads
  the fixes again, asking the server where it must; a check turned off
  stays off.

### clang-tidy specifically

- The checks are `.clang-tidy`'s (`Checks`, `CheckOptions`), read by clangd
  from the file's folder up; nothing to configure in Kode. clangd needs the
  compilation database (Kode already finds it).
- clangd runs clang-tidy on open documents only and may skip checks it
  considers slow (`FastCheckFilter` in `.clangd`). The whole project with
  every check is `run-clang-tidy`'s: see Later.
- Its exported fixes are raw text (misc-const-correctness inserts
  ` const` before the `*`: `S  const*const p`); `clang-tidy -fix` formats
  them after, by the style file. Kode does the same: the lines its fixes
  change are formatted by the table's formatter when the project has its
  configuration (`.clang-format`; `Formatters::formatFixed()`; not a custom
  command, which takes the whole text, nor the server's) — in an open
  document, or in a file not open: loaded apart, formatted, saved
  (`OpenDocuments::formatOnDisk()`; not a file of 2 MB or more).

## 5b. Linting the project

The language servers lint the open documents. Analyze Project runs each
language's linter over **every file of the project** instead, and its
findings fill the same Apply Fixes… panel, across files.

### The linters' table

As the formatters': by syntax, found on the search path, each with its
install command, the user's own replacing the table's for their syntax.
Each one is run per file (progress, parallel runs, a slow file not holding
the rest) and its output read by a parser of its own. From the survey
(F9's start):

| Linter | Languages | Command | Output | Fixes |
|---|---|---|---|---|
| clang-tidy | C, C++, Objective-C | `-p {build} --quiet --export-fixes={temp} {file}` | `--export-fixes` YAML: UTF-8 byte offsets, a fix's replacements in several files (a header and its source) | yes |
| qmllint | QML | `--json - -I {build} {file}` | JSON: line, column, `charOffset`, `length`, `suggestions` | its suggestions' |
| ruff | Python | `check --output-format=json {file}` | JSON: row, column (1-based, characters), `fix.edits`, `url` | yes (safe and unsafe) |
| shellcheck | Bash, Zsh (sh) | `-f json1 {file}` | JSON: line, column, `fix.replacements` (`insertionPoint`, `precedence`) | yes |
| eslint | JavaScript, TypeScript (and JSX, TSX) | `--format json {file}` (the project's `node_modules/.bin/eslint` first) | JSON: line, column (1-based, characters), `ruleId`, `fix.range` (characters as read, `\r` counted) | yes |
| custom | the user's syntax | the user's | `file:line:column: severity: message [code]`, as compilers write | no |

- `{build}`: the project's build folder with a `compile_commands.json`
  (clang-tidy) or a `CMakeCache.txt` (qmllint's `-I`: its QML modules), as
  clangd and qmlls get them. `{temp}`: a temporary file Kode reads after.
- clang-tidy lints the files of `compile_commands.json` under the project
  (each translation unit once); its findings in headers come once per
  source including them: kept once (file, offset, check).
- The other linters lint the project's files of their syntaxes, listed as
  ⌘K lists them (`.git`, `build`, `node_modules`… left out).
- The checks are each tool's configuration (`.clang-tidy`, `ruff.toml`,
  `.qmllint.ini`, `.shellcheckrc`), found by the tool from the file's folder.
- biome's JSON reporter is experimental and gives no fixes: not in the
  table (a custom linter can run it).

### Running

- Edit > Analyze Project, ⇧⌘B (the folder's analysis shown when it has one; the panel's **Analyze** button runs it again, **Clear** drops it): every
  linter found, as many files at a time as the Mac has cores; the panel
  shows the files done of all, and **Stop**. Findings arrive as each file
  ends. Nothing runs by itself: a large project takes minutes.
- A finding: its file, range (characters, from the file as the linter read
  it), severity, linter, check, link, message and fixes (each a list of
  file edits). The text each file had is remembered (its hash): a fix is
  made only on a file still as it was; one edited since is counted and
  left (analyze again).

### In Apply Fixes…

- A scope at the top: **This File** (the document's problems, as F6) and
  **Project** (the analysis'). The project's: grouped by check across
  files, each finding with its file and line; those without a fix listed
  too, without a checkbox (a click opens the place).
- Applying: an open document is edited (one undo step per file); a file
  not open is written on disk as Kode saves (its encoding and line ending
  kept). The findings fixed leave the list.

### Settings > Linters

As Settings > Formatters: each linter found (its path) or its install
command (press and hold to copy), its note (qmllint comes with Qt); custom
linters (a syntax, a command with `{file}`); Detect Again.

---

## 6. Remote

- **The table on the host**: each formatter found there by `process/which`
  (the host's server folders, `remoteServerFolders`, then its PATH), asked
  once per host (at the first Format there, or with Settings > Remote's
  Detect), run in the document's folder on the host. qmlformat's temporary
  file is written there (`/tmp/kode-format-<id>/<name>`, removed after;
  looked for in `/usr/lib/qt6/bin` and `/usr/lib64/qt6/bin` too). The
  project's configuration chooses as here, looked up on the host: one
  `fs/stat` of every candidate file up the folders, then the text of those
  whose text tells (`pyproject.toml`, `package.json`, `Cargo.toml`). Settings
  > Remote lists the formatters found on the host, a missing one's install
  command for its distribution (press and hold to copy), under its servers.
  A custom command runs the same on every host.
- **The agent's `process/spawn` takes `stderr: true`** (instead of a
  `process/run` of its own: `RemoteProcess` already streams stdin and
  stdout): the last 4 KB of the program's stderr kept and sent with
  `process/exited` (`{id, code, stderr}`); Kode stops it (SIGTERM) past the
  5 s timeout, as here.
- **Through a server**: formatting fallback, findings and fixes work as
  they do here; the server reads the host's `.clang-tidy`; its `file://`
  URIs in fix edits are already mapped back to `ssh://` ones.
- Saving waits for formatting up to the same 2 s; a host offline formats
  nothing (saving refuses anyway).

---

## 7. Stages

| Stage | Status |
|---|---|
| F0 — Survey | ✅ |
| F1 — The formatters' table | ✅ |
| F2 — Custom formatters and the server's fallback | ✅ |
| F3 — Format on save | ✅ |
| F4 — Formatting on a host | ✅ |
| F5 — Findings with their linter | ✅ |
| F6 — Apply Fixes… | ✅ |
| F7 — Server settings | ⬜ |
| F8 — A second server for linting | replaced by F12 and eslint in the table |
| F9 — The linters' table | ✅ |
| F10 — Analyze Project | ✅ |
| F11 — Analyzing on a host | ✅ |
| F12 — The linters in the editor | ✅ |

Each ends with something usable and tested; none depends on a later one.

### Left to do

The stage not started: F7 (server settings, only if needed). F8 is not
done as planned (see its section). And what the done ones left:

- [x] F2: a test of a language server's formatting dropped after an edit
  (`tst_format`'s `serverFormattingDroppedAfterAnEdit`, a stand-in server).
- [x] F3: Format on save tried by hand in the app (Edited Lines, a
  project with a `.clang-format`: a line typed badly formatted, ⌘S, the
  file on disk formatted on that line only; `EditorWindow.qml`'s wait for
  `savable()` has no automated test).
- [x] F3: a language server's answer that comes after the 2 s is dropped
  (`saveDropsALateServerAnswer`).
- [x] F4: formatting and linting on a real host (KDE neon 24.04, x86_64:
  `formatsOnARealHost` — clang-format, qmlformat, ruff, shfmt, gersemi —
  and `lintsOnARealHost` — clang-tidy, qmllint, ruff, shellcheck — pass).
  Its apt packages checked there (`apt-cache policy`): all exist; qmllint,
  qmlformat and qmlls are in `qt6-declarative-dev` on neon and in
  `qt6-declarative-dev-tools` on Ubuntu, so both are named.
- [ ] F4: the install commands of the other distributions (Fedora, Arch,
  openSUSE, Alpine) checked on each (best guesses so far); those with no
  package nor a sure command (swift-format, terraform, google-java-format,
  ktfmt on Linux) show none.
- [x] F4: qmlformat on a host, its temporary file written there
  (`tst_remote`'s `formatsQmlOnAHost`).
- [ ] Section 3: the servers not installed here surveyed (only clangd,
  qmlls and taplo were).
- [x] F6: Apply Fixes… tried by hand in the app, as a page of the panel
  (at the right and at the bottom; its QML has no automated test).
- [x] F6: a fix in another file, not open: opened and edited through
  `applyEdit()` (`fixesAskedOfAServer`).
- [x] F6: a host's document's server fixes through the stand-in host
  (`tst_remote`'s `fixesARemoteDocumentsProblems`: the server's file://
  URIs back as ssh://, a fix in another file of the host). It found that
  an edit to a file opened for it was dropped while the file was read (a
  host's always is, a large local one too): now made once its text is
  there.
- [x] F6: a quick fix that is a server `command` is listed; it runs alone
  (its arguments are for the text as it is: with other fixes chosen it
  waits for the next pass), its edit coming back as `workspace/applyEdit`.
- [x] F10: Analyze Project tried by hand in the app (the panel's Project
  scope; no automated test of its QML).
- [x] F10: clang-tidy's fixes formatted where they are made in an open
  document (`tst_lint`'s `formatsClangTidysFixes`, the real clang-tidy and
  clang-format).
- [x] F10: clang-tidy's fixes in a file not open formatted too, only with a
  `.clang-format` (`tst_splits`' `formatsClangTidysFixesOnDisk`).
- [x] F10: a file with CRLF line endings or a byte order mark is read as
  the editor shows it, fixed in its document or written back with its
  line ends (`readsLineEndsAndByteOrderMarks`, `fixesKeepLineEnds`).
- [x] F10: a file in another encoding than UTF-8 is decoded as Document
  does (`codec::decodeFile()`), its byte offsets read in it, a fix written
  back in it (not made when the encoding cannot hold it).
- [x] F10: qmllint's suggestions as fixes: Qt 6.12's come as
  `documentEdits` (qualifying an unqualified access with the parent's id,
  `pragma ComponentBehavior: Bound`), read with the older
  `charOffset`/`replacement` as a fallback; offsets count the `\r`s
  (`readsQmllintsDocumentEdits`).
- [x] Untitled documents are formatted once Save As names them, then
  saved again.

### F0 — Survey ✅

Done: clang-format, qmlformat, ruff, black, prettier, biome, swift-format,
shfmt (Bash and Zsh), stylua, taplo and gersemi run on stdin with a
configuration file beside the input (each one's options found and used),
their range options, their exit codes and stderr on a syntax error and on a
broken configuration; clangd's, qmlls's and taplo's `initialize` answers.
Section 3 holds the results and the rules they gave (`{config}`, `{temp}`,
stdout discarded on failure); then rustfmt, gofmt, terraform,
google-java-format and ktfmt, installed for it (`{edition}`, `-no-color`,
ktfmt's style). The servers not installed here are surveyed as they are.

Planned:

Each formatter of section 3 run by hand on a small file with a
configuration file beside it: stdin and stdout, the flags, the exit code on
a syntax error, the range syntax. Each language server's `initialize`
answer (formatting, code-action kinds). Section 3 corrected from it.

**Done when:** every row of section 3 comes from a run.

### F1 — The formatters' table ✅

Done: `src/format/` — `Formatters` (owned by `OpenDocuments`, beside
`LanguageServers`, whose search path it uses: the table, each program
found, the choice for a document by the project's configuration, the
placeholders; `formatted()`/`formatFailed()`), `Formatter` (one run: the
text read and encoded on a worker, the command, its output diffed on a
worker, applied as one `replaceEach()`; dropped when the text changes
meanwhile), `TextDiff` (`textDiff()`: Myers by lines, iterative, at most
1000 line edits, each run narrowed to the characters). Edit > Format
Document / Format Selection (⌃⇧I) and the right-click menu; an alert with
the formatter's message when it fails. Settings > Formatters: each
formatter found (its path) or its install command (press and hold to
copy), qmlformat's note; Detect Again. The menu item does not name the
formatter: which one runs may depend on the file's folder (ruff or black).
Measured (`tst_format`, Debug): formatting 10 MB whose every line changes
returns at once and holds the GUI thread ~32 ms in all, applying the one
edit; everything else is on workers or the process.

Planned:

`src/format/`: `Formatters` (the table, found on the search path, the
choice for a document), `Formatter` (the process), `TextDiff` (free
functions: the edits from the old and new text). Edit > Format Document /
Format Selection (⌃⇧I), the right-click menu, disabled where nothing
formats. Settings > Formatters: each group's formatter found or its install
command; Detect Again.

**Tests** (`tst_format`): `TextDiff` randomized against applying its edits
to a `QString` (as `tst_textbuffer`); a stand-in formatter script
(uppercase, fail with stderr, sleep past the timeout, echo unchanged);
with clang-format installed, a file with a `.clang-format` beside it
formatted as `clang-format` does, one undo step, the caret on its text, a
selection formatted alone (`--lines`); an edit made while formatting drops
the result; 10 MB formatted without blocking the GUI thread (measured as
`kode-work-bench` does).

### F2 — Custom formatters and the server's fallback ✅

Done: Settings > Formatters' custom formatters (`Preferences.customFormatters`,
bound to `Formatters.customFormatters`; `custom` with each one's path),
replacing the table's for their syntax. The server's formatting where
nothing else formats, and for a host's documents (their server runs there):
`LanguageServer` offers `formatting`/`rangeFormatting` and keeps what the
server provides; `LanguageServers::format()` (`textDocument/formatting`, or
`rangeFormatting` with a selection where offered; the document's
indentation as `options`; an error answer told, an answer to an older
version dropped); `applyTextEdits()` out of `applyEdit()` (edits that
change nothing left out: no empty undo step); `TextDocument`'s
`languageServerFormats` enables Edit > Format for it. Tests: a custom
command replaces the table's and removing it goes back; a missing one fails
saying so; clangd (as the server of a syntax the table has no formatter
for) formats with the project's `.clang-format`, one undo step.

Planned:

Settings > Formatters' custom formatters (`Preferences.formatters`),
replacing the table's for their syntax. The server's formatting where
nothing else formats: `requestFormatting()`, `applyTextEdits()` out of
`applyEdit()`.

**Tests:** a custom command replaces the table's; removing it goes back;
a syntax without a formatter formatted by clangd when clang-format is not
on the search path; the server's answer dropped after an edit.

### F3 — Format on save ✅

Done: `Preferences.formatOnSave` (Settings > Editor: Off, Edited Lines,
Whole Document); `Formatters::formatEdited()` (`TextDocument::editedLines()`
as ranges, by each formatter's way of taking several) and `prepareSave()`
(`savable()` once formatted, failed, or after 2 s with the formatter
stopped); `EditorWindow.qml`'s `save()` waits for `savable()` (the quit
review and the other saves go through it), re-indenting only when nothing
formats. Tests: only the edited lines formatted by clang-format, all of it
by a formatter without a range, gersemi's and ruff's range arguments,
saving after the formatter, after 2 s of one that hangs (nothing later),
after one that fails (told), at once when nothing formats.

Planned:

`Preferences.formatOnSave` (Off, Edited Lines, Whole Document), in
`EditorWindow.qml`'s `save()`: format, then `document.save()` once
`formatted` (or the 2 s timeout) arrives; re-indent on save only when
nothing formats. The quit review and Save All go the same way.

**Tests:** Edited Lines formats only the lines edited with a ranged
formatter (a badly formatted line elsewhere left as it is) and the whole
document with one without a range; a formatter that never ends delays
saving 2 s and saves; a failing one saves as it is and says so.

### F4 — Formatting on a host ✅

Done: the agent's `process/spawn` keeps stderr on request (`stderr: true`,
its last 4 KB with `process/exited`); `RemoteProcess` asks for it
(`keepErrors`) and tells `exitCode()` and `errors()`; `Formatter` runs a
command on a host through it (`Command::destination`); `Formatters` asks
each host for the table's formatters and the user's programs
(`process/which`, its `/etc/os-release`: `hostSyntaxes`, `hostTools`,
`detectOnHost()`, also when Settings > Remote looks for the host's
servers), looks the project's configuration up there, and falls back to
the document's server; Edit > Format is enabled for a host's document until
its host was asked, then as here. Tests (`tst_remote`): stderr and the exit
code kept; a remote document formatted by a stand-in formatter in the
host's folders (one undo step); black chosen by the host's
`pyproject.toml`, given the host's path; a failing formatter's stderr told.

Planned:

`process/run` in the agent; `RemoteProcess` gains a run of its own;
`Formatters` finds the table's programs on each host (`process/which`) and
runs there; Settings > Remote lists them with their install commands per
distribution.

**Tests** (`tst_remote`): `process/run` (exit code, stderr's tail, the
timeout, 3 MB through); a remote document formatted on the stand-in host by
a stand-in formatter found on its PATH; a host without it falls back to the
server or disables Format.

### F5 — Findings with their linter ✅

Done: `TextDocument::Diagnostic` keeps `source`, `code`, `link`
(`codeDescription.href`) and `fixes` (`TextDocument::Fix`: a title and its
changes to the document, moved by edits as the diagnostic is); the client
asks for `codeDescriptionSupport` and clangd's `codeActionsInline`; a fix
touching another file is not kept (F6 asks the server for those). The
problem's tip shows "clang-tidy: readability-…" under the message, a link
to the check's page, and Copy copies both; the status bar's list adds the
code; `diagnosticList()` tells each one's `code`, `link` and `fixes`. The
diagnostics kept to send back with a code action request lose their
inline fixes. Test (`tst_lsp`, clangd): a `.clang-tidy` enabling
`readability-braces-around-statements`: the finding is clang-tidy's, with
its code, page and fix, the fix still right after an edit above it; the
same file under a `.clang-tidy` turning it off has none.

Planned:

`source`, `code`, `codeDescription` kept with each diagnostic
(`TextDocument`'s diagnostics gain them), shown in the help tag and the
status bar's list; ⌥click opens the check's page. clangd's
`codeActionsInline`; fixes kept with their diagnostic and moved by edits.

**Tests:** a `.clang-tidy` enabling `readability-braces-around-statements`
on a file breaking it: the finding comes as clang-tidy's with its code and
a fix; with the check off, it is gone.

### F6 — Apply Fixes… ✅

Done: `lsp::Fixes` (QML type): the document's fixes grouped by check (by
position, a check's fixes under it), each chosen or not (a check's row
turns all of its on or off, remembered across reloads), how many overlap
one before them (touching counts: two insertions at one place have no
order); `apply()` makes the rest in one `replaceEach()` (one undo step),
other files' edits through `LanguageServers::applyEditFor()`; the list
empty and `loading` until the server publishes again (the fixes made are
stale). clangd's come with its diagnostics; for a server without them,
`LanguageServers::requestFixes()` asks once over the whole document
(`only: quickfix, source.fixAll`; an answer to an older version comes
empty), "fix all" a group of its own. `ApplyFixes.qml`: a sheet on the
window, now a page of its panel (each check with its linter and count; each fix with its line, the
problem and the line before → after; a click shows the place), Cancel and
"Apply N Fixes" (Return). Edit > Apply Fixes… (⌥⇧↩) and "Apply Fixes…" at
the top of the status bar's list when a problem has a fix. Tests
(`tst_lsp`): three fixes of two checks made at once and undone at once; an
overlapping fix waits, and fits once the other is off; a check turned off
stays off when the server publishes again; a stand-in server's quick fix
and "fix all" asked for and made (its bare command left out); with
clangd, `readability-braces-around-statements` and `modernize-use-nullptr`
fixed together.

Planned:

The sheet of section 5 (`ApplyFixes.qml`), its model in C++ (`lsp::Fixes`:
groups and fixes, the selection, the overlap counted; from the inline fixes
or one `codeAction` request, and `source.fixAll`); applying in
`LanguageServers` (one `replaceEach()` per file). Edit > Apply Fixes… (⌥⇧↩)
and the status bar's list.

**Tests:** three findings of two checks fixed at once, one undo step; two
overlapping fixes: one made, one left and counted; a fix in a header opened
and made; a document edited while the sheet is open asks again; a remote
document through the stand-in host.

### F7 — Server settings (only if needed)

Some findings need a server setting, not a file: rust-analyzer's clippy
(`rust-analyzer.check.command`), gopls's staticcheck, pylsp's plugins.
`workspace/configuration` answered from a JSON object per server, sent
again with `workspace/didChangeConfiguration` when it changes; edited in
Settings > Language Servers as text. Done only if F0 shows a common
language that lints poorly without it.

### F8 — A second server for linting

Python's and JavaScript's linters are servers of their own beside the main
one: `ruff server` and `vscode-eslint-language-server` (which also needs
F7). A document gets a main server and linters: diagnostics merged by
server (each replaces only its own), code actions asked of both and listed
together. Formatting stays the table's.

Not done as planned. F12 lints a file with the table's linter as it opens
and after each save, its findings merged with the server's and offered by
Quick Fix: ruff that way gives Python what `ruff server` would, except as you
type; a second server per document would change `LanguageServers`
throughout for that. ESLint went into the linters' table instead (section
5b; the project's own `node_modules/.bin/eslint` first, its configuration
found from the file's folder): Analyze Project, the file's lint and Apply
Fixes, without F7. Tests (`tst_lint`): `readsEslint` (CRLF, a plugin's
rule, a note skipped, a parse error kept), `prefersTheProjectsEslint`. A
real eslint is not installed here (only stand-ins ran); a host's project
uses the eslint on the host's search path, not its `node_modules`.

### F9 — The linters' table ✅

Done: `src/lint/LintOutput` — `Finding` (file, range, severity, linter,
check, link, its fix as `FileEdit`s in any file, its line before and after
the fix: `describe()`), `Sources` (a file's text read once, positions from
UTF-8 bytes or line and column; the hash of each file read), and the
parsers: `clangTidyFindings()` (the YAML line by line: plain, '…' and "…"
scalars, notes skipped, paths relative to `BuildDirectory`),
`qmllintFindings()`, `ruffFindings()`, `shellcheckFindings()`,
`eslintFindings()`,
`compilerFindings()`; `clangTidyLink()`. `Linters` (owned by
`OpenDocuments`, `linters`): the table (clang-tidy, qmllint, ruff,
shellcheck, eslint — the project's own in `node_modules/.bin` first; Homebrew's LLVM and Xcode's toolchain after the search path),
`customLinters` (`Preferences.customLinters`) replacing the table for
their syntax (their files by the syntax's extensions). Settings > Linters.
Tests (`tst_lint`): each parser on the survey's outputs, a fix over a
header and its source, byte offsets after a non-ASCII character,
shellcheck's insertions, compiler lines with and without a column, the
checks' links; a custom linter replacing ruff.

Planned:

`src/lint/`: `Linters` (owned by `OpenDocuments`, exposed as `linters`:
the table, each found on the search path, the user's `customLinters`
(`Preferences.customLinters`)), the parsers (`LintOutput`: clang-tidy's
YAML, qmllint's, ruff's and shellcheck's JSON, compiler-style lines) into
findings with their fixes in characters. Settings > Linters.

**Tests** (`tst_lint`): each parser on the survey's outputs (a fix over a
header and its source; UTF-8 byte offsets after a non-ASCII character;
shellcheck's insertion points; a compiler-style line with and without a
column); the table found on a search path; a custom linter replacing the
table's.

### F10 — Analyze Project ✅

Done: `Linters::analyze()` lists the project on a worker (clang-tidy:
the compilation database's sources under the project, once each; the rest
by their patterns, the build folder, the git submodules (`.gitmodules`)
and ⌘K's left-out folders aside), runs
as many files at a time as the Mac has cores (`QProcess`, 5 minutes a
file; clang-tidy's `--export-fixes` to a temporary file, the SDK passed to
Homebrew's), parses each output on a worker, keeps the project's findings
once each (a header's from every source including it; qmllint with each
module's import paths and resources from the build's response files, so
its findings are the build's `all_qmllint`'s), paths canonical
(`/var` is `/private/var`); `stop()`; `notes` (no compilation database, a
linter that did not start). `apply()`: each file once — an open document
edited (one undo step), else the file rewritten (`QSaveFile`) — only if
it is as the analysis read it (its hash); the findings fixed leave, the
rest in those files move with the edits. `Fixes`' `project` scope: every
finding by check (those without a fix listed, not chosen), overlaps
counted across files, `leftOut`. `ApplyFixes.qml`: This File / Project,
Analyze / Stop and the progress, each finding's file and line (a click
opens it there). Edit > Analyze Project…. Tests: a project's files linted
once (the build folder and other languages aside); a header's finding
once over two sources; fixes in an open document (one undo step) and on
disk; a file changed since left and counted; with the real linters
installed, each one's finding (and fix).

Planned:

Running the linters over the project's files (parallel, progress, Stop),
findings by file; Apply Fixes…'s Project scope; applying to open documents
(one undo step each) and to files on disk; a file changed since its
analysis left. Edit > Analyze Project.

**Tests:** a project with stand-in linters: every file linted once, the
build folder left out; clang-tidy's header finding once; fixes in two
files made, one open (one undo step) and one on disk (its encoding kept);
a file edited since left and counted; Stop.

### F12 — The linters in the editor ✅

Why: the editor showed only the language server's findings, and clangd's
clang-tidy does not see function bodies in headers (its preamble skips
them), so checks that follow calls there (`bugprone-exception-escape`)
found nothing; Analyze Project's findings stayed in its sheet.

Done: `TextDocument` keeps the server's diagnostics and the linter's apart
(`setDiagnostics()`, `setLintDiagnostics()`), shows them merged (one where
both report it: same range and check, the server's), each moved by edits.
`Linters::lintFile()` lints one file alone by its project's linter (the
nearest folder with a .git; its build folder, compilation database and
qmllint's options read once on a worker, `Context`), as Analyze Project
does, a newer run replacing one still going; its findings replace that
file's. `diagnosticsFor()` gives a file's findings as diagnostics while
the text is the one linted (its hash), with their fix where it changes
only that file; `filesLinted()` tells which files changed (after a run,
an analysis, Apply Fixes) and `OpenDocuments` shows them in their
documents. A document is linted once read and after each save
(`Preferences.lintFiles`, Settings > Linters, on by default). Quick Fix
offers the linter's fix on the line, without a server too; This File
lists the linter's fixes beside the server's. Tests: a file linted alone
(off, then on; its findings replaced once fixed; none for another text),
the lists merged and moved, Quick Fix making the linter's fix.

### F11 — Analyzing on a host ✅

The project's files listed on the host (`search/files`), the linters
found there (`process/which`) and run through `RemoteProcess`; clang-tidy's
`{temp}` read back with `fs/read`; fixes written through `remote::files`.

Done: `LintProject` holds what both sides share (the table, a project's
.gitmodules and compilation database read from bytes, a linter's output
parsed, with the linted file's bytes when they come from a host).
`LintersHost.cpp`: a host's linters found with `process/which` in its
Settings > Remote folders, then Qt's (`/usr/lib/qt6/bin`…), then its PATH;
the user's commands there too; Settings > Remote lists them with each
missing one's install command for that system (`hostTools`, Linux's by
distribution). A host project's context read there: its build folder (the
newest with a CMakeCache.txt or compile_commands.json, in the root, build/
or one level under either), its submodules, its compilation database's
files and the build's qmllint response files (`search/files` over the
build, `fs/read`). Analyze Project on an ssh:// folder lists its files
with `search/files` and runs four at a time there, without this Mac's
SDK; each file's output read with its bytes (`fs/read`: positions and the
hash), only its own findings kept, named by its URL
(`Linters::fileKey()`, also `OpenDocuments`' and Fixes' key). Apply Fixes
writes a file not open over the version it read, when its hash is the
analysis'. A host's document is linted as it opens and saves, as a local
one. Test (`tst_remote`, the local agent): a stand-in shellcheck on the
host finds a file's problem, Apply Fixes writes it there, a file linted
alone; Settings > Remote's list.

Left: a header outside the compilation database is not linted alone
(here too); Analyze Project lists the files of one project at a time.

---

## 8. Later (not planned now)

- Formatting on type (`textDocument/onTypeFormatting`) and on paste.
- Organize Imports (`source.organizeImports`) as an item of its own.

---

## 9. Decided

- Kode has its own table of formatters; the language server's formatting is
  the fallback.
- A command set for a syntax replaces the table's formatter there,
  everywhere; no per-project choice.
- Format on save stays, Off by default.
- Format Document / Format Selection: ⌃⇧I.
- Where a language has two formatters (ruff/black; prettier/biome), the one
  whose configuration the project has (section 3), else the first found.

