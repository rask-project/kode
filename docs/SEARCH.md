# Searching the project

Finding text across a folder (and replacing it), and finding where a symbol
is used, as Qt Creator's Advanced Find and "Find References to Symbol Under
Cursor", Xcode's Find navigator and VS Code's Search view do. One place
shows both: the Search panel page.

## What editors do

- **Qt Creator** — Advanced Find (⇧⌘F): a scope (project, folder, open
  documents), case, whole words, regular expression, file patterns;
  results in the Search Results pane, by file, each match's line; Replace
  with a preview, matches unchecked to skip them. Find References (⇧⌘U):
  the C++ model's or clangd's references in the same pane; for a C++ symbol
  exposed to QML (a `Q_PROPERTY`, a `Q_INVOKABLE`), its uses in QML too.
- **Xcode** — the Find navigator (⇧⌘F): text, references or regular
  expression; replace; results by file; Find Selected Symbol in Workspace.
- **VS Code** — the Search view: include/exclude globs, results by file,
  a match dismissed with ×; references in the peek view or the References
  view.

## Stages

### S1 — Find in Folder, Replace All ✅

The Search panel page (at the bottom; moved to the right as any panel
page), Edit > Find > Find in Folder… (⇧⌘F, the editor's selection taken). `ProjectSearch` (C++, one per window: the
results outlive the page, made while shown):

- The folder's files listed as Find File lists them (`.git`, build
  folders, `node_modules` aside), binary files (a NUL in the first 8000
  bytes) and those over 8 MB aside; an open document's text as it is,
  unsaved edits included (`OpenDocuments::textsUnder()`).
- Line by line on a worker, results reaching the page every 100 ms, by
  file; at most 20 000 matches.
- Case, whole words, regular expression; files to include and to exclude
  (comma-separated patterns, on the name or the path).
- A match's line shown around it, the match marked; a click goes there in
  the active split; × leaves a match or a file out; Expand and Collapse
  All.
- Replace All, confirmed: an open document's replacements in one undo
  step (left unsaved), the other files written as they were read
  (encoding, line ends, byte order mark), only while their text is the one
  searched (else listed as left alone); `$0`…`$9` with a regular
  expression.

### S2 — Find References ✅

Navigate > Find References to Symbol Under Cursor (⌃⇧U: ⇧⌘U is Unselect
Block) and the editor's right-click menu: the document's language server's
`textDocument/references` (the declaration included), shown on the Search
page under "References to name", each with its line (`showLocations()`;
those in build folders, as moc's, aside).

### S3 — C++ used from QML ✅

clangd knows no QML. For a C++ symbol exposed to QML, the references add
its uses in the folder's QML files: found by name, then each asked of
qmlls (`textDocument/definition`, the files opened on it for the while)
and kept only where it is that C++ declaration (the member's line or its
`Q_PROPERTY`'s) — not a string, a comment, nor another object's member of
the same name. The names:

- a `Q_PROPERTY`'s name (also from its READ, WRITE or NOTIFY member):
  `name`, and `onNameChanged`;
- a signal's: `name()`, and its handler `onName`;
- a `Q_INVOKABLE` method's or a slot's: `name(`;
- a class's QML name (`QML_ELEMENT`, `QML_NAMED_ELEMENT(Name)`).

From QML: qmlls's references, then its definition at the caret; in a C++
header, clangd's references from there (a `Q_PROPERTY`'s READ member) and
the other QML uses, confirmed the same way.

A handler qmlls does not resolve (`onNameChanged` in a `Connections`) is
not listed.

### S4 — On a host ✅

An ssh:// folder: its files listed by the host's agent (`search/files`,
the folders left out as here), stat-ed 256 at a time (over 8 MB aside),
read through it eight at a time (`fs/read`; binary ones aside, open
documents' texts as they are) and searched in Kode with the same
expression, results arriving file by file. Replace All: an open document
in one undo step; a closed file read again, replaced only while its text
is the one searched, written over the version read (`fs/write`); one
that changed meanwhile or could not be written is told after
(`notReplaced`). Checked on a host. Later, if reading every file proves
slow on large projects: a `search/text` method in the agent, matches
streamed on a channel.
