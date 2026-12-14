# Phase 16 — Document access during block moves and searches

The [raw measurements](benchmark-document-access.csv) compare `astra-63-test` (`80aa105`), phase 15 (`0dd291b`) and phase 16. The primary series contains 432 matched triples across two machines. Phase 16 took less time than the original in all 432 and less than phase 15 in 420. All 12 exceptions involved a one-row horizontal column shift. These counts cover the selected commands only.

## Changes

- Local moves resolve removal and insertion on a private piece table derived from one snapshot. The editor commits the ordered edits with one version check and one undo entry. Shared spans skip byte comparison when their addresses coincide. Equal final bytes preserve the version and history. The original full marker and view invalidation range remains in effect.
- Horizontal stream shifts read the marked rows with adjacent context. Geometry is calculated relative to those rows and stored in document coordinates. Line and column destinations use the intermediate text, including CRLF pairs formed by the removal.
- Synchronous PCRE scans and preview generation borrow the editor's materialized subject. The first read can still materialize the entire subject. Dialogs own the resulting previews. The selection used to seed a search is read by range.
- MRMac literal search visits candidate starts in either direction, with overlap for matches spanning pieces or search windows. A contiguous case-sensitive window needs no scratch copy. Page-break navigation scans the same pieces. Each match variable is computed on demand. Coordinates continue to count LF separators and bytes, including tabs and standalone CR.

## Timings

Values are medians in milliseconds for the operation or batch stated in the first column. Each row has twelve recorded triples per machine after one discarded warm-up triple. All six execution orders occur twice. Ratios divide unrounded medians. Each version ran as a separate native process. Fixture creation, process startup, checks after the command, redraw, interactive prompts and disk I/O are outside the timer. The timed search batches include their result checksums.

### Apple M1, macOS

| Operation | Original ms | Phase 15 ms | Phase 16 ms | Original / 16 | 15 / 16 |
|---|---:|---:|---:|---:|---:|
| Move stream, near | 12.15355 | 3.47337 | 0.12100 | 100.44× | 28.71× |
| Move stream, middle | 14.39870 | 3.42887 | 0.29785 | 48.34× | 11.51× |
| Move 31 lines, near | 16.60565 | 3.33180 | 0.05717 | 290.48× | 58.28× |
| Move 31 lines, middle | 19.06055 | 3.36022 | 0.25277 | 75.41× | 13.29× |
| Move rectangle, near | 182.74100 | 3.74867 | 3.27963 | 55.72× | 1.14× |
| Move rectangle, middle | 182.83050 | 3.84856 | 3.00875 | 60.77× | 1.28× |
| Shift a single row one column right | 23.22980 | 0.27046 | 0.31694 | 73.29× | 0.85× |
| Move 32 lines, identical result | 15.44240 | 2.19515 | 0.03548 | 435.25× | 61.87× |
| Build 12 match previews | 2.00225 | 1.64254 | 0.13490 | 14.84× | 12.18× |
| Read 4 sets of match variables | 28.45595 | 28.02210 | 1.10894 | 25.66× | 25.27× |
| Editor, 4 forward searches | 2.14429 | 1.75489 | 0.36485 | 5.88× | 4.81× |
| Background, 2 forward searches | 45.94265 | 45.87915 | 0.18800 | 244.38× | 244.04× |
| Editor, 4 backward searches | 2.45981 | 2.10523 | 0.43512 | 5.65× | 4.84× |
| Background, 4 backward searches | 27.52050 | 27.53010 | 0.43504 | 63.26× | 63.28× |
| Editor, 2 case-insensitive searches | 15.49120 | 15.07035 | 2.28575 | 6.78× | 6.59× |
| Background, 2 case-insensitive searches | 59.72425 | 59.67910 | 2.28610 | 26.12× | 26.11× |
| Editor, 16 one-line searches | 2.34471 | 2.07412 | 0.00448 | 523.49× | 463.08× |
| Background, 16 one-line searches | 0.01433 | 0.01479 | 0.00469 | 3.06× | 3.16× |

### Intel N150, CachyOS

