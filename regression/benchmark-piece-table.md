# Phase 9 — Applying separate edits in one piece-table pass

MR builds the final list of pieces in document order and appends the staged
bytes once. It keeps the original order of index updates. A version conflict
still rejects the transaction before any work on the live document.

This path covers separated replacements submitted from higher to lower
offsets. Overlapping or touching ranges, changes to CR or LF, erasures
that would join CR and LF, large erasures and edits with an exact edited
line-start table retain sequential processing. The old piece vector stays
available to snapshot readers. The new vector reserves at most two extra
descriptors per edit on top of the original count.

## Editor commands against phase 8

Median elapsed milliseconds on the [native systems](benchmark-editor.md).
Each row has nine measured pairs per host, one excluded warm-up pair,
alternating order and a fresh process per measurement. Ratios use the
unrounded medians. The `matched` series links both drivers with identical
surrounding objects and substitutes only the document object from phase 8
(`b24055a`). The [phase 8 inputs](benchmark-indentation.md) and timing
boundaries apply. The command includes staging, commit and cursor and
selection updates. It excludes loading, redraw, saving and undo.

| Case | Rows | M1 before | M1 after | Ratio | N150 before | N150 after | Ratio |
|---|---:|---:|---:|---:|---:|---:|---:|
| `indent` | 1 | 0.0945 | 0.0954 | 0.99× | 0.1954 | 0.1936 | 1.01× |
| `indent` | 128 | 0.2960 | 0.2647 | 1.12× | 0.4712 | 0.4463 | 1.06× |
| `indent` | 1,024 | 2.0023 | 0.5501 | 3.64× | 2.8914 | 0.8066 | 3.58× |
| `undent` | 1,024 | 2.0095 | 0.5643 | 3.56× | 2.8059 | 0.7873 | 3.56× |
| `tab` | 1,024 | 2.3039 | 0.8803 | 2.62× | 3.2793 | 1.2017 | 2.73× |
| `spaces` | 1,024 | 1.7871 | 0.3147 | 5.68× | 2.6079 | 0.5516 | 4.73× |
| `split` | 1,024 | 2.0001 | 0.5749 | 3.48× | 2.8730 | 0.7833 | 3.67× |
| `stream` | 1,024 | 2.1251 | 0.5849 | 3.63× | 2.8381 | 0.8198 | 3.46× |
| `long` | 512 | 3.2044 | 2.7155 | 1.18× | 4.4134 | 4.1396 | 1.07× |
| `indent` | 4,096 | 29.4341 | 2.0305 | 14.50× | 47.5505 | 2.4373 | 19.51× |
| `indent` | 8,192 | 126.7970 | 3.6174 | 35.05× | 191.2890 | 4.9732 | 38.46× |

At 4,096 rows the median process peak was 16,096 to 15,984 KiB on M1
and 20,100 to 20,100 KiB on N150. These peaks include process setup.

## Isolated document commit against the original

Only `TextDocument::tryApply` was timed. Both drivers compiled the three
piece-table translation units with native Clang at `-O3` from their
respective sources, `astra-63-test` and phase 9. Timings in milliseconds
use the same pairing rules. This excludes editor work and staging.

| Case | Rows | M1 before | M1 after | Ratio | N150 before | N150 after | Ratio |
|---|---:|---:|---:|---:|---:|---:|---:|
| `shrink` | 128 | 0.0352 | 0.0050 | 7.04× | 0.0464 | 0.0070 | 6.62× |
| `shrink` | 1,024 | 1.5627 | 0.0287 | 54.43× | 2.1872 | 0.0509 | 43.00× |
| `shrink` | 4,096 | 29.0416 | 0.1030 | 282.07× | 46.0787 | 0.2020 | 228.06× |
| `grow` | 4,096 | 30.8388 | 0.1138 | 271.11× | 46.0675 | 0.2221 | 207.46× |
| `erase` | 4,096 | 9.4133 | 0.0827 | 113.87× | 15.1273 | 0.1584 | 95.53× |
| `partial` | 4,096 | 27.8121 | 0.1008 | 275.94× | 45.0731 | 0.2022 | 222.91× |
| `again` | 1,024 | 9.6742 | 0.0453 | 213.60× | 12.1853 | 0.0727 | 167.64× |

Rows contain eight spaces, 64 ASCII letters and alternating CRLF and LF.
Each command replaces the eight spaces in descending order. `shrink`
inserts two tabs, `grow` inserts 16 spaces and `erase` removes the prefix.
`partial` skips completing the index before shrinking. `again` first
replaces all prefixes with identical bytes to fragment the source, then
times the shrink. Each run checks the expected bytes, retained snapshot
and line count. Pairs also compare versions, piece counts, add-buffer
lengths and the change range.

## Single-line control

The [raw measurements](benchmark-piece-table.csv) include these series.

- `initial` used the saved phase 8 editor driver. On N150 the first single-line
  command went from 0.182 to 0.213 ms. In 100 more pairs (`repeat`) it went
  from 0.183 to 0.193 ms. The two binaries also differed in process peak
  memory by about 2.4 MiB even for a single edit.
- `matched` relinked the old document object with the current surrounding
  objects for every editor case above. In 100 additional single-line pairs
  (`matched-repeat`) medians were 0.0922 to 0.0914 ms on M1 and 0.1984
  to 0.1942 ms on N150. The initial difference did not persist. Its cause
  remains uncertain.
- `successive` compares 20 pairs of processes per size. Each process times
  the first command and then the median of 250, 100 or 50 more commands
  on fresh selections of 1, 8 or 128 rows respectively. A single row
  took 0.0420 to 0.0425 ms on M1 and 0.0949 to 0.0944 ms on N150 after
  warm-up. Single edits use the existing path. No speedup is claimed.
  Fault counts cover the first command or the sum across subsequent
  commands. Peak memory is the process high-water mark in KiB.

## Verification per host

- Compared 18,000 transactions, 3,200 boundary cases and nine longer
  checkpoint cases with phase 8, including mapped files, fragmented text,
  mixed endings, snapshot restore, conflicts and fallback operations.
- AddressSanitizer and UndefinedBehaviorSanitizer passed for the document
  drivers and all three piece-table units with leak detection disabled.
  ThreadSanitizer passed a concurrent reader test with 80 batches of
  256 replacements, stale write rejection and a cancelled scan.
- Compared 3,840 editor commands, 128 line-drawing boxes, 80 terminal
  views and 39 additional minimap views. Checked saved bytes, undo,
  navigation in enwik9, and the column-block and extended cursor probes.
  On M1 the first terminal capture was blank at the initial deadline.
  The unchanged rerun passed, as did two local executable checks.
- MRMac v1 passed. Two successful background runs each delivered all
  55 messages in order. Two conflicting runs delivered none.
- Native builds passed. The M1 linker warned about newer macOS libraries
  12 times during the build and 24 times in the macro suite. The background
  probe also reported a duplicate TVision library. On CachyOS the compiler
  and linker reported no warnings. PulseAudio rejected the build sound.
