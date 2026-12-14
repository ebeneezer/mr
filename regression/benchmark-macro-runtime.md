# Phase 15 — Macro execution, modeless timers and diagnostics

The reference revisions are `astra-63-test` (80aa105) and phase 14 (8a7c619). Each host ran all three versions natively. The [raw observations](benchmark-macro-runtime.csv) contain twelve measured triplets per workload and host. One warm-up triplet was excluded. Each of the six execution orders occurs twice. All three versions had to return the same workload-specific control value before recording a row.

## What changed

- The lexer keeps fixed spellings as literals, decodes strings into token storage and allocates overflow storage for long source spans. Local symbol search uses a sorted array with the original declaration indices.
- VM stores transfer owned stack values to the destination. Restored variables and array elements avoid redundant copies. The published value still reaches the session or closure store. Normal runners skip unrequested instruction tracing in nested macros, leaving room for diagnostics. Explicit trace requests and debugger operation remain available.
- Session snapshots reserve space and move individual records. Numeric history eviction finds the minimum for one expired entry and orders only the removal prefix for bulk eviction.
- Retired workers are collected by stable compaction. Per-lane state is inspected under its original lock. Joining remains outside the worker lock. Package creation, CPU selection, ordering and adoption are unchanged.
- A close request now arms one TVision one-shot per modeless window. An ordinary posted close command can reach only the focused window and a later post can overwrite it. The new callback resolves the live owner before closing. Manual close cancels pending delivery. User timers still belong to the runtime scheduler.
- Load, compile and execution diagnostics go to MR's log. A missing close target returns zero and error level 1001 without opening a dialog. The original also sent some file-profile, key binding and modeless callback failures to the message line. Automatic reporting for these paths now uses the log only. An explicit `MARQUEE_ERROR` still uses the error style on the message line, including deferred playback. Explicit dialogs, confirmations and interactive file management retain their existing roles.

## Timings

Elapsed milliseconds are medians from a monotonic clock. Ratios divide the two medians. The faster count uses paired elapsed times. Peak memory shows median process high-water RSS in KiB, including setup, libraries and teardown up to the measurement point. It does not isolate an allocation cost. Small changes near parity are inconclusive. The tests measure individual operations rather than full editor latency.

### M1

| Workload | Original ms | Phase 14 ms | Phase 15 ms | Original / 15 | 14 / 15 | Faster vs 14 | Peak KiB, 14 → 15 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Compile 41 macro files × 12 | 93.2670 | 53.7216 | 37.0219 | 2.52× | 1.45× | 12/12 | 13864 → 13728 |
| Integer loop × 20,000 | 110.2065 | 84.4022 | 83.1853 | 1.32× | 1.01× | 12/12 | 12904 → 12888 |
| Substring and concatenation × 20,000 | 147.0590 | 107.5375 | 104.5645 | 1.41× | 1.03× | 12/12 | 13072 → 13024 |
| Whole string array assignment × 20,000 | 105.1675 | 79.3845 | 73.8667 | 1.42× | 1.07× | 11/12 | 12976 → 12928 |
| String array element write × 20,000 | 102.4660 | 77.1671 | 75.8637 | 1.35× | 1.02× | 11/12 | 12960 → 12896 |
| Append 1,000 scheduler events | 6.4471 | 6.2233 | 5.4180 | 1.19× | 1.15× | 12/12 | 12936 → 12800 |
| Read 30 scheduled consumers × 120 | 10.4996 | 9.8922 | 9.3789 | 1.12× | 1.05× | 9/12 | 12864 → 12792 |
| Insert and trim × 2,000 | 4.6780 | 4.6134 | 3.2257 | 1.45× | 1.43× | 12/12 | 12800 → 12784 |
| Reap two lists of 16 lanes × 100 | 0.2500 | 0.2476 | 0.2253 | 1.11× | 1.10× | 10/12 | 12816 → 12784 |
| Reap two lists of 1,024 lanes | 1.9644 | 1.9555 | 0.1305 | 15.06× | 14.99× | 12/12 | 13336 → 13360 |
| Run a loaded string macro × 20,000 iterations | 161.2400 | 116.9175 | 106.6380 | 1.51× | 1.10× | 11/12 | 13408 → 13440 |

### N150

| Workload | Original ms | Phase 14 ms | Phase 15 ms | Original / 15 | 14 / 15 | Faster vs 14 | Peak KiB, 14 → 15 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Compile 41 macro files × 12 | 56.9712 | 28.4710 | 22.0861 | 2.58× | 1.29× | 12/12 | 15782 → 15890 |
| Integer loop × 20,000 | 93.2738 | 67.1889 | 66.4702 | 1.40× | 1.01× | 7/12 | 16594 → 16562 |
| Substring and concatenation × 20,000 | 119.3030 | 83.3637 | 80.9437 | 1.47× | 1.03× | 10/12 | 16544 → 16616 |
| Whole string array assignment × 20,000 | 84.7850 | 60.9562 | 57.7574 | 1.47× | 1.06× | 10/12 | 16652 → 16660 |
| String array element write × 20,000 | 86.3375 | 61.0394 | 59.9276 | 1.44× | 1.02× | 9/12 | 16480 → 16540 |
| Append 1,000 scheduler events | 6.0209 | 5.7809 | 5.4227 | 1.11× | 1.07× | 10/12 | 16234 → 16290 |
| Read 30 scheduled consumers × 120 | 9.5320 | 8.6473 | 8.3763 | 1.14× | 1.03× | 12/12 | 16002 → 16030 |
| Insert and trim × 2,000 | 4.2787 | 4.1059 | 3.5084 | 1.22× | 1.17× | 12/12 | 15892 → 15832 |
| Reap two lists of 16 lanes × 100 | 0.1467 | 0.1454 | 0.1322 | 1.11× | 1.10× | 10/12 | 15338 → 15308 |
| Reap two lists of 1,024 lanes | 0.7231 | 0.7275 | 0.2480 | 2.92× | 2.93× | 12/12 | 17112 → 17108 |
| Run a loaded string macro × 20,000 iterations | 136.1080 | 95.4518 | 90.2232 | 1.51× | 1.06× | 11/12 | 17366 → 17400 |

