# Phase 26 — Macro screen updates and modeless windows

## Time to terminal output

The foreground [DrawProbe macro](DrawProbe.mrmac) opens a box and updates a progress line in place. The table measures elapsed milliseconds from process launch until the pseudo-terminal reader receives the final `DONEQXZ` marker. This includes startup, opening the document, compilation, execution and terminal output. Physical display latency is outside the measurement.

| Host | Progress writes | Original ms | Phase 25 ms | Phase 26 ms | Original / 26 | 25 / 26 | Faster than 25 |
|---|---:|---:|---:|---:|---:|---:|---:|
| M1 | 240 | 135.193 | 119.976 | 100.745 | 1.34× | 1.19× | 11/12 |
| M1 | 2400 | 445.070 | 366.192 | 172.919 | 2.57× | 2.12× | 12/12 |
| N150 | 240 | 81.538 | 52.675 | 50.640 | 1.61× | 1.04× | 7/12 |
| N150 | 2400 | 261.467 | 180.777 | 147.581 | 1.77× | 1.22× | 12/12 |

At 2,400 writes phase 26 finished ahead of both references in all 24 comparisons across the two hosts. At 240 writes the N150 beat phase 25 in only seven of twelve rounds. On M1 one short run took 204.815 ms. All measured rounds are included.

For reproduction, start MR with an isolated home, a 120×40 terminal, an LF XML file with 80 items, folding on the left and a four-column minimap on the right. Use `--run-macro` with the probe file and change the loop bound to 240 for the shorter case. The runner decoded the output and checked both markers and the final progress value. This startup route uses foreground execution. Separate staged runs exercise the deferred queue.

[Terminal samples](benchmark-macro-screen-pty.csv) also contain `begin_done_ms` from the first read containing `BEGINQXZ` to the read containing `DONEQXZ`. Both markers can arrive in the same read. A zero denotes coalesced output. Only the launch-to-output interval is used above.

## Internal operations

The desktop keeps the character, attribute and known-cell strings from the central store as a short-lived snapshot. Resizing copies retained rows into the expanded planes. Overlay grids still use interleaved three-byte cells. The encoder sizes its output once and the decoder reads box payloads in place. After initial state creation, entering and leaving a batch updates the depth and pending flush without rebuilding the whole grid. The outermost exit handles the deferred flush. Explicit message-line refresh still has its own immediate path.

Modeless field reads use one owned lookup. Readers obtain the section length once per traversal and reserve canvas command storage within the 2,048-command limit. No additional persistent store or worker queue is involved.

[Internal samples](benchmark-macro-screen.csv) measure the timed loops below in milliseconds, excluding process launch, fixture setup and physical screen output. The batch rows isolate bookkeeping with no commands or pending flush. Their ratios do not predict the speedup of a macro.

| Host | Operation | n | Original ms | Phase 25 ms | Phase 26 ms | Original / 26 | 25 / 26 | Faster than 25 |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| M1 | batch | 0 | 3.087 | 2.015 | 0.296 | 10.44× | 6.81× | 12/12 |
| M1 | batch | 120 | 92.761 | 90.808 | 0.279 | 332.62× | 325.62× | 12/12 |
| M1 | batch | 240 | 391.259 | 383.306 | 0.278 | 1408.78× | 1380.15× | 12/12 |
| M1 | grid | 120 | 30.666 | 30.047 | 3.294 | 9.31× | 9.12× | 12/12 |
| M1 | grid | 240 | 129.549 | 126.971 | 10.548 | 12.28× | 12.04× | 12/12 |
| M1 | load | 120 | 6.697 | 6.602 | 0.671 | 9.98× | 9.84× | 12/12 |
| M1 | load | 240 | 27.352 | 27.118 | 1.401 | 19.52× | 19.36× | 12/12 |
| M1 | desktop | 120 | 18.111 | 17.926 | 1.492 | 12.14× | 12.02× | 12/12 |
| M1 | desktop | 240 | 71.883 | 71.652 | 5.832 | 12.32× | 12.29× | 12/12 |
| M1 | scene | 64 | 17.100 | 16.455 | 8.022 | 2.13× | 2.05× | 12/12 |
| M1 | scene | 2048 | 19.126 | 17.056 | 9.073 | 2.11× | 1.88× | 12/12 |
| M1 | dialog | 16 | 11.492 | 10.537 | 5.284 | 2.17× | 1.99× | 12/12 |
| N150 | batch | 0 | 2.872 | 1.856 | 0.298 | 9.64× | 6.23× | 12/12 |
| N150 | batch | 120 | 33.717 | 32.200 | 0.253 | 133.39× | 127.39× | 12/12 |
| N150 | batch | 240 | 129.809 | 126.461 | 0.245 | 529.75× | 516.08× | 12/12 |
| N150 | grid | 120 | 11.266 | 10.792 | 5.842 | 1.93× | 1.85× | 12/12 |
| N150 | grid | 240 | 43.023 | 41.448 | 20.862 | 2.06× | 1.99× | 12/12 |
| N150 | load | 120 | 3.092 | 3.142 | 0.698 | 4.43× | 4.50× | 12/12 |
| N150 | load | 240 | 11.087 | 11.502 | 2.890 | 3.84× | 3.98× | 12/12 |
| N150 | desktop | 120 | 13.057 | 13.052 | 1.515 | 8.62× | 8.61× | 12/12 |
| N150 | desktop | 240 | 50.070 | 52.151 | 5.462 | 9.17× | 9.55× | 12/12 |
| N150 | scene | 64 | 13.601 | 13.055 | 7.017 | 1.94× | 1.86× | 12/12 |
| N150 | scene | 2048 | 19.361 | 18.220 | 9.174 | 2.11× | 1.99× | 12/12 |
| N150 | dialog | 16 | 10.351 | 9.651 | 5.545 | 1.87× | 1.74× | 12/12 |

