# Phase 30 — Final native comparison for 63-recode

## Results

The complete first viewport of the 1 GB XML input took **290 ms on M1** and **200 ms on N150**, down from 753 and 903 ms respectively. The first page of text alone arrived in 98 and 36 ms. Search and Replace All took about 105–113 ms to show the measured result on either host. For an 8 MiB LF save, the N150 median fell from 54.0 to 5.9 ms. These are warm-file measurements.

The candidate had a lower median on all 63 component workloads and all 12 terminal metrics on each machine. It finished sooner in 754 of 756 component pairs. Both exceptions were mapping trials. On M1 the mapping median differed by just 0.015 ms for 100 mappings. Treat that result as essentially tied. All 192 terminal metric pairs favored the candidate. Several metrics share a run, so the 192 pairs come from 96 pairs of launches across both hosts (48 on each machine). Adding those to the 756 component pairs gives **852 paired trials** across the two hosts. Speedups apply to individual workloads. There is no single editor-wide speed multiplier.

## Comparison and controls

- Original `astra-63-test` at `80aa105a7be8eef1bc3864e338b2c62e1d9f8004`. Final code at `2f6d70d61ec264f38c2f10a8be5f9548306ebf0e` with incremental Makefile correction `98630ef`. The reporting commit changes no runtime source.
- Apple M1, macOS 26.7.3, Apple Clang 21.0.0. Intel N150, CachyOS x86-64, Clang 23.1.5. Both used the native optimized build and a separate process for each timed revision. The hosts ran independently. Measured comparisons on each host were serialized.
- Both source sets were checked against Git on both machines. All 247 Makefile C/C++ inputs and 180 project headers matched the respective revision. From the tag to the candidate 111 of the 247 translation units changed directly. The [phase 31 coverage report](benchmark-coverage.md) extends the [phase 28 inventory](benchmark-runtime-reads.md) with runtime measurements for all 247 units.
- All times below are **median milliseconds per operation or stated batch**. Ratios divide the unrounded original median by the unrounded candidate median. Wins count pairs in which the candidate was faster. Each workload alternated which build ran first. All recorded rounds are included.
- The terminal tests used fresh settings directories, 120 × 40 cells and eight recorded pairs per scenario after warm-up. Component batches used six pairs after a discarded warm-up pair. The [terminal CSV](benchmark-final-terminal.csv) and [component CSV](benchmark-final-components.csv) preserve run order and both times. Component control fields are truncated digests of the compared results. The temporary drivers compared values before digesting them.

## Terminal results

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 GB XML, first complete text page | 113.954 | 98.043 | 1.16× | 8/8 | 51.183 | 36.315 | 1.41× | 8/8 |
| 1 GB XML, Down reflected at 2:1 | 125.361 | 114.828 | 1.09× | 8/8 | 79.089 | 58.154 | 1.36× | 8/8 |
| 1 GB XML, XML color samples | 616.942 | 202.197 | 3.05× | 8/8 | 727.112 | 147.937 | 4.92× | 8/8 |
| 1 GB XML, fold markers | 708.112 | 264.949 | 2.67× | 8/8 | 846.991 | 195.292 | 4.34× | 8/8 |
| 1 GB XML, populated minimap | 153.109 | 141.179 | 1.08× | 8/8 | 79.089 | 58.816 | 1.34× | 8/8 |
| 1 GB XML, all criteria together | 753.249 | 289.973 | 2.60× | 8/8 | 902.900 | 199.742 | 4.52× | 8/8 |
| 16 MiB plain text, launch to End and Home | 126.191 | 103.158 | 1.22× | 8/8 | 87.632 | 71.439 | 1.23× | 8/8 |
| 4,096 matches, Enter to results list | 686.159 | 107.449 | 6.39× | 8/8 | 782.169 | 105.159 | 7.44× | 8/8 |
| 4,096 replacements, Enter to first redraw | 695.030 | 112.832 | 6.16× | 8/8 | 785.559 | 107.615 | 7.30× | 8/8 |
| Modeless tree, table and chart ready | 726.099 | 164.035 | 4.43× | 8/8 | 651.280 | 121.549 | 5.36× | 8/8 |
| 2,400 writes, launch to final marker | 440.373 | 167.228 | 2.63× | 8/8 | 262.285 | 146.869 | 1.79× | 8/8 |
| 2,400 writes, first to final marker | 324.845 | 64.117 | 5.07× | 8/8 | 198.281 | 97.394 | 2.04× | 8/8 |

