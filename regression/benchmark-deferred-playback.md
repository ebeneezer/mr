# Phase 25 — Deferred macro playback, timers and VM string operations

## Long output queues

A staged edit could commit while its messages never reached the screen. Each pump rebuilt every command from `DEFERREDUI` before checking its 2 ms deadline. A sufficiently long queue exhausted the budget before the first command. The next pump repeated the same work.

The queue stays in the central VM store. Each snapshot starts at `nextIndex` and reads up to the unused part of the 48-command budget, stopping at the first `DELAY`. A sleeping entry supplies its deadline without reloading the screen or command payload. Enqueue writes directly from the supplied commands. The UI thread still checks the live screen epoch, opens and closes each batch, and saves only actual progress. The budget remains cooperative. A slow render or checkpoint can take longer than 2 ms.

### Reproduction

Open a disposable document in an editor window and run [DeferredPlaybackProbe.mrmac](DeferredPlaybackProbe.mrmac) through normal macro playback. The startup `--run-macro` route forces foreground execution and does not exercise this queue. Expect one insertion of `STAGED` and a final `Playback 1536` message. The probe requests a 150 ms delay at command 48. Consecutive messages share the message line, so a screen capture cannot count them individually.

On both hosts the original (`astra-63-test`, `80aa105`) committed the edit and delivered zero messages during the roughly four-second observation window. Phase 25 delivered all 1,536 once and in order. Phase 24 (`70aa9dc`) also stalled in a separate 1,536-message run without the delay. There is no completion-time ratio for a stalled run.

In a separate instrumented terminal run with two windows, the interval from first batch start to last batch end was 538 ms on M1 and 542 ms on N150, including the delay and tracing. These are single observations. They exclude compilation, worker execution, queue insertion and terminal display latency. No batch exceeded 48 commands. A conflicting edit rejected the staged result and produced zero messages.

## Native measurements

The [raw observations](benchmark-deferred-playback.csv) contain 264 primary triplets and 132 additional N150 triplets. For each case, one warm-up triplet was discarded and each of the six revision orders ran twice. Each sample used a new process and a steady clock. The tables report median elapsed milliseconds and ratios of medians. The last column counts paired wins against phase 24. Each triplet had to agree on its control value.

### Apple M1

| Operation | Original ms | Phase 24 ms | Phase 25 ms | Original / 25 | 24 / 25 | Faster vs 24 |
|---|---:|---:|---:|---:|---:|---:|
| COPY and concatenate × 20,000 | 144.1843 | 102.9813 | 100.5420 | 1.43× | 1.02× | 12/12 |
| POS, XPOS, LENGTH and ASCII × 20,000 | 223.4546 | 166.6066 | 161.1713 | 1.39× | 1.03× | 12/12 |
| Compare two strings × 250,000 | 26.8812 | 26.8881 | 2.9470 | 9.12× | 9.12× | 12/12 |
| 8,000 early pumps, 2 timers | 7.6131 | 5.1657 | 1.7948 | 4.24× | 2.88× | 12/12 |
| 8,000 early pumps, 30 timers | 12.2697 | 8.1591 | 1.8210 | 6.74× | 4.48× | 12/12 |
| 120 snapshots of 30 timers | 10.5196 | 9.4389 | 5.1757 | 2.03× | 1.82× | 12/12 |
| Enqueue 384 messages × 4 | 4.0725 | 4.0734 | 3.9687 | 1.03× | 1.03× | 12/12 |
| Read and checkpoint 24 × 48 | 3.9082 | 3.8400 | 2.0566 | 1.90× | 1.87× | 12/12 |
| Read and checkpoint 3 × 384 | 30.5480 | 28.2488 | 2.1728 | 14.06× | 13.00× | 12/12 |
| Read and checkpoint 1 × 1,152 | 88.5348 | 81.4495 | 2.1018 | 42.12× | 38.75× | 12/12 |
| 40 polls during DELAY, 384 pending | 50.5951 | 46.8813 | 0.0290 | 1745.92× | 1617.77× | 12/12 |

### Intel N150, CachyOS

| Operation | Original ms | Phase 24 ms | Phase 25 ms | Original / 25 | 24 / 25 | Faster vs 24 |
|---|---:|---:|---:|---:|---:|---:|
| COPY and concatenate × 20,000 | 141.9319 | 99.6711 | 95.4119 | 1.49× | 1.04× | 9/12 |
| POS, XPOS, LENGTH and ASCII × 20,000 | 218.0706 | 153.1308 | 147.5618 | 1.48× | 1.04× | 10/12 |
| Compare two strings × 250,000 | 11.6209 | 11.8715 | 2.4816 | 4.68× | 4.78× | 12/12 |
| 8,000 early pumps, 2 timers | 7.6689 | 4.6909 | 1.8654 | 4.11× | 2.51× | 12/12 |
| 8,000 early pumps, 30 timers | 13.8084 | 9.8856 | 2.2351 | 6.18× | 4.42× | 12/12 |
| 120 snapshots of 30 timers | 11.8298 | 10.5164 | 7.1022 | 1.67× | 1.48× | 12/12 |
| Enqueue 384 messages × 4 | 6.8694 | 7.0793 | 6.4443 | 1.07× | 1.10× | 12/12 |
| Read and checkpoint 24 × 48 | 3.8543 | 3.8162 | 2.1475 | 1.79× | 1.78× | 12/12 |
| Read and checkpoint 3 × 384 | 31.5830 | 30.2716 | 2.4354 | 12.97× | 12.43× | 12/12 |
| Read and checkpoint 1 × 1,152 | 96.7075 | 92.8957 | 2.7181 | 35.58× | 34.18× | 12/12 |
| 40 polls during DELAY, 384 pending | 50.3553 | 48.5679 | 0.0342 | 1471.30× | 1419.08× | 12/12 |

