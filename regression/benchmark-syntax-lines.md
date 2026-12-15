# Phase 24 — Language detection, tokenization, folding and rendering

Benchmarks compare `astra-63-test` (`80aa105`), phase 23 (`f7a01a0`) and phase 24. The raw files label these builds `tag`, `pre` and `final`. The measurements used native Apple M1 and Intel N150 builds.

## Opening a 1 GB XML document

The [terminal measurements](benchmark-syntax-open.csv) use enwik9, 1,000,000,000 bytes with 13,147,026 lines. Each launch used a fresh process, warm file data and a 120 × 40 terminal. The driver sent Down on receipt of the XML header. XML coloring, bracket pairing, leading folds and a trailing minimap were enabled. Language selection was explicit, so this test excludes automatic language detection.

Times are medians in milliseconds from process launch. Text requires the first and last visible XML rows. The cursor must reach line 2, column 1. Colors are sampled at the top and bottom of the visible text. The fold check requires two markers. The minimap check counts 66 populated cells. Complete is the first sample satisfying all criteria together. The columns measure overlapping events.

| Host | Series | Build | Text | Cursor | Colors | Folds | Minimap | Complete |
|---|---|---|---:|---:|---:|---:|---:|---:|
| M1 | primary | Original | 112.86 | 124.19 | 609.50 | 716.64 | 153.02 | 781.61 |
| M1 | primary | P23 | 95.75 | 115.64 | 243.29 | 293.31 | 143.32 | 304.70 |
| M1 | primary | P24 | 97.36 | 113.61 | 202.61 | 269.88 | 139.67 | 288.51 |
| M1 | repeat | P23 | 96.13 | 107.72 | 214.73 | 267.10 | 133.98 | 283.60 |
| M1 | repeat | P24 | 97.93 | 114.24 | 210.41 | 255.03 | 139.26 | 280.22 |
| N150 | primary | Original | 58.33 | 85.89 | 723.91 | 843.01 | 85.89 | 899.85 |
| N150 | primary | P23 | 41.64 | 65.28 | 155.48 | 203.75 | 65.28 | 213.80 |
| N150 | primary | P24 | 41.98 | 62.88 | 169.46 | 205.60 | 63.51 | 222.75 |
| N150 | repeat | P23 | 40.96 | 62.73 | 156.33 | 202.14 | 62.73 | 221.83 |
| N150 | repeat | P24 | 41.22 | 62.59 | 159.46 | 201.35 | 63.05 | 219.39 |

The primary series covers all six launch orders per machine. The repeat alternates phase 23 and 24 over twelve pairs per machine. Both series exclude trial zero from their medians. All 94 launches, including the ten warm-ups, produced the same final viewport hash. The first M1 phase 24 warm-up took 988.09 ms to complete, with colors arriving at 912.94 ms. Its cause is unknown. The slowest measured M1 phase 24 launch took 350.12 ms.

The primary complete-view median improved on M1 and increased by 8.95 ms on N150. Phase 24 was quicker in three of six M1 pairs and two of six N150 pairs. In the repeat, phase 24 led in eight of twelve M1 pairs and seven of twelve N150 pairs. The differences in repeat medians were 3.37 and 2.44 ms respectively. First text was slightly later on both machines in both series. These runs do not establish a consistent startup gain over phase 23. The larger difference from the original includes earlier phases.

## Isolated operations

The [operation data](benchmark-syntax-lines.csv) contain 192 matched triples. Each task and host used one excluded warm-up triple and six timed triples, one per ordering of the builds. Each invocation ran in a separate process with native optimized editor objects. Median times cover the entire batch. Wins count paired times below phase 23. The last column compares median whole-process peak RSS with phase 23, including the input and test driver. All three builds produced matching workload checksums on each host.

All 32 task and host medians improved over phase 23. Phase 24 won 191 of 192 pairs. The exception was a JSON run on M1. The large ratios on forced classification and shebangs reflect the removal of work proportional to a 64 KiB sample. Those two batches now take less than 0.1 ms each. The ratios are sensitive to timing noise and do not describe file opening.

### Apple M1

