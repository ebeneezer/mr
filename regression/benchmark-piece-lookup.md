# Phase 23 — Position lookup in edited documents

The [raw measurements](benchmark-piece-lookup.csv) contain 324 primary and 336 repeat triples from native Apple M1 and Intel N150 runs. The tables use `primary` and `repeat` for the final implementation. The CSV also retains 660 earlier triples under `initial-primary` and `initial-repeat`, collected after the shorter-side change and before the direct-read refinement. Each row compares the original (`tag`), phase 22 (`pre`) and its candidate (`new`). The original is `astra-63-test` (`80aa105`). Phase 22 is `dde3bc6`. The build dependency change is `11436ad`.

## Representation and editing

Each piece stores its buffer, source offset and exclusive end. The vector doubles as a binary search index. Descriptors remain 24 bytes on both systems. A document and its read snapshots share the same descriptors until a writer takes a private copy.

The last end minus the document length gives the origin. Subtracting this origin from a stored end yields the document position. Differences use unsigned arithmetic, so a prepend can move the origin through zero. The search compares **relative** ends. The difference between successive ends gives the length of each span.

After an insertion or deletion MR adjusts the shorter side of the boundary. Moving the prefix shifts the origin and leaves the suffix ends untouched. Consecutive typing can extend the preceding add-buffer span in place. A vector insertion or erase can still move the suffix in memory. The previous draft updated every following end and increased the cost of repeated edits at the beginning.

- Byte, line, range and snapshot reads start in the piece containing the requested position. Line-index workers and the snapshot line reader use the same lookup.
- Visual columns, forward and backward word movement, MRMac byte searches, literal search windows, `FIRST_WORD` and `GET_WORD` skip unrelated pieces. Cursor targets, delimiter rules and macro ownership are unchanged.
- For a single contiguous source, the direct path resolves the backing pointer once. The mapped save path derives the original source range from the same boundaries. File selection, backup policy and I/O fallback are unchanged.
- `MRFEBlockOps.o` now tracks both document headers for incremental builds.

## Method

Each table entry is the median elapsed time in **milliseconds per batch**. In the primary series six fresh-process trials follow a warm-up for each workload on each host. All six execution orders of the three builds occur once. Tasks with zero or eight initial edits use the same input and probe sequence as their counterparts in the other builds. The driver checks call counts, checksums, piece counts and descriptor sizes for every matched triple. The checksum combines observed results, final document contents, piece count and version. Final text assembly and fixture preparation are outside the timer. The readings exclude terminal rendering, disk access, worker scheduling and VM dispatch.

The fixture contains 4,096 ASCII lines with LF and CRLF endings. Its line count is resolved before editing. A descending transaction replaces one byte on each of 2,048 evenly spaced lines, producing 4,097 pieces. Two control sets use the original single piece and eight replacements. Random probes use a fixed seed and a byte offset of eight within the chosen line. Navigation comparisons use ASCII words with following words so that the intended UTF-8 correction in phase 21 does not alter the reference results.

## Fragmented document

| Task | Calls | M1 original | M1 P22 | M1 P23 | N150 original | N150 P22 | N150 P23 |
|---|---:|---:|---:|---:|---:|---:|---:|
| bytes | 4096 | 32.74975 | 32.73552 | 0.19112 | 33.91692 | 33.90216 | 0.43552 |
| lines | 1024 | 26.53715 | 26.54706 | 0.21760 | 27.03404 | 26.31059 | 0.24139 |
| readline | 1024 | 35.43479 | 33.41012 | 0.46733 | 35.52139 | 34.72096 | 0.50125 |
| snapshot | 4096 | 41.47465 | 41.46358 | 0.18444 | 39.64389 | 39.52664 | 0.42318 |
| index | 256 | 76.76044 | 13.11142 | 8.84956 | 14.75336 | 13.54797 | 11.81904 |
| words | 512 | 62.43313 | 6.87271 | 0.10671 | 64.73176 | 7.50617 | 0.12745 |
| columns | 1024 | 51.73992 | 25.44121 | 0.23679 | 52.57701 | 25.41310 | 0.29235 |
| macro | 512 | 56.15873 | 16.42829 | 0.15810 | 57.16790 | 16.73096 | 0.20495 |
| front | 1000 | 4.47925 | 4.48998 | 4.59358 | 6.31126 | 6.53182 | 6.48112 |
| middle | 512 | 15.57844 | 15.56079 | 3.41977 | 17.73675 | 17.87676 | 5.87453 |
| tail | 1000 | 25.35738 | 25.32665 | 0.22088 | 27.80345 | 27.93088 | 0.18629 |
| randomedit | 512 | 15.88077 | 15.91133 | 2.90906 | 15.49819 | 15.77156 | 3.70180 |
| type | 2000 | 8.90096 | 8.92915 | 0.13875 | 10.82518 | 10.94318 | 0.11475 |
| enumerate | 256 | 4.57787 | 4.57827 | 4.53127 | 4.21907 | 4.05194 | 4.11930 |
| batch | 1 | 9.27823 | 0.06752 | 0.07102 | 11.41192 | 0.11145 | 0.12173 |

