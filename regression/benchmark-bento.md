# Phase 17 — Debugger, compiler diagnostics, file comparison and hex panes

The [raw measurements](benchmark-bento.csv) compare `astra-63-test` (`80aa105`), phase 16 (`7058f79`) and phase 17. All 216 measured triples returned matching controls on the same machine. The phase 17 operation finished sooner than both earlier builds in all 216 triples. These timings cover specific in-process operations. They exclude debugger startup, terminal painting, disk I/O and user input.

## External debugger

The [technical manual](../documentation/manuals/mr-technical-manual.tex#L1877) identifies a qualification gap on Apple Silicon. A breakpoint condition combining GDB’s `$_thread` with a local expression must stop on the intended hit in the correct frame. MR uses GDB/MI3 on both platforms. The [user manual](../documentation/manuals/mr-users-manual.tex#L918) describes the disabled assertion controls on Apple Silicon. The platform restriction remains in effect.

- **Thread selection in MR** — A valid stop or explicit source thread takes precedence. If the ID is missing or absent from the live list, MR now uses the live `current-thread-id` from `-thread-info`. The first row is the last fallback. Variables and Watches still support separate selections. Existing generation checks run before adoption.
- **MI replay** — A temporary MI responder sent four `*stopped,reason="breakpoint-hit"` records without `thread-id`. Each `-thread-info` response listed IDs 1 and 7 in that order, with current IDs 1, 7, 7 and 1. The [session probe](MRNativeGdbProbe.cpp) reported 1, 1, 1, 1 with the phase 16 session and 1, 7, 7, 1 with the fix on both hosts. Ten individual cases also included invalid and stale IDs, a conflicting live selection, reverse order, a single thread, no current ID and an empty list.
- **Native Linux GDB 18.1** — The [qualification driver](native-gdb-assertions.py) passed direct execution, unconditional stops (1, 2, 2, 1), the mixed condition (only call 3, thread 2, input 48), stepping and worker shutdown for C and C++.
- **Open issue on M1** — The experimental Darwin GDB 18.0.50.20251024-git built from the repository probe sources accepted the source breakpoint. It produced a BFD Mach-O warning and failed to reach the first stop in C and C++. Both fixtures ran directly. The phase 16 C control also timed out. A standalone GDB run outside MR remained in `darwin_wait` for 65 seconds. No stop arrived to test the selection fix in that session. The separate [LLDB-DAP experiment](apple-dap-assertions.py) stopped at call 3 in C and C++. It uses a different backend and does not qualify GDB conditions. Other languages were outside this run.

## Measurement method

Each host used temporary native drivers and one process per build per trial. Each row has one excluded warm-up triple and twelve recorded triples covering all six orders twice. The table reports median milliseconds and ratios of unrounded medians. Controls hash the projected results after timing. Peak RSS is measured in KiB for the whole process through verification, including fixture setup. The machine descriptions are in the [initial report](benchmark-editor.md).

### Apple M1, macOS

| Operation | Original ms | Phase 16 ms | Phase 17 ms | Original / 17 | 16 / 17 |
|---|---:|---:|---:|---:|---:|
| 160 source breakpoints | 536.33250 | 89.04740 | 18.15145 | 29.55× | 4.91× |
| 4,096 MRMac variables | 14.83600 | 14.83425 | 1.23015 | 12.06× | 12.06× |
| 3,600 compiler warnings | 1722.47500 | 51.55830 | 3.48935 | 493.64× | 14.78× |
| Acquire both diff inputs | 7.72243 | 7.13214 | 6.07548 | 1.27× | 1.17× |
| Align both read-only panes | 3.35038 | 3.32829 | 2.35893 | 1.42× | 1.41× |
| Hex, fragmented ×3 | 16.89195 | 16.64645 | 0.03213 | 525.82× | 518.18× |
| Strings, fragmented ×3 | 193.87450 | 71.05155 | 0.06394 | 3032.27× | 1111.27× |
| Inspector, fragmented ×3 | 0.96792 | 0.97573 | 0.03398 | 28.49× | 28.72× |
| Hex, contiguous ×96 | 5.61827 | 0.91427 | 0.40590 | 13.84× | 2.25× |

### Intel N150, CachyOS

| Operation | Original ms | Phase 16 ms | Phase 17 ms | Original / 17 | 16 / 17 |
|---|---:|---:|---:|---:|---:|
| 160 source breakpoints | 119.63150 | 94.69095 | 39.53815 | 3.03× | 2.39× |
| 4,096 MRMac variables | 22.78905 | 22.78860 | 2.56724 | 8.88× | 8.88× |
| 3,600 compiler warnings | 171.90450 | 104.86750 | 5.34675 | 32.15× | 19.61× |
| Acquire both diff inputs | 16.44215 | 15.75085 | 12.65915 | 1.30× | 1.24× |
| Align both read-only panes | 7.09086 | 7.16678 | 4.19008 | 1.69× | 1.71× |
| Hex, fragmented ×3 | 18.79355 | 18.53780 | 0.04125 | 455.62× | 449.42× |
| Strings, fragmented ×3 | 213.13450 | 77.95740 | 0.08290 | 2570.91× | 940.35× |
| Inspector, fragmented ×3 | 1.12309 | 1.09303 | 0.06975 | 16.10× | 15.67× |
| Hex, contiguous ×96 | 6.17249 | 1.20139 | 0.58951 | 10.47× | 2.04× |

## Workloads and limits

- **Breakpoints** — 160 line requests in 96,000 numbered lines with alternating LF and CRLF. Every fifth request carries an assertion marker. The projection traverses the source in line order, retains LF semantics and borrows the source buffer during the scan. Timing covers creation of editor markers. It excludes GDB communication.
- **Variables** — Refresh 4,096 shuffled MRMac entries across four scopes with arrays and hash keys. Every fifth value changes. A temporary ordered index of previous paths preserves the first match for duplicates. The pane keeps its display order. GDB Variables and Watches reuse previous row expressions during one refresh and read optional fields with a single lookup. The MRMac timing covers only the MRMac pane.
- **Diagnostics** — Map 3,600 warnings at column five from 18,000 mixed-ending log records to 18,000 UTF-8 source lines with tabs. The log contains 120 same-byte replacements. The parser reads LF records across pieces. Nearby forward references advance from the preceding source line. Other lookups use the snapshot index. The original M1 time in this row includes the cost of the original line lookup for each warning.
- **Compare** — Two 96,000-line documents with alternating LF and CRLF and 120 single-byte replacements per document. The right side has edits at intervals of 400,017 bytes. Acquisition splits pieces into owned rows and leaves the final row open across adjacent pieces. The display timer sums the two read-only projections, with space reserved for aligned rows and gaps. Myers computation is outside both timers. An initial design counted LF before splitting and was slower on both hosts. The final version uses one pass.
- **Hex** — Mixed ASCII and UTF-8, at least 64 KiB. The fragmented cases make 768 same-byte replacements before timing three projections. Each projection has its own piece cursor, reused for neighboring bytes and UTF-8 lookaround. Numeric and string views use 32 rows, capacity 44, record length 64, first record 850 and first column 9. The inspector reads offset 55,123. Large ratios here reflect repeated lookups deep in a fragmented piece table. The contiguous control uses 96 numeric projections. Batch sizes differ between the two layouts.

Median peak RSS during acquisition fell from 86,912 to 74,864 KiB on the M1 and from 85,982 to 74,236 KiB on the N150 relative to phase 16. The read-only display processes peaked at 80,944 and 81,736 KiB respectively, including acquisition and diff. Smaller increases occurred in some other cases. The largest median increase from phase 16 was 52 KiB in the N150 fragmented hex test.

## Verification on each host

- The 750 combined cases matched both earlier builds for diff inputs, hunks, change groups, editable and aligned projections, minimap slices, diagnostics, breakpoint ranges and hex pane contents. The first 120 included reordered MRMac values, duplicate paths and refresh from the displayed list. Pre-cancelled diff and hex requests returned no payload.
- An additional 9,216 diagnostic positions matched phase 16 across adjacent, reversed, scattered and out-of-range line references. Another 3,000 fragmented byte strings matched an independent LF splitter, including CRLF boundaries, embedded NUL, final CR and empty input.
- 144 GDB Variables and Watches updates matched phase 16 for row identities, values, format strings, positions, changed ranges and pane text, including byte arrays, thread changes and resizing.
- All six hex panes matched the original projection output across 55 inputs and 24 layouts per role. The 16 terminal views matched phase 16 through Tab, Shift-Tab, numeric entry, Enter, save, undo and navigation. Saving the inserted byte produced 163,841 bytes. Undo and save restored the exact 163,840 input bytes. A separate binary save check covered insertion, overwrite, endian changes and workspace restoration.
- 39 minimap views matched phase 16 across LF, CRLF and mixed endings. The gigabyte file passed early and repeated end jumps and a return to the start. Successful staged macros delivered 55 messages in order. Conflicts delivered none. The analog clock continued after the other timer window closed. A duplicate close was logged.
- The combined cases passed ASan and UBSan with instrumented MR objects and leak detection disabled. Both native builds, the cursor probe and MRMac v1 suite passed. The M1 linker reported 12 deployment-target warnings in the build and 24 in the suite from libraries built for macOS 26 against a 15.0 target. CachyOS emitted no compiler warnings. The build sound could not connect to PulseAudio. The separate Darwin GDB failure remains open.