The six XML intervals start before launching MR on enwik9 (1,000,000,000 bytes). XML syntax coloring, automatic bracket pairing, leading folding and a four-column trailing minimap were enabled. The harness sent Down when text first appeared. The complete-view check required the text boundaries, a visible cursor at line 2 column 1, sampled XML colors on the first and last visible rows, two folding glyphs and 66 populated minimap cells in the same frame. The final screen sample covering rows 3–36 and columns 3–116 (zero-based) had digest `f27bd9a39ec6be` in every measured build and host. This endpoint excludes subsequent indexing and the terminal emulator's physical refresh. No separate bracket keystroke is timed.

The [editor driver](benchmark-editor.py) ran with eight pairs and two warm-up pairs for open, find and replace. Find stops at the result list. Replace stops at the first changed row and subsequently saves and verifies every byte. The other terminal cases used the [modeless chart](ModelessProbe.mrmac) and the [macro screen workload](benchmark-macro-screen.md) with 2,400 writes. In the terminal CSV, `check` gives the viewport digest, the input byte count for the editor driver or a successful marker and screen check for the macro routes.

## Component results

The temporary probes timed native functions, excluding process launch and fixture construction. File operations used local temporary files of at least 8 MiB with the final complete row retained. The save cases timed the actual in-place save and checked bytes after timing. The backup case checked both versions. Mapping times cover opening and length checks, with contents verified afterwards. No cache eviction or device durability measurement was attempted.

The multi-file search cases each supplied a single in-memory file through the multi-file collector. The control checks the file and hit counts. Formatting used 32,768 input rows. The block-transfer cases used 256 source rows in two windows containing 16,384 mixed-EOL rows each. They compared both text hashes, size, target block kind and undo depths. The [intentional cursor change](benchmark-window-transfers.md) is outside the equality control. All syntax tokenization batches used 32,768 lines. The two pane projections used fragmented text containing printable runs, tabs and multibyte characters. They measure three projections of a small viewport. Large ratios on these synthetic inputs must not be extrapolated to arbitrary binary data or interactive speed.

### Multi-file search

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 4,096 lines, one match each | 282.639 | 1.466 | 192.80× | 6/6 | 332.529 | 1.390 | 239.29× | 6/6 |
| 4,096 matches on one line | 1061.490 | 1.403 | 756.86× | 6/6 | 812.887 | 1.355 | 599.86× | 6/6 |

### Paragraph layout

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Reflow one paragraph in editor | 40.676 | 17.689 | 2.30× | 6/6 | 51.085 | 18.973 | 2.69× | 6/6 |
| Justify text | 36.298 | 12.088 | 3.00× | 6/6 | 63.430 | 10.394 | 6.10× | 6/6 |
| Format whole document | 42.894 | 15.078 | 2.84× | 6/6 | 40.760 | 16.374 | 2.49× | 6/6 |

### Indentation

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Indent 1,024 lines | 7.430 | 0.774 | 9.59× | 6/6 | 4.270 | 0.676 | 6.32× | 6/6 |
| Second indent, 4,096 lines | 1986.860 | 6.344 | 313.18× | 6/6 | 1609.660 | 4.558 | 353.14× | 6/6 |

### Block transfers between two windows

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Move rectangle into unmarked target | 553.288 | 1.198 | 461.91× | 6/6 | 310.381 | 1.331 | 233.26× | 6/6 |
| Move rectangle into rectangle | 514.233 | 0.993 | 518.02× | 6/6 | 285.895 | 1.121 | 255.08× | 6/6 |
| Copy lines into line block | 7.378 | 0.927 | 7.96× | 6/6 | 5.207 | 1.013 | 5.14× | 6/6 |
| Copy stream into rectangle | 0.485 | 0.110 | 4.40× | 6/6 | 0.941 | 0.117 | 8.05× | 6/6 |

### Macro compiler, interpreter and scheduler

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Compile 41 macro sources 12 times | 90.649 | 36.157 | 2.51× | 6/6 | 57.349 | 22.358 | 2.57× | 6/6 |
| 20,000 string iterations | 144.390 | 101.675 | 1.42× | 6/6 | 119.519 | 82.685 | 1.45× | 6/6 |
| Record 1,000 scheduler events | 6.249 | 5.319 | 1.17× | 6/6 | 6.013 | 5.478 | 1.10× | 6/6 |

### File comparison, hex panes and debugger display

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Acquire both 96,000-line snapshots | 11.528 | 9.067 | 1.27× | 6/6 | 17.698 | 13.210 | 1.34× | 6/6 |
| Project both read-only diff panes | 4.909 | 3.673 | 1.34× | 6/6 | 7.739 | 4.273 | 1.81× | 6/6 |
| Three fragmented hex projections | 27.544 | 0.048 | 578.09× | 6/6 | 18.742 | 0.038 | 490.88× | 6/6 |
| Three fragmented strings projections | 317.005 | 0.102 | 3116.16× | 6/6 | 217.229 | 0.082 | 2635.46× | 6/6 |
| Project 160 breakpoint positions | 874.251 | 30.239 | 28.91× | 6/6 | 119.838 | 39.811 | 3.01× | 6/6 |
| Compiler diagnostics, 18,000 entries | 2810.715 | 5.766 | 487.44× | 6/6 | 171.800 | 5.322 | 32.28× | 6/6 |

