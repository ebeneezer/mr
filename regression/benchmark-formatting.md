# Phase 4 — Paragraph and document formatting

The N150 displayed the first reflowed line of a 2,129,942-byte paragraph
in 16.59 ms, down from 35.83 ms in the original. The M1 comparison with
the original used a smaller input because the original timed out on exit
with the larger file.

## Time to visible output

Each time is the median of nine runs in milliseconds. The last column
counts rounds in which phase 4 beat phase 3. Compare builds within a row.

| CPU | Input bytes | Original | Phase 3 | Phase 4 | Faster rounds |
|---|---:|---:|---:|---:|---:|
| M1 | 532,502 | 17.86 | 15.77 | 11.97 | 7/9 |
| M1 | 2,129,942 | — | 36.73 | 24.66 | 8/9 |
| N150 | 2,129,942 | 35.83 | 35.25 | 16.59 | 9/9 |

The original is `astra-63-test`, phase 3 is `25d775b`, and phase 4 is the
revision introducing this report. The [native machines and toolchains](benchmark-editor.md)
were reused. The [raw data](benchmark-formatting.csv) include 312 timings
in 147 rounds. Build order rotated each round. The screen series excluded
one warmup round and the component series excluded two.

The temporary terminal driver used a fresh 120 × 40 session with XML
coloring, bracket pairing, folding and a trailing four-column minimap.
The file started with `MR_START`, followed by 8,192 or 32,768 lines of
`quick brown fox jumps over one green chair and rests until noon.` and a
final `LAST_SENTINEL`. Lines used LF with no terminator after the sentinel.
Timing started when the driver issued the Text menu command to reformat the
paragraph. It ended when the first row showed `MR_START quick`. Saving with
F2, comparing the entire file and exiting ran outside the timer. All saved
bytes matched within each completed series.

**Limit on the original M1 build.** The larger file redrew successfully,
but even a retry allowing more than 30 seconds for exit timed out. A sample
showed a minimap worker repeatedly counting line breaks while computing
overlay positions. This identifies work in progress during the delay.
It does not establish the full cause. The original has no completed series
for this row. Both newer builds completed it. These times measure the first
visible change and exclude background completion.

## Native component measurements

Each row shows medians of 15 pairs. RSS is the peak resident size of the
entire test process through the measured call, including the input, editor
and linked libraries. Each trial ran in a fresh process. Values in the CSV
are in KiB. An empty field means the quantity was not measured.

| CPU | Case | Phase 3 ms | Phase 4 ms | Phase 3 MiB | Phase 4 MiB | Faster rounds |
|---|---|---:|---:|---:|---:|---:|
| M1 | Wrap | 23.68 | 12.54 | 53.91 | 25.75 | 15/15 |
| M1 | Justify | 38.00 | 12.42 | 69.73 | 25.78 | 15/15 |
| M1 | Paragraph | 32.56 | 18.44 | 73.64 | 48.73 | 15/15 |
| M1 | Doc | 36.53 | 15.54 | 42.70 | 42.45 | 14/15 |
| N150 | Wrap | 41.18 | 9.23 | 55.40 | 27.49 | 15/15 |
| N150 | Justify | 61.46 | 10.26 | 69.66 | 28.08 | 15/15 |
| N150 | Paragraph | 48.26 | 18.61 | 64.55 | 44.43 | 15/15 |
| N150 | Doc | 40.50 | 15.96 | 43.27 | 43.33 | 15/15 |

The native driver repeated a 101-byte LF-terminated line 32,768 times,
with margins 3 and 78. The line contained
`The quick brown fox jumps over a lazy dog. Words in a paragraph can be short or extraordinarilylong.`
Wrap and Justify timed the two text functions directly. Paragraph timed
the editor command with the cursor at the start. Doc added a blank line
after every eight lines, alternating CRLF and LF, then timed the editor's
whole-document command. Output lengths and checksums matched for every
pair. The M1 Doc series includes a 122.49 ms phase 4 outlier in round 5.
The other 14 phase 4 times were below their paired phase 3 times.

## Checks

On each machine, 16,000 generated inputs matched phase 3 byte for byte
for both formatting modes. The editor comparison covered 26,532 cases,
including positions inside whitespace, read-only documents, split CRLF
sequences, edits, selection, cursor and undo state. AddressSanitizer and
UndefinedBehaviorSanitizer reported no failures in the instrumented
formatting units and driver.

Twelve viewport comparisons per CPU checked the editor cells, minimap
and cursor on opening, reformatting, undoing and reformatting again with
LF, CRLF and mixed line endings. The MRMac v1 suite passed. Separate
background checks delivered all 55 deferred messages in order for each
accepted session and none for rejected sessions.
