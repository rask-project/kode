# EditorView prototype — benchmark

Roadmap Stage 3: does a C++ `QQuickItem` editing surface (`EditorView`, on a
piece table, laying out and drawing only the visible lines) beat Qt Quick's
`TextEdit` enough to build the editor on it?

**Answer: yes.** `EditorView`'s cost per keystroke and per scroll stays the
same from 1 MB to 100 MB; `TextEdit`'s grows with the file until it drops
frames for seconds. Opening is 15–235× faster and memory 25–40× lower. Stage 4
(`EditorView` replaces `TextEdit`) goes ahead.

## Results

Release build, Apple M1, macOS 27.2.1, Qt 6.12.0, 2560 × 1600 Retina at
60 Hz, window 900 × 700 pt, Menlo 13 pt, no wrapping (both editors).
Taken on 2026-11-25 with `tools/editor-bench/run.sh`.

| Editor | Size (MB) | Open to first frame (ms) | Keystroke work avg (ms) | Keystroke work max (ms) | Keystroke to screen max (ms) | Scroll work avg (ms) | Scroll work max (ms) | Memory (MB) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| TextEdit | 1 | 483 | 11.25 | 12.38 | 16.85 | 19.02 | 34.49 | 119 |
| EditorView | 1 | 32 | 11.63 | 13.36 | 18.94 | 12.27 | 17.77 | 3 |
| TextEdit | 10 | 4 935 | 76.12 | 105.41 | 105.45 | 167.59 | 203.80 | 375 |
| EditorView | 10 | 33 | 11.60 | 13.16 | 19.22 | 13.24 | 17.50 | 9 |
| TextEdit | 100 | 19 550 | 548.51 | 1 194.08 | 1 517.82 | 528.82 | 971.31 | 1 241 |
| EditorView | 100 | 83 | 11.68 | 12.94 | 16.74 | 12.45 | 14.66 | 32 |

What the columns are:

- **Open to first frame**: from handing the decoded text to the editor to its
  first frame on screen (reading and decoding the file are outside the clock,
  the same for both).
- **Keystroke work**: one character typed in the middle of the text, until
  the frame showing it is rendered (`afterRendering`). This still includes
  waiting for the next render tick, which the threaded render loop aligns
  with the display, so ~11 ms is the floor for both editors here: compare how
  the numbers *grow with the file*, not their absolute value.
- **Keystroke to screen**: until that frame is on the display
  (`frameSwapped`); above 16.7 ms a frame was missed.
- **Scroll work**: one jump of the view to another part of the text, until
  the frame is rendered.
- **Memory**: resident size after the first frame minus before loading. macOS
  compresses memory, so this is noisy (TextEdit measured 646 MB for 10 MB in
  an earlier run); the order of magnitude is what counts.

## Reading the numbers

- `EditorView` is flat: typing and scrolling cost the same at 1, 10 and
  100 MB, because it lays out and draws only the ~50 lines in view and edits
  the piece table without copying text. Its memory is the text itself (UTF-16)
  plus the newline index.
- `TextEdit` lays out and keeps nodes for the whole document: at 10 MB every
  keystroke misses about six frames, at 100 MB it freezes for up to 1.5 s per
  key and takes 20 s to open.
- At 1 MB both keep up with the display; the difference there is opening
  (15×) and memory (40×).

## Scene graph update cost

After the prototype, `EditorView` stopped rebuilding its scene every frame
(Stage 4): each line is a `QSGTextNode` placed by its own matrix inside a
transform that carries the scroll (relative to the first line laid out, so
coordinates stay small in huge files); a line's node is found again by its
row (rows are reused by their text, wherever an edit moved them) and filled
only when it first shows; line numbers likewise; the selection is drawn as
rectangles behind the text. "Update" is from the end of animations to the
end of synchronization: polishing (layout) plus `updatePaintNode`.

| EditorView | Size (MB) | Keystroke update avg (ms) | Keystroke update max (ms) | Scroll jump update avg (ms) | Scroll jump update max (ms) |
|---|---:|---:|---:|---:|---:|
| Before | 1 | 1.13 | 1.98 | 1.63 | 2.97 |
| Before | 10 | 1.21 | 1.89 | 1.62 | 3.67 |
| Before | 100 | 1.30 | 1.80 | 1.64 | 3.71 |
| After | 1 | 0.32 | 0.71 | 1.13 | 3.60 |
| After | 10 | 0.30 | 0.79 | 1.02 | 3.22 |
| After | 100 | 0.36 | 0.75 | 1.11 | 2.90 |

A keystroke now lays out one line instead of every line in view (≈ 4×
less work). The scroll test jumps to unrelated parts of the file, where
every line in view is new; scrolling through lines already laid out only
changes a matrix.