- `batch` runs 240 begin/end pairs. Zero starts with no grid. Positive widths use a 120×40 or 240×80 grid and two saved boxes.
- `grid` reads that grid with both boxes, changes a cell and stores it 160 times.
- `load` reads a desktop snapshot 600 times at the given width. `desktop` also changes one cell per iteration and writes the snapshot back.
- `scene` reads a committed modeless canvas with `n` commands 128 or four times, covering 8,192 commands per case. The check includes command fields and text lengths. A 2,049th command was rejected.
- `dialog` reads a dialog with 16 labels, 16 displays and 16 buttons 256 times.

## Method and limits

Original is `astra-63-test` (`80aa105`), phase 25 is `9fdfc4a` and `phase26` denotes the code accompanying this report. Both hosts ran native optimized Clang builds. Each case excludes one warm-up triplet and runs all six orders twice with a new process for each sample. Tables use medians of 12 measurements per revision. Ratios divide unrounded medians. The last column compares elapsed times within the same round. The 288 internal triplets and 48 terminal triplets are separate workloads.

Each internal case returned the same check value across revisions and hosts. The raw `rss_kib` column records peak process RSS including setup. It is not the memory needed by an individual operation. The component timings and terminal results cannot be added together.

## Verification on M1 and N150

- Desktop state, invalid plane lengths, attributes, repeated writes and clears, 1,000 binary cell and snapshot inputs, typed fallback conversions, zero to three saved boxes and eight nesting levels produced identical output across all three builds (2,390,731 bytes per build). An extra unmatched exit kept the depth at zero.
- A second test varied the reported desktop dimensions, including zero, and checked clipping, growth, shrinkage, blits, extreme coordinates and clear. The 1,800 resulting snapshots per host matched the original byte for byte (12,634,641 bytes). Live terminal resizing was checked separately.
- Eighteen dialog, tree/table and canvas views per host matched phase 25, including attributes, keyboard navigation and resizing. The canvas demo's animation timer was disabled for still comparisons. The analog clock and a second timer ran independently in a live test. Closing the other window left the clock running. A repeated close and automatic VM errors stayed in the log.
- The [staged probe](DeferredPlaybackProbe.mrmac) delivered all 1,536 messages in order, with the delay at command 48. Conflicting edits produced no playback. Each of the two smaller document workloads delivered 55 ordered messages on acceptance and none on conflict. Foreground resume, cancellation and forbidden runtime `MRSETUP` passed.
- Six consecutive queue entries contained 203 message commands including intentional repeats. An initial M1 run rendered 199 instead of the expected 198. The initial run had no epoch trace. A controlled replay logged every index once and rendered 198. Forcing an additional screen change between equal commands reproduced 199 on both hosts. Each extra render followed an invalidation in the traced runs.
- The mixed playback test covered color, clear, redraw, box, text, delay, resize and box removal. The selected attribute survived clear. A nested probe initially counted the explicit `MARQUEE` refresh as a batch flush. Counting the two separately verified exactly one deferred flush on outer exit for each pending batch, none at inner exit and one immediate message refresh.
- Seven fold views and 39 minimap views per host matched phase 25. Large-file jumps, UTF-8 word navigation, double-click selection, save and backup, the cursor probe and the MRMac v1 suite passed.
- Both native builds and the six-object incremental dependency check passed. M1 emitted 12 deployment warnings per native link for macOS 26 libraries against target 15. The clean build also warned about the existing unused `cleanHeaderComment`. Temporary instrumented links warned about a duplicate TVision library. N150 had no compiler or linker warnings. Its headless PulseAudio build signal could not connect.
- ASan and UBSan passed the state fixtures and selected component runs with leak detection disabled. M1 used 247 instrumented MR objects. The first instrumented terminal run exceeded the five-second harness deadline. With a longer deadline the same binary completed all 2,400 writes and exited cleanly. Sanitized runs are excluded from timing tables. N150 instrumented the five changed implementation units plus runtime state, K/V and hash code. These checks cover the named scenarios only.
