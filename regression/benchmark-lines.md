# Phase 2 — Reading lines and computing the horizontal scroll range

MR can draw a complete viewport before it knows the widest line in the file.
The main gain in phase 2 is earlier completion of that background calculation.

## Results for enwik9

Each entry is the median elapsed time from process launch, in milliseconds.
Rows within a series use the same input and rotating build order. Each series
starts with one unreported warmup round. [All 95 measured runs](benchmark-lines.csv)
include the build order and the final viewport hash.

| CPU | File cache | Series | Rounds | Metric | Original | Phase 1 | Phase 2 |
|---|---|---|---:|---|---:|---:|---:|
| N150 | Cold | Opening | 9 | Full view | 1811.72 | 1686.91 | 1688.71 |
| N150 | Cold | Confirmation | 6 | Full view | — | 1633.91 | 1631.49 |
| N150 | Cold | Confirmation | 6 | Exact width | — | 2846.88 | 1755.04 |
| N150 | Warm | Baseline | 6 | Full view | 900.95 | — | 740.47 |
| N150 | Warm | Baseline | 6 | Exact width | 2014.85 | — | 870.81 |
| N150 | Warm | Incremental | 8 | Full view | — | 750.47 | 738.53 |
| N150 | Warm | Incremental | 8 | Exact width | — | 1961.02 | 867.43 |
| M1 | Warm | Baseline | 6 | Full view | 674.78 | — | 570.69 |
| M1 | Warm | Baseline | 6 | Exact width | 1483.45 | — | 599.79 |
| M1 | Warm | Incremental | 8 | Full view | — | 589.97 | 569.54 |
| M1 | Warm | Incremental | 8 | Exact width | — | 1309.77 | 601.92 |

Cold SSD opening took 6.8% less time than the original in the median. Phase 2
beat phase 1 in only four of nine rounds. One phase 2 run took 3535.94 ms.
The minimap and cursor were present at 59.90 ms, but the XML colors only
appeared at 3466.32 ms. The cause remains unknown. The run is included.
The separate confirmation series did not reproduce the delay.

On both CPUs the width became exact earlier in every measured pair. In the
cold confirmation runs, the median interval between the exact line count and
the exact width fell from 1283.46 to 194.67 ms. That interval includes result
delivery on the UI thread. It is not a measure of total editor performance.

## Method

The original is `astra-63-test`. Phase 1 is `0628ea0`, including the cursor fix.
The phase 2 fingerprint of the six changed application files is
`6c8a4455eb823ddd67521ab58191fb8fec7aed680cbf58a0dcd00c679437fa7a`.
Recompute it at the phase 2 revision with the following command.

```sh
git diff --name-only 0628ea0 HEAD -- '*.cpp' '*.hpp' ':!regression/*' | LC_ALL=C sort | xargs shasum -a 256 | shasum -a 256
```

The [phase 1 machines and native build flags](benchmark-editor.md) were reused.
The input was the 1,000,000,000-byte enwik9 file, SHA-1
`2996e86fb978f93cca8f566cc56998923e7fe581`, with 13,147,026 editor lines.
Cold runs used an SSD copy on the N150 with zero resident pages verified by
`fincore` after `POSIX_FADV_DONTNEED`. Warm runs reused an in-memory file on
the N150 and a cached file on the M1.

The driver opened a fresh 120 × 40 pseudoterminal with XML coloring, automatic
bracket pairing, leading folds and a trailing four-column minimap. It sent
Down on seeing the opening XML tag. The first page requires the first and
last visible text markers. The cursor delay starts at the keypress. The full
view requires line 2, column 1, XML colors at both ends, two fold markers and
66 populated Braille cells. The final hash covers the settled editor region,
including cell attributes. It excludes the menu and status bars.

The opening series used ordinary executables. The other series used temporary
diagnostic builds which sampled the exact line count and width flags during
idle processing. The CSV leaves unobserved flags blank. The temporary drivers
and probes are separate from the phase 1 interactive benchmark script.

## Correctness checks

Each machine passed 2,036,063 comparisons of snapshot line contents and offsets
under AddressSanitizer and UndefinedBehaviorSanitizer, 84,768 display width
comparisons, 354,984 syntax comparisons across 24 modes and 9,865 fold packet
comparisons. The cursor probe, 34 fold selection scenarios and MRMac v1 suite
also passed.

The 39 settled view comparisons per machine covered both minimap positions,
three widths, LF, CRLF and mixed line endings, scrolling, selection, bracket
insertion, undo, help and terminal resize. The editor cells and cursor matched
phase 1. The minimap implementation was unchanged.

An instrumented editor ran a staged macro with two documents open and width
work pending. Both accepted cases per machine rendered all 55 deferred marquee
commands in order. Both version conflicts per machine rejected the macro edit
and rendered none. Saved bytes matched the configured UNIX and legacy CRLF
formats. This checks playback order at the renderer. It does not establish
how long each message remains visible or cover every worker schedule.

Both native builds passed. The M1 linker reported 12 existing warnings per
editor link about macOS 26 libraries with a macOS 15 deployment target. Some
auxiliary probes also linked the TVision archive twice. The optional N150
build sound could not connect to PulseAudio.
