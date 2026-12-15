# Phase 21 — Cursor navigation and horizontal scrolling

The initial phase 21 results below refer to `a214645`. See the [UTF-8 word correction](#utf-8-word-correction) for the subsequent change.

The original is `astra-63-test` (`80aa105`). Phase 20 is `149f37b`. Each host ran native builds with the same settings and input across versions. All times below are median milliseconds from six trials after a separate warm-up. Each of the six execution orders appears once. Ratios divide the earlier median by the phase 21 median.

## Time from keypress to terminal output

On a 256 KiB XML line, the first End key produced the target row and cursor in 1.66 ms on the M1 and 0.92 ms on the N150. Even the slowest phase 21 End response on either host beat its fastest phase 20 response. The return to column one improved by only 0.26 ms and 0.17 ms respectively.

| Host | Operation | Original | Phase 20 | Phase 21 | Original / 21 | 20 / 21 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| M1 | end | 50.6933 | 26.4215 | 1.6561 | 30.61× | 15.95× |
| M1 | home | 31.9184 | 1.4533 | 1.1952 | 26.71× | 1.22× |
| M1 | end2 | 51.2509 | 26.3142 | 1.7243 | 29.72× | 15.26× |
| N150 | end | 17.3692 | 12.3490 | 0.9220 | 18.84× | 13.39× |
| N150 | home | 6.6886 | 0.8324 | 0.6613 | 10.11× | 1.26× |
| N150 | end2 | 17.4618 | 12.0689 | 0.9476 | 18.43× | 12.74× |

The [terminal samples](benchmark-navigation-pty.csv) cover separate launches of all three editors in a 120 × 40 pseudo-terminal. The first XML line contains 262,144 ASCII bytes followed by CRLF. The next 45 lines contain UTF-8 text and LF. XML coloring, bracket pairing and a four-column trailing minimap were enabled. After one second the test sent End, Home and End again, 290 ms apart.

Each time starts immediately before writing a key. It ends at the first received chunk that reconstructs the final first editor row and visible cursor for that key. The test verified the expected XML start or end marker and compared the row attributes and cursor across versions. Screen hashes cover columns 3 through 116 of row 3 and cursor state, using zero-based coordinates. This measures editor response through terminal output. It excludes physical display latency and does not require all background work to finish.

## Editor operations

All 14 batch medians decreased on both hosts. The M1 full-width control changed by only 0.006 ms per 30,000 calls. Small differences like this can be sensitive to timing noise.

| Host | Operation | Original | Phase 20 | Phase 21 | Original / 21 | 20 / 21 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| M1 | short | 12.9832 | 12.0756 | 0.8651 | 15.01× | 13.96× |
| M1 | long | 121.7490 | 111.5090 | 1.6536 | 73.62× | 67.43× |
| M1 | early | 199.4485 | 18.9049 | 0.0451 | 4426.04× | 419.53× |
| M1 | edited | 122.8360 | 112.3960 | 2.2367 | 54.92× | 50.25× |
| M1 | earlyedit | 211.3050 | 31.2069 | 0.0411 | 5145.94× | 759.99× |
| M1 | draw | 157.6310 | 71.0312 | 3.4415 | 45.80× | 20.64× |
| M1 | utf8 | 36.4846 | 33.4644 | 31.1629 | 1.17× | 1.07× |
| M1 | width | 7.7572 | 0.3303 | 0.3242 | 23.93× | 1.02× |
| M1 | tabs | 30.8755 | 30.1781 | 2.3538 | 13.12× | 12.82× |
| M1 | words | 12.1237 | 12.1075 | 1.9412 | 6.25× | 6.24× |
| M1 | pieces | 129.3475 | 130.7470 | 0.0961 | 1345.62× | 1360.18× |
| M1 | arrows | 39.5583 | 39.8683 | 6.4755 | 6.11× | 6.16× |
| M1 | front | 4.5122 | 4.7562 | 0.8680 | 5.20× | 5.48× |
| M1 | vertical | 5.3067 | 4.5234 | 0.5424 | 9.78× | 8.34× |
| N150 | short | 12.2951 | 12.1609 | 1.0312 | 11.92× | 11.79× |
| N150 | long | 99.8327 | 101.5180 | 1.5746 | 63.40× | 64.47× |
| N150 | early | 24.3231 | 24.3380 | 0.0489 | 496.99× | 497.29× |
| N150 | edited | 97.0568 | 95.4473 | 2.2940 | 42.31× | 41.61× |
| N150 | earlyedit | 32.1755 | 32.1354 | 0.0468 | 687.86× | 687.00× |
| N150 | draw | 136.8375 | 44.0648 | 3.5744 | 38.28× | 12.33× |
| N150 | utf8 | 14.6639 | 15.3715 | 10.1617 | 1.44× | 1.51× |
| N150 | width | 8.8353 | 0.4764 | 0.3402 | 25.97× | 1.40× |
| N150 | tabs | 17.4883 | 17.6584 | 2.0866 | 8.38× | 8.46× |
| N150 | words | 16.7364 | 16.6544 | 5.4473 | 3.07× | 3.06× |
| N150 | pieces | 125.1705 | 124.8915 | 0.2612 | 479.28× | 478.21× |
| N150 | arrows | 39.3325 | 39.4269 | 7.5928 | 5.18× | 5.19× |
| N150 | front | 5.9997 | 5.9264 | 2.2931 | 2.62× | 2.58× |
| N150 | vertical | 4.3879 | 4.5627 | 0.5240 | 8.37× | 8.71× |

The [operation samples](benchmark-navigation.csv) contain 168 three-way comparisons. Each observation timed a batch inside a fresh editor probe using a monotonic clock. The timer included result checksumming and excluded startup, document creation, initial edits and terminal output. Within each triple the iteration count, result checksum and piece count had to match. The order field uses `tag`, `pre` and `new` for the original, phase 20 and phase 21.

An interim phase 20 probe had linked objects from an early phase 21 build. Its measurements were discarded. The replacement recompiled the four affected translation units and used the editor header from `149f37b`, with all five sources checked against Git by SHA-256. The remaining code was common to both versions. The terminal comparison used the phase 20 executable saved before editing.

| Operation | Timed batch |
| --- | --- |
| short | 10,000 byte-to-column and column-to-byte pairs near the end of an 81-byte ASCII line |
| long, edited | 32 pairs near the end of a 256 KiB line, contiguous or edited |
| early, earlyedit | 512 pairs at offsets 16–43 of the same long lines |
| draw | 80 horizontally scrolled 82-cell rows near the end of a 256 KiB line, including buffer clearing and a checksum over 84 cells. Syntax runs were supplied separately |
| utf8 | 420 pairs near the end of 160 repetitions of text containing Latin, CJK, a combining accent and an emoji |
| width | 30,000 full-width calculations on the short ASCII line |
| tabs | 80 pairs near the end of 384 repetitions of tab, a, b, tab with a custom ruler |
| words, pieces | 90 or 4 pairs of forward and backward word moves over an 8,192-byte word on line two. In the second case the preceding line was edited |
| arrows | 2,000 pairs of forward and backward character moves on the second line after editing the first |
| front | 30,000 previous-word queries at offsets 12–18 of the edited first line |
| vertical | 4,000 alternating single-line moves with the target column derived from the source |

Edited documents had 256 spaced single-byte replacements in the first line and 513 pieces. Column lookup now stops at the requested byte or display column while reading pieces directly. Horizontal drawing skips hidden ASCII runs in eight-byte groups. Word movement traverses pieces without looking up each byte from the beginning. The largest ratios occur when the old path copied a very long line for a near-start position or repeatedly located one byte in a fragmented document. Those ratios apply only to those workloads.

## Correctness and build checks

On each host the three builds produced matching cumulative checksums for 42,000 navigation cases, 33,600 ruler positions and 6,000 drawn rows. The same phase 21 checks passed under ASan and UBSan with leak detection disabled. Inputs included invalid UTF-8, split characters, zero-width accents, tabs, CRLF, lone CR and LF, reversed ranges and partial columns. The permanent column probe now exercises split words, CRLF, UTF-8, accents and tabs.

- Phase 20 and 21 matched in 88 editing views and eight saved files, 39 minimap views and seven folding views per host. All 24 column-block sequences passed with keyboard and mouse input.
- The 1 GB enwik9 test checked the cursor, exact line number and minimap for Ctrl+End immediately after opening, then Ctrl+Home and Ctrl+End. Six rapid reversal sequences checked the final three settled states of each sequence.
- Accepted background operations delivered 55 ordered messages each. Conflicts delivered none. The native timer test covered repeated close. An instrumented session verified the analog clock continued after another timer window closed.
- Native builds, the cursor and column probes and the MRMac v1 suite passed on Apple M1 and Intel N150. Apple Clang 21 linked 12 libraries built for macOS 26 against a macOS 15 target, with 12 warnings for the editor and 24 across the suite links. A separate macro probe also reported a duplicate TVision library. CachyOS Clang 23 emitted no compiler or linker warnings. The optional PulseAudio build signal could not connect.

These checks cover the listed cases. The timing distributions in the two CSV files include every measured trial of the final comparison.

## UTF-8 word correction

With `Größe Test`, Ctrl+Right from the first column stopped on `ß` on the M1 and `e` on the N150. Both the original and `a214645` classified individual UTF-8 bytes using the C locale functions. Forward word deletion left part of the word behind. The preceding comparisons against the original could not detect this shared defect.

The editor and background macros now use the same word boundaries in the original and add buffers. Letters, numbers and underscores form words. Combining marks follow their base. The scanner uses GLib, already linked through Pango, to classify complete non-ASCII code points. Invalid bytes separate words. This is editor word navigation without language-specific dictionary segmentation.

- Ctrl+Right lands on `T` in column 7. Ctrl+Left returns to `G` in column 1. If no destination word exists the cursor stays put. Selection and deletion can still extend to the file boundary.
- A double-click on `ß` selected exactly `Größe`. Repeated double-clicks selected the line, paragraph and document in both native terminals with LF, CRLF and CR.
- Each host checked 63,040 byte positions against known word starts in contiguous, add-only and two mixed layouts. Another 76 cases checked keys, selection, deletion, undo, macro movement and double-click expansion. Both sets passed again under ASan and UBSan.
- A staged macro ran WORD_RIGHT, WORD_LEFT and WORD_RIGHT before inserting text. The insertion appeared immediately before `Test` on adoption. All 55 messages arrived in order on success and none on conflict.

The [ASCII control samples](benchmark-word-navigation.csv) compare `a214645` with the correction. Each series used two warm-up pairs and 12 measured pairs per batch in alternating order. The first series overlapped terminal checks. The table reports the isolated repeat. Times are median milliseconds per batch as defined above. Positive changes mean higher elapsed time. The comparison uses operations with identical results in both versions.

| Host | Batch | Initial phase 21 | Corrected | Time change |
| --- | --- | ---: | ---: | ---: |
| M1 | words | 1.94094 | 1.99042 | +2.5% |
| M1 | pieces | 0.09617 | 0.09808 | +2.0% |
| M1 | front | 0.86765 | 0.92852 | +7.0% |
| N150 | words | 5.35737 | 2.02745 | -62.2% |
| N150 | pieces | 0.25698 | 0.10629 | -58.6% |
| N150 | front | 2.29207 | 0.92116 | -59.8% |