| Operation | Original ms | Phase 15 ms | Phase 16 ms | Original / 16 | 15 / 16 |
|---|---:|---:|---:|---:|---:|
| Move stream, near | 19.97935 | 10.57835 | 0.21671 | 92.19× | 48.81× |
| Move stream, middle | 19.92305 | 10.36755 | 0.71108 | 28.02× | 14.58× |
| Move 31 lines, near | 21.95330 | 10.05585 | 0.17620 | 124.60× | 57.07× |
| Move 31 lines, middle | 22.16665 | 10.28245 | 0.57663 | 38.44× | 17.83× |
| Move rectangle, near | 194.46450 | 11.65450 | 4.50116 | 43.20× | 2.59× |
| Move rectangle, middle | 187.12850 | 11.37850 | 4.56836 | 40.96× | 2.49× |
| Shift a single row one column right | 34.43600 | 0.31507 | 0.31037 | 110.95× | 1.02× |
| Move 32 lines, identical result | 18.45145 | 6.26111 | 0.06277 | 293.96× | 99.75× |
| Build 12 match previews | 7.27128 | 5.45717 | 0.48655 | 14.94× | 11.22× |
| Read 4 sets of match variables | 30.82660 | 28.58910 | 2.10899 | 14.62× | 13.56× |
| Editor, 4 forward searches | 13.63740 | 11.80815 | 0.57610 | 23.67× | 20.50× |
| Background, 2 forward searches | 56.92885 | 56.12980 | 0.35182 | 161.81× | 159.54× |
| Editor, 4 backward searches | 19.03980 | 17.37425 | 7.51887 | 2.53× | 2.31× |
| Background, 4 backward searches | 30.43580 | 30.40470 | 7.34266 | 4.15× | 4.14× |
| Editor, 2 case-insensitive searches | 32.55895 | 33.08655 | 3.09318 | 10.53× | 10.70× |
| Background, 2 case-insensitive searches | 89.70370 | 89.96925 | 3.01772 | 29.73× | 29.81× |
| Editor, 16 one-line searches | 8.28248 | 6.24523 | 0.00946 | 875.57× | 660.21× |
| Background, 16 one-line searches | 0.02101 | 0.01910 | 0.00904 | 2.32× | 2.11× |

### One-row column shift

This command takes the existing horizontal path before general block removal. The first M1 sample showed a slower median. A separate 72-triple series per machine repeated the same one-column shift, cycling all six orders twelve times. Both series are retained. The M1 difference changed sign and the N150 medians remained close. No consistent acceleration is claimed for this path.

| Host | Series | Phase 15 ms | Phase 16 ms | Faster than phase 15 |
|---|---|---:|---:|---:|
| M1 | measured | 0.27046 | 0.31694 | 4 / 12 |
| M1 | repeat | 0.35379 | 0.29208 | 38 / 72 |
| N150 | measured | 0.31507 | 0.31037 | 8 / 12 |
| N150 | repeat | 0.31534 | 0.30911 | 49 / 72 |

### Peak resident memory

Median process high-water marks in MiB, sampled immediately after the timed operation. They include setup, the fixture and runtime libraries. The CSV reports KiB using the platform-specific units of `getrusage`.

| Host | Operation | Original MiB | Phase 15 MiB | Phase 16 MiB |
|---|---|---:|---:|---:|
| M1 | Move stream, middle | 59.68 | 59.75 | 34.46 |
| M1 | Move 31 lines, middle | 59.66 | 59.70 | 34.43 |
| M1 | Move rectangle, middle | 61.01 | 59.91 | 34.70 |
| M1 | Build 12 match previews | 33.38 | 29.45 | 25.34 |
| M1 | Background, 2 forward searches | 25.36 | 25.44 | 25.42 |
| N150 | Move stream, middle | 60.33 | 59.38 | 32.86 |
| N150 | Move 31 lines, middle | 59.80 | 59.44 | 32.88 |
| N150 | Move rectangle, middle | 60.97 | 59.28 | 32.81 |
| N150 | Build 12 match previews | 33.85 | 33.44 | 29.49 |
| N150 | Background, 2 forward searches | 29.38 | 29.43 | 29.50 |

