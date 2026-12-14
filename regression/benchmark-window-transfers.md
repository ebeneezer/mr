# Phase 13 — Window transfers, edit history and save throughput

## Window behavior

Each editor window owns its mark. A transfer inserts or overwrites at the target cursor according to the existing mode. An existing target mark does not itself delete text. The transferred block becomes the visible target mark. Copy retains the source. Move removes the source after the target accepts the edit. The two undo stacks remain independent.

A cross-window copy or move places the caret on the first display cell of the transferred block. Line blocks start at column one. Stream padding precedes the first cell. If an initial LF completes a destination CR, the caret moves past the pair and the stream still owns the exact inserted bytes. Local commands retain their former cursor policy.

Undo records now retain directed corners and visual cursor coordinates. Sorting the columns lost the original direction. Several virtual rows also share the same byte offset at EOF. Reconstructing these rows from the offset alone lost the original rectangle. Nonpersistent typing and undo/redo now use the same window state. The restored cursor enters the usual metrics and drawing pass.

## Measurements

The baseline is phase 12 at `6cc3d88`. Both native builds use the same host toolchain for each pair. A temporary driver creates two editor windows in fresh processes and times the synchronous command with a steady clock. Document setup, hashing and terminal painting are outside the transfer interval. Save includes normalization, writing and committing a new local file. Peak RSS covers the process through the command. These are command timings, not end-to-end terminal latencies.

Each series has 26 scenarios per host. Each scenario discards one warm-up pair and retains ten pairs with alternating order. The table uses the isolated repeat, with no other test suite running on the host. The [raw CSV](benchmark-window-transfers.csv) also retains the earlier series overlapping other verification, for 1,040 pairs total. All samples are included in their respective series. Ratios divide the two medians. The driver checked target length, both content hashes, block type, target endpoints and undo depths before recording a pair. Cursor offsets are separate because their intended behavior changed.

- Each window starts with 16,384 nonempty ASCII rows of 79 bytes alternating CRLF and LF, with a trailing break. Transfer starts on row 2 at column 4 and ends at column 13 on the final source row. Insert mode, source gap deletion, target row 8,193 at column 16. The old target mark runs backwards from row 8,201 column 25 to row 8,181 column 5.
- Delete and undo each follow a 256-row column copy into an existing line mark. Redo follows undo. Input overwrites 8,192 ASCII bytes in a 16,384-byte line. Save uses 65,536 rows and writes 5 MiB. The file test does not measure sustained disk throughput.
- An existing column mark already completes the destination index. For other targets, finishing the index before fragmentation avoids expensive lookups afterwards. Only the affected rows are copied into the working buffer. Staging still uses the original row order. Reading forward from each checkpoint avoids repeated searches through earlier pieces during delete and redo.

### Median milliseconds by source and prior target

| Command | Source | Prior target | Units | M1 before | M1 after | Ratio | N150 before | N150 after | Ratio |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|
| copy | line | line | 256 | 1.5228 | 1.4702 | 1.04× | 1.1396 | 1.1085 | 1.03× |
| move | line | line | 256 | 1.8518 | 1.9046 | 0.97× | 1.2870 | 1.3044 | 0.99× |
| copy | line | column | 256 | 0.7291 | 0.6697 | 1.09× | 0.7409 | 0.7144 | 1.04× |
| move | line | column | 256 | 0.8481 | 0.7995 | 1.06× | 0.9105 | 0.9213 | 0.99× |
| copy | line | stream | 256 | 1.1631 | 1.1664 | 1.00× | 1.1286 | 1.1222 | 1.01× |
| move | line | stream | 256 | 1.2390 | 1.2112 | 1.02× | 1.2961 | 1.3674 | 0.95× |
| copy | column | line | 256 | 46.7964 | 1.5960 | 29.32× | 38.0551 | 1.5350 | 24.79× |
| move | column | line | 256 | 47.5767 | 2.1089 | 22.56× | 38.6837 | 2.1733 | 17.80× |
| copy | column | column | 256 | 2.0663 | 1.5074 | 1.37× | 2.4222 | 1.3964 | 1.73× |
| move | column | column | 256 | 3.7684 | 3.0024 | 1.26× | 3.1550 | 2.1187 | 1.49× |
| copy | column | stream | 256 | 83.7965 | 3.0338 | 27.62× | 37.9133 | 1.5936 | 23.79× |
| move | column | stream | 256 | 78.3130 | 4.0522 | 19.33× | 38.7960 | 2.2230 | 17.45× |
| copy | stream | line | 256 | 0.3342 | 0.3566 | 0.94× | 0.5033 | 0.5165 | 0.97× |
| move | stream | line | 256 | 0.4576 | 0.4384 | 1.04× | 0.6742 | 0.6736 | 1.00× |
| copy | stream | column | 256 | 0.1497 | 0.1659 | 0.90× | 0.1227 | 0.1213 | 1.01× |
| move | stream | column | 256 | 0.2514 | 0.2309 | 1.09× | 0.3128 | 0.3146 | 0.99× |
| copy | stream | stream | 256 | 0.3485 | 0.3307 | 1.05× | 0.5382 | 0.5291 | 1.02× |
| move | stream | stream | 256 | 0.4406 | 0.4493 | 0.98× | 0.7183 | 0.7280 | 0.99× |
| move | column | none | 256 | 49.2170 | 2.2774 | 21.61× | 38.6080 | 2.1999 | 17.55× |
| move | column | line | 1 | 1.6579 | 0.7112 | 2.33× | 2.4048 | 0.9297 | 2.59× |
| move | column | line | 1,024 | 182.0300 | 17.1497 | 10.61× | 145.3940 | 14.5053 | 10.02× |
| delete | column | line | 256 | 1.1565 | 0.6186 | 1.87× | 0.9611 | 0.6032 | 1.59× |
| undo | column | line | 256 | 0.4116 | 0.3123 | 1.32× | 0.6008 | 0.2542 | 2.36× |
| redo | column | line | 256 | 0.5970 | 0.2528 | 2.36× | 0.6290 | 0.1656 | 3.80× |
| input | none | none | 8,192 | 7.3374 | 0.8290 | 8.85× | 6.7248 | 0.7293 | 9.22× |
| save | none | none | 65,536 | 7.0005 | 5.6194 | 1.25× | 7.4723 | 3.7946 | 1.97× |

