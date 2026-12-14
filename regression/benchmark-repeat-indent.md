# Phase 10 — Repeated indentation on edited text

After the first indent, a prefix and its line body can live in separate
pieces. Looking up every tabbed row again made later commands expensive.
MR now measures the leading whitespace of the text already in hand, using
the editor's display settings. It still checks bytes when both length and
display column could match. The command reuses the normalized range and
normalizes again when a stream becomes a line block.

## Editor commands against phase 9

Median elapsed milliseconds from nine pairs per [native system](benchmark-editor.md).
Both drivers use the same surrounding editor objects. The baseline uses the
block, indentation and formatting objects from phase 9 (`86eb160`). Ratios
use unrounded medians.

| Case | Lines | M1 before | M1 after | Ratio | N150 before | N150 after | Ratio |
|---|---:|---:|---:|---:|---:|---:|---:|
| `repeat` | 16 | 0.140 | 0.128 | 1.09× | 0.158 | 0.157 | 1.01× |
| `repeat` | 128 | 1.312 | 0.912 | 1.44× | 1.122 | 0.743 | 1.51× |
| `repeat` | 1,024 | 20.128 | 1.928 | 10.44× | 16.041 | 1.411 | 11.37× |
| `back` | 1,024 | 22.945 | 2.462 | 9.32× | 15.754 | 1.379 | 11.42× |
| `third` | 1,024 | 30.010 | 3.597 | 8.34× | 16.039 | 1.547 | 10.37× |
| `stream` | 1,024 | 31.062 | 2.681 | 11.59× | 16.050 | 1.371 | 11.71× |
| `split` | 1,024 | 24.430 | 2.200 | 11.10× | 15.841 | 1.362 | 11.63× |
| `custom` | 1,024 | 26.149 | 3.080 | 8.49× | 16.238 | 1.749 | 9.28× |
| `spaces` | 1,024 | 1.820 | 1.885 | 0.97× | 1.508 | 1.364 | 1.11× |
| `same` | 1,024 | 27.331 | 1.324 | 20.65× | 17.205 | 0.894 | 19.25× |
| `tab` | 1,024 | 2.840 | 2.541 | 1.12× | 1.183 | 1.021 | 1.16× |
| `indent` | 1,024 | 0.940 | 0.888 | 1.06× | 0.791 | 0.770 | 1.03× |
| `repeat` | 4,096 | 285.574 | 6.976 | 40.94× | 230.042 | 4.862 | 47.32× |
| `back` | 4,096 | 281.698 | 6.949 | 40.54× | 230.945 | 4.903 | 47.10× |

The [raw measurements](benchmark-repeat-indent.csv) record alternating order,
one fresh process per command, and peak process RSS in KiB. One initial
pair per case was excluded. Only the indicated command was timed, including
staging, adoption and editor state updates. File setup, earlier commands,
redraw, saving, result checks and undo were outside the interval.

- `repeat` times the second indent of the same [phase 8 block](benchmark-indentation.md).
  `back` unindents after the first indent. `third` times a third indent.
- `stream` starts with a stream selection. `split` splits CRLF across pieces.
  `custom` uses a custom ruler with numeric fallback. `spaces` writes spaces
  at a tab size of four. Each times the second indent.
- `same` replaces a one-byte space prefix in the add buffer with a tab.
  `tab` and `indent` time a first indent with two tabs or 8–14 spaces as input.

## Original indentation routines

The `original-indent` pairs substitute the original block indentation,
edit-format and indentation routines from `astra-63-test` into the same
editor. Both sides use the phase 9 piece table. These numbers isolate the
indentation changes and do not represent a full original executable.

| Case | Lines | M1 before | M1 after | Ratio | N150 before | N150 after | Ratio |
|---|---:|---:|---:|---:|---:|---:|---:|
| `repeat` | 1,024 | 128.968 | 1.799 | 71.69× | 96.301 | 1.411 | 68.27× |
| `back` | 1,024 | 127.058 | 1.766 | 71.97× | 96.075 | 1.372 | 70.01× |
| `repeat` | 4,096 | 1991.420 | 7.041 | 282.82× | 1503.530 | 4.980 | 301.90× |

## Controls

A pilot retained redundant range normalization. On M1 its spaces-only
median rose from 1.606 to 1.639 ms. The final version normalizes once
at dispatch. The table gives 40 further pairs per case. The CSV keeps
the earlier `pilot` measurements separate from the final `control` runs.

| Case | Lines | M1 before | M1 after | Ratio | N150 before | N150 after | Ratio |
|---|---:|---:|---:|---:|---:|---:|---:|
| `indent` | 1,024 | 0.887 | 0.873 | 1.02× | 0.790 | 0.764 | 1.03× |
| `spaces` | 1,024 | 1.604 | 1.501 | 1.07× | 1.527 | 1.437 | 1.06× |

In the nine-pair command series, the M1 spaces-only result was slower
(1.820 to 1.885 ms). The 40-pair control above and a second 40-pair
`recheck` (1.587 to 1.500 ms) did not reproduce that slowdown.
The cause of the variation is unknown.

## Verification per host

- Compared text hashes, status, cursor, selection, block corners, version,
  undo depth, change ranges, piece counts and add-buffer lengths in each pair.
  Verified retained snapshots and undo against the original bytes.
- Matched 3,840 editor cases and 960 five-command sequences with undo and redo.
  Covered reversed blocks, read-only files, mixed EOL, combining marks,
  tab overrides and different display and output settings.
- Matched 640 formatting scenarios across Bash, Zsh, Fish, Perl, C++, XML,
  Python and MRMac. Compared automatic fill, shell step, smart indentation
  and dedent columns on eight lines in each scenario.
- AddressSanitizer and UndefinedBehaviorSanitizer passed on the three
  changed implementation units and test drivers. Leak detection was disabled.
- Matched 88 terminal captures with saved bytes and 39 further minimap
  views. Verified enwik9 jumps, cursor, column blocks and MRMac v1.
  Two successful background runs delivered 55 messages each in order.
  Two conflicting runs delivered none.
- Native builds passed. The M1 linker reported newer macOS libraries
  (12 warnings for the build and 24 for the macro suite). A background
  probe also reported a duplicate TVision library. CachyOS reported no
  compiler or linker warnings. PulseAudio refused the build sound.
