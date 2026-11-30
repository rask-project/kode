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
  saves as it is, the formatter stopped (a language server's answer cannot
  be stopped: one later than that is still made, leaving the document
  modified). With a formatter, re-indenting on save is skipped; without
  one, `reindentOnSave` works as today. Untitled documents are not
  formatted on save (the save panel comes first).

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
  diagnostics, `only: ["quickfix"]`, when the sheet opens.
- `source.fixAll` (`source.fixAll.ts`, ruff's, ESLint's) asked for
  separately and offered as one item: "Fix all auto-fixable problems".

### Apply Fixes… (the sheet)

Edit > Apply Fixes… (⌥⇧↩), and "Apply Fixes…" at the top of the status
bar's list when any finding has a fix. A sheet on the window (QML: an
`NSAlert` holds no list):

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
- When the server publishes again (the document changed), the sheet reads
  the fixes again, asking the server where it must; a check turned off
  stays off.

### clang-tidy specifically

- The checks are `.clang-tidy`'s (`Checks`, `CheckOptions`), read by clangd
  from the file's folder up; nothing to configure in Kode. clangd needs the
  compilation database (Kode already finds it).
- clangd runs clang-tidy on open documents only and may skip checks it
  considers slow (`FastCheckFilter` in `.clangd`). The whole project with
  every check is `run-clang-tidy`'s: see Later.

---

## 6. Remote

- **The table on the host**: each formatter found there by `process/which`
  (the host's server folders, `remoteServerFolders`, then its PATH), asked
  once per host (at the first Format there, or with Settings > Remote's
  Detect), run in the document's folder on the host. Not qmlformat: its
  temporary file would be on this Mac (qmlls formats QML there). The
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
| F8 — A second server for linting | ⬜ |

Each ends with something usable and tested; none depends on a later one.

### Left to do

The stages not started: F7 (server settings, only if needed), F8 (a second server for
linting). And what the done ones left:

- [ ] F2: a test of a language server's formatting dropped after an edit
  (the code drops it: `LanguageServers::format()` compares the version).
- [ ] F3: Format on save tried by hand in the app (`EditorWindow.qml`'s
  wait for `savable()` has no automated test).
- [ ] F3: a language server's answer that comes after the 2 s is still
  made, leaving the document modified (it cannot be stopped); drop it
  instead.
- [ ] F4: formatting on a real host (`worksOnARealHost` covers servers,
  not formatters), and the Linux install commands checked on each
  distribution (best guesses so far).
- [ ] F4: qmlformat on a host (its temporary file would have to be written
  there); qmlls formats QML there meanwhile.
- [ ] Section 3: the servers not installed here surveyed (only clangd,
  qmlls and taplo were).
- [ ] F6: Apply Fixes… tried by hand in the app (the sheet's QML has no
  automated test).
- [ ] F6: a fix in another file (a header) — made through `applyEdit()`,
  not tested — and a host's document through the stand-in host.
- [ ] F6: a fix that is only a server `command` is not listed (Quick Fix,
  ⌥↩, makes it alone).
- [ ] Untitled documents are not formatted on save (the save panel comes
  first): format after it, or leave it so.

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
window (each check with its linter and count; each fix with its line, the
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

---

## 8. Later (not planned now)

- **Linting the whole project**: `run-clang-tidy -export-fixes`, ruff,
  ESLint on every file, in a Problems list per file; their fixes through
  the same sheet. On a host, it needs the task service of
  `docs/REMOTE.md`'s Later list.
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

