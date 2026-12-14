# MR native performance comparison, phase 1

The reference is `astra-63-test` at `80aa105a7be8eef1bc3864e338b2c62e1d9f8004`. Both builds report MR 0.3.7. Phase 1 changes 27 of the 247 C and C++ translation units in the editor target and seven headers. Both builds compile all 247 units.

The interactive samples and component measurements below predate the cursor correction. The fingerprint of the 34 measured source and header files was `6703a43e24d585ffc740362c9e22de22ceb8b8314ac0293d9ac1fa18097177fd`. Only `piecetable/MRTextDocumentLineIndex.cpp` changed between that measurement and the phase 1 commit.

The phase 1 source fingerprint including the cursor correction is `bba0e1b05536666975207444298823ca455be5373b24cfdb7a8df5f014420764`. Recompute it from the repository root at the phase 1 commit.

```sh
git diff --name-only astra-63-test HEAD -- '*.c' '*.cpp' '*.hpp' ':!regression/*' | LC_ALL=C sort | xargs shasum -a 256 | shasum -a 256
```

## Cursor correction

In a separate test on the N150, MR opened the 1,000,000,000-byte `enwik9` file from SSD with a cold file cache, XML coloring, folding, automatic bracket pairing and the minimap enabled. The terminal driver sent Down as soon as the opening XML tag appeared. Each of five pairs compared the phase 1 build immediately before and after the cursor correction.

Before the fix, all five runs initially displayed line 4. After the fix, all five displayed line 2 immediately. The median time from the keypress to the correct position fell from 1,480.0 ms to 18.4 ms. This measures cursor response. The median time from launch to the fully drawn viewport changed from 1,597.7 ms to 1,596.3 ms.

The editor counts actual line breaks up to 256 KiB beyond the confirmed prefix. More distant positions can still use estimates until indexing catches up. The standalone `MRCursorLineProbe.cpp` checks LF, CRLF, a packet boundary inside CRLF and the absence of a synchronous full index build on a distant lookup.

### Follow-up after phase 5 — Jumping during indexing

An immediate Ctrl+End moved the cursor to the correct byte, but later
index packets revised the estimated line number without moving the
viewport with it. The indicator eventually showed the correct line while
the last line and cursor disappeared. The correction preserves the screen
row of a visible cursor as the estimate changes. The line number can still
be provisional while the background index is incomplete.

On both CPUs the original and phase 5 (`202184f`) each failed all five
early jumps. The fixed build passed all five per machine. Its settled
minimap cells and attributes matched those of a second jump after indexing.
All three builds passed both returns to the start and the later jump.

| Fixed build | Early jump to visible cursor | Early jump to exact position and minimap | Indexed jump to exact position and minimap |
|---|---:|---:|---:|
| M1 | 31.24 ms | 783.57 ms | 19.71 ms |
| N150 | 28.82 ms | 1,048.82 ms | 16.82 ms |

The [30 terminal trials](cursor-jumps.csv) rotated build order over five
rounds per machine without flushing the file cache. Each column above is
the median from the keypress. A fresh 120 × 40 terminal opened the same
1,000,000,000-byte enwik9 file with XML coloring, automatic bracket pairing,
a leading fold gutter and a four-column trailing minimap.

1. Send Ctrl+End as soon as the opening XML tag appears. Leave the editor
   untouched for three seconds. Check that the last text remains in view
   and the cursor settles at line 13,147,026, column 107.
2. Send Ctrl+Home, Ctrl+End and Ctrl+Home at approximately 3.00, 3.65
   and 4.50 seconds from the first jump. Check the first line at column 1
   on both returns. Compare the two settled end-of-file minimaps.

In the CSV, `cursor_ms` records the first visible cursor on the expected
text. It can be transient in failing builds. `ready_ms` also requires the
exact indicator and the expected nonempty Braille cell count (88 at the
end, 66 at the start). Empty fields mean the milestone was not observed.
`settled_ok` checks the final state of each step. The first jump can fail
that check even after a correct initial redraw. `same_end_minimap` compares
all 102 body cells, including attributes, at both end positions.

Separate editor checks on each machine exercised seven scenarios with LF,
CRLF and mixed LF, CRLF and CR. They covered jumps to the end and middle,
an intentionally offscreen cursor, a selection, five virtual rows past
the end, a return to the start and a pending line request. All 21 passed.

## Interactive results

Times are in milliseconds. Speedup is the reference median divided by the candidate median. The p95 is the 20th sorted observation out of 21. A win is a lower wall-clock time in the same pair. Each row describes one workload. The workloads have different costs and frequencies, so there is no aggregate editor speedup.

| CPU | Workload | Reference median | Candidate median | Speedup | Reference p95 | Candidate p95 | Wins |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| M1 | List all matches | 498.23 | 114.97 | 4.33× | 561.35 | 118.46 | 21/21 |
| M1 | Open, end, home | 113.70 | 97.45 | 1.17× | 127.03 | 105.90 | 21/21 |
| M1 | Replace all | 502.90 | 113.53 | 4.43× | 551.38 | 116.51 | 21/21 |
| N150 | List all matches | 904.15 | 106.13 | 8.52× | 957.79 | 107.41 | 21/21 |
| N150 | Open, end, home | 98.07 | 83.02 | 1.18× | 104.04 | 86.25 | 21/21 |
| N150 | Replace all | 906.02 | 111.26 | 8.14× | 953.37 | 113.95 | 21/21 |

[Raw paired samples](benchmark-editor.csv) include the run order. All warmup samples are excluded. Both machines used the repository Makefile, native Clang at `-O3`, C++20 and the same build epoch, 1796083376. The measurements use the standard linker. An experimental ThinLTO build had no consistent interactive improvement on the M1 and failed to link on the N150.

