# Phase 20 — File operations and large-file startup

The baseline is `astra-63-test` (`80aa105`). Phase 19 is `78518c6`. Tests used native Apple M1 and Intel N150 builds. Each comparison uses the same host, input and operation. Times are milliseconds. The [startup samples](benchmark-file-open.csv) and [file operation samples](benchmark-file-io.csv) include the slower runs.

## Opening enwik9

The first complete viewport appeared in 199.83 ms on the M1 and 205.52 ms on the N150, 3.47× and 4.29× faster than the original. Time to the first text was within 0.3 ms of phase 19 on both hosts. Across six launches per host, the slowest complete viewport in phase 20 (233.52 ms on the M1 and 216.24 ms on the N150) still beat the fastest phase 19 viewport (598.37 and 719.65 ms).

| Host | Build | First text | Complete viewport | Exact line count | Exact document width |
| --- | --- | ---: | ---: | ---: | ---: |
| M1 | original | 75.00 | 692.56 | 516.94 | 1474.33 |
| M1 | phase19 | 63.31 | 641.25 | 544.93 | 689.41 |
| M1 | phase20 | 63.56 | 199.83 | 123.62 | 250.80 |
| N150 | original | 53.29 | 880.94 | 704.46 | 2022.47 |
| N150 | phase19 | 36.62 | 744.09 | 675.51 | 872.82 |
| N150 | phase20 | 36.43 | 205.52 | 132.29 | 330.36 |

Each row gives medians of six fresh launches with warm file data. The three builds rotated after an excluded warm-up round. The 120 × 40 terminal test timed from process launch and sent Down when the first XML text arrived. The input was 1,000,000,000 bytes and 13,147,026 lines. XML coloring, bracket pairing, folding and a trailing minimap were enabled.

- First text required both the opening tag and the expected ID on the last visible row.
- Complete viewport required a visible cursor at line 2, column 1, XML colors at both ends of the viewport, fold markers and 66 populated minimap cells. The final viewport hash including cell attributes matched across all 180 samples. Parsing the entire document can continue afterwards.
- A temporary refresh probe recorded the first observations of exact line count and full-document width. The timings overlap. The installed executable has no probe.

The `final` series measures the selected version. The CSV also retains the tuning runs. In `before-resizing`, file I/O changes alone left the complete viewport at 672.76 ms and 753.05 ms. The `adaptive` trial enlarged the very first index requests and delayed first text by about 8 ms. The `cap64` trial tested a lower ceiling. The `first-batch` trial kept short initial requests. Phase 20 uses 8 MiB initially for each new document version and keeps the 8 MiB focus buckets. Later requests use the document length divided by the runtime CPU allowance, rounded up and bounded to 8–128 MiB. The scanner retains its cancellation checks, and the existing worker ownership, reservations and version checks still govern adoption.

## Reading, saving and exporting

The table reports medians from 222 three-way comparisons. Ratios divide each earlier median by the phase 20 median. Each main workload used an excluded warm-up triple and all six execution orders. Separate repeats of two variable workloads used all orders twice. The 1 GB save used three cyclic orders, with the first triple collected separately and no warm-up. Each observation ran in a fresh process. The I/O comparison preceded the index packet tuning and used the same I/O code as the final build.

