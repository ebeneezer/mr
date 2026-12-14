# Phase 12 — Stream, line and column commands

## Scope

- Column capture, removal, placement and horizontal moves reuse the VM's edit settings within each synchronous pass. Tab stops and the two gap policies keep their existing sources.
- Column removal and horizontal moves read the selected rows from a snapshot. The editor resolves the new corners after adoption. A horizontal move can now take that path before assembling text for a vertical move.
- Direct deletion and source removal after a cross-window move share the same routine. Target adoption still precedes source removal. Read-only checks, transaction labels, descending row edits and separate undo histories are preserved.
- Line insertion uses document offsets. Stream overwrite reads up to four source bytes per step within the line. Stream export shares range capture with the clipboard. Remaining temporary line lists use the existing line-break scanner.
- A local move between rows still replaces the complete text in one transaction. Column insertion can still build a temporary destination and line list. The results below include these costs.

## Phase 11 comparison

The main series in the [raw results](benchmark-block-operations.csv) records ten pairs per case on each [native host](benchmark-editor.md). Each pair uses fresh processes. Order alternates after one excluded warm-up pair. The drivers share surrounding editor objects and differ in the block operations object, with phase 11 (`075d210`) as the baseline.

The timer covers the command through editor adoption and block updates. It excludes process startup, document setup, marking, validation, undo, terminal redraw, and disk writes. Columns labeled before and after are medians in milliseconds. Ratios use unrounded medians. Peak RSS in the CSV covers the driver through the command, including setup, in KiB.

| Type | Operation | Units | Rows in file | M1 before | M1 after | Speedup | N150 before | N150 after | Speedup |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| column | copy | 256 | 16,384 | 14.017 | 2.011 | 6.97× | 13.705 | 2.479 | 5.53× |
| column | overwrite | 256 | 16,384 | 19.457 | 2.215 | 8.78× | 19.347 | 2.704 | 7.16× |
| column | move | 256 | 16,384 | 20.884 | 1.859 | 11.24× | 22.173 | 4.560 | 4.86× |
| column | delete | 256 | 16,384 | 8.035 | 0.586 | 13.71× | 7.664 | 0.684 | 11.21× |
| column | across | 256 | 16,384 | 66.404 | 45.771 | 1.45× | 56.520 | 38.554 | 1.47× |
| line | copy | 256 | 16,384 | 4.512 | 1.048 | 4.30× | 4.274 | 1.106 | 3.86× |
| line | overwrite | 256 | 16,384 | 4.483 | 1.075 | 4.17× | 3.957 | 1.151 | 3.44× |
| line | move | 256 | 16,384 | 6.691 | 1.322 | 5.06× | 6.678 | 4.085 | 1.63× |
| line | delete | 256 | 16,384 | 2.262 | 0.122 | 18.52× | 2.001 | 0.171 | 11.72× |
| line | across | 256 | 16,384 | 6.589 | 1.125 | 5.86× | 5.806 | 1.377 | 4.21× |
| stream | copy | 256 | 16,384 | 0.322 | 0.318 | 1.01× | 0.564 | 0.572 | 0.99× |
| stream | overwrite | 256 | 16,384 | 2.437 | 0.323 | 7.54× | 2.298 | 0.524 | 4.39× |
| stream | move | 256 | 16,384 | 4.838 | 1.400 | 3.46× | 5.854 | 4.066 | 1.44× |
| stream | delete | 256 | 16,384 | 3.560 | 0.188 | 18.92× | 2.038 | 0.212 | 9.63× |
| stream | across | 256 | 16,384 | 2.581 | 0.462 | 5.59× | 2.524 | 0.685 | 3.69× |
| column | inside | 1 | 16,384 | 6.793 | 0.312 | 21.77× | 6.040 | 0.432 | 13.99× |
| column | inside | 256 | 16,384 | 43.919 | 1.852 | 23.71× | 43.078 | 1.934 | 22.27× |
| stream | inside | 1 | 16,384 | 4.511 | 0.735 | 6.14× | 3.762 | 1.220 | 3.08× |
| stream | export | 128 | 32 MiB | 11.100 | 1.938 | 5.73× | 16.031 | 3.747 | 4.28× |
| column | move | 1,024 | 16,384 | 69.418 | 2.928 | 23.71× | 69.420 | 5.490 | 12.64× |