## With syntax highlighting

Stage 5: the benchmark's EditorView highlights the text as C++
(KSyntaxHighlighting, the file is the project's own sources). States are
computed from the top in 3 ms slices between frames, so right after
opening, typing in the middle of a large file starts plain and turns
highlighted when the slices get there (at 10 MB after about one second;
at 100 MB not within the test).

| Size (MB) | Open to first frame (ms) | Keystroke update avg (ms) | Keystroke update max (ms) | Keystroke to screen max (ms) | Scroll jump update avg (ms) | Scroll jump update max (ms) | Memory (MB) |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 36.2 | 0.47 | 4.50 | 20.35 | 0.81 | 1.89 | 4 |
| 10 | 33.2 | 0.21 | 2.81 | 32.41 | 0.94 | 3.31 | 9 |
| 100 | 99.9 | 0.09 | 0.20 | 33.16 | 0.44 | 2.79 | 32 |

A highlighted keystroke costs about 0.5 ms (the line highlighted again
and laid out with its formats; the next lines only checked). The max
update is the frame where the view's lines first get their colors (all
laid out again). While slices run, a frame is missed now and then
(33 ms); with 8 ms slices it was most of the first keystrokes. Moving the
work off the GUI thread is the next step if this shows in use.

## Work that grows with the file

Stage 10: what blocks the GUI thread (or, sliced, keeps it busy) in
proportion to the file, measured with `kode-work-bench` on the same files
(`tools/editor-bench/run-work.sh`, offscreen, no window). Release build,
Apple M1 with 8 GB, macOS 27.2.1, Qt 6.12.0, on 2026-11-26.

| Size (MB) | Read (ms) | Decode (ms) | Set text (ms) | Highlight all (ms) | Search (ms) | Search, sliced (ms) | Replace All (ms) | Undo (ms) | Re-indent all (ms) | Save (ms) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1.2 | 0.9 | 1.8 | 0.9 | 269.4 | 13.8 | 14.1 | 5.7 | 4.7 | 298.2 | 15.9 |
| 10.2 | 3.6 | 14.5 | 5.5 | 2 282.5 | 122.4 | 126.7 | 25.0 | 17.5 | 2 715.2 | 218.6 |
| 100.4 | 38.7 | 143.5 | 50.1 | 22 434.6 | 1 277.5 | 1 355.3 | 234.4 | 154.0 | 60 341.4 | 14 424.7 |

- **Opening** (read + decode + set text) blocks for 25 ms at 10 MB and
  about 230 ms at 100 MB; decoding is most of it.
- **Highlighting** every line takes 2.3 s at 10 MB and 22 s at 100 MB. It
  runs in 3 ms slices, so it never blocks, but it takes the GUI thread's
  spare time and a jump far down a large file shows plain text until the
  slices get there.
- **Find** is already sliced: done in about the time it takes in one go
  (1.4 s against 1.3 s at 100 MB), never blocking.
- **Replace All** and its undo block for 0.2 s and 0.15 s at 100 MB.
- **Re-indent on save** (`Preferences.reindentOnSave`, off by default) is
  the worst: 0.3 s at 1 MB, 2.7 s at 10 MB and a minute at 100 MB, all
  blocking, with highlighting ready; when it is not ready the save waits up
  to 2 s for it and then saves without re-indenting. It builds the whole
  text twice and every line as a string: at 100 MB the process peaks at
  1.5 GB and the system compresses memory, which also slows the save that
  follows (14 s, against 0.2 s without re-indenting).
- **Saving** blocks for about 0.2 s at 100 MB.

Opening off the GUI thread (from 2 MB on: reading, decoding and the line
index on a worker): `Document::load()` now blocks for 0.1 ms at 10 and
100 MB, and the text shows 27 ms and 213 ms later; smaller files are still
read in place (1.2 MB: 11 ms, most of it loading the syntax definitions the
first time).

Highlighting far ahead of the slices: the lines in view are highlighted
from a guessed state, starting with no state 200 lines above them (from
the last line highlighted when closer), until the exact highlighting gets
there (`SyntaxHighlighter::guess()`). A view at the end of the file takes
7 ms that way at 10 and 100 MB (the "Guess at the end" column of
`run-work.sh`), against the 22 s the slices need at 100 MB. A worker
thread would not bring the colors sooner: each line's state comes from the
one before, and KSyntaxHighlighting's definitions cache states as they
highlight (`DefinitionData::unify`), so two threads cannot share one.