| Host | Task | Triples | Original | Phase 19 | Phase 20 | Original / 20 | 19 / 20 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| M1 | read | 6 | 30.717 | 30.647 | 1.185 | 25.93× | 25.87× |
| M1 | cancel | 6 | 1.136 | 1.105 | 1.104 | 1.03× | 1.00× |
| M1 | map | 6 | 1.346 | 1.359 | 1.361 | 0.99× | 1.00× |
| M1 | lf | 6 | 40.799 | 11.124 | 10.467 | 3.90× | 1.06× |
| M1 | dos | 6 | 40.737 | 11.454 | 9.598 | 4.24× | 1.19× |
| M1 | convert | 6 | 41.120 | 11.022 | 11.317 | 3.63× | 0.97× |
| M1 | mixed | 6 | 44.095 | 15.899 | 14.307 | 3.08× | 1.11× |
| M1 | tabs | 6 | 50.570 | 19.962 | 15.706 | 3.22× | 1.27× |
| M1 | backup | 6 | 40.799 | 10.989 | 9.735 | 4.19× | 1.13× |
| M1 | frag | 6 | 24.024 | 23.920 | 8.482 | 2.83× | 2.82× |
| M1 | binary | 6 | 8.807 | 8.802 | 8.278 | 1.06× | 1.06× |
| M1 | edit | 6 | 41.039 | 11.196 | 9.811 | 4.18× | 1.14× |
| M1 | long | 6 | 56.285 | 13.459 | 11.963 | 4.70× | 1.13× |
| M1 | pdf | 6 | 132.822 | 132.883 | 115.177 | 1.15× | 1.15× |
| M1 | convert repeat | 12 | 40.954 | 11.526 | 11.000 | 3.72× | 1.05× |
| M1 | dos repeat | 12 | 40.992 | 11.367 | 9.644 | 4.25× | 1.18× |
| M1 | big | 3 | 4649.940 | 1020.590 | 929.421 | 5.00× | 1.10× |
| N150 | read | 6 | 11.023 | 11.709 | 2.938 | 3.75× | 3.99× |
| N150 | cancel | 6 | 2.836 | 3.032 | 2.927 | 0.97× | 1.04× |
| N150 | map | 6 | 0.482 | 0.504 | 0.494 | 0.97× | 1.02× |
| N150 | lf | 6 | 56.223 | 21.017 | 5.951 | 9.45× | 3.53× |
| N150 | dos | 6 | 54.296 | 220.722 | 5.838 | 9.30× | 37.81× |
| N150 | convert | 6 | 53.086 | 19.480 | 12.576 | 4.22× | 1.55× |
| N150 | mixed | 6 | 58.893 | 24.662 | 16.847 | 3.50× | 1.46× |
| N150 | tabs | 6 | 65.801 | 29.125 | 19.220 | 3.42× | 1.52× |
| N150 | backup | 6 | 54.069 | 20.293 | 5.511 | 9.81× | 3.68× |
| N150 | frag | 6 | 60.863 | 62.045 | 14.278 | 4.26× | 4.35× |
| N150 | binary | 6 | 48.048 | 48.253 | 3.405 | 14.11× | 14.17× |
| N150 | edit | 6 | 53.744 | 20.933 | 9.557 | 5.62× | 2.19× |
| N150 | long | 6 | 62.988 | 31.699 | 19.032 | 3.31× | 1.67× |
| N150 | pdf | 6 | 124.793 | 125.978 | 96.291 | 1.30× | 1.31× |
| N150 | convert repeat | 12 | 56.919 | 21.160 | 13.781 | 4.13× | 1.54× |
| N150 | dos repeat | 12 | 54.496 | 20.839 | 5.385 | 10.12× | 3.87× |
| N150 | big | 3 | 35065.700 | 25656.400 | 13416.100 | 2.61× | 1.91× |

### What changed

The reader reserves space for regular files and fills the result in 64 KiB chunks. The editor writes binary pieces and already canonical text directly, batching small pieces. A possible conversion forces streaming normalization, which carries the column and unresolved whitespace, line-ending and Ctrl-Z state across piece boundaries. PDF export borrows slices of the input and reuses each measured Pango layout until a page header or footer changes it.

On Linux, eligible large ranges are copied from the mapped descriptor with `copy_file_range`. A partial transfer resumes at the first remaining byte. The backup reads the version currently on disk, even if another application replaced the path after it was mapped. macOS uses `fcopyfile` for backup data. The privileged broker continues to control the commit of protected targets.

### What was timed

Fixtures used local storage on macOS and a Btrfs volume under `/var/tmp` on CachyOS. The harness synchronized each source file before timing. The save timer covered `saveInPlace()`, including conversion, writes to a temporary file, backup where enabled, file synchronization, close and atomic replacement. It excluded fixture setup, initial mapping, edits, display and subsequent verification. The test used no pre-save macro during timing. Separate terminal tests exercised that path. These are warm-data measurements. Filesystem support for copying or sharing extents affects the results.

- `read` reads the whole file into a string. `cancel` uses the cancellable reader with cancellation clear. `map` measures a batch of 100 mappings without a scan or viewport.
- Default data repeats the UTF-8 line `  Example input with UTF-8 ä and a regular length, followed by a line break.` (two leading spaces) up to the first whole line at or above 8 MiB. `lf` and `dos` retain LF and CRLF respectively. `convert` converts CRLF to LF. `mixed` normalizes mixed CR, LF and CRLF and trims whitespace. `tabs` also expands tabs. `long` saves one 8 MiB line without a final terminator.
- `binary` saves one contiguous binary piece. `frag` saves binary and `edit` saves LF text after 4,096 one-byte edits at intervals of 701 bytes, leaving 8,193 pieces.
- `backup` and `big` replace the byte at offset 10 and save with an every-save backup. The latter uses enwik9. Each backup matched the previous file byte for byte. The normalized large output contained 999,314,354 bytes.
- `pdf` exports 90,012 input bytes with a header and footer. The CSV checksum covers the input for this task. Independent page comparisons checked rendered output.

For the other tasks the harness checked the resulting bytes after timing. Result length, FNV-1a digest and piece count agreed across builds. The peak RSS columns include fixture preparation and are sampled before verification. For `read`, median peak RSS fell from 54,832 to 30,096 KiB on the M1 and from 43,590 to 34,576 KiB on the N150 versus phase 19.