## Fixtures and controls

- Block moves used 65,536 repeated ASCII rows with alternating CRLF and LF (5,275,648 bytes). Offsets here are zero-based. Selection began at row 1, column 3 and ended at column 12 of row 32 for stream and column moves. The cursor went to column 15 of row 35 or row 32,768. Line moves used 31 rows so the alternating separators changed order. The even-length control preserves all bytes and records no undo entry. The separate one-row test moved to column 4 of row 1.
- The block driver compared length, content hash, cursor, selection, undo depth, version, mode, status and corner coordinates, then undid changed content and checked the original bytes. The two document versions and the candidate had to agree on all controls before recording a triple.
- The search fixture used 4 MiB of 62 lowercase `x` bytes plus CRLF per row. A five-byte `NeedL` match at seven eighths of the subject plus 12 bytes had its middle three bytes in the add buffer. Forward searches started at zero, backward searches at the final byte and one-line searches four bytes before the match. Case-insensitive searches used `nEedl`. Repeats used the same unmodified document and cursor. The one-line ratios are sensitive to the cost of copying a large subject for a very short search.
- Preview timing covers the subject access and preview helper used by the prompt. The variable test reads `FOUND_X`, `FOUND_Y`, `FOUND_STR` and `SEARCH_FILE` from a background session four times. The checksums include the returned fields or search success and offsets. These are focused measurements of the native functions, excluding the VM dispatch loop, UI latency and scheduling.
- CSV arguments give block mode, destination, row count and document rows, or search operation, repetitions and subject bytes. The `measured` and `repeat` series are separate. Raw control values are retained for each triple.

## Verification per machine

- 14,400 mixed editor cases compared with phase 15. An additional 28,800 move cases compared the old and new block code linked into the same build. Checks covered saved snapshots, text, cursor, selection, mark refresh, undo and redo, including empty and short rows, split CRLF, stray CR, mixed line endings, UTF-8, tabs, embedded zero bytes, virtual positions and read-only rejection.
- 7,200 column cases compared using the same driver and current fixture on both sides. An older archived N150 column output differed. Relinking the previous block code with the same driver gave identical output. The two-window matrix passed 2,178 cases. The [column probe](MRColumnBlockProbe.cpp) and [cursor probe](MRCursorLineProbe.cpp) passed.
- 20,000 generated search cases matched both reference versions. Another 480 literal searches and 5,760 byte scans checked piece and 64 KiB boundaries, long needles, direction and case folding. The [search probe](MRDocumentSearchProbe.cpp) exercises a split match from both directions, LF limits, byte coordinates and invalidation. Link it with the native core objects and libraries in place of the application entry point.
- PCRE match collection, preview fields, backward limits, cancellation and the accompanying diff checks agreed with the original driver output. All 27 search and replace terminal scenarios passed, including Enter, paste, Tab and resize.
- The terminal comparisons matched 88 editor views and 39 minimap views. The command checks covered 24 column workflows and large-file end, start and end navigation. Screen comparisons and functional checks were separate from the timing series.
- MRMac v1, the compile sweep, the analog clock, independent timer, repeated close and log-only errors passed. Background sessions delivered the 55 ordered messages after adoption and none on conflicts. No worker ownership, priority or UI dispatch change was made.
- ASan and UBSan instrumented all 246 linked MR core objects for the mixed block, search and boundary runs. No sanitizer finding. Leak detection was disabled. The M1 instrumentation build reported the existing unused `cleanHeaderComment` in `MRLibraryReference.cpp`.
- Native editor and suite builds passed. On M1 the linker reported macOS 26 libraries against a macOS 15 deployment target (12 editor warnings, 24 suite warnings). The N150 build had no compiler or linker warning. PulseAudio refused the build notification in the headless session.

The results describe these workloads. Very long individual lines, fragmented add buffers and first-time subject materialization can still require large copies. Full editor equivalence remains subject to broader use and visual review.