- `bytes` and `snapshot` read individual bytes in the live document and in a retained snapshot. `lines` reads both line boundaries. `readline` copies and hashes the line. `index` queries the snapshot line number.
- Each `words` iteration finds the previous and next word positions. `columns` calculates the visual column 35 bytes beyond the probe. `macro` calls the staged editor operations for `FIRST_WORD` and `GET_WORD` and records the returned text and cursor.
- `front`, `middle`, `tail` and `randomedit` each insert and erase one byte at the specified location. `type` inserts consecutive bytes starting at offset zero. These edit timings use an unshared table.
- `enumerate` visits every piece per iteration. `batch` times the single transaction from one initial piece to 4,097 pieces. For every other task the edits are prepared before timing.

## Single-piece control

| Task | Calls | M1 original | M1 P22 | M1 P23 | N150 original | N150 P22 | N150 P23 |
|---|---:|---:|---:|---:|---:|---:|---:|
| bytes | 100000 | 0.76865 | 0.76738 | 0.51194 | 0.72640 | 0.76963 | 0.42117 |
| lines | 20000 | 1.38833 | 0.62610 | 0.52208 | 0.41777 | 0.43619 | 0.32541 |
| readline | 10000 | 2.50725 | 2.13010 | 2.00392 | 1.80160 | 1.79464 | 1.66932 |
| words | 3000 | 0.40519 | 0.12335 | 0.10540 | 0.54402 | 0.13563 | 0.13400 |
| macro | 4000 | 1.05113 | 0.27065 | 0.26244 | 0.68664 | 0.25701 | 0.25798 |
| randomedit | 2000 | 0.22256 | 0.22540 | 0.21262 | 0.23829 | 0.24723 | 0.23824 |

## Seventeen-piece control

| Task | Calls | M1 original | M1 P22 | M1 P23 | N150 original | N150 P22 | N150 P23 |
|---|---:|---:|---:|---:|---:|---:|---:|
| bytes | 100000 | 5.76063 | 5.76608 | 1.44015 | 5.77545 | 5.59836 | 3.41534 |
| lines | 20000 | 4.20281 | 3.39852 | 1.30442 | 3.16888 | 3.18482 | 1.25213 |
| readline | 10000 | 4.35935 | 3.82108 | 2.58075 | 3.67026 | 3.64027 | 2.18477 |
| words | 3000 | 2.54738 | 0.34300 | 0.22733 | 2.51394 | 0.35643 | 0.22230 |
| macro | 4000 | 3.59452 | 0.94662 | 0.51694 | 2.99074 | 0.90766 | 0.42742 |
| randomedit | 2000 | 0.51642 | 0.52042 | 0.45819 | 0.58133 | 0.55679 | 0.39184 |

## Repeated controls

Seven tasks were repeated with 24 measured triples per machine and task, four full rotations of the six orders. The first table covers 4,097 pieces, including the transaction that produces them. The second covers a single piece. The primary data above are retained.

| Task | Calls | M1 original | M1 P22 | M1 P23 | N150 original | N150 P22 | N150 P23 |
|---|---:|---:|---:|---:|---:|---:|---:|
| front | 1000 | 4.48219 | 4.50454 | 4.60425 | 6.39471 | 6.48757 | 6.55931 |
| enumerate | 256 | 4.57306 | 4.58431 | 4.53623 | 4.82187 | 4.62756 | 4.66798 |
| batch | 1 | 9.22246 | 0.06733 | 0.07121 | 13.43841 | 0.12662 | 0.12640 |