| Task | Units | Original ms | P23 ms | P24 ms | P23 / P24 | Wins vs P23 | Peak RSS change, KiB |
|---|---:|---:|---:|---:|---:|---:|---:|
| forced | 512 | 88.09830 | 88.19135 | 0.03935 | 2240.98× | 6/6 | -48 |
| guess | 8 | 77.26805 | 76.62715 | 37.97645 | 2.02× | 6/6 | +48 |
| plain | 8 | 41.51140 | 41.49620 | 37.20270 | 1.12× | 6/6 | -160 |
| lines | 8 | 296.62700 | 297.45300 | 54.22775 | 5.49× | 6/6 | +120 |
| sh | 64 | 11.10745 | 11.13085 | 0.01496 | 744.14× | 6/6 | -56 |
| cpp | 32,768 | 131.33550 | 64.63095 | 25.17855 | 2.57× | 6/6 | -56 |
| xmltext | 32,768 | 50.43045 | 50.54950 | 5.76920 | 8.76× | 6/6 | -24 |
| xmltag | 32,768 | 12.63190 | 12.65280 | 9.18477 | 1.38× | 6/6 | -48 |
| python | 32,768 | 56.14780 | 21.80495 | 20.00045 | 1.09× | 6/6 | -24 |
| json | 32,768 | 11.94320 | 11.92890 | 11.52170 | 1.04× | 5/6 | -56 |
| fold | 16,384 | 38.46815 | 26.64255 | 19.71720 | 1.35× | 6/6 | -88 |
| xml | 16,384 | 5.36921 | 3.69623 | 1.78177 | 2.07× | 6/6 | -48 |
| frame | 4,096 | 1193.72000 | 8.89100 | 3.20800 | 2.77× | 6/6 | -32 |
| longframe | 4,096 | 37.20805 | 6.02596 | 2.25602 | 2.67× | 6/6 | -16 |
| frag | 4,096 | 40.38895 | 7.53980 | 2.75346 | 2.74× | 6/6 | +0 |
| scroll | 4,096 | 1392.45500 | 34.65730 | 12.10875 | 2.86× | 6/6 | +8 |

### Intel N150

| Task | Units | Original ms | P23 ms | P24 ms | P23 / P24 | Wins vs P23 | Peak RSS change, KiB |
|---|---:|---:|---:|---:|---:|---:|---:|
| forced | 512 | 108.44650 | 108.06600 | 0.05985 | 1805.66× | 6/6 | -170 |
| guess | 8 | 60.95485 | 60.58525 | 27.14925 | 2.23× | 6/6 | -46 |
| plain | 8 | 28.51150 | 28.54270 | 24.60105 | 1.16× | 6/6 | -8 |
| lines | 8 | 170.72200 | 169.90400 | 36.29975 | 4.68× | 6/6 | +140 |
| sh | 64 | 13.95555 | 13.72010 | 0.02358 | 581.85× | 6/6 | -46 |
| cpp | 32,768 | 130.59650 | 56.16895 | 23.28060 | 2.41× | 6/6 | +100 |
| xmltext | 32,768 | 46.36475 | 46.19970 | 4.24743 | 10.88× | 6/6 | +94 |
| xmltag | 32,768 | 11.14180 | 10.94420 | 7.58730 | 1.44× | 6/6 | +84 |
| python | 32,768 | 61.97325 | 23.93540 | 17.69445 | 1.35× | 6/6 | +58 |
| json | 32,768 | 9.36027 | 9.11854 | 7.45556 | 1.22× | 6/6 | -24 |
| fold | 16,384 | 36.54245 | 24.54005 | 18.62480 | 1.32× | 6/6 | +38 |
| xml | 16,384 | 7.60110 | 4.96988 | 2.16236 | 2.30× | 6/6 | -8 |
| frame | 4,096 | 1636.82000 | 11.94340 | 4.36235 | 2.74× | 6/6 | +56 |
| longframe | 4,096 | 16.81225 | 9.47774 | 3.60974 | 2.63× | 6/6 | +20 |
| frag | 4,096 | 30.92735 | 10.09265 | 3.59023 | 2.81× | 6/6 | +178 |
| scroll | 4,096 | 1699.53500 | 41.21470 | 15.48885 | 2.66× | 6/6 | -100 |

### Inputs and timing boundaries

