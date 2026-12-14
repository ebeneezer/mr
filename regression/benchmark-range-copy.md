# Phase 11 — Copying selected ranges

An uncached selection used to assemble all document pieces before extracting the requested bytes. MR now reads just the range, reusing existing contiguous text when available. Case conversion and the comparison in the formatter use the same operation. Stream and line payloads own their bytes. Column exports and transfers use a snapshot reader and retain separate byte and display-cell formats.

## Measurements

The [524 paired observations](benchmark-range-copy.csv) use fresh processes on the [two native hosts](benchmark-editor.md), alternating order after one excluded warm-up pair per case. Tables show medians in milliseconds. Setup, mapping, selection, result validation, redraw and OS clipboard transport are outside the timer. Files were read repeatedly without flushing the OS cache.

- `select` and `stream` start halfway through the mapped file. Units are bytes. The 32 MiB file is the beginning of the 1,000,000,000-byte enwik9 file.
- `edited` and `split` replace a byte halfway through the selection or stream block, producing three pieces. `cached` assembles the document before timing.
- `line` and `column` start halfway through the line list. Units are rows. Columns cover 12 cells starting at zero-based column 3.
- `move` and `inside` use a nine-column block in 16,384 rows with alternating CRLF and LF. The targets are halfway down the document and one column to the right on the first block line. The result fields cover the full edited text for those cases and the payload for all others.
- Dirty flags indicate that the complete text has yet to be assembled. The CSV records process peak RSS through the timed step in KiB, including setup and resident mapped pages. For the 128-byte selection in 1 GB the median editor driver peaks fell from 1,920.3 to 13.0 MiB on M1 and 1,924.4 to 16.8 MiB on N150. A later whole-document operation can still incur that cost. The first N150 phase 10 sample took 1,147 ms and remains in the series.

## Editor and block capture

Baseline and candidate use the same surrounding editor objects. Only the document, block operations, formatting and clipboard objects differ. The baseline is phase 10 (`ac65952`). The selection test calls `copySelection` with an isolated in-process clipboard. Stream, line and column tests time `captureTransferPayload` including normalization. The move cases include the entire editor command through adoption.

| Case | File | Units | Pairs per CPU | M1 before (ms) | M1 after (ms) | N150 before (ms) | N150 after (ms) |
|---|---|---:|---:|---:|---:|---:|---:|
| select | 32 MiB | 128 | 10 | 5.858 | 0.004667 | 7.488 | 0.006115 |
| edited | 32 MiB | 128 | 10 | 6.025 | 0.004646 | 7.565 | 0.006677 |
| cached | 32 MiB | 128 | 10 | 0.007000 | 0.007104 | 0.004230 | 0.004282 |
| stream | 32 MiB | 128 | 10 | 11.388 | 1.945 | 18.072 | 3.746 |
| split | 32 MiB | 128 | 10 | 11.641 | 1.946 | 17.130 | 3.757 |
| line | 32 MiB | 128 | 10 | 10.318 | 0.305 | 17.399 | 0.201 |
| column | 32 MiB | 128 | 10 | 65.414 | 4.744 | 50.386 | 7.572 |
| select | 32 MiB | 1,048,576 | 10 | 7.630 | 0.362 | 8.436 | 1.028 |
| select | 1 GB | 128 | 6 | 206.615 | 0.007145 | 503.963 | 0.008227 |
| move | 16,384 rows | 256 | 10 | 22.004 | 22.081 | 21.929 | 22.385 |
| inside | 16,384 rows | 1 | 10 | 7.014 | 7.366 | 6.058 | 6.080 |

## Additional controls

Forty more pairs per case after the first series showed small increases with cached selections and same-window moves. The horizontal case returns before the changed capture step. The full move still processes the entire document. Neither move shows a consistent speedup.

| Case | File | Units | Pairs per CPU | M1 before (ms) | M1 after (ms) | N150 before (ms) | N150 after (ms) |
|---|---|---:|---:|---:|---:|---:|---:|
| cached | 32 MiB | 128 | 40 | 0.005583 | 0.004854 | 0.004220 | 0.004139 |
| move | 16,384 rows | 256 | 40 | 21.675 | 21.678 | 21.947 | 22.000 |
| inside | 16,384 rows | 1 | 40 | 6.904 | 7.004 | 6.179 | 6.132 |

## Original piece table

An isolated driver compiles the three document sources and both headers from `astra-63-test` and phase 11 separately with Clang at -O3. It times the original `text().substr(...)` and the new `rangeText` on the same mapped bytes. This excludes editor dispatch and clipboard handling. Each pair checks the selected bytes against a held snapshot.

| Case | File | Units | Pairs per CPU | M1 before (ms) | M1 after (ms) | N150 before (ms) | N150 after (ms) |
|---|---|---:|---:|---:|---:|---:|---:|
| select | 32 MiB | 128 | 10 | 11.144 | 0.002667 | 13.858 | 0.003783 |
| edited | 32 MiB | 128 | 10 | 9.358 | 0.002666 | 14.245 | 0.003810 |
| select | 32 MiB | 1,048,576 | 10 | 14.203 | 0.332 | 13.977 | 0.532 |
| select | 1 GB | 128 | 6 | 372.646 | 0.004458 | 949.876 | 0.006157 |

## Checks per host

- 3,600 selection and transfer comparisons, 7,200 column operations, 640 formatting cases across eight language profiles and 960 five-command sequences. Payloads, row offsets, editor states and undo/redo matched phase 10.
- 32,768 range comparisons plus an empty document, including reversed and out-of-bounds endpoints. The cursor probe retains a copy spanning split UTF-8 and CRLF after the document is cleared.
- Eight terminal workflows with 88 view comparisons and saved bytes, 39 further minimap views, large-file end/home/end navigation, column probe and MRMac suite passed. Two accepted macro sessions each delivered 55 ordered messages. Two conflicting sessions delivered none.
- On M1, two early terminal samples differed around the mixed-EOL end jump. The first showed a displaced baseline cursor. Another run during compilation caught a partial candidate redraw. All 39 views matched with extra settling time and again at the original sampling interval. The exact cause of the transient differences is unresolved.
- ASan and UBSan passed the selection and formatting probes. Partial M1 instrumentation reported libc++ container overflows in settings and undo code. Rebuilding the container writers with the same sanitizer flags cleared both reports without suppressing container checks. Leak detection was disabled.
- Native builds passed. M1 emitted 12 linker warnings about newer libraries targeting macOS 26 with a deployment target of 15. Separate macro probe links repeated those warnings and one reported a duplicate TVision library. The N150 compiler and linker emitted no warnings. PulseAudio refused the build notification.