## Measurement boundaries

- Compiler input consists of the same 41 files under `mrmac/macros`, sorted by path, read before timing. Each pass compiles and frees every result. The control sums emitted byte counts.
- The four VM loops use precompiled bytecode, one fresh VM and 20,000 iterations without instruction tracing. The integer loop accumulates the counter. String operations take 122 bytes from a 190-byte string and append five. The array copy assigns three 75-byte strings. Element writes store a 158-byte string at index two. Controls combine counters, numeric values and string lengths.
- The loaded macro case includes invocation by name and execution of 20,000 substring and concatenation iterations on a 140-byte input. Loading and compilation precede timing. A global integer records the final count. A separate call requested the complete bounded diagnostic trace.
- Scheduler cases append 1,000 events with the normal 64-entry cap, read 30 consumers 120 times, or perform 2,000 insertions into a 64-entry numeric history. The tests check retained IDs, intervals, bulk trimming, trimming to zero and preservation of an unrelated nonnumeric key.
- Worker cases construct two lists outside the timed interval, with three of every four entries retired. They time collection and destruction, checking the exact order of the survivors. The small case sums 100 sweeps. The large case is a synthetic stress test of bookkeeping. Neither measures thread launch, actual thread joins or editor throughput. Timer and staged execution tests separately exercise live workers.

## Verification

- Compared bytecode, source maps, unit metadata and diagnostics for the 41 files and 39 additional compiler inputs, including long spans, the string limit, heredocs, duplicate names and case. Checked original declaration indices and the 200-symbol boundary. The three versions also produced identical debug and VM traces, including malformed bytecode and error cases.
- Ran the shipped analog clock closure at one second alongside a 250 ms modeless timer in an isolated terminal. Checked changing clock faces after closing the other window, owner removal, repeated close, reopening with the same IDs and closing both windows from a single macro. A runtime error after a 100-iteration loop, invalid source, missing file, unresolved name and nested load failures were logged without an error popup. The explicit timer error was visible on the message line.
- In separate staged runs on 260,000 and 420,000 XML entries, verified all 55 deferred messages in order on acceptance and none on version conflict. Repeated with error marquees. Checked saved bytes and the other window.
- On both hosts the reference and candidate agreed across 88 editor frames and 39 minimap views, including LF, CRLF and mixed endings. The large-file navigation check, 24 column-block scenarios, cursor probe and MRMac v1 suite passed. These comparisons cover specific scenarios and do not establish equivalence of the entire application.

## Reproducing the window regression

Run [TimerCloseProbe.mrmac](TimerCloseProbe.mrmac) in a fresh test profile, leaving the editor open for several seconds. Check MR's log. The probe deliberately divides by zero in a nested macro after the ordinary instruction trace would have filled. Expect one diagnostic. The two pending requests return `1,1`. A later request returns `0,1001`. The two pulse samples must be equal and positive. Both modeless windows disappear. Only the deliberately requested error marquee should appear on the message line.

The phase 14 close-only control returned `1,0` on the later request and counted 12 then 20 pulses on each host. The phase 15 close-only control counted 4 then 4. The final native regression including the late runtime error also produced stable counts (5 then 5 on each host in the final runs). Exact tick counts depend on scheduling. Stability after closure is the criterion.

## Build and sampling notes

- M1 native build and suite passed. The linker warned about libraries built for macOS 26 with a deployment target of 15 (12 warnings for the editor and 24 for the suite). Auxiliary test links also reported a duplicate TVision archive. An initial incremental link used a stale object. The Makefile now lists the missing edit-window header dependency.
- N150 native CachyOS build and suite passed. PulseAudio refused the build notification in the headless session. The unused compiler diagnostic line variable identified in the first build was removed.
- Initial M1 terminal sampling showed one unequal frame after Undo, a delayed first timer image during compilation and a two-row column selection at the 105 ms Undo sample. The isolated repetitions passed, including the full column suite and the backward CRLF case individually. The early samples do not establish the cause or a worst-case response time.
- The targeted N150 AddressSanitizer and UndefinedBehaviorSanitizer checks passed. A mixed M1 build with partial instrumentation reported a libc++ vector container overflow during nested trace insertion. With all 247 MR translation units instrumented together, the 257-line and 773-line traces matched native output byte for byte. The compiler comparison, VM operations, scheduler, worker cleanup, close probe and two-timer scenario all passed without that report. This check did not cover leaks or instrument third-party libraries. The mixed-build report alone does not identify a production defect.
- The isolated M1 sanitizer build also warned about an unused helper in MRLibraryReference.cpp. The first test link omitted the version object's build epoch and stopped at the settings version prompt. Restoring the normal per-object definition resolved that issue. The unoptimized instrumented UI missed the last observation within the native observation window. Tripling only the test action and sampling intervals allowed the owner counts and seven distinct post-close clock images to be checked. Both application timer intervals stayed unchanged. No instrumented timings enter the table.