### N150 repeat

The initial Linux process high-water mark included memory from the parent holding the VM comparison output. This repeat ran with those comparisons in a separate process. Both series are retained. The raw `rss_kib` field includes process setup and can have an inherited floor. It cannot establish the size of an individual allocation.

| Operation | Original ms | Phase 24 ms | Phase 25 ms | Original / 25 | 24 / 25 | Faster vs 24 |
|---|---:|---:|---:|---:|---:|---:|
| COPY and concatenate × 20,000 | 143.6309 | 101.4377 | 96.9975 | 1.48× | 1.05× | 9/12 |
| POS, XPOS, LENGTH and ASCII × 20,000 | 221.2011 | 157.9006 | 150.0429 | 1.47× | 1.05× | 11/12 |
| Compare two strings × 250,000 | 11.8725 | 11.8370 | 2.5310 | 4.69× | 4.68× | 12/12 |
| 8,000 early pumps, 2 timers | 8.0263 | 4.9316 | 1.9789 | 4.06× | 2.49× | 12/12 |
| 8,000 early pumps, 30 timers | 13.6962 | 9.7365 | 2.2247 | 6.16× | 4.38× | 12/12 |
| 120 snapshots of 30 timers | 10.9147 | 9.9870 | 6.8321 | 1.60× | 1.46× | 12/12 |
| Enqueue 384 messages × 4 | 6.9059 | 6.9252 | 6.2920 | 1.10× | 1.10× | 12/12 |
| Read and checkpoint 24 × 48 | 4.0108 | 3.8464 | 2.1987 | 1.82× | 1.75× | 12/12 |
| Read and checkpoint 3 × 384 | 31.7371 | 29.6533 | 2.3887 | 13.29× | 12.41× | 12/12 |
| Read and checkpoint 1 × 1,152 | 98.4591 | 96.0308 | 2.6842 | 36.68× | 35.78× | 12/12 |
| 40 polls during DELAY, 384 pending | 50.1138 | 47.7961 | 0.0322 | 1556.89× | 1484.88× | 12/12 |

### Measurement boundaries

- VM loops start after compilation. Input is 190 copies of `x` followed by `End`. One loop appends ` more` to `COPY(input, 2, 122)`. The other sums `POS` and `XPOS` of `End` (start 2 for `XPOS`), `LENGTH` and `ASCII`. Read-only intrinsics borrow their input, and `COPY` owns its result. The separate comparison loop compares two 190-byte strings differing at the last byte.
- Early scheduler pumps use time 1,000 ms and a deadline of 1,010 ms. Registration and removal reset that deadline under the scheduler lock. Consumer snapshots read 30 ordered consumers, including 160-byte sources. Execution-session and playback fields use one tracked K/V lookup instead of a presence check followed by a second read.
- Enqueue times four insertions of 384 commands, excluding removal. Each read/checkpoint row covers 1,152 commands in total. The driver loads the head, verifies each message and ordinal, advances by up to 48 and saves progress. This isolates K/V work with an empty screen model. It excludes initial queue creation, rendering, sleeps and teardown.
- The delay row measures 40 calls with a wakeup far in the future. The ratio concerns redundant polling work only. It does not shorten the requested delay or predict the time to draw a message.

## Validation and build notes

- On both hosts, the three revisions produced byte-identical VM results and diagnostics (11,034,010 bytes per revision) for character values 0–255, embedded NUL, UTF-8, empty and maximum-length strings, arrays, invalid argument types and index bounds. The operations retain byte indexing and the empty-string behavior of `CHAR(0)`.
- Two foreground sessions yielded on `DELAY`. Cancelling one owner left the other to resume with local value 17. A separate background job completed. Both 2- and 30-consumer overrun probes recorded skipped ticks. The analog clock continued after the second timer window closed. Repeat close and automatic VM errors stayed in the log. An explicit error message remained visible. Startup settings loaded, and a later forbidden `MRSETUP` was logged.
- Six consecutive queue entries crossed batch boundaries and delivered 198 expected messages after duplicate suppression and a screen epoch change. Desktop draw, clear and redraw retained the selected attribute. Overlay drawing, resize and removal passed. The two smaller staged document workloads each delivered 55 ordered messages on acceptance and none on conflict.
- Per host, seven folding and 39 minimap views matched phase 24. Large-file navigation, word selection, double-click, saving, the cursor probe and the MRMac v1 suite passed. The UI probes used isolated settings and pseudo-terminals.
- Both native Clang builds passed. On M1 each normal link emitted 12 deployment-target warnings for macOS 26 libraries linked against target 15. The suite linked twice. The full sanitizer build also warned about the existing unused `cleanHeaderComment`. Temporary UI probes also emitted duplicate TVision library and unused instrumentation warnings. N150 had no compiler or linker warnings. Its headless PulseAudio build signal could not connect.
- ASan and UBSan passed on the changed N150 units. A partial M1 sanitizer link reported a container overflow while copying the runtime macro stack. The complete 247-object instrumented MR build passed the same VM cases, queue boundary checks and native timer test with container checks enabled. Leak checking was disabled. A standalone pump test without TVision initialization faulted on screen geometry after playback began, so all rendering checks used a live editor.