### Keyboard resolver

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Resolve 16,384 editor keys | 56.190 | 4.886 | 11.50× | 6/6 | 63.514 | 4.574 | 13.88× | 6/6 |
| Chord sequence, 256 passes | 52.648 | 25.616 | 2.06× | 6/6 | 41.557 | 20.920 | 1.99× | 6/6 |
| Rebuild binding trie 12 times | 9.965 | 4.140 | 2.41× | 6/6 | 6.430 | 3.435 | 1.87× | 6/6 |

### Settings

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Parse settings 32 times | 32.638 | 9.774 | 3.34× | 6/6 | 29.236 | 8.794 | 3.32× | 6/6 |
| Execute settings in VM | 75.891 | 47.354 | 1.60× | 6/6 | 65.032 | 37.586 | 1.73× | 6/6 |
| Workspace with 512 entries, four passes | 69.260 | 2.791 | 24.82× | 6/6 | 14.943 | 2.929 | 5.10× | 6/6 |
| Capture 80 snapshots | 9.820 | 4.515 | 2.18× | 6/6 | 6.313 | 3.973 | 1.59× | 6/6 |

### File operations

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Read warm text | 49.375 | 1.658 | 29.77× | 6/6 | 10.362 | 2.831 | 3.66× | 6/6 |
| Map 100 times | 2.270 | 2.255 | 1.01× | 5/6 | 0.567 | 0.482 | 1.18× | 5/6 |
| Save LF text | 64.230 | 11.061 | 5.81× | 6/6 | 53.996 | 5.911 | 9.14× | 6/6 |
| Save CRLF as LF | 63.821 | 12.826 | 4.98× | 6/6 | 53.100 | 13.724 | 3.87× | 6/6 |
| Save with tab processing | 79.287 | 21.630 | 3.67× | 6/6 | 66.515 | 22.033 | 3.02× | 6/6 |
| Save with backup | 63.887 | 11.089 | 5.76× | 6/6 | 53.360 | 6.573 | 8.12× | 6/6 |
| Save edited binary, 4,096 replacements | 34.797 | 9.435 | 3.69× | 6/6 | 61.711 | 15.844 | 3.89× | 6/6 |
| Save unchanged binary | 9.820 | 9.227 | 1.06× | 6/6 | 49.434 | 3.602 | 13.73× | 6/6 |

### Cursor and long lines

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| UTF-8 display columns | 35.461 | 31.175 | 1.14× | 6/6 | 12.464 | 9.514 | 1.31× | 6/6 |
| 90 pairs of word queries | 12.104 | 2.101 | 5.76× | 6/6 | 14.543 | 1.910 | 7.61× | 6/6 |
| Draw near end of 256 KiB line | 156.481 | 3.376 | 46.35× | 6/6 | 116.196 | 2.807 | 41.39× | 6/6 |

### Macro navigation

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 10 jumps in 100,000 lines | 39.208 | 0.550 | 71.29× | 6/6 | 16.202 | 0.384 | 42.15× | 6/6 |
| Six first-word jumps in staged text | 49.544 | 0.043 | 1140.03× | 6/6 | 39.911 | 0.043 | 934.55× | 6/6 |
| 2,500 current-word reads | 121.810 | 26.480 | 4.60× | 6/6 | 106.445 | 28.114 | 3.79× | 6/6 |

### Piece table after 2,048 edits

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 4,096 byte reads | 32.742 | 0.192 | 170.97× | 6/6 | 26.713 | 0.356 | 75.12× | 6/6 |
| 1,024 line reads | 35.356 | 0.468 | 75.58× | 6/6 | 28.050 | 0.404 | 69.51× | 6/6 |
| 4,096 snapshot byte reads | 41.441 | 0.184 | 224.64× | 6/6 | 30.101 | 0.340 | 88.61× | 6/6 |
| 2,000 insertions | 8.930 | 0.140 | 63.68× | 6/6 | 9.910 | 0.111 | 89.04× | 6/6 |

### Syntax and rendering

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| C++ tokenization | 131.820 | 25.071 | 5.26× | 6/6 | 105.326 | 18.732 | 5.62× | 6/6 |
| XML tags | 12.663 | 9.033 | 1.40× | 6/6 | 9.240 | 6.271 | 1.47× | 6/6 |
| Python tokenization | 56.288 | 20.111 | 2.80× | 6/6 | 52.508 | 15.691 | 3.35× | 6/6 |
| Scan folds in 16,384 lines | 38.502 | 19.540 | 1.97× | 6/6 | 34.020 | 17.722 | 1.92× | 6/6 |
| Format 4,096 viewport rows | 1195.625 | 3.132 | 381.78× | 6/6 | 1292.570 | 3.612 | 357.88× | 6/6 |
| Format 4,096 horizontally scrolled rows | 1385.630 | 11.840 | 117.03× | 6/6 | 1386.740 | 12.902 | 107.48× | 6/6 |