### Variability

- The N150 `dos` main series included stalls up to 458 ms across builds. The 37.81× ratio against phase 19 is unstable. The independent 12-triple repeat measured 20.84 to 5.39 ms, or 3.87×.
- M1 `convert` took 11.32 ms against 11.02 ms in phase 19. The repeat measured 11.00 against 11.53 ms. Mapping and cancellable reads showed little change and some medians were slower than the original.
- The three phase 20 saves with a 1 GB source and backup ranged from 0.82 to 2.22 s on the M1 and from 11.41 to 17.70 s on the N150. In the second M1 round, phase 20 took 2.22 s versus 1.02 s in phase 19. Treat the three-run medians as indicative. The measurements do not isolate the cause of the stalls.

## Correctness checks

- On each host, 64 option combinations × 550 inputs compared whole and chunked normalization. The cumulative digests matched across the three builds. Inputs included embedded NUL, Ctrl-Z, tabs, UTF-8, split CRLF and boundaries at 256 KiB. Another 576 physical saves checked 32 option combinations against 18 inputs and matched the baseline aggregate.
- Tests covered first-only and every-save backups, backup directories, replaced pathnames, held mappings, symlinks, permission bits, hard-link alias rejection, failed saves and retry. Linux also exercised cross-filesystem backup and the privileged broker in a private user and mount namespace. The broker preserved mode, owner and a test extended attribute, discarded a pending write on client exit and rejected an intervening file change.
- F2 and autosave each applied the pre-save macro exactly once and backed up the previous disk bytes. Hex save and reload, six input roles, the cursor probe and the MRMac suite passed. Each host matched 39 minimap views with LF, CRLF and mixed endings. End/Home/End passed on enwik9. Six additional jump sequences spaced 45–110 ms apart checked the last three settled views of each sequence.
- Background macros delivered 55 ordered outputs on acceptance and none on conflict. Staged edits, repeated close and a running analog clock in a second window passed. The I/O tests passed ASan and UBSan before index tuning, with leak detection disabled.
- Rasterizing 44 PDF cases at 72 dpi matched the original on each host, covering 273 pages on the M1 and 302 on the N150. PDF metadata could differ.
- Both native builds passed. The M1 clean build reported the existing unused `cleanHeaderComment` and 12 newer-library deployment target warnings per link. Auxiliary links also reported duplicate library flags. The N150 build had no compiler or linker warnings. The audio notification could not connect to PulseAudio.

### Focused save probe

After the native build, run the following from the repository root. Use the compiler and make command from that build. The probe verifies stream boundaries, mapped data after pathname replacement, the previous disk version in the backup and snapshot isolation.

```sh
out=$(mktemp -d)
make -s -f Makefile -f - save-probe OUT="$out" <<'MAKE'
save-probe:
	$(CXX) $(CXXFLAGS) -I. -o "$(OUT)/save-probe" regression/MRFileSaveProbe.cpp $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(LDFLAGS)
MAKE
HOME="$out" XDG_CONFIG_HOME="$out" "$out/save-probe"
```

## Filesystem independence

The follow-up keeps native transfers optional. MR does not identify the filesystem or require shared extents. If a native backup transfer is unavailable, the editor uses a 64 KiB read buffer and the same write loop as the document. Linux resumes from the offsets advanced by the last successful copy. On macOS the editor resets both offsets and truncates only the temporary backup before retrying. I/O errors, exhausted space and quota failures during backup abort the save.

The [follow-up measurements](benchmark-file-fallback.csv) use the same 8 MiB inputs, six timed triples per task and host, one warm-up and all six execution orders. Times are medians in milliseconds. The reference is phase 20 at `c63e0fb`. The last column uses a test build that returns `ENOTSUP` for the optional copy calls. All output digests, byte counts and piece counts matched the original results. On macOS only the backup task uses a native copy call, so the two binary rows there are controls.

| Host | Task | Phase 20 | Updated | Forced fallback |
| --- | --- | ---: | ---: | ---: |
| M1 | backup | 11.668 | 11.967 | 12.125 |
| M1 | binary | 10.243 | 9.435 | 10.196 |
| M1 | frag | 9.296 | 9.367 | 10.183 |
| N150 | backup | 6.102 | 6.089 | 19.328 |
| N150 | binary | 3.505 | 3.499 | 48.835 |
| N150 | frag | 14.544 | 14.567 | 50.749 |

The N150 passed the physical save checks on Btrfs and tmpfs and backed up across the two mounts. Separate test builds injected unavailable and partial transfers and backup failures for text and binary saves (40 cases on the M1, 44 on the N150). These checks verified the target, backup, held snapshot and cleanup of temporary files. They model transfer outcomes and do not establish performance on other filesystems.
