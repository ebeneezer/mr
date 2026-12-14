# Phase 3 — Multi-file search and result previews

The recursive search worker finished sooner in all 15 pairs on both machines.
Time to the first visible result improved on the M1. On the N150 it was
essentially unchanged from phase 2.

## Results

All times are medians in milliseconds. The last column counts rounds in which
phase 3 took less time than phase 2. The [raw data](benchmark-search.csv)
contain 108 measured rounds and 234 individual timings.

| CPU | Case | Original | Phase 2 | Phase 3 | Faster rounds |
|---|---|---:|---:|---:|---:|
| M1 | Dialog | 240.781 | 233.203 | 182.262 | 9/9 |
| N150 | Dialog | 144.185 | 129.677 | 129.792 | 5/9 |
| M1 | Files | — | 70.301 | 17.082 | 15/15 |
| N150 | Files | — | 17.231 | 5.345 | 15/15 |
| M1 | Lines | — | 0.892 | 0.892 | 9/15 |
| N150 | Lines | — | 1.396 | 1.318 | 13/15 |
| M1 | Long | — | 123.438 | 0.888 | 15/15 |
| N150 | Long | — | 169.055 | 1.290 | 15/15 |

The long-line case deliberately concentrates 4,096 hits on one line. It
exposes repeated scans for distant line boundaries. With one hit per line
the gain is much smaller. Neither case predicts whole-editor performance.

## Method

The original is `astra-63-test`. Phase 2 is `bc89709`. Phase 3 here is the
search change in the commit introducing this report, before the separate
TVision input correction. The [machines and native build settings](benchmark-editor.md)
were reused. Temporary drivers created local fixtures and reused the file
cache. No run forced a cold cache.

**Dialog.** A fresh 120 × 40 pseudoterminal opened `main.cpp` with XML
coloring, folding and a four-column minimap enabled. The driver searched
recursively for the case-insensitive literal `needle` in `*.cpp`, including
open documents. The tree held 2,048 filler files in 32 directories, one in
four with a matching extension, plus the open file and `result.cpp` with
two hits on CRLF lines. The driver checked the result name and file bytes.
The timer ran from sending Enter to receiving the screen update showing
`[1/2]`. A 350 ms pause after the query appeared preceded the timer in all
three builds. Build order rotated after each round. One warmup was excluded.

**Worker.** A temporary native driver timed the call to
`runMultiFileSearchTask` through return, including progress posting and
result construction. Fixture preparation, UI scheduling and drawing were
outside the interval. Phase 2 and phase 3 alternated first place after
two warmup pairs. Original worker timings were not collected.

- **Files** searched 2,048 files across 32 directories. Of 512 matching
  filenames, 32 contained a hit. Four snapshots supplied three more hits
  after duplicate paths were resolved. Every run produced 35 matching
  files in normalized path order.
- **Lines** and **Long** searched a single 262,144-byte workspace snapshot.
  Each 64-byte record held `needle`, 57 copies of `x` and either LF or a
  space. Every run returned 4,096 hits.

## Correctness checks

On each CPU, 800 combinations of starting path, masks and search options
matched phase 2 byte for byte. The comparisons covered path aliases, unsaved
snapshots, document identity and version, hit order, offsets, previews and
errors. Separate checks covered cancellation, short reads and 64 KiB chunk
boundaries. Single-file scanner and preview output matched the original,
including empty matches, malformed UTF-8 and multiline patterns.

Interactive checks covered cancellation and replace-all followed by a
byte comparison of the saved and untouched files. The MRMac v1 suite passed.
During background editor work, accepted macro sessions delivered all 55
deferred messages in order. Conflicting sessions delivered none.

An independent stress test sent Enter immediately after the query appeared.
It sometimes took a second Enter, including on the original build. An event
trace showed TVision treating the first Enter as pasted text. The timed
series above used a single Enter per trial.
