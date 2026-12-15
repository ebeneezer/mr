# Phase 27 — Macro trees, tables and canvas lines

## Time to first committed chart

[ModelessProbe.mrmac](ModelessProbe.mrmac) builds a tree, a table and a chart in a single modeless window. The full case has 256 nodes, 512 rows, three columns and 256 clipped lines. The small case uses 8 nodes, 16 rows and 8 lines. Both use a 62×14 canvas with an outline and text.

Elapsed milliseconds run from process launch to the pseudo-terminal read containing `Ready27` in the committed chart. They include startup, opening the file, foreground macro compilation and execution, window creation and output up to the marker. Remaining terminal bytes, physical display refresh and process exit are outside this interval. The test also checks the tree root and first table row, a clean exit and the absence of VM errors.

| Host | Rows | Original ms | Phase 26 ms | Phase 27 ms | Original / 27 | 26 / 27 | Faster than 26 |
|---|---:|---:|---:|---:|---:|---:|---:|
| M1 | 16 | 118.389 | 90.719 | 89.505 | 1.32× | 1.01× | 9/12 |
| M1 | 512 | 726.561 | 335.462 | 163.661 | 4.44× | 2.05× | 12/12 |
| N150 | 16 | 64.914 | 38.882 | 36.630 | 1.77× | 1.06× | 12/12 |
| N150 | 512 | 646.338 | 273.844 | 121.808 | 5.31× | 2.25× | 12/12 |

At full size the candidate finished ahead of both references in all 24 rounds across the two hosts. The slowest full-size candidate runs took 265.902 ms on M1 and 154.274 ms on N150. At 16 rows the M1 improvement relative to phase 26 was only about 1.2 ms and three rounds were slower. All measured samples are included.

A separate first launch of the M1 working checkout took 1,086.432 ms. Five further full-size runs of that executable took 151.397, 160.998, 161.292, 166.218 and 161.145 ms. Interleaved runs of the benchmark build took 182.044, 162.374, 162.959, 163.387 and 165.580 ms. Both changed object files were byte-identical across the two builds. The cause of the initial delay is unknown. These local checks are separate from the balanced comparison, which measures launches after warm-up.

To reproduce, use a 120×40 terminal with isolated settings, an LF XML file with 80 items, code coloring, bracket pairing, leading folding and a four-column trailing minimap. Launch MR with the file and `--run-macro` followed by the path to the probe. For the small case change the loop bounds from 512 to 16 and both occurrences of 256 to 8. This route runs in the foreground. The separate staged tests below cover background execution.

## What changed

- Tree parsing resolves each previously declared parent and records depth and the first child. A forward pass derives visibility from the parent, including when siblings and other subtrees are interleaved. Selection and expansion are still restored by logical ID per window and control.
- The parser borrows IDs from its input during validation. A displayed tree or table owns its data. Table validation counts the separators without building each row's cells. Full parsing still preserves empty cells. Appending a typed item still reads and validates the whole list because the same list can receive ordinary entries.
- Populated rows already fill their background. The views clear only uncovered rows.
- Canvas drawing finds the clipped horizontal run of a line on the current row. It preserves the direction-dependent rounding of the old Bresenham loop. Widened arithmetic also covers extreme signed endpoints, box edges and fills. The view still consumes the ordered scene via TVision. Timer ownership, focus handling and the central VM store are unchanged.

## Component measurements

Each entry is the total loop time in milliseconds. These isolated operations exclude process startup and terminal output. The larger ratios for deep trees and repeated selection changes apply only to those operations.

