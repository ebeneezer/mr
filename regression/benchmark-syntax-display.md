# Phase 14 — Syntax, folding, outline and display

## Scope

- Merge only adjacent or overlapping syntax coverage intervals. Reuse the map insertion position within a confirmed syntax packet. The document, language, version and state checks still control adoption.
- Keep fold history in a bounded queue while scanning and publish the same ordered history at packet boundaries. Build masked text only for lines that need masking. Walk disjoint explicit folds once for inverse navigation. Document-level projections use their existing path.
- Deduplicate outline keys within each sorted start line. Reuse byte positions within exact line-index intervals for single-piece snapshots. Keep the snapshot lookup for incomplete indexes, fragmented text and out-of-range lines.
- Read exact minimap packets sequentially. Preserve the provisional viewport anchor for early jumps. Compress adjacent printable ASCII cells into a dot interval and stop at the viewport edge. Tabs and UTF-8 retain their configured display widths.
- Reuse the next-line position during drawing. Borrow contiguous text only inside the current call, retain assembled lines for fragmented text and use TVision's single-cell operation for printable ASCII. Format line numbers with integer conversion.

## Fold header lifetime

Five language paths passed a temporary string from `substr` into a trimming function that returned a view. The subsequent header classification could read expired storage. The same expressions are present at `astra-63-test`. AddressSanitizer reproduced a stack-use-after-scope in C# on both hosts. Slicing a view of the owned uppercase line keeps the input alive through classification. Five long-header cases in `MRFoldSelectionProbe.cpp` cover C#, Swift, Rust, Go and Kotlin across chunk sizes.

The N150 cumulative comparison first differed in the Rust profile after the lifetime repair. An independent phase 13 control with only the five lifetime corrections produced the same digests as phase 14 on both hosts. Timing uses unmodified phase 13.

## Measurements

The [raw trials](benchmark-syntax-display.csv) contain two series. Each has 13 workloads per host, one discarded warm-up triplet per workload and 12 retained triplets. Each permutation of original, phase 13 and candidate runs twice. The tables use the final series. Ratios divide the respective baseline median by the phase 14 median.

The original uses sources from `astra-63-test` (80aa105), phase 13 uses `821893f`. Temporary C++ drivers link each host's own editor objects using the project Makefile flags, C++20 and native Clang at -O3. Each process times only the indicated operation with a steady clock. Process startup, fixture construction, file reads and terminal I/O are outside the measured region. Each host runs the timing loop separately from builds and UI checks. Peak RSS is the whole process high-water mark in KiB including fixtures. Control values are operation digests, with separate byte comparisons for drawing.

These timings measure individual operations. They cannot be added to estimate time to first paint or attributed entirely to phase 14 when comparing to the original.

### Apple M1, macOS, Apple Clang 21

| Operation | Units | Original ms | Phase 13 ms | Phase 14 ms | vs original | vs phase 13 | Faster than phase 13 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Small outline | 5 | 0.03358 | 0.03175 | 0.03112 | 1.08× | 1.02× | 8/12 |
| Dense outline | 2,048 | 231.80500 | 181.59100 | 2.44104 | 94.96× | 74.39× | 12/12 |
| Outline training text | 2,048 | 6.96256 | 6.96700 | 4.66796 | 1.49× | 1.49× | 12/12 |
| C++ fold scan | 16,384 | 39.00335 | 28.69115 | 26.78710 | 1.46× | 1.07× | 12/12 |
| XML fold scan | 16,384 | 5.43240 | 5.41385 | 3.69158 | 1.47× | 1.47× | 12/12 |
| Visible to document row | 2,450 | 40.05180 | 40.04555 | 1.49065 | 26.87× | 26.86× | 12/12 |
| Adjacent syntax ranges | 65,536 | 6.75085 | 6.78240 | 0.43746 | 15.43× | 15.50× | 12/12 |
| Gapped syntax ranges | 1,024 | 2.80623 | 2.81258 | 0.03223 | 87.07× | 87.27× | 12/12 |
| Minimap, code | 4,096 | 2.68431 | 2.69094 | 0.65413 | 4.10× | 4.11× | 12/12 |
| Minimap, long lines | 4,096 | 91.25495 | 91.27585 | 0.72465 | 125.93× | 125.96× | 12/12 |
| Draw code lines | 4,096 | 1156.62000 | 14.15645 | 9.25352 | 124.99× | 1.53× | 12/12 |
| Draw long lines | 4,096 | 37.24610 | 12.62475 | 6.29575 | 5.92× | 2.01× | 12/12 |
| Draw line numbers | 32,768 | 5.05548 | 5.07658 | 1.76944 | 2.86× | 2.87× | 12/12 |

Median process peak RSS differences against phase 13 ranged from -160 to +112 KiB across workloads.

### Intel N150, CachyOS, Clang 23