- Apple M1, arm64, macOS 26.7.3, Apple Clang 21.0.0.
- Intel N150, x86-64, CachyOS 7.3.8-1-cachyos-eevdf-lto, Clang 23.1.5, powersave governor.

## Reproduction

Build both versions separately using the same native toolchain. Leave the corresponding `mr.hlp` beside each executable. From the candidate checkout run the following command with the two executable paths as shell variables.

```sh
python3 regression/benchmark-editor.py "$REFERENCE_MR" "$CANDIDATE_MR"
```

The Python standard library driver uses a fresh 120 × 40 pseudoterminal and an isolated home and configuration directory for each process. It alternates which build runs first, with two warmup pairs followed by 21 measured pairs. It writes one JSON record per workload. The input files are freshly written to temporary storage and normally resident in the OS cache. Timing includes PTY output and host scheduling. Neither host was isolated from all other processes.

- **List all matches** uses 4,096 matching lines in a 262,174-byte file. Timing starts at Enter and stops at the first appearance of the FOUND LIST title.
- **Replace all** replaces `needle` with `NEW` in the same input. Timing starts at Enter and stops at the first visible replaced row. F2 save and a comparison of the entire file against the expected 4,096 replacements run outside the timed interval.
- **Open, end, home** measures process launch through the initial display, Ctrl+End to the unique last line and Ctrl+Home back to the first line of a 16,777,236-byte file.

The driver checks the full file contents, successful exit and creation of `settings.mrmac` after every run. Results describe time to the specified visible output. They do not measure background work after that point, cold disk access or physical display latency.

## Component measurements

These are diagnostic timings collected during development using temporary native drivers, with 21 measured samples per version. The table shows median milliseconds for a whole batch. These timings exclude the terminal and filesystem. The paired CSV and the Python driver above cover the interactive measurements only.

| Operation | M1 reference | M1 candidate | N150 reference | N150 candidate |
| --- | ---: | ---: | ---: | ---: |
| Initial line index, 16 MiB, mixed CR, LF and CRLF every 81 bytes | 14.954 | 1.580 | 2.953 | 2.175 |
| Materialize a 16 MiB document after a one-byte insertion | 2.573 | 0.981 | 6.677 | 3.506 |
| Normalize 16 MiB of LF text for saving | 61.833 | 4.305 | 74.328 | 8.569 |
| Compile 20 macro files 12 times | 23.779 | 11.164 | 16.286 | 6.777 |
| Myers diff, 240,000 lines with one change, eight comparisons | 16.803 | 10.814 | 19.492 | 11.779 |
| Project 4,000 hexadecimal cells 128 times | 20.567 | 3.102 | 27.429 | 4.911 |
| Project 4,000 string cells in a uniform ASCII run four times | 75.787 | 0.341 | 106.117 | 0.513 |

The string projection case favors early termination after four printable characters. Its ratio cannot be extrapolated to arbitrary binary files. The unchanged binary save path showed 1.783 versus 3.916 ms on the N150 when run after three text workloads. In isolation it measured 3.823 versus 3.831 ms. The mixed sequence therefore needs separate consideration when evaluating binary saves.

## Native builds

The M1 build emitted the existing unused-function warning for `cleanHeaderComment` and 12 linker warnings about macOS 26 libraries with a deployment target of 15. Auxiliary probe links also reported a duplicate TVision archive. The N150 build emitted the existing unused-variable warning for `g_last_error_line`. The optional build sound could not connect to PulseAudio. A Linux build attempt encountered macOS metadata files in the temporary source copy. Removing those metadata files allowed all targets to build.

## Differential checks

Both machines passed the MRMac v1 suite and workspace service context probe. The BASIC probe needed isolated executable fixtures for FreeBASIC, QB64-PE and Gambas because the compilers were absent on both hosts. That check covers language behavior, flag selection and command construction. It does not establish that those compilers can build projects.

Temporary comparison programs linked against the editor objects checked the following cases on both architectures.

- 12,000 line-index cases under AddressSanitizer and UndefinedBehaviorSanitizer, including CRLF across boundaries, edits, snapshot restoration and cancellation.
- 32,768 stream and option combinations for saving text and binary data. Output and intermediate stream state matched.
- 8,000 diff input pairs, plus search results, line and column positions, previews, backward search, Unicode, malformed input, zero-width matches and cancellation. The two versions also returned the same PCRE2 JIT rejection for the unsupported byte escape.
- All 41 repository macro inputs plus five additional inputs for bytecode, source maps and diagnostics. VM traces covered strings, numbers, arrays, hashes, stepping and errors.
- 32,768 color projections, syntax token streams, rendered editor cells, and 7,920 hex pane projections covering all six roles. The hex corpus included all byte values, UTF-8, invalid sequences, long strings and varied viewports.

Interactive checks covered editing text with German and Japanese characters, undo, line endings, empty and long lines, exact binary save after hex insertion and undo, pane switching, forward and backward replacement, search cancellation, help, settings across two launches, running a bundled macro and exporting PDF.

**Limits of the comparison.** Transient status text and the F2 label during modal search depend on when background results arrive. One N150 comparison differed in 75 terminal cells while the list was open. Replays of the original also exhibited both states. The repeated comparisons after dismissal matched. One M1 capture differed while a warning was being replaced. The completed replacement messages and saved files matched. Runtime counters can reflect fewer hash lookups. The checks do not prove equivalence across all inputs, terminal states, external integrations or thread schedules.