| Host | Operation | n | Original ms | Phase 26 ms | Phase 27 ms | Original / 27 | 26 / 27 | Faster than 26 |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| M1 | tree-add | 32 | 0.587 | 0.447 | 0.228 | 2.57× | 1.96× | 12/12 |
| M1 | tree-add | 256 | 36.552 | 25.119 | 9.807 | 3.73× | 2.56× | 12/12 |
| M1 | table-add | 64 | 3.244 | 2.572 | 0.806 | 4.02× | 3.19× | 12/12 |
| M1 | table-add | 512 | 208.105 | 156.704 | 39.621 | 5.25× | 3.96× | 12/12 |
| M1 | table | 32 | 1.728 | 1.723 | 0.502 | 3.44× | 3.43× | 12/12 |
| M1 | table | 512 | 26.670 | 26.661 | 7.488 | 3.56× | 3.56× | 12/12 |
| M1 | tree | 32 | 1.286 | 1.275 | 0.351 | 3.66× | 3.63× | 12/12 |
| M1 | tree | 256 | 23.234 | 23.047 | 2.843 | 8.17× | 8.11× | 12/12 |
| M1 | chain | 256 | 44.390 | 44.395 | 0.167 | 265.11× | 265.15× | 12/12 |
| M1 | navigate | 256 | 44.735 | 44.747 | 0.166 | 269.25× | 269.33× | 12/12 |
| M1 | raster | 256 | 56.087 | 55.927 | 3.418 | 16.41× | 16.36× | 12/12 |
| N150 | tree-add | 32 | 0.480 | 0.368 | 0.218 | 2.20× | 1.69× | 12/12 |
| N150 | tree-add | 256 | 32.879 | 22.377 | 9.562 | 3.44× | 2.34× | 12/12 |
| N150 | table-add | 64 | 2.568 | 1.977 | 0.679 | 3.78× | 2.91× | 12/12 |
| N150 | table-add | 512 | 178.786 | 131.063 | 38.787 | 4.61× | 3.38× | 12/12 |
| N150 | table | 32 | 2.199 | 2.198 | 0.805 | 2.73× | 2.73× | 12/12 |
| N150 | table | 512 | 32.732 | 32.694 | 11.419 | 2.87× | 2.86× | 12/12 |
| N150 | tree | 32 | 0.992 | 0.965 | 0.389 | 2.55× | 2.48× | 12/12 |
| N150 | tree | 256 | 18.497 | 18.349 | 3.207 | 5.77× | 5.72× | 12/12 |
| N150 | chain | 256 | 28.159 | 28.812 | 0.192 | 146.67× | 150.08× | 12/12 |
| N150 | navigate | 256 | 29.978 | 29.343 | 0.093 | 323.67× | 316.81× | 12/12 |
| N150 | raster | 256 | 45.269 | 45.776 | 4.049 | 11.18× | 11.31× | 12/12 |

- `tree-add` and `table-add` append `n` nodes or six-column rows through the VM procedures. Argument setup, column declarations and the final list checksum are outside the timed interval.
- `table` refreshes a 16-column view with `n` rows 32 times. `tree` refreshes a binary tree with `n` expanded nodes 64 times. `chain` refreshes a single 256-level path four times.
- `navigate` collapses and expands the root of a 256-node tree 128 times. The control probes use detached views and include selection and visibility checks.
- `raster` draws 256 deterministic lines across each of 40 rows in an 80-column TVision draw buffer for 32 passes. It samples a cell on each row. This excludes scene loading and screen dispatch.

## Method

The references are `astra-63-test` (`80aa105`) and phase 26 (`67a2503`). The candidate is the code in this commit. Native optimized Clang builds ran on Apple M1 and Intel N150. After a warm-up triplet for each case, all six execution orders ran twice with fresh processes. Tables report medians of 12 observations for each revision and ratios of unrounded medians. Wins compare the candidate with phase 26 within each round.

[Component data](benchmark-modeless.csv) contain 264 triplets and [terminal data](benchmark-modeless-pty.csv) contain 48. Component checksums match for all three builds. `rss_kib` is the peak resident size of the whole component process, including setup.

## Verification per host

- The original and candidate agreed on 12,040 definition cases and 16,800 navigation steps. Cases included invalid and duplicate IDs, undeclared parents, tabs, empty cells, UTF-8 data, embedded zeros, column widths and the node, column and row limits. Two windows with the same control IDs retained independent selections and expansion after refresh.
- The line test compared every affected draw-buffer row and adjacent cells against the original routine for all 130,321 ordered endpoint pairs on a 19×19 grid and another 16,000 clipped lines. Additional candidate checks covered the signed integer extremes for a diagonal, a reversed horizontal line, a box and a fill. No equivalence claim is made for overflowing arithmetic in the old routine.
- Fifty terminal snapshots matched phase 26, covering modal input, modeless demos, the full probe, keyboard and mouse interaction, collapse and expansion, scrolling, callbacks and resizing. The canvas demo timer was paused for the still comparison. The first keyboard-only test assumed Tab would switch from the table to the tree. In the demo the next Enter still activated a table row on all three revisions. The subsequent tree double-click returned `commands` at visible row 3. Focus routing remains unchanged.
- The analog clock continued when the independent timer window closed. Repeated close and automatic errors stayed in the log. Foreground resume, cancellation, startup settings and rejected runtime `MRSETUP` passed. Two staged document sizes each delivered 55 ordered messages on adoption and none on conflict.
- Seven fold and 39 minimap views matched phase 26. The cursor probe, large-file jumps, UTF-8 word movement, double-click, save and backup checks and the MRMac v1 suite passed.
- Native builds passed. M1 emitted 12 deployment target warnings per normal link for macOS 26 libraries against target 15. Some instrumented test links also reported a duplicate TVision library. N150 emitted no compiler or linker warnings. Its headless PulseAudio signal could not connect.
- ASan and UBSan passed the definition, navigation, window and raster probes with leak detection disabled. M1 used the instrumented MR object set and also ran the full window macro. N150 instrumented the changed code and the probe. Verification is limited to these paths.
