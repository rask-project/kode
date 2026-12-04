# Kode — Git (the `kode-git` plugin)

A plan for git in Kode: what editors' git support usually does, what the
`kode-git` plugin (`rask-project/kode-git`) does of it and in what order,
and what Kode gives it (`docs/PLUGINS.md`, stage P7). Git stays out of
Kode's core (`ROADMAP.md`): everything here is the plugin, over the SDK.

How to use it: the plugin's guide,
<https://github.com/rask-project/kode-git/blob/main/docs/GUIDE.md>.

Status: **done** (G0–G7, here and on a host; what this plan asked for and
the SDK allows — the few things it does not are said where they are). Stages are marked ✅ done · 🚧 in progress · ⬜ not
started.

---

## 1. What editors do

What the usual git support offers, from the editors' own and the most used
extensions: VS Code's built-in Git (the Source Control view), GitLens (VS
Code), JetBrains' IDEs (the Commit and Git tool windows), Xcode (Source
Control), Zed (the Git panel), Qt Creator (Git and its Locator), Sublime
Merge. Grouped by how common it is.

**Everyone has it:**

| Feature | What it is |
|---|---|
| Changed lines in the gutter | a bar beside each added or changed line, a mark where lines were removed, against the index or HEAD; updated as one types |
| The file tree's status | each file's state (modified, added, untracked, deleted, renamed, conflicted) as a color and a letter; folders holding changes tinted |
| The branch | the current branch in the status bar or toolbar, a menu to switch or create one; ahead/behind counts; fetch, pull, push |
| The changes | a list of the changed files, staged and not; stage, unstage and discard by file; a click shows its diff |
| Commit | a message field (the first line's length counted), Commit, Amend |
| Diff | a file against HEAD or the index, side by side or inline, highlighted |
| Conflicts | the conflicted files listed; each conflict block marked in the editor with Accept Current, Accept Incoming, Accept Both; resolved files staged |

**Most have it:**

| Feature | What it is |
|---|---|
| A change's peek | clicking a gutter mark shows the old lines in place, with Revert and Stage for that change (hunk), and next/previous change |
| Staging part of a file | a hunk, or the selected lines, staged alone |
| Blame | who changed each line and when: the current line's author, date and summary after its end (GitLens, Zed, VS Code since 2024), or a column beside the gutter for the whole file (JetBrains' Annotate, Xcode's Authors) |
| File history | the commits that touched a file (`log --follow`), each one's diff |
| Stash | stash (with a message, untracked files included), apply, pop, drop |
| The commands' log | an output page with every git command run and its output (VS Code's Git output) |

**Some have it (GitLens, JetBrains, Sublime Merge):**

| Feature | What it is |
|---|---|
| Blame's details | a hover on the blame with the full message, hash (copied), date, the change's diff, links to the commit on GitHub/GitLab |
| Line history | the commits that touched the selected lines (`log -L`) |
| The commit graph | branches and merges drawn |
| A commit's details | its files and their diffs; a file at a revision opened read-only |
| Branch comparison | a branch's commits and files against another |
| Interactive rebase | the todo list edited as a list (pick, squash, reorder) |
| Worktrees | the repository's worktrees listed (branch, changes, ahead/behind); one created from a branch, opened in a window, removed, pruned, locked (GitLens' Worktrees view, VS Code since 1.103, JetBrains since 2025.3) |
| Cherry-pick, revert a commit, tags, submodules | from the history or menus |
| Hosting | pull requests, issues, "open on GitHub", permalinks |
| Generated commit messages | from the staged diff, by a model |

---

## 2. Principles

- **The editor shows git's state and does the short, frequent things**;
  the terminal stays the place for the rest. A user who lives in the
  command line gets what a terminal cannot show: the changes beside the
  code, who changed a line, a diff in place.
- **`git` itself, never a reimplementation** (no libgit2): the plugin runs
  the user's `git` through the SDK's `Process`, here or on the folder's
  host, with the user's configuration (hooks, signing, credentials, pull
  strategy). Every command it runs is in its Output page, as typed.
- **Nothing waits on git while typing.** Commands run as processes, their
  output parsed in C++ (porcelain formats, `-z`); results replace what is
  shown when they arrive; one run of a kind at a time, a newer request
  replacing a waiting one.