Line and stream results vary by destination. Some medians increased. The largest increase in the isolated repeat was 0.0528 ms on M1 and 0.0713 ms on N150. Short differences should not be interpreted as a consistent improvement. Absolute M1 latencies varied substantially across runs, particularly during concurrent activity.

### Median peak RSS in KiB

| Operation | M1 before | M1 after | N150 before | N150 after |
|---|---:|---:|---:|---:|
| move into line | 22,984 | 21,424 | 26,462 | 24,924 |
| move into column | 23,064 | 21,464 | 26,416 | 24,866 |
| move into stream | 23,040 | 21,792 | 26,564 | 24,980 |
| move into none | 23,024 | 21,472 | 26,456 | 24,816 |
| input | 14,256 | 14,256 | 18,486 | 18,370 |
| save | 45,760 | 35,440 | 46,914 | 34,470 |

The save path feeds at most 256 KiB per slice to the existing streaming normalizer. State survives slice and piece boundaries. Very long lines and expanded tabs can still require larger buffers. Binary writes, pre-save macros, backups and the final commit retain their original paths.

## Validation on each host

- 2,160 successful transfers across all nine source/target combinations, copy/move, insert/overwrite, forward/reverse, one/three rows, three line-ending fixtures and five cursor positions. The 432 interior transfers also ran against unmarked controls. Eighteen more read-only targets rejected the operation. The driver checked a third uninvolved window, retained snapshots and both histories. The original reversed-column failures occurred in 360 target undos and 180 source undos. No failures remained.
- 288 follow-up keystroke cases with persistent blocks on/off, text or Enter and undo/redo. Nine free-column cases plus six directly constructed virtual-row states checked the positions lost by byte-only restoration. The six states exercise internal history restoration, not keyboard navigation below EOF.
- The 14,400-command comparison preserved content, block geometry, history depths and snapshot checks. The only output differences were 2,338 intentional cursor and collapsed selection updates. Additional comparisons covered 7,200 column commands, 3,600 capture/clipboard cases using an isolated clipboard, and 5,440 formatting cases.
- 225,508 line-start checks on documents and snapshots against an independent byte scan and 80,000 additional piece traversal checks. Mixed CR, LF and split CRLF included. Ninety-six save cases compared the actual output bytes with single-pass normalization or binary input, including Ctrl-Z, UTF-8, tab and CRLF boundaries.
- 88 terminal snapshots across eight workflows, 39 minimap views including resize, 24 keyboard/mouse cases and large-file end/start/end navigation. On M1 an early baseline capture was empty, and two early samples caught intermediate cursor or tab frames. The final runs completed all comparisons with additional startup and page-navigation settling time. The tab sequence passed again at the original delay.
- Native build, cursor probe, window probe and MRMac v1 passed. In two accepted background macro runs the 55 expected messages arrived in order per run. Two conflicting runs emitted none. The instrumented editor, history and line traversal checks passed AddressSanitizer and UndefinedBehaviorSanitizer with leak detection disabled.
- The M1 build emitted 12 dependency deployment-target linker warnings, repeated 24 times across the macro suite links. CachyOS emitted no compiler or linker warnings. PulseAudio refused the remote build sound. No release package was built.

The checked-in [window probe](MRColumnBlockProbe.cpp) covers all nine combinations in an existing reversed mark, undo/redo, padding and CRLF formation. The [cursor probe](MRCursorLineProbe.cpp) covers split CRLF lookup. The larger drivers were temporary. This evidence covers the tested scenarios and leaves the full application visual review outstanding.