- `forced`, `guess`, `plain`, `lines` and `sh` classify repeated 64 KiB samples. The first two use the same Python-like text with a decisive `.cpp` suffix or no path. The remaining samples use a single line of repeated lowercase a, short mixed-ending lines and a Bash shebang. The driver checks the language and confidence for each invocation.
- `cpp`, `xmltext`, `xmltag`, `python` and `json` each tokenize 32,768 lines, carrying the outgoing state to the next line. The C++ line includes a condition, call and comment. The XML samples contain 385 bytes of body text followed by a title, or an element with two attributes. The Python line contains a condition and an interpolated string. The JSON input is a key and mixed array. The timing checksum includes run counts and line states. Separate comparisons cover every run's type, start and length.
- `fold` and `xml` scan 16,384 preloaded lines in a single packet with finalization. Four-line functions or sections repeat. The checksum includes spans, branches, open blocks and continuation state.
- `frame`, `longframe`, `frag` and `scroll` format 4,096 rows into a TVision draw buffer. Each cycles through 1,024 CRLF lines with 76 visible columns and precomputed C++ tokens. The lines contain switch statements, 4,096 printable bytes, 2,048 bytes with a single-byte edit every eighth line, or 1,024 repetitions of `if(x) x=2; ` scrolled to column offset 11,000. The driver hashes the final row. Comparison runs also check individual rows and overlays. Terminal I/O, process startup, text generation and syntax warm-up are outside these timers.

## Changes

- Apply decisive extensions before copying or folding sample bytes. Check a Bash shebang on the first line. For ambiguous input, link trimmed nonempty lines by their first byte once. The 109 prefix queries retain their original caps, weights and whitespace rules. The temporary index uses 512 bytes for heads and six bytes per indexed line before vector capacity overhead. No index is kept in the editor. Median peak RSS changed by −160 to +120 KiB on M1 and −170 to +178 KiB on N150.
- Read token inputs as views. Use stored keyword lengths, reject impossible C++ raw-string starts early, skip whitespace and jump over XML body text. Identifier tests retain the locale fallback for bytes above ASCII.
- Reuse uppercase lines across sibling and selection rules. XML uses case-sensitive tag names and prepares only the history needed at the packet boundary. A closing name still requires an exact delimiter.
- Borrow contiguous rows for the draw call. Reassemble split lines and provisional offsets. Start horizontally scrolled output at the first relevant syntax run. Consecutive printable ASCII cells share color resolution on rows without overlays. Marked rows retain the original precedence. TVision still owns the buffer. Drawing consumes existing syntax data. Worker scheduling, ownership and version checks are unchanged.

## Verification per host

- The classification comparison matched language and confidence on 5,200 inputs, including path and shebang conflicts, whitespace, mixed line endings, binary bytes and the 64 KiB cut. A source comparison also checked all 109 prefix queries, their limits and the scoring expressions.
- Compared outgoing states and token positions, lengths and kinds with phase 23 on 12,000 lines across 24 languages. Each output state became the input to the next line within its language. A further 354,984 calls compared snapshot line traversal with line extraction in the changed build.
- The [fold probe](MRFoldSelectionProbe.cpp) passed 40 scenarios at every possible chunk size. It includes a case-sensitive XML name with two misleading close tags and continuation checks for five C++ raw-string prefixes. The fold, outline and training comparisons matched phase 23 across 24 profiles. The same tests checked 80,000 coverage operations, 25,000 minimap masks and 4,096 gutter rows. The indentation test retained all 3,840 expected results.
- The 1,800 draw-buffer rows with plain text, markers, debugger overlays, UTF-8, tabs and column selections matched phase 23 byte for byte.
- An extended comparison linked the phase 23 implementations and the changed units against the same remaining editor objects. It covered 2,098 XML packet states across 11 chunk sizes, 57,600 token lines and 23,040 formatted rows. Inputs included horizontally scrolled text, mixed UTF-8, malformed bytes, tabs, CRLF splits, retained original text and add-buffer edits. The output digests matched within each host in normal and instrumented runs.
- Terminal comparisons covered 88 editor states and saved bytes across eight workflows, 39 minimap states including resize, seven mouse fold states and jumps to the end, start and end of enwik9. Also checked long headers in C#, Go, Rust, Kotlin and Swift, 24 keyboard and mouse column-block cases, word navigation, double-click, pre-save macros, autosave, F2 and backups.
- Two accepted background runs produced 55 ordered messages each. Two conflicting runs produced none. The analog clock continued after a second timer window closed. Repeated close passed.
- The cursor probe and MRMac v1 suite passed. The BASIC profile check first reported missing FreeBASIC profiles. FreeBASIC, Gambas and QB64-PE were absent on both hosts. The check passed with the existing isolated executable fixtures, which exercise language detection and command construction only. ASan and UBSan passed the targeted syntax and fold runs with leak detection disabled.
- Native incremental builds succeeded. The M1 linker reported 12 warnings per editor build and 24 in the suite, linking macOS 26 libraries against a macOS 15 deployment target. The N150 build had no compiler or linker warnings. PulseAudio refused the build signal in the headless session.

The checks cover these workloads and input sets. They do not establish equivalence for every editor interaction.