Re-indenting on save now re-indents only the lines edited since the last
save (`TextDocument::editedLines()`), changing only the indentation that
moves: after a line typed in the middle (the "Re-indent, a line edited"
column), 0.1 ms at 1 MB, 11 ms at 10 MB and 19 ms at 100 MB, against
0.3 s, 2.7 s and a minute when it re-indented every line; the save after
it takes 0.2 s at 100 MB again (14 s before). Re-indenting a line still
highlights it again when it has brackets (77% of the code lines here),
to skip those in comments and strings. Past 1 000 lines moved (a large
paste or Replace All), they go as one replacement from the first to the
last: the piece table slows with each edit.

## Memory in the app, against Xcode and VS Code

The prototype's memory column above is resident size, which macOS memory
compression understates (it was measured with the text compressed away).
This is the physical footprint (`footprint`, which counts compressed
memory too), of the whole app: Kode's Release build, Xcode 27.2 and VS Code
1.148 run from its disk image, each with the 100 MB C++ file of
`run-work.sh` (3.1 million lines) open; for VS Code, the sum of its
processes. Apple M1 with 8 GB, macOS 27.2.1, on 2026-11-27.

| App | Empty (MB) | File open (MB) | Peak (MB) | Highlighted |
|---|---:|---:|---:|---|
| Kode | 250 | ~500 | 495 | yes, to the end |
| VS Code | 722 | ~1 220 | 2 094 | no |
| Xcode | — | ~3 160 | 3 307 | yes |

- **Kode** keeps the text as UTF-16 (200 MB for 100 MB of ASCII), its line
  index (32 MB) and a highlighting state per line (32 MB): about 265 MB for
  the file. "Empty" is a window with two splits and a folder in the
  sidebar. Opening peaked at 782 MB before: the file's bytes (100 MB), the
  text decoded (200 MB) and a second decoding made only to check the bytes
  were UTF-8 (200 MB, freed at once); malloc then kept the bytes' block
  for reuse. Now `codec::readFile()` decodes UTF-8 as it reads, 4 MB at a
  time, into the text, and tries each encoding by decoding it once: the
  peak is the footprint at rest. (`QByteArrayView::isValidUtf8()` would
  have saved the second decoding's memory, but it checks byte by byte:
  68 ms for 100 MB, where decoding takes 8–20 ms.)
- **VS Code** turns highlighting, folding and wrapping off for files over
  20 MB; with `editor.largeFileOptimizations` off and the file opened again
  it still showed it plain. Its renderer (the editor) went from 252 MB to
  ~610 MB, peaking at 1.5 GB while opening.
- **Xcode** holds 2.3 GB in small allocations; with 8 GB of RAM nearly all
  of it was compressed (37 MB resident), and scrolling and jumping in the
  file were slow.

## Minimap

Stage 11: `kode-editor-bench minimap` is the `editorview` case with the
`Minimap` beside the view (100 pt wide, 2 pt a line: ~350 lines shown);
`run.sh` with `MODES="editorview minimap"`. Release build, Apple M1 with
8 GB, macOS 27.2.1, Qt 6.12.0, on 2026-11-27. Two columns are new: 30
Returns (each moves every line below it) and 120 short scrolls of 48 pt
from the middle, as a trackpad does.

"Update" is measured from the window's update request now: the threaded
render loop polishes the items (the editor's layout, the minimap's lines)
*before* `afterAnimating`, so the update columns of the tables above,
timed from there, leave layout out; they are synchronization only.

| Editor | Size (MB) | Keystroke update avg (ms) | Keystroke update max (ms) | Return update avg (ms) | Return update max (ms) | Scroll jump update avg (ms) | Scroll jump update max (ms) | Short scroll update avg (ms) | Short scroll update max (ms) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| EditorView | 1.2 | 1.51 | 4.66 | 0.60 | 2.17 | 4.50 | 11.11 | 0.73 | 4.75 |
| + minimap | 1.2 | 1.79 | 5.11 | 1.14 | 2.67 | 5.50 | 10.10 | 1.21 | 3.17 |
| EditorView | 10.0 | 3.69 | 5.03 | 0.90 | 2.19 | 5.89 | 11.10 | 1.07 | 2.75 |
| + minimap | 10.0 | 3.84 | 8.24 | 1.31 | 2.78 | 6.70 | 10.52 | 1.50 | 2.62 |
| EditorView | 100.1 | 4.37 | 4.85 | 4.31 | 4.61 | 5.59 | 10.34 | 3.39 | 4.87 |
| + minimap | 100.1 | 4.38 | 4.99 | 4.37 | 4.70 | 6.56 | 10.72 | 3.30 | 4.69 |

- **CPU**: the minimap adds about 0.5 ms to a Return (the lines below
  move: their chunks are filled again), about 1 ms to a jump (its ~350
  lines highlighted and measured, in 2 ms slices, over a frame or two)
  and up to 0.5 ms to a short scroll (the lines coming in); a keystroke
  costs about the same. A second run gave the same picture, with one
  66 ms frame in a short scroll at 10 MB that did not repeat. At 10 and
  100 MB typing in the middle, highlighting has not got there: both cases
  pay the view's 4 ms slice in its layout.
