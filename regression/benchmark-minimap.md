# Phase 5 — Minimap markers

After reformatting a 2,129,942-byte paragraph on the N150, the terminal
showed all 102 changed minimap cells in 63.76 ms, down from 768.14 ms in
phase 4. The first reflowed text appeared in 16.42 ms versus 17.36 ms.
These are separate milestones measured from the same command. The test
does not measure file opening or completion of every background task.

## Time to the marked minimap

The tables show medians in milliseconds. Each comparison uses the same
input and machine within a row. Wins count rounds where phase 5 beat
phase 4. The original is `astra-63-test`, phase 4 is `ea4187f` and phase 5
is the commit adding this report. See the [native builds](benchmark-editor.md)
and [measurements](benchmark-minimap.csv).

| CPU | Series | Input bytes | Original | Phase 4 | Phase 5 | Wins |
|---|---|---:|---:|---:|---:|---:|
| M1 | Screen | 266,262 | 541.14 | 58.30 | 41.82 | 6/7 |
| M1 | Screen | 2,129,942 | — | 247.59 | 86.47 | 5/5 |
| M1 | Confirmation | 266,262 | — | 69.15 | 49.07 | 17/17 |
| N150 | Screen | 266,262 | 146.33 | 93.17 | 21.85 | 7/7 |
| N150 | Screen | 2,129,942 | — | 768.14 | 63.76 | 5/5 |
| N150 | Confirmation | 266,262 | — | 92.01 | 30.89 | 17/17 |

## Time to the first reflowed text

| CPU | Series | Input bytes | Original | Phase 4 | Phase 5 | Wins |
|---|---|---:|---:|---:|---:|---:|
| M1 | Screen | 266,262 | 10.41 | 20.47 | 21.68 | 3/7 |
| M1 | Screen | 2,129,942 | — | 25.41 | 23.18 | 2/5 |
| M1 | Confirmation | 266,262 | — | 7.26 | 7.38 | 10/17 |
| N150 | Screen | 266,262 | 9.51 | 17.07 | 21.22 | 2/7 |
| N150 | Screen | 2,129,942 | — | 17.36 | 16.42 | 4/5 |
| N150 | Confirmation | 266,262 | — | 5.10 | 4.86 | 11/17 |

On the smaller input the first text appeared later in the initial series.
A separate series varied the delay before the command to check how much
the result depended on timing. The first text medians were then within
0.25 ms of each other on both machines. There was no consistent improvement
in first text latency. The minimap finished earlier in all 34 extra pairs.

### Terminal procedure

Each trial used a fresh 120 × 40 terminal with XML coloring, bracket
pairing, a leading fold gutter and a four-column trailing minimap. The file
contained `MR_START`, then 4,096 or 32,768 copies of
`quick brown fox jumps over one green chair and rests until noon.`, then
`LAST_SENTINEL`. Lines were separated by LF without a final terminator.

The driver waited 320 ms after detecting the opening marker, verified
the initial minimap background and issued the Text menu command to
reformat the paragraph. It timestamped terminal reads and replayed the
output into a screen model. The first milestone required `MR_START quick`.
The second also required all 34 × 3 body cells to contain nonempty blue
Braille on white at the same time. The driver saved, compared the entire
file and exited outside the timed interval. Saved bytes matched in every
series. Five additional phase 5 trials per CPU saved and exited successfully
on the larger input without waiting for the minimap before initiating save.

Each terminal series excluded one warmup round. The smaller screen
series rotated all three builds. The larger series alternated phases
4 and 5 on both CPUs because of the [original M1 exit timeout](benchmark-formatting.md).
The confirmation series alternated phases 4 and 5, with a common delay
per pair from 250 to 394 ms in permuted 9 ms steps.

## Computing the masks in isolation

The overlay reader now advances across nearby ranges instead of looking
up the line index and copying the line for each step. It seeks again for
backward jumps or a gap of more than 4,096 bytes beyond the current line.
The projection computes the dot interval once per visible slice. Ordered
results skip sorting and duplicate line masks still merge. The measurements
cover these changes together.

| CPU | Case | Phase 4 ms | Phase 5 ms | Wins |
|---|---|---:|---:|---:|
| M1 | Dirty | 21.33 | 0.77 | 15/15 |
| M1 | Hits | 83.14 | 0.22 | 15/15 |
| M1 | Indexed | 21.39 | 0.77 | 15/15 |
| M1 | Wide | 19.72 | 0.18 | 15/15 |
| N150 | Dirty | 44.21 | 1.23 | 15/15 |
| N150 | Hits | 172.48 | 0.36 | 15/15 |
| N150 | Indexed | 45.72 | 1.22 | 15/15 |
| N150 | Wide | 39.90 | 0.29 | 15/15 |

A native driver timed one `computeOverlayState` call per process with
107 text columns, three Braille cells, tab size 8 and margins 1 and 78.
It excluded two warmup pairs and alternated the build order. The driver
checked mask counts, checksums and index completion state outside the timer.

- Dirty covered all 4,096 LF-terminated copies of the sentence above.
- Hits used a separate search range at byte offsets [6, 12) on each line.
- Indexed repeated Dirty after requesting the exact line count.
- Wide covered 384 lines of 4,000 ASCII x characters followed by LF.

The CSV contains 178 rounds and 370 measured trials. The `rows` column
counts repeated input lines. The `*_ms` columns without `text` contain
the second milestone for terminal trials or the isolated call duration
for component trials. Empty fields indicate unmeasured values.

## Correctness and limits

On each machine 13,842 comparisons matched the phase 4 line numbers and
dot masks byte for byte. AddressSanitizer and UndefinedBehaviorSanitizer
reported no errors in the instrumented driver and overlay unit. Coverage
included selections, searches, edits, diagnostics, all four diff masks,
overlaps, reordered ranges, blank lines, 64-bit clipping, tabs, partial
and malformed UTF-8, CRLF split across pieces, LF, CR, compacted indexes
and widely separated ranges in the 1,000,000,000-byte enwik9 file.

All 51 viewport comparisons per CPU matched, including cursor, attributes
and minimap cells across both sides, widths 4, 7 and 12, scrolling, editing,
undo, reflow and resizing. Opening enwik9 and moving down one line also
gave identical settled views. A separate jump to the end during indexing
exposed a viewport positioning defect in the original, phase 4 and phase 5.
This overlay change leaves that navigation path untouched.

Both native builds and MRMac v1 suites passed. Each accepted background
macro delivered all 55 deferred messages in order. Version conflicts
delivered none. The M1 linker warned about dependencies targeting a newer
macOS and the temporary macro probe linked TVision twice. On CachyOS the
optional audio signal could not connect to PulseAudio.