Phase 12 finished sooner in 196 of 200 pairs on M1 and 194 of 200 on N150. All ten slower runs were plain stream copies in insert mode. That path retains its prior logic. In 40 extra control pairs per host, the M1 medians were 0.326 and 0.325 ms. N150 medians were 0.497 and 0.514 ms, with phase 12 faster in 22 pairs. There is no consistent gain for this operation. The CSV keeps the 80 controls separate.

For a horizontal move of 256 column rows, median peak RSS fell from 22,864 to 18,320 KiB on M1 and from 26,148 to 21,744 KiB on N150. Moving the same block between editors still took 45.77 and 38.55 ms respectively.

- Inputs repeat the 79-byte [phase 7 line](benchmark-column-blocks.md) with alternating CRLF and LF. The selection starts at zero-based row 1, column 3 and ends at column 12 on the last selected row. Units count source rows. Line blocks expand to whole rows.
- The target is column 15 halfway through the document. `inside` targets column 4 on the first block row. `across` moves into a second document with identical initial bytes. `overwrite` copies with insert mode off. Other cases use insert mode. All timed edits use the gap-closing policy.
- `export` only times preparation of a 128-byte stream block at the midpoint of the mapped 32 MiB [phase 11 fixture](benchmark-range-copy.md). Validation also tested actual writes separately.
- Both sides compare output size and digest, cursor, selection, undo depth, document version and block geometry. Cross-window comparisons cover both editors. The CSV retains the source digest for those pairs. Export compares the captured bytes by size and digest. Undo restores the input for edited documents.

## Original column code

The retained phase 6 driver uses the original `MRFEBlockOps.cpp`, verified against `astra-63-test`. The candidate uses the phase 12 editor objects. These pairs measure cumulative changes since phase 6. Other phase 6 components already contain earlier optimizations. The [phase 7 fixture and driver](benchmark-column-blocks.md) also include extension past the last row.

| Type | Operation | Units | Rows in file | M1 before | M1 after | Speedup | N150 before | N150 after | Speedup |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| column | copy | 256 | 8,192 | 263.669 | 1.725 | 152.86× | 134.334 | 1.897 | 70.80× |
| column | move | 256 | 8,192 | 274.267 | 1.244 | 220.55× | 146.480 | 2.598 | 56.38× |
| column | extend | 128 | 4,096 | 129.007 | 0.452 | 285.19× | 64.978 | 0.532 | 122.05× |
| column | inside | 1,024 | 8,192 | 175.533 | 16.066 | 10.93× | 174.710 | 16.073 | 10.87× |
| column | copy | 1 | 8,192 | 4.370 | 0.597 | 7.32× | 3.257 | 0.841 | 3.87× |
| column | move | 1 | 8,192 | 5.596 | 0.878 | 6.37× | 4.907 | 2.228 | 2.20× |
| column | inside | 1 | 8,192 | 4.610 | 0.303 | 15.19× | 3.951 | 0.322 | 12.25× |

Every one of these 140 command pairs produced matching output and ran faster in phase 12. Process peak memory varied. For the 256-row move it rose from 20,916 to 22,962 KiB on N150 and fell from 19,896 to 19,616 KiB on M1.

## Validation per host

- 14,400 stream, line and column cases compared with phase 11, including 120 byte-checked exports. Coverage includes cross-window transfer, read-only errors, reversed endpoints, mixed and split line endings, Unicode, embedded NUL, short rows, virtual positions, both gap policies, overwrite, custom tab stops, refresh, undo and redo.
- 7,200 additional column cases, 3,600 selection and transfer cases, 640 formatting cases and 960 five-command sequences matched the baseline. ASan and UBSan passed the 14,400 mixed and 7,200 column cases with the block unit instrumented and leak detection off.
- The public column probe covers independent undo after moving accented and multibyte text across windows with CRLF split between pieces. Both the old and new block engines passed it.
- 24 keyboard and mouse workflows passed, including a one-row move inside the rectangle. Eight additional workflows matched 88 editor views and saved bytes. All 39 minimap views and early end/home/end jumps in enwik9 matched. Two accepted background sessions each delivered 55 messages in order. Two rejected sessions delivered none.
- Native builds, cursor probe and MRMac suite passed. M1 reported 12 link warnings for libraries built for macOS 26 with a deployment target of 15. Probe links repeated the version warnings. The separate macro instrumentation link also reported duplicate TVision linkage. The N150 compiler and linker emitted no warnings. PulseAudio refused the build sound.