- **What is not shown is not run** (Kode's rule): blame only for documents
  open in a split, the history only while its page shows, the status
  refreshed only while a window shows the folder.
- **Destructive actions ask first** (discard, drop a stash, push --force is
  not offered). Nothing is pushed or pulled by itself: no auto-fetch by
  default.
- **The same on a host**: an ssh:// folder's git runs there, its files read
  there (`Process`, `Files`); nothing is copied to the Mac.
- Git ≥ 2.25 (`switch`, `restore`, `status --porcelain=v2`, `blame
  --contents`); an older one is told in the status item.

---

## 3. Blame (as GitLens)

The feature asked for first. Three parts:

**The current line** — after the end of the caret's line, faint, in the
editor's font:

```
    return m_buffer.lineCount();        Mauro Marssola, 3 days ago • TextBuffer: lines by index
```

- Format: `author, when • summary`; the user's own commits as **You**;
  lines not committed yet: **You • Uncommitted changes**. `when` relative
  ("3 days ago", "2 years ago").
- Shown once the caret rests on a line (no delay when the blame is
  already known), only with one caret and no selection; hidden on the line
  being typed in until the caret moves.
- Off with a setting, or View > Toggle Line Blame.

**Its details** — the pointer resting on the annotation shows a tip (as
the problems' tip: selectable text, stays while the pointer is on it):

- the author's name and email, the date (absolute and relative), the
  commit's full message, its short hash (Copy);
- what that commit changed in these lines (a small diff);
- Show Commit (its details: files and diffs), Previous Revision (who
  changed the line before that commit — the line blamed at the commit's
  parent —, in the same tip; Back returns), Line History (`log -L` for the
  line), and, when the remote is GitHub, GitLab or Bitbucket, Open Commit
  on the site / Copy Link to the Line.

**The whole file** — View > Toggle File Blame (⌃⌥⌘B): a column at
the gutter's left for every line, as JetBrains' Annotate:

- consecutive lines of the same commit as one block: on its first line the
  author (short) and the date; a thin bar beside it colored by age (the
  newest warm, the oldest cold, as GitLens' heatmap);
- a click on a block selects that commit (its lines tinted while its tip
  is open) and shows its tip; the column closes with the toggle or Escape
  (`ViewRef.escapePressed()`, SDK 1.7: Escape the editor left unused).

**How it is computed**

- `git blame --porcelain --contents - -- <path>` with the document's text on
  stdin: the blame of what is in the editor, unsaved edits included (their
  lines "not committed yet"), so it never disagrees with what is shown.
- `-w` (whitespace ignored) by a setting, on by default;
  `--ignore-revs-file .git-blame-ignore-revs` when the repository has one
  (GitHub's convention for formatting commits).
- Run when a document opens in a split, after it is saved, and when HEAD
  moves (checkout, commit, pull); between runs the annotations move with
  the edits (Kode's decorations follow edits) and edited lines read
  "Uncommitted".
- Parsed in C++ on a worker into a run per block (commit, first line,
  count) and the commits' details once each; the line annotation reads it,
  nothing is asked per caret move.
- A file over 20 000 lines: the current line only (`-L n,n`), asked as the
  caret rests (300 ms); no whole-file column (the SDK does not tell a
  plugin which lines are in view).
- Untracked or ignored files, and files outside the repository: nothing.

---

## 4. The rest of the plugin

### The gutter: changed lines

- A bar for added lines (green), changed lines (blue), a mark between lines
  for removed ones (red), as Xcode and VS Code; colors from Kode's theme.
- Against the index (what `git diff` shows: staged changes are done);
  untracked files: none. The index's text read once (`git show :<path>`),
  again when the index changes; the diff (`Diff.lines()`) on a worker, again
  300 ms after an edit stops.
- A click on a mark: the change's **peek**, a popup under its lines with
  the old text (highlighted, removed lines struck), and Revert Change (the
  old lines back, one undo step), Stage Change (`git apply --cached` with
  that hunk), Previous / Next Change.
- Navigate > Next Change / Previous Change (⌥F5 / ⌥⇧F5).
- Stage Selected Lines (the editor's right-click menu): only the changed
  lines selected, the rest of each change left unstaged.

### The file tree

- Each file's state as a letter at its row's end and its name's color:
  **M** modified (blue), **A** added (green), **U** untracked (green, the
  name only), **D** deleted (red; shown while open), **R** renamed, **C**
  conflicted (red, bold); ignored files dimmed (a setting). A folder
  holding changes: a dot.
- From `git status --porcelain=v2 -z --untracked-files=all`, refreshed when
  `.git/index`, `.git/HEAD` or the refs change and after a save, at most
  once per 500 ms.

### The status bar

- The branch (or the commit when detached; "Rebasing", "Merging",
  "Cherry-picking" while one is in progress), `↑2 ↓1` ahead/behind its
  upstream, a dot while the work tree has changes.
- A click: a native menu with the local branches (the current checked),
  then the remote ones; New Branch…; Fetch, Pull, Push (Push sets the
  upstream when there is none, after asking); while a merge or rebase is
  in progress, Continue and Abort.
- A running fetch/pull/push shows as Kode's notification (spinner, the
  command); a failure in an alert with git's message.

### The Git page (sidebar, as VS Code's Source Control)

Everything git is managed from one sidebar page, **Git** (⌘2, beside
Files), for the window's folder: one scrolled column of sections, each
collapsible by its title (its count there, its state kept per folder), its
actions as buttons on its title and on a row's hover, and in their
right-click menus. The editor shows (blame, the gutter, conflicts); the
page manages. In order:

1. **The state bar** (only while a merge, rebase, cherry-pick or revert
   is under way: "Conflicts" below).
2. **The commit**: the message and Commit (below).
3. **Changes**: Merge Changes, Staged, Changes, Untracked (below).
4. **Branches**: the local ones, the window's first and checked, each with
   `↑ ↓` against its upstream and those checked out in another worktree
   marked; then each remote's (collapsed). A click switches to it (with
   changes: asks to stash them around it); its menu: Create Branch From…,
   Rename…, Delete… (`-d`, then `-D` asked), Merge into Current, Rebase
   Current onto, Pull, Push, Publish, Set Upstream…, Compare with Current,
   Open Its Worktree. The title: + (New Branch…), Fetch, Pull, Push, Sync.
5. **Worktrees** (below).
6. **Stashes**: each by message and age; a click shows its diff; Apply,
   Pop, Drop (asked); the title: + (Stash…: a message, untracked files or
   not).
7. **History**: the repository's commits (or the file in view's, a toggle
   in the title), a filter field; below.

The status bar's branch item opens the page at Branches; the page's icon
in the sidebar carries the number of changes. On a host the same, run
there.

#### Changes

- Groups: **Conflicts**, **Staged**, **Changes**, **Untracked**; each file
  by name with its folder faint, its letter; a group's count; collapsed by
  a click on its title.
- On a file: a click opens its diff (against the index, or HEAD for staged
  ones) in a split; buttons on hover: Open File, Stage/Unstage (+/−),
  Discard (asks: the changes are lost; an untracked file goes to the
  Trash). A group's title: Stage All, Unstage All, Discard All.
#### The commit

- Commit… opens the message in a native sheet on the window (`TextPrompt`
  with `multiline`: an `NSTextView`, Return breaks the line, ⌘↩ commits;
  what was typed kept when it is cancelled or the commit fails; the first
  line's length under the field, `end/50`, orange past 50 and the
  characters past it tinted: `TextPrompt.firstLineLimit`, rask); a menu
  beside it: Amend (the last message filled in), Sign Off, Commit All
  (stages tracked changes first; asked when nothing is staged). Hooks run as git
  runs them; a failing hook's output in an alert.

### Diffs

- In a split (`DiffView`): side by side, or inline (a toggle), both texts
  highlighted by their syntax, changed words marked inside changed lines,
  the scroll synced, next/previous change; read-only.
- File > Compare With > HEAD / Index / Branch or Commit… for the document
  in view.

### History

- The Git page's History section: the repository's commits, or the file
  in view's (`log --follow`); each row: summary, author, date, short hash,
  its branches and tags; loaded a page at a time while the section is
  open; a click opens the commit's details in the section (message, files
  changed; a file's click its diff in a split); a filter field (message,
  author, path).
- From a commit: Copy Hash, Open File at This Revision (a read-only
  document), Compare With Current, Revert Commit, Cherry-Pick, Create
  Branch Here, Checkout (detached, asked).
- Line History: the commits of the selected lines (`log -L`), from the
  editor's right-click menu and blame's tip.

### Conflicts (as VS Code)

A merge, rebase, cherry-pick, revert or stash pop that stops on conflicts
leaves markers in the files (`<<<<<<<`, `|||||||` with `diff3`, `=======`,
`>>>>>>>`). Kode resolves them two ways, as VS Code: in place, block by
block, or in the merge editor for the whole file.

**What is going on** — while the repository is in such a state (`.git/
MERGE_HEAD`, `rebase-merge/`, `CHERRY_PICK_HEAD`, `REVERT_HEAD`):

- A bar on top of the Git page: "Merging *feature* into *main*"
  ("Rebasing *main* onto *origin/main* — 3 of 7", "Cherry-picking
  *a1b2c3d*"), the conflicts left (`2 files, 5 conflicts`), and Continue
  (enabled once none is left: `git merge --continue`, `rebase
  --continue`…), Skip (rebase, cherry-pick) and Abort (asks: `--abort`).
- The Git page's Merge Changes group first: the conflicted files, red in
  the tree; their letter (!) in the split's documents pop-up and, in its
  color, in Ctrl+Tab's switcher (Kode reads `FileDecorations` there too).
- The status item shows the state (`main ↑1  2 conflicts  MERGING`: the
  document's conflicts, a click goes to the next); its menu has the same
  Continue, Skip and Abort.

**In place** — in a document with markers:

- Each block's parts tinted: current (ours, green), base (gray, with
  `diff3`), incoming (theirs, blue); the marker lines dimmed.
- Above each block a bar of links, as VS Code's CodeLens: **Accept Current
  Change | Accept Incoming Change | Accept Both Changes | Compare
  Changes**; each one edit, one undo step. Compare opens the two sides in
  `DiffView`.
- Edit, and the editor's right-click menu while the caret is in a block
  (`"when": "git.atConflict == true"`: `Plugin.setContext()`, SDK 1.7):
  Accept Current / Incoming / Both Changes for the block at the caret; Accept All Current, Accept All Incoming, Accept All Both for the
  file (one undo step); Next Conflict / Previous Conflict (Navigate, ⌥F8 /
  ⌥⇧F8 as VS Code's).
- The blocks are tinted (bands) and marked, from the first marker to the
  last, in the gutter and the minimap (`LineMark::Conflict`, SDK 1.7, in
  the error color); the status bar counts the conflicts left in the
  document.
- When the last block goes, a button above the first line offers **Mark
  as Resolved** (the document saved, then `git add <file>`), while git
  still lists the file as unmerged. The SDK has no hook into saving, so
  the markers are checked when staging instead: staging a file with
  markers left (Merge Changes' +, Stage All) asks first (Stage Anyway).

**The merge editor** (a file's Resolve in Merge Editor, from its block bar,
its row in Merge Changes or Edit > Conflicts; as VS Code's three-way
editor):

- Three panes: **Incoming** (theirs) at the top left, **Current** (ours)
  at the top right, **Result** under them, editable; Show Base adds the
  common ancestor as a fourth (`git show :1:<file>`, `:2:`, `:3:` for the
  three versions). Scrolling is synced through the changes.
- In Incoming and Current each change has a checkbox (**Accept
  Incoming**, **Accept Current**); taking both puts them in order (current
  first, a menu to swap); the result shows each conflict's state —
  unhandled (red), taken from one side, both, or edited by hand.
- A counter "3 conflicts remaining" with next/previous; Accept All
  Incoming / Current / Both and Reset (back to the markers) for the file.
- **Complete Merge** writes the result, stages it and closes the editor;
  with conflicts left it asks first. Closing without completing keeps the
  file as it was (markers included).
- A file with conflicts only in one side's deletion (deleted by them / by
  us) offers Keep / Delete instead (`git add` / `git rm`).

On a host the same: the versions read there, `git` run there.

### Worktrees

A worktree is another folder checked out from the same repository, on its
own branch (`git worktree`): working on two branches at once without
stashing, a review beside the work, an agent's branch apart. All of them
share one repository: a commit made in one is at once in the others'
history, a fetch serves them all, and a branch is checked out in one
worktree at most. What each has alone is its files, its index and its
branch: "syncing" a worktree means its branch with its upstream (pull and
push) and with the branch it came from (main moved on meanwhile). In Kode a
worktree is a folder like any other, so each has its own window and
session (its splits, documents and panels), and everything above works in
it as in the main one.

**The Worktrees section** (in the Git page, after Branches; collapsible,
its count in the title):

- Each worktree: its folder's name, its branch (or the commit, detached),
  a dot while it has changes, `↑2 ↓1` against its upstream, `3 behind
  main` against its base branch (the branch it was created from, kept in
  `branch.<name>.kodeBase`; else the main worktree's); the main one
  first and marked, the window's own one checked. Locked ones with a lock,
  missing ones (their folder gone) dimmed with "missing".
- A click opens it: in this window when its folder is the window's (none
  else), otherwise a new window (⌥click: this window, replacing its
  folder). Its window's session comes back as for any folder.
- From `git worktree list --porcelain -z`, its changes and ahead/behind by
  `git -C <worktree> status --porcelain=v2 --branch` for each one, asked
  while the section is open; refreshed when `.git/worktrees` changes.

**Actions** (on a worktree's row: hover buttons and its right-click menu;
the section's title: + and a menu):

| Action | What it runs |
|---|---|
| New Worktree… | a sheet: the branch — a new one (its name, from HEAD or a branch/commit chosen) or an existing one not checked out elsewhere, a remote one making its tracking branch —, the folder (default `<repository>-worktrees/<branch>` beside the repository, `/` in a branch as `-`), Open after creating (on: in a new window); `git worktree add [-b <new>] <folder> <start>` |
| Open / Open in This Window / Open in New Window | Kode's folder opening (`Workspace.openFolder()`) |
| Reveal in Finder, Copy Path, Open in Terminal | the system's (Terminal: Konsoll when installed, else Terminal) |
| Sync | its branch with its upstream, as VS Code's Sync: `git -C <worktree> pull` (`--ff-only`, or `--rebase` per the setting) then `push`; without an upstream, **Publish Branch** (`push -u origin <branch>`) instead; with local changes, asks to stash them around it |
| Pull / Push | each half of Sync alone |
| Update from *base*… | brings the base branch's new commits in: Merge (`git -C <worktree> merge <base>`) or Rebase (`rebase <base>`), chosen in the sheet (the setting's default); the base fetched first when it has an upstream (checked out nowhere: `fetch <remote> <ref>:<base>`; else `fetch <remote>` and `merge --ff-only @{upstream}` where it is), left as it is here when it cannot move (offline, diverged: Git Output tells why); conflicts go to the resolution above, in that worktree's window |
| Merge into *base* / Squash into *base* | the other way, when the work is done: in the base's worktree, `git merge <branch>` (or `merge --squash`, then a commit with git's prepared message); then offers to remove the worktree, with its branch or not |
| Fetch | `git fetch --prune` (shared by all worktrees: the repository's) |
| Sync All | Sync for each worktree with an upstream and no changes, one after another; a summary of what moved and what was skipped |
| Switch Branch… | `git -C <worktree> switch <branch>`, as Branches' switch, for that worktree |
| Rename… / Move… | `git worktree move <worktree> <new folder>`; an open window on it follows the new folder |
| Lock… / Unlock | `git worktree lock --reason <text>` / `unlock` (a lock keeps prune and remove away, e.g. a worktree on a removable disk) |
| Remove… | asks; with changes or untracked files, says so and offers Remove Anyway (`--force`); windows on it are closed first (their documents saved or the review asked, as closing a window); then `git worktree remove [--force] <worktree>`; Remove with Its Branch (a button beside Remove: then `git branch -d`, refused unless merged) |
| Prune | `git worktree prune` for the missing ones (listed first, asked) |
| Repair | `git worktree repair`: links fixed after a worktree or the repository was moved outside Kode |
| Compare with This Worktree | the window's document against the same file in another worktree, in `DiffView` |

**Elsewhere:**

- The status item shows the worktree's name before the branch when the
  window is not on the main worktree (`kode-feature ⎇ feature`), and its
  menu has Worktrees ▸ (each one, to open; New Worktree…).
- Branches (the Git page) marks those checked out in another worktree (they
  cannot be switched to here) and offers Open Its Worktree instead.
- The start page's recent folders are Kode's; nothing changes there.
- On a host: the same, the folders on the host; Reveal in Finder and Open
  in Terminal hidden (left out of the menu: a native menu ignores an
  item's `visible`).

### Stash

- The Git page's Stashes section (above); also Stash… and Pop Latest in
  the menu of Changes' title.

### Output

- A panel page **Git Output** (bottom by default; a log to read, not to
  manage, so not in the sidebar), opened from the Git page's menu: each
  command as run (`$ git …`, its folder,
  its time) and its output, the last 500 commands; errors in red.

### Settings (Settings > Plugins > Git)

- Line blame on/off, its format (`${author}, ${ago} • ${summary}`), dates
  relative or absolute, whitespace ignored.
- Gutter marks on/off; the tree's letters on/off, ignored files dimmed.
- Fetch every N minutes (0: never, the default).
- Confirm before discarding (on).
- Pull: fast-forward only (default) or rebase; Update from base: merge
  (default) or rebase.
- New worktrees' folder: beside the repository (`<repository>-worktrees`,
  default) or one chosen.
- Conflicts: show the block bar (on); open the merge editor first (off).

### Not planned

The commit graph, interactive rebase, submodules' own UI, tags
beyond the history's menu, pull requests and issues, generated commit
messages. The terminal does them better or they belong to other tools;
each can come later as its own stage when asked for.

---

## 5. What Kode gives the plugin (P7, SDK 1.6)

| Piece | What it is | Used by |
|---|---|---|
| `Decorations` | per document, set as a whole by a plugin and moved by edits: **gutter marks** (added, changed, removed — Kode's colors), **line backgrounds** (conflict blocks, a selected commit), an **end-of-line annotation** (faint text after a line, one per line), a **gutter column** of text runs and color bars with its width (file blame); a click or hover on any of them reported with its line | changed lines, blame, conflicts |
| Tips | a plugin's component shown in Kode's tip window (as the problems' tip) anchored at a line, for a hover or a click; popups the same way for a change's peek | blame's details, peek |
| `FileDecorations` | the tree's files by path: a letter, a color, a folder's dot | the tree |
| `Diff` | `lines(a, b)`: the changes between two texts on a worker (Kode's `textDiff()`), by lines and the words inside | gutter, peek, diff view |
| `MergeView` | a split's three-way view: incoming and current read-only with a checkbox per change, the result editable (a document's text, undo as any edit), base on request; synced scrolling, the conflicts' states, next/previous; Kode lays them out, the plugin gives the texts and the changes | conflicts |
| Line actions | links over a line (as CodeLens: the conflict block's Accept…), set by a plugin with its other decorations, a click reported with its line and key | conflicts |
| `DiffView` | a split's view of two texts: side by side or inline, highlighted, synced, next/previous change; read-only (P10 adds accept/reject) | diffs, history, conflicts' Compare |
| `Workspace.openFolder()` | a folder opened in this window or a new one, as Kode opens folders (sessions included); the windows on a folder closed (`closeFolder()`, the save review first) and followed to a new path (`moveFolder()`) | worktrees |
| `Workspace.openText()` | a read-only document of a text with a title and syntax (a file at a revision) | history |
| `Files.watch()` | a file or folder's changes, here (FSEvents) or on a host (`watch/set`) | `.git/index`, `HEAD`, refs |
| `Process` prompts | a program's password prompts (`GIT_ASKPASS`, `SSH_ASKPASS`) answered by Kode's prompt sheet, as Kode's own ssh does | push/pull over HTTPS or a key with a passphrase |
| Editor actions | a plugin's actions in the editor's right-click menu (`editor/context`) and Navigate (Next/Previous Change) | Line History, Compare |

Diagnostics by source (P7 in `PLUGINS.md`, SDK 1.8's `Diagnostics`) are the
CMake plugin's need, not git's; done with P7.

---

## 6. Stages

| Stage | Status |
|---|---|
| G0 — Kode's side: decorations, tips, file decorations, `Diff`, watching, prompts | ✅ |
| G1 — The plugin's base; blame (line, tip, file); the branch item | ✅ |
| G2 — Changed lines in the gutter, the peek; the tree's status | ✅ |
| G3 — Worktrees: list, open, create, update, remove, prune, lock; `openFolder()` | ✅ |
| G4 — The Git page: stage, unstage, discard, commit; `DiffView` | ✅ |
| G5 — Branches and remotes: switch, create, fetch, pull, push; prompts | ✅ |
| G6 — History, commit details, line history; `openText()` | ✅ |
| G7 — Conflicts; stash; Output; the merge editor | ✅ |

### G0 — Kode's side

SDK 1.6: `Decorations` (marks, backgrounds, annotations, a gutter column;
moved by edits, drawn only for the rows in view, in one geometry node as
the diagnostics), tips anchored at a line, `FileDecorations` (`FileTree`'s
`decoration` role, the sidebar's delegate), `Diff.lines()`, `Files.watch()`.
Tests: decorations moved by edits and drawn only in view; annotations laid
out after a row's text without touching its layout's reuse; the tree's
decorations by path; a watched file's change told here and on a host.
**Done when:** a test plugin marks lines, annotates one, colors a file in
the tree and is told of a file's change.
**Status:** ✅ the lines (`Decorations` in `TextDocument`, drawn by
`EditorView`: marks, bands, the label column and the caret line's
annotation; `LabelTip.qml` over a label, on hover or click). ✅
`FileDecorations`, `Diff.lines()`, editor actions (`editor/context`,
Next/Previous Change), `FileWatch` (a file's or folder's change, here;
the host's side through the agent's `watch/set`; on a host the plugin
also reads the repository again as Kode comes back to the front), `Workspace.compare()` (`DiffView`), prompts (a plugin's
programs run with `kode-askpass` as `GIT_ASKPASS` and `SSH_ASKPASS`: git's
username and password, a key's passphrase, a host key's question, as
Kode's sheets; checked against a server asking for Basic authentication).

### G1 — Blame

`rask-project/kode-git`: the service, `git` found and its version checked,
the repository's root (`rev-parse --show-toplevel`), the branch item
(read-only). Blame as section 3: the current line, its tip, the file's
column, `--contents -`, `.git-blame-ignore-revs`.
**Done when:** on Kode's own repository, here and on a host, the caret's
line tells who changed it and when, its tip shows the commit, and the
file's column shows every line's.
**Status:** ✅ on this Mac (View > Toggle File Blame ⌃⌥⌘B, Toggle Line
Blame; the tip's message, hash and link; the branch, ahead/behind and a dot
for changes in the status bar), here and on a host. ✅ The tip's whole
plan: what the commit changed around the line (`git show -U0`, the hunk
holding it: `hunkAround()`, tested), Show Commit (`git show --stat
--patch` in `Workspace.openText()`), Previous Revision (`git blame -L o,o
hash^ -- <path at the commit>`, the line's origin from the porcelain:
runs split where origins are not consecutive), Copy Link to the Line
(`lineLink()`, tested), the file column's commit tinted while its tip is
open (`Decorations`, merged with the conflicts' and the changes'); documents over 20 000 lines:
the caret's line alone (`-L n,n`, with `--contents -` only when
modified). The git version checked once per machine (`git version`; under
2.25: a warning on the status item). Checked by hand here. ✅ Escape
closes the file's column (`ViewRef.escapePressed()`, SDK 1.7). Checked
here and on a host (the column, its tip with the commit's hunk, Escape).

### G2 — Changes in place

The gutter's marks against the index, the peek with Revert and Stage
Change, Next/Previous Change, the tree's letters and colors.
**Done when:** editing a file marks its lines as one types, a change is
reverted or staged from its peek, and the tree shows what `git status`
does.
**Status:** ✅ on this Mac: the marks against the index (`Changes`: `git
show :path`, `Diff.lines()` 250 ms after an edit; added, changed, removed
above and below), a mark's tip (`ChangeTip`: the index's lines, Revert,
Stage with `git apply --cached --unidiff-zero`), Navigate > Next/Previous
Change (⌥F5, ⌥⇧F5: `EditorView::goToChange()`), Stage File in the editor's
right-click menu (the document's text as edited: `hash-object`,
`update-index --add`), the tree's letters, colors
and folders' dots from `git status --porcelain=v2 -z` (`Files.decorate()`,
`FileDecorations`); ignored files dimmed; checked by hand here and on a
host (the tree read again as Kode comes back to the front). ✅ The peek's
Previous / Next Change (the tip moves to that change), Stage Selected
Lines (`stagedText()`, tested: the index's text with the selected lines of
each change; written with `hash-object -w`, `update-index --cacheinfo`).

### G3 — Worktrees

The Worktrees section and its actions (section 4), the status item's
worktree name and menu; `Workspace.openFolder()`, `closeFolder()`,
`followMove()` in Kode.
**Done when:** on Kode's repository a worktree is created for a new
branch and opens in its own window, is synced (published, pulled,
pushed), updated from its base by merge and by rebase, renamed, locked and
removed (with changes: asked), and a missing one pruned and repaired; here
and on a host. Update from base's conflicts wait for G7 (until then git's
message, the merge left to the terminal).
**Status:** ✅ `Workspace.openFolder()`, `closeFolder()`, `followMove()` (SDK 1.6). The Worktrees section
(`Worktrees`, `git worktree list --porcelain -z` read by `worktreesOf()`,
tested): each one's folder, branch, changes, ↑ ↓, the main one and the
window's marked, locked and missing ones; a click opens it in its window
(a new one), Open in This Window, Compare Document with This Worktree
(the window's document against the same file there, `Workspace.compare()`;
missing there: an empty side), Switch Branch ▸ (the local branches
checked out nowhere), Move… (`git worktree move`; its windows, documents
and Open Recent follow), Sync, Pull, Push (Publish Branch
without an upstream; `Remotes`, a spinner on its row while it runs),
Reveal in Finder, Copy Path, Lock…/
Unlock, Remove… (its windows closed first, unsaved documents asked about:
Cancel keeps it; with changes: Remove Anyway, `--force`); the title's +
New Worktree… (a sheet: a new branch from HEAD, a branch or a commit
typed, or an existing one — a local branch checked out nowhere, a remote's
tracked by a new local one —; the folder, `<repository>-worktrees/<branch>`
until typed; opened in a new window or not), Prune
Missing, Repair, Sync All (each worktree with an upstream and no changes,
one after another; a summary of those synced, skipped and failed). The
status item: the worktree's name before the branch
when it is not the main one (`git rev-parse --git-dir --git-common-dir`),
its menu's Worktrees ▸ (each one, to open; New Worktree…). Checked by hand
here and on a host (created, opened, removed). ✅ Each branch's base
(`branch.<name>.kodeBase` in git's config, set when a worktree makes its
branch: the start point, else the window's branch; else the main
worktree's), Set Base…; Update from “base” (merge, or rebase: the
setting) and Merge into “base” (run in the worktree where the base is
checked out); conflicts in another worktree offer to open it. Checked by
hand here and on a host. ✅ Squash into “base”, Open in Terminal, Remove
with Its Branch (`branch -d` after the removal), and the offer to remove
the worktree once its branch is merged into its base. ✅ Update from
“base” fetches the base first when it has an upstream (checked here: the
remote's commit reached the base and the worktree); Reveal in Finder and
Open in Terminal left out of a host's worktree menu (checked on a host).

### G4 — Committing

The Git page, `DiffView` in a split, Compare With.
**Done when:** a change is staged, reviewed in a diff and committed from
Kode, and amended.
**Status:** ✅ the page (`GitPage`, `Repository`: `git status
--porcelain=v2 -z --untracked-files=all`), its groups (Merge Changes,
Staged, Changes, Untracked; collapsed by their title), stage, unstage
(`rm --cached` before the first commit), discard (asked; untracked files
to the Trash: `Files.trash()`, SDK 1.6) by file and by group, paths on
stdin (`--pathspec-from-file`, literal), Commit… (the message in a native
sheet, the first line's length counted against 50; nothing staged: asked, Commit All), Amend (the last message filled in), Sign Off; a click opens
the file's diff in `DiffView` (`Workspace.compare()`: staged, HEAD against
the index; not staged, the index against the work tree; untracked and
conflicted files open as they are; Open File on hover), side by side,
read-only, each side numbered by its own lines, scrolled together, ⌥F5
between changes; the page only in a repository (`folderContains`).
Compare with HEAD and with Index in the editor's right-click menu (the
document as edited against git's). The page's count on its button (the
files changed, untracked too: `Plugin.setBadge()`). The changed words inside a changed line (tokens of the line
removed and the one added beside it, their common subsequence; lines
sharing no word tinted whole). Compare With… (the editor's right-click
menu: a branch, tag or commit asked in a sheet, HEAD~1 first, the last
one again). The inline view (the bar's button, `Preferences.unifiedDiff`:
one text, each change's removed lines before its added ones, numbered by
the after side). Checked by hand here and on a host (side by side and
inline). Changes made outside Kode (the
terminal's add, commit, checkout) show at once: each repository shown is
watched (`FileWatch`, SDK 1.6: its git folder and `logs/HEAD`; reads run
with `--no-optional-locks`, so they never write the index themselves);
the work tree's files edited elsewhere still show when Kode comes back to
the front.

### G5 — Branches and remotes

The Git page's Branches section, New Branch, Fetch/Pull/Push with notifications, prompts
answered by Kode.
**Done when:** a branch is created, switched to, pushed with its upstream
set, and pulled, here and on a host.
**Status:** ✅ Fetch (`--prune`), Pull (`--ff-only`), Push (Publish
Branch without an upstream: `push --set-upstream` to the first remote) in
the page's options menu; what runs, with a spinner, else "2 to pull, 1 to
push" with ↓ and ↑; failures in an alert with git's message; checked by
hand here. The Branches section (`Branches`, `git for-each-ref`: the
local ones, the current first and checked, ↑ ↓ against the upstream,
"worktree" for one checked out elsewhere, "gone"; then Remote Branches,
shown by their title): a click switches (a remote's tracked by a new
local branch), the title's + New Branch… (checked out), the right-click
menu Switch, New Branch From…, Set Upstream… (`origin/<name>` offered,
empty: none), Rename…, Delete… (`-d`; not merged: asked, `-D`). Sync (pull, then push). The status bar's branch menu: the
local branches, New Branch…, Fetch, Pull, Push, Sync (`Remotes`: one at a
time per repository, the page's and the status bar's alike, in Kode's
notification while it runs). Checked by hand here and on a host (a
click switches, Delete… asked, Fetch, Pull, Push, a commit from the
prompt). ✅ Merge “X” into
Current (`--no-edit`), Rebase Current onto “X”… (asked), Compare with
Current (the files that differ above the branches, each a `DiffView`;
read again as HEAD moves), a switch with changes in the way: Stash and
Switch (stashed with new files, popped on the branch; a conflicting pop
keeps the stash). Conflicts stop in the state bar, without an alert:
told by the index's unmerged entries (`ls-files --unmerged`), whatever
git's language. Checked by hand here and on a host. ✅ The branch menu's
Pull and Push for a branch not checked out (`fetch <remote>
<branch>:<branch>`, fast-forward only; `push <remote> <branch>:<branch>`,
Publish without an upstream; checked out in another worktree: run there)
and Open Its Worktree (a click on such a branch opens it too).

### G6 — History

The Git page's History section, commit details, a file at a revision, Line History, the
commits' actions.
**Done when:** a file's history is browsed and an old version compared with
the current one.
**Status:** ✅ `Workspace.openText()` (SDK 1.6). The History section
(`History`; `git log` read by `commitsOf()`, tested): the repository's
commits or the file in view's (`--follow`; the last one while Kode's own
document is in view), 50 at a time, filtered by message or "@author"
(git ANDs `--grep` with `--author`); a commit opened in place (`show -s
--format=%B`, `diff-tree --name-status` against its first parent), a
file's diff in a split; Copy Hash, Open File at This Revision, Compare
with Current, Create Branch Here…, Checkout (detached, asked),
Cherry-Pick, Revert Commit; Line History (`log -L`) of the selected
lines from the editor's right-click menu and blame's tip
(`Workspace.activeView`, `Plugin.showPage()`); checked by hand here and
on a host. ✅ The filter's paths (`/path`, from the repository's top:
`-- :(top)path`, tested) and Open Commit on the Web.

### G7 — Conflicts, stash, output

The repository's state bar (Continue, Skip, Abort), Merge Changes, the
conflicts in place (tints, the block bar, Edit's Accept and Accept All,
Next/Previous, Mark as Resolved), the merge editor (`MergeView` in Kode); stash; Output.

**Done when:** a merge with conflicts is resolved in place and one in the
merge editor, and continued from Kode; a rebase's conflicts resolved step
by step and one aborted; here and on a host;
a stash is made and popped; every command run is in Output.
**Status:** ✅ The repository's state (`RepositoryState`; the git
folder listed, then only the operation's files read: `operationOf()`,
`operationStateOf()`, tested): the Git page's bar ("Merging feature into
main", "Rebasing topic onto a1b2c3d — 1 of 2", the files with conflicts
left), Continue (`-c core.editor=true <op> --continue`: git's message
kept) once none is left, Skip (not a merge's), Abort (asked); the status
item's badge (`MERGING`, `REBASING 1/2`); checked by hand on a merge, a
rebase (Skip) and a cherry-pick (Abort). ✅ The conflicts in place
(`Conflicts`, `conflictsIn()`/`resolve()` tested): the active document's
blocks as bands (current, base, incoming, the markers), Edit > Accept
Current / Incoming / Both Changes at the caret (one undo step), Navigate >
Next / Previous Conflict; staging the file marks it resolved. ✅ The
status item's badge: a click, Continue, Skip, Abort… ✅ Stashes
(`Stashes`, `stashesOf()` tested): the Git page's section, each by
message, branch and age; a click shows its patch (`Workspace.openText()`,
named by its commit); Apply, Pop, Drop (asked); + Stash… (a message; New
files included or not). ✅ The links on each block's first line
(Accept Current / Incoming / Both Changes, as VS Code's: SDK 1.6's
`DocumentRef.setActions()`). ✅ Stash… and Pop Latest Stash in the Commit Options menu (⋯). ✅ Git Output (`OutputLog`, a QML singleton the `Git` runner
fills; `OutputPage`, a bottom panel page; Show Git Output in the Commit
Options menu). ✅ The merge editor (Kode's `MergeView`, SDK 1.6's
`Workspace.merge()` / `mergeCompleted()`; `src/Merge` tested): from the
markers, incoming and current side by side, lines facing lines, each
conflict's Accept above it in either (both: current first; Incoming First
swaps them), Show Base with diff3's markers, the result editable, each
conflict's state read from its text (undo and edits by hand count) and
tinted; Accept All, Next/Previous Conflict; Complete Merge (asked while
conflicts are left) gives the result to the plugin (`MergeEditor`: the
open document edited and saved, else the file written; then staged).
Opened from Merge Changes' row, the blocks' Merge Editor link, Edit >
Resolve in Merge Editor, or at once (a setting). A file one side deleted:
Keep (+) or Delete (`git rm`). ✅ The settings (Settings > Plugins > Git,
`Options`). Checked by hand here and on a host (a merge resolved in place
and one in the merge editor, a rebase aborted, a stash made and popped).
✅ Compare Changes on each block (its two sides in `DiffView`), Accept All
Current / Incoming / Both (Edit; one undo step), ⌥F8 / ⌥⇧F8, the
document's conflicts counted on the status item (a click: the next), Mark
as Resolved above the first line (`ls-files --unmerged`: both sides
there), staging a file with markers left asked first (`git grep
--no-index`; Stage Anyway). Checked by hand here. ✅ SDK 1.7: each block
marked in the gutter and the minimap (`LineMark::Conflict`); Accept
Current / Incoming / Both in the editor's right-click menu while the caret
is in a block (`Conflicts.atConflict` → `Plugin.setContext("atConflict")`,
the commands' `"when": "git.atConflict == true"`); the conflicted file's
letter in the documents pop-up and Ctrl+Tab. Checked by hand here and on
a host (the marks, Compare Changes, Accept Incoming from the right-click
menu, Mark as Resolved, Continue).

---

## 7. Decisions

- The gutter is against the index, as `git diff`: what is staged is done.
- Fetching on a schedule is offered, off by default.
- Git is managed from one sidebar page with sections (changes, branches,
  worktrees, stashes, history), not from panels or menus; the bottom panel
  only for Git Output.
- Conflicts as VS Code: in place by default, the merge editor on request
  (Resolve in Merge Editor); Continue only when none is left.
- What the plugin needs of the editor goes into the SDK as a general
  piece, not a git-only one: a command's `when` on the plugin's own state
  (`Plugin.setContext()`), Escape the editor left unused
  (`ViewRef.escapePressed()`), a conflict's mark (`LineMark::Conflict`,
  the minimap showing every mark), the documents pop-up and Ctrl+Tab
  reading `FileDecorations` (SDK 1.7). Where there is still no hook
  (saving, the lines in view) it does without: markers checked when
  staging, large files blamed by the caret's line.
- A worktree's base branch is kept in git's config (`branch.<name>.
  kodeBase`), so the terminal and other worktrees see it; Update from base
  merges or rebases per a setting (merge by default).

## 8. Open questions

- Generated commit messages could come from the Agents plugin (P10)
  rather than this one.
