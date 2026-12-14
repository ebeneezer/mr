# Phase 8 — Indenting and unindenting line and stream blocks

On the Intel N150, indenting 1,024 lines with spaces as output took
2.61 ms, down from 6.29 ms. With tab stops every eight columns and
tabs allowed in the output, the 4,096-line command went from 53.07 to
47.30 ms. The largest relative gains include commands that leave the
document unchanged.

## Command times

Each cell gives the median elapsed time in milliseconds for nine runs
on the [native systems](benchmark-editor.md). Speedup divides the phase 7
median by the phase 8 median before rounding. The new command finished
sooner in all 216 [measured pairs](benchmark-indentation.csv).

| Case | Lines | M1 phase 7 | M1 phase 8 | Speedup | N150 phase 7 | N150 phase 8 | Speedup |
|---|---:|---:|---:|---:|---:|---:|---:|
| `indent` | 128 | 0.477 | 0.301 | 1.59× | 0.631 | 0.453 | 1.39× |
| `indent` | 1,024 | 3.424 | 2.002 | 1.71× | 4.268 | 2.806 | 1.52× |
| `undent` | 1,024 | 3.204 | 2.021 | 1.59× | 4.012 | 2.793 | 1.44× |
| `tab` | 1,024 | 3.773 | 2.341 | 1.61× | 4.530 | 3.188 | 1.42× |
| `spaces` | 1,024 | 5.883 | 1.759 | 3.34× | 6.292 | 2.608 | 2.41× |
| `deep` | 1,024 | 8.300 | 2.324 | 3.57× | 9.419 | 3.586 | 2.63× |
| `split` | 1,024 | 3.589 | 1.996 | 1.80× | 4.590 | 2.815 | 1.63× |
| `zero` | 4,096 | 1.110 | 0.187 | 5.92× | 1.470 | 0.415 | 3.54× |
| `stream` | 1,024 | 3.418 | 1.964 | 1.74× | 4.312 | 2.859 | 1.51× |
| `long` | 512 | 4.273 | 3.067 | 1.39× | 5.875 | 4.413 | 1.33× |
| `blank` | 4,096 | 0.353 | 0.107 | 3.31× | 0.477 | 0.214 | 2.23× |
| `indent` | 4,096 | 33.826 | 27.997 | 1.21× | 53.075 | 47.296 | 1.12× |

The two source files in phase 7 (`2ca05fb`) still matched `astra-63-test`.
The temporary native drivers used the same surrounding editor objects
and differed only in the two objects under test. This comparison isolates
the phase 8 changes. It does not measure the entire original executable.

Each sample ran in a fresh process. One warm-up pair per case and host
was excluded. The driver alternated execution order and timed
`MREditWindow::indentBlock` or `undentBlock` with a monotonic clock.
The range was already marked. Timing includes normalizing the block,
computing and applying staged edits, and updating the block and cursor.
Loading, terminal redraw, saving, verification and undo were outside the
interval.

## Inputs

The default case (`indent`) marks a line block from byte zero through
the penultimate byte. Each row starts with 8, 10, 12 or 14 spaces in
rotation, followed by 64 lowercase ASCII a characters. Row endings
alternate between CRLF and LF, starting with CRLF. The default ruler
uses margins 1 and 78, a tab size of 8 and tabs where they fit.

- `undent` shifts the default block to the left.
- `tab` starts each row with two tabs. `deep` starts with 128 spaces.
- `spaces` uses the default input, a tab size of 4 and spaces only for output.
- `split` puts the first LF in the add buffer, separate from its CR.
  Temporary insertions and deletions at regular intervals fragment the text.
- `stream` marks the same range as a stream block. `long` uses 4,096 body characters per row.
- `zero` unindents text already at column one. `blank` indents rows containing
  only a space, a tab and a space. Both are no-ops for the document.

## Work and memory

The editor walks the snapshot forward and records the offset, prefix
length and display column of each nonblank row. Tabbed prefixes still
use the editor's display calculation. The command stages changes from
the bottom up, reusing the previous fill for equal target columns.
A fill of spaces takes one construction. A tabbed fill resolves the
ruler once and computes regular stops beyond the last explicit stop
in bulk.

Each collected row uses 24 bytes on the tested systems, plus spare
vector capacity. The command releases this storage on return. For
`indent` at 4,096 lines, median peak resident memory rose from 15,952
to 16,048 KiB on M1 and from 20,132 to 20,176 KiB on N150. The CSV
records the process high-water mark from `getrusage` immediately after
the command. It includes setup and allocator effects.

## Behavior checks

Both hosts passed the following checks.

- Each timed pair agreed on status, error and text hashes, byte length,
  cursor, selection, block geometry, document version, change range and
  lengths, piece count, add-buffer length, undo depth and cursor after undo.
  The retained snapshot and the text after undo matched the input byte for byte.
- 3,840 command comparisons per host covered both directions, reversed
  selections, read-only documents, blank lines, UTF-8, embedded NUL,
  LF, CRLF, CR, mixed endings and fragmented snapshots.
- 24,000 fills matched phase 7 by length and hash across tab preferences,
  custom and invalid rulers, margins and numeric fallback. A separate
  64-bit reference checked 10,323 fills near the signed column limit.
  AddressSanitizer and UndefinedBehaviorSanitizer covered the driver
  and both changed translation units in the differential sweeps.
  Leak detection was disabled.
- Settings probes covered accepted, repeated and rejected assignments,
  dirty state and extension-specific overrides. A stale staged edit was
  rejected without changing the retained snapshot or adding undo history.
- Eight terminal scenarios matched across 80 viewport captures per host
  and saved bytes. They covered Tab, Shift+Tab, undo, scrolling, custom
  rulers, XML with smart indentation and plain text. Another 39 views
  matched with the minimap on either side, including edits and resizing.
- In the 1,000,000,000-byte enwik9 file, both versions showed the correct
  line number, cursor and minimap after an early jump to the end, a return
  to the start and another jump to the end. This was a correctness check.
- The cursor probe, column-block probe and MRMac v1 suite passed. Two
  background macro runs per host each delivered 55 messages in order.
  Two conflicting runs per host delivered none. Saved text matched in
  both cases.

Both native builds succeeded. On M1 the linker reported 12 warnings
for libraries built for macOS 26 while targeting 15, and 24 of the same
kind during the MRMac suite. The separate background macro probe also
reported a duplicate TVision library. The CachyOS build on N150 had
no compiler or linker warnings. PulseAudio refused the build sound
connection. These checks cover the exercised paths only.
