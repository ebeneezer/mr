# Phase 28 — Runtime values, macro globals and search sessions

## Scope

The [inventory](benchmark-runtime-reads-audit.csv) covers all 141 of the 247 Makefile C and C++ units whose source still matched `astra-63-test` at `8387263`. The lexical columns count source lines, loop tokens, indentation-based nesting and selected call sites. These are inspection hints. An instrumented M1 build of those units used Clang source coverage with atomic counters. Modeless collections, a 1 GB XML open, navigation, saving and timer scenarios entered functions in 86 units. The other 55 have no dynamic evidence from this sample. Execution counts describe coverage, not time. No instrumented build supplied benchmark timings.

Five files with redundant value lookups were changed. Each typed read now obtains presence and an owned value from a single store lookup. The enclosing locks, value conversions and fallbacks are unchanged. Search previews and settings strings move out of private copies. Global writes check the existing order directly until the first matching name, including slots retained after erasure. Resetting the order while retaining the values remains supported. Worst-case scanning is still linear.

## Native results

[Raw samples](benchmark-runtime-reads.csv) use one discarded warm-up triple, then all six running orders twice per workload on each host. Each process checked case-insensitive reads, copy independence, type fallback, erase and reinsert, clearing enumeration, a 64-bit index and settings round trips. Timings exclude fixture setup. RSS in the CSV is process peak in KiB. Median times in milliseconds follow.

| Host | Operation | Count | astra-63-test | 8387263 | Phase 28 | Gain vs 27 |
|---|---|---:|---:|---:|---:|---:|
| M1 | updates | 512 | 32.388 | 32.155 | 8.969 | 3.59× |
| M1 | reads | 20000 | 21.771 | 16.449 | 10.838 | 1.52× |
| M1 | order | 256 | 15.850 | 15.823 | 8.664 | 1.83× |
| M1 | search | 2048 | 7.491 | 7.381 | 4.422 | 1.67× |
| M1 | settings | 1024 | 3.804 | 3.660 | 2.038 | 1.80× |
| M1 | window | 8192 | 11.155 | 8.410 | 6.603 | 1.27× |
| M1 | matches | 4 | 19.245 | 17.787 | 10.866 | 1.64× |
| N150 | updates | 512 | 34.751 | 35.059 | 10.283 | 3.41× |
| N150 | reads | 20000 | 21.788 | 15.004 | 11.254 | 1.33× |
| N150 | order | 256 | 16.934 | 17.162 | 10.021 | 1.71× |
| N150 | search | 2048 | 6.481 | 6.203 | 3.708 | 1.67× |
| N150 | settings | 1024 | 2.395 | 2.212 | 1.167 | 1.89× |
| N150 | window | 8192 | 11.611 | 8.263 | 6.628 | 1.25× |
| N150 | matches | 4 | 15.327 | 14.550 | 9.248 | 1.57× |

Updates cycle twice through 256 existing global names. Reads select a single global. Order collects all names. Search restores a dialog state, settings reads 32 autoexec entries, window reads an integer, an unsigned value and a string, and matches restores 128 files with 16 previews each. Updates are validated by comparing the ordered names after timing, hence the zero accumulator. Both hosts passed the native build, cursor regression and MRMac v1 suite. M1 linked with 12 deployment target warnings per link. The headless N150 audio notification could not reach PulseAudio.