- It used to highlight ahead itself, in 3 ms slices, on top of the
  view's: +3.1 ms every frame until highlighting got past its lines (7.5
  against 4.4 ms a keystroke at 100 MB). It now takes the view's
  highlighting, which runs 1 000 lines ahead of the view and so covers the
  minimap's, and draws the lines it has not reached plain until the view's
  `highlightingAdvanced()` says they are ready.
- **GPU** (`QSG_RENDERER_DEBUG=render`): each chunk of 64 lines is a batch
  of its own (its transform is the batch root, so a scroll changes a
  matrix and uploads nothing): 6–7 batches, 12 000–14 000 vertices of
  12 bytes, ~160 KB. A short scroll uploads one chunk (the one lines come
  into, ~25 KB); a jump all of them.
- **Memory**: the lines it keeps, ~350 with a block (12 bytes) per run of
  characters in one color: ~100 KB whatever the file's size. Resident
  size moved by 0–7 MB between runs, within its noise.

## Suggestions

Plugins' P8: `kode-editor-bench suggester` is the `editorview` case with a
suggestion shown through the keystrokes. A stand-in suggester answers at
once with 400 of the letter typed and three more lines, so each keystroke
keeps the rest and its row (the suggestion inserted into its text, three
extra rows) is laid out again. That is the worst case: while one types
without a pause no suggestion is asked (100 ms after the last move). Run
with `run.sh` and `MODES="editorview suggester"`. Release build, Apple M1
with 8 GB, macOS 27.2.1, Qt 6.12.0, on 2026-12-04.

| Editor | Size (MB) | Keystroke update avg (ms) | Keystroke update max (ms) | Return update avg (ms) | Return update max (ms) | Scroll jump update avg (ms) | Scroll jump update max (ms) | Short scroll update avg (ms) | Short scroll update max (ms) | Memory (MB) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| EditorView | 1.4 | 1.62 | 4.80 | 0.96 | 2.63 | 5.70 | 17.67 | 1.49 | 3.41 | 5 |
| + suggestion | 1.4 | 2.09 | 5.12 | 0.98 | 3.12 | 5.65 | 13.92 | 1.40 | 2.67 | 5 |
| EditorView | 11.2 | 3.59 | 6.02 | 0.89 | 2.11 | 5.45 | 11.12 | 1.37 | 4.77 | 12 |
| + suggestion | 11.2 | 3.71 | 4.96 | 0.81 | 2.49 | 6.29 | 16.30 | 1.43 | 4.88 | 12 |
| EditorView | 101.2 | 4.37 | 4.88 | 4.40 | 4.86 | 6.51 | 11.52 | 3.57 | 4.84 | 52 |
| + suggestion | 101.2 | 4.50 | 4.95 | 4.34 | 4.63 | 6.47 | 12.42 | 3.56 | 5.47 | 52 |

- A keystroke with a suggestion shown costs 0.1–0.5 ms more: its row's
  400 characters and three rows laid out again. The rest is within the
  runs' noise. Without a suggestion shown, typing only restarts a timer.
- Memory is the same: the suggestion is a row's text, not kept elsewhere.

## Not covered by the prototype

Selection, undo, preedit (marked text) display, soft wrap, horizontal
scrolling, accessibility, the gutter. These are Stage 4. Two things to watch
there:

- `TextBuffer` walks its piece list (O(pieces)) to find a line or position.
  Typing coalesces into one piece, but many scattered edits (find and
  replace all) grow the list; a balanced tree of pieces (or a piece index
  with cumulative counts) fixes that if it shows up in measurements.
- Soft wrap needs a visual-line index next to the logical-line one, built
  incrementally, so that scrolling stays independent of the file size.

## Re-running

```sh
cmake -B build/Qt_6_12_0_for_macOS_Release -G Ninja \
  -DCMAKE_PREFIX_PATH=/opt/Qt/6.12.0/macos -DCMAKE_BUILD_TYPE=Release
cmake --build build/Qt_6_12_0_for_macOS_Release --target kode_editor_bench
tools/editor-bench/run.sh build/Qt_6_12_0_for_macOS_Release
cmake --build build/Qt_6_12_0_for_macOS_Release --target kode_work_bench
tools/editor-bench/run-work.sh build/Qt_6_12_0_for_macOS_Release
# By hand: build/…/tools/editor-bench/kode-editor-bench try FILE
```

Each case runs in its own process and opens a window: leave the machine alone
while it runs (the 100 MB TextEdit case takes several minutes).