| Operation | Units | Original ms | Phase 13 ms | Phase 14 ms | vs original | vs phase 13 | Faster than phase 13 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Small outline | 5 | 0.02531 | 0.02457 | 0.02215 | 1.14× | 1.11× | 7/12 |
| Dense outline | 2,048 | 102.78950 | 100.00640 | 1.89524 | 54.24× | 52.77× | 12/12 |
| Outline training text | 2,048 | 6.20491 | 6.30852 | 3.54674 | 1.75× | 1.78× | 12/12 |
| C++ fold scan | 16,384 | 33.35785 | 24.89625 | 21.90935 | 1.52× | 1.14× | 12/12 |
| XML fold scan | 16,384 | 7.09448 | 7.19234 | 4.39227 | 1.62× | 1.64× | 12/12 |
| Visible to document row | 2,450 | 40.99855 | 40.61095 | 1.23326 | 33.24× | 32.93× | 12/12 |
| Adjacent syntax ranges | 65,536 | 2.33777 | 2.29146 | 0.44929 | 5.20× | 5.10× | 12/12 |
| Gapped syntax ranges | 1,024 | 6.23690 | 6.26062 | 0.02593 | 240.57× | 241.49× | 12/12 |
| Minimap, code | 4,096 | 2.98195 | 2.96340 | 0.77276 | 3.86× | 3.83× | 12/12 |
| Minimap, long lines | 4,096 | 126.24400 | 125.91700 | 0.73045 | 172.83× | 172.38× | 12/12 |
| Draw code lines | 4,096 | 1302.65500 | 13.83465 | 9.47210 | 137.53× | 1.46× | 12/12 |
| Draw long lines | 4,096 | 13.11425 | 12.27175 | 7.04469 | 1.86× | 1.74× | 12/12 |
| Draw line numbers | 32,768 | 3.70512 | 3.71818 | 1.91705 | 1.93× | 1.94× | 12/12 |

Median process peak RSS differences against phase 13 ranged from -122 to +162 KiB across workloads.

## Workloads and limits

- **Outline** builds a structure snapshot from five or 2,048 four-line C++ functions with a complete index, mixed CRLF, LF and CR, and no final break. Fold spans and line texts already exist. Training emits structure and function sections from the dense input. Sparse, partial or edited documents can benefit much less.
- **Folding** scans 16,384 C++ or XML lines in a single call including finalization. Inverse navigation resolves 2,450 visible indices in 4,096 lines with 1,024 explicit outer folds, each with one nested fold. The navigation fixture includes clamped requests beyond the last visible line.
- **Syntax coverage** adds a 32-line interval and checks it on each iteration. The contiguous case grows one range. The gap stress case leaves 32 lines between intervals. This isolates cache bookkeeping and excludes tokenization.
- **Minimap** measures the dot mask loop on 4,096 preloaded ASCII code lines or 4,096 lines of 4,096 printable bytes, 24 dot columns and a 120-cell viewport. The latter concentrates work outside the viewport. It is a stress test. Neither case measures packet queueing or on-screen readiness.
- **Drawing** formats 4,096 rows into a TVision buffer, cycling through 1,024 CRLF rows with a 76-cell viewport and a precomputed C++ token sequence. The long-line case uses 4,096 bytes per row. The gutter case draws 32,768 seven-column numbers with alternating zero and space padding. The original also predates phase 1 color lookup changes.
- **Preliminary series** retains the measurements before the printable ASCII drawing change. On the M1 all 12 ordinary code drawing trials were slower than phase 13 (14.45705 vs 14.12190 ms at the median). The final series repeats all workloads with the single-cell path. Small samples and timings below a tenth of a millisecond are noise-sensitive.

## Validation

Checks per host on native M1 and N150 builds included the following.

- Compared fold spans, branches, state across chunks, outline trees, offsets and training text on all 24 language profiles with the lifetime-only control. Inputs included an exact index, a partial request, cancellation, duplicate spans, nested levels, fragmented text, UTF-8 and mixed line endings.
- Compared 80,000 syntax-cache operations, including out-of-order inserts, invalidations and ownership changes. Checked 354,984 syntax line results against the snapshot text path, including token runs and outgoing state.
- Compared 25,000 projected minimap masks against the original loop within the displayed columns. Inputs included tabs, combining marks, wide characters, control bytes, malformed UTF-8 and varying viewport widths. Compared 4,096 gutter cases and 1,800 rendered rows, including search hits, edits, debugger overlays and column marks.
- Ran the cursor probe, the MRMac v1 suite and 39 fold scenarios at every chunk size. AddressSanitizer and UndefinedBehaviorSanitizer covered the affected code and supporting syntax and document routines. The initial M1 run mixed instrumented and ordinary libc++ token-vector operations. Rebuilding the token producers and consumers together cleared that container diagnostic with the checks enabled. Leak detection was disabled for these runs.
- Compared 88 terminal states plus saved bytes for eight editing workflows, 39 XML minimap states and seven mouse fold states with phase 13. Checked 24 keyboard and mouse column-block cases and early and late jumps in the 1,000,000,000-byte enwik9 file. Exercised fold, reopen, edit and undo with long headers in each of the five affected languages, including the local M1 review binary.
- With two XML windows, each of two successful background sessions produced 55 ordered messages. Both conflicting sessions discarded their results and produced no messages. Checked the saved document bytes in both windows.

### M1 terminal sampling

During concurrent checks one 105 ms snapshot after Enter in column overwrite mode still showed one marked row. With a second observation and no further input, the same one-row intermediate image changed to the expected two rows. All six paired overwrite repeats per build reached the expected mark and saved bytes. A separate local run also sampled the previous mark after Undo with space retention. All 24 cases passed on a repeat with the original sampling interval. The local review executable also passed all 24 with an additional 220 ms observation after typing, Enter and each Undo. Both repeats yielded identical saved-file digests. The exact cause of the occasional late frame remains open. These checks do not establish a 105 ms response bound.

### Build diagnostics

The M1 native link reported 12 existing macOS 26 library versus deployment target 15 warnings. The macro suite repeated them across two links. The separate session probe also reported a duplicate TVision library. The CachyOS native build and suite had no compiler or linker warnings. The remote PulseAudio build signal could not connect. The original comparison build additionally warned about an unused header-comment helper on M1 and an unused last-error line variable on N150.

The comparisons cover these workflows and fixtures only. Whole-editor equivalence and interactive latency for arbitrary documents remain unverified.