| Task | Calls | M1 original | M1 P22 | M1 P23 | N150 original | N150 P22 | N150 P23 |
|---|---:|---:|---:|---:|---:|---:|---:|
| bytes | 100000 | 0.76752 | 0.76740 | 0.51173 | 0.82112 | 0.86995 | 0.44660 |
| lines | 20000 | 1.38619 | 0.62656 | 0.52175 | 0.42714 | 0.46180 | 0.30978 |
| readline | 10000 | 2.40287 | 2.12450 | 2.00258 | 1.56518 | 1.55862 | 1.45338 |
| macro | 4000 | 1.05198 | 0.27229 | 0.26250 | 0.59455 | 0.22279 | 0.21619 |

The largest reductions occurred with scattered reads in fragmented documents. For example, the N150 spent 0.423 ms reading 4,096 bytes from random snapshot positions, down from 39.527 ms in phase 22. In the single-piece repeats the N150 spent 0.310 ms on 20,000 line boundary queries, down from 0.462 ms. The primary single-piece macro difference on the N150 was under 0.001 ms for 4,000 iterations and reversed on repetition.

There are trade-offs. Against phase 22, the repeated front-edit test took an additional 0.100 ms on the M1 and 0.072 ms on the N150 per 1,000 insert/erase pairs. The M1 bulk transaction took an additional 0.004 ms. On the N150 its initial 0.010 ms penalty disappeared on repetition, while 256 full enumerations still cost an additional 0.040 ms. These paths either move or traverse the vector and benefit little from faster position lookup.

## Verification per system

- Compared 18,000 generated transactions, 3,200 boundary cases and nine large checkpoint cases against phase 22. The comparison includes source lengths, resulting pieces, bytes, versions, change records, line positions and snapshots.
- Checked 48,000 additional randomized edits against a flat string, with 1,831,614 position probes. Cases include mapped and owned sources, mixed line endings, NUL, UTF-8, prepends, split pieces, range copies and snapshot restoration. A separate sparse mapping crossed the 4 GiB boundary with split CRLF, split UTF-8, a prefix change, deletion and snapshot restoration. The [cursor probe](MRCursorLineProbe.cpp) retains a snapshot across prefix changes and checks offsets around CRLF.
- ASan and UBSan passed the document tests with leak detection disabled. ThreadSanitizer passed a concurrent snapshot reader and writer test with stale transaction rejection and scan cancellation.
- 20,000 MRMac search and 14,400 block operation cases matched phase 22. The 7,200 column cases, 2,178 two-window cases and 3,840 indentation cases passed with the existing expected results.
- Word checks covered 63,040 positions and 76 keyboard, selection, deletion, undo, macro and double-click workflows. The navigation, ruler and draw checks covered 4,600 cases. The first M1 comparison used output from before the phase 21 word fix. Repeating against the corrected navigation reference matched. The N150 navigation reference was relinked with the phase 22 sources for the affected units.
- MRMac text checks matched 1,080 phase 22 result groups. UTF-8 delimiters, VM length boundaries, 288 large jumps and 264 additional UTF-8 boundary cases passed.
- Save checks covered 35,200 normalization inputs, 576 save cases, fragmented mapped text and binary saves, backups, pinned sources, failed writes, pre-save macros, autosave and F2.
- Four two-window background sessions produced 55 ordered messages after successful adoption and none on conflicts. Timer windows, the analog clock, repeated closure, 39 minimap views, end/start/end jumps in the gigabyte file and terminal word tests passed.
- Both hosts passed a clean build with the new Makefile dependency, followed by incremental builds including the final direct-read refinement. The cursor probe and MRMac v1 suite passed. Both headers invalidated the block object. A simulated compiler failure propagated to Make and preserved the previous object. On M1 the clean build reported an unused `cleanHeaderComment` and 12 linker warnings for newer macOS libraries against the macOS 15 deployment target. The suite reported 24 linker warnings. N150 had no compiler or linker warnings. PulseAudio refused the build signal in the headless session.

These measurements apply to the listed operations and fragmentation levels. Whole-editor equivalence remains unverified.