### VM and deferred UI

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 20,000 VM string-search iterations | 223.149 | 163.262 | 1.37× | 6/6 | 189.293 | 130.118 | 1.45× | 6/6 |
| Read 30 timer consumers 120 times | 10.530 | 5.352 | 1.97× | 6/6 | 9.706 | 5.679 | 1.71× | 6/6 |
| Load three batches of 384 commands | 30.544 | 2.172 | 14.07× | 6/6 | 25.623 | 2.011 | 12.74× | 6/6 |

### Macro graphics

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 160 grid edits, 240 columns | 129.496 | 10.569 | 12.25× | 6/6 | 43.828 | 21.356 | 2.05× | 6/6 |
| 600 desktop edits, 120 columns | 18.113 | 1.488 | 12.17× | 6/6 | 13.497 | 1.490 | 9.06× | 6/6 |
| Read four 2,048-command scenes | 19.145 | 8.940 | 2.14× | 6/6 | 19.334 | 9.189 | 2.10× | 6/6 |

### Modeless windows

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Append 256 tree nodes | 36.532 | 9.795 | 3.73× | 6/6 | 32.922 | 9.708 | 3.39× | 6/6 |
| Append 512 table rows | 209.096 | 39.846 | 5.25× | 6/6 | 180.172 | 38.454 | 4.69× | 6/6 |
| Rasterize 256 clipped lines, 32 passes | 56.093 | 3.519 | 15.94× | 6/6 | 45.176 | 4.044 | 11.17× | 6/6 |

### Runtime values

| Workload | M1 tag | M1 final | Ratio | Wins | N150 tag | N150 final | Ratio | Wins |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 512 global updates | 32.321 | 9.199 | 3.51× | 6/6 | 34.437 | 10.344 | 3.33× | 6/6 |
| 1,024 reads of 32 autoexec entries | 3.823 | 2.046 | 1.87× | 6/6 | 2.420 | 1.168 | 2.07× | 6/6 |
| Restore 2,048 matches four times | 19.099 | 10.925 | 1.75× | 6/6 | 15.457 | 9.220 | 1.68× | 6/6 |

## Verification and limitations

- Both native builds passed the cursor probe and MRMac v1 suite. M1 linked with 12 deployment target warnings per link (libraries built for macOS 26, deployment target 15). The headless N150 audio notification was refused by PulseAudio. A temporary settings test fixture produced an ignored-trigraph warning on both hosts.
- A source-to-object comparison found five stale objects in the M1 working checkout. The timed build already had the updated implementations. The Makefile now tracks the missing transitive headers. A simulated update to each of five headers selected all five consumers on both hosts. After rebuilding with matching version stamps, all 247 M1 object files, the help file and all ten file-backed Mach-O sections matched the measured build. Link metadata differs. The N150 forced rebuild preserved the executable and help file byte for byte.
- Both final executables passed two additional XML openings, both macro display cases, Tab and explicit button binding, double-click, timer close, pre-save, autosave, F2 and backup. These untimed checks are excluded from the paired results. The [M1 first-run penalty](benchmark-open-issues.md) remains visible after a fresh link.
- The macro compiler returned byte-identical bytecode and source map output within each host. Staged runs delivered 55 ordered messages on adoption and zero after conflicts on LF and CRLF inputs. A separate delayed run delivered 1,536 messages in order. A mixed desktop and window run checked command ordering. Both rejected sessions withheld output. The analog clock continued after another window closed.
- Both hosts passed UTF-8 word navigation and mouse selection, early jumps, seven fold views and 39 minimap comparisons against the pre-phase-28 build. The [focus and debugger report](benchmark-open-issues.md) describes the fixed traversal and the remaining native Darwin GDB issue. Intentional fixes include cursor placement, UTF-8 word starts and [macro diagnostic routing](benchmark-macro-runtime.md).
- ASan and UBSan covered value reads and modeless focus with leak checks disabled. M1 used instrumented project objects. N150 instrumented the changed units and drivers. The first M1 sanitizer screen was blank at the fixed 1.6 s sampling point. Waiting for the ready marker passed, as did a repeat at the original deadline. No sanitizer violation was reported in these checks.
- These checks cover selected behavior. They do not prove complete equivalence. Native Darwin GDB failed to reach the first breakpoint, including outside MR. The maintainer's visual review and daily-use testing remain outstanding. No integration into the main branch or release is included.
