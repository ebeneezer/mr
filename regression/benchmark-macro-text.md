# Phase 22 — MRMac line access and UTF-8 word extraction

The [raw data](benchmark-macro-text.csv) compare `astra-63-test` (`80aa105`), phase 21 including the word navigation fix (`5d94a47`) and phase 22. The primary series contains 228 matched triples across Apple M1 and Intel N150. The two background controls have a separate repeat series of 96 triples.

## Changes

- Foreground `GOTO_LINE` uses the document line index. Out-of-range jumps retain the existing foreground EOF behavior and the staged document keeps its own line lookup. `PG_LINE` resolves the preceding page break through the index. The page break scan itself is unchanged.
- `FIRST_WORD` skips leading spaces and tabs in contiguous pieces. Foreground `GET_LINE` reads the line through the editor's existing text buffer. Column measurement avoids a repeated line-start lookup.
- `GET_WORD` scans pieces up to the first supplied delimiter or line ending. The original foreground loop returned just the initial byte of each multibyte character. Its background counterpart could split a character on a shared delimiter byte. Both paths now copy a full UTF-8 word and match complete delimiter characters even across piece boundaries. The cursor remains on the delimiter.
- The VM limit is 254 bytes. A longer token retains at most 255 bytes for the length check, advances to the same stop and reports the existing length error. This does not change the word-start rules used by cursor movement or double-click selection.

## Measurements

Each cell is a median in milliseconds per **batch**. The harness invoked the editor operations directly with a real editor window or a staged edit session. It included the corresponding cursor updates. Process startup, fixture construction, macro compilation, VM dispatch, asynchronous adoption, terminal redraw and disk I/O are outside the timer. The line timings cover retrieval of the text before conversion to a VM value. They do not predict the speedup of an entire macro.

Each task used one unrecorded warm-up triple followed by all six permutations of original, phase 21 and phase 22 in separate processes. The CSV uses `tag`, `pre` and `new` for these builds. The driver required equal iteration counts, result checksums and piece counts across each triple. Non-ASCII correctness was checked separately because the two references have a known defect.

| Task | Calls | Pieces | M1 original | M1 P21 | M1 P22 | N150 original | N150 P21 | N150 P22 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `goto` | 10 | 1 | 39.57042 | 26.09238 | 0.59208 | 18.67958 | 20.67537 | 0.61633 |
| `cold` | 1 | 1 | 7.22181 | 2.76954 | 0.47613 | 2.53275 | 2.60232 | 0.88641 |
| `jumpedit` | 4 | 129 | 33.33183 | 32.14802 | 0.11848 | 29.97834 | 30.46217 | 0.15361 |
| `page` | 10 | 1 | 40.07790 | 26.62506 | 0.99052 | 18.68848 | 21.03076 | 0.77820 |
| `index` | 10 | 1 | 46.77135 | 32.98894 | 0.02592 | 18.02148 | 20.38576 | 0.04345 |
| `first` | 36 | 1 | 28.55981 | 6.04744 | 0.88079 | 25.19919 | 6.58402 | 1.00414 |
| `firstedit` | 6 | 257 | 301.36735 | 90.91252 | 0.26533 | 290.16954 | 95.92723 | 0.30462 |
| `bgfirstedit` | 6 | 257 | 49.46946 | 48.84935 | 0.05485 | 47.91235 | 48.08023 | 0.06062 |
| `line` | 120 | 1 | 22.09185 | 19.57367 | 0.14156 | 15.96926 | 18.38213 | 0.17041 |
| `lineedit` | 32 | 257 | 530.36119 | 520.21096 | 0.14321 | 511.29169 | 507.90499 | 0.16126 |
| `word` | 2500 | 1 | 125.11767 | 39.63263 | 25.92554 | 126.33239 | 45.33210 | 33.69405 |
| `wordedit` | 80 | 257 | 113.00683 | 34.37719 | 1.92706 | 108.78667 | 36.65968 | 2.11577 |
| `bgwordedit` | 80 | 257 | 18.17865 | 17.91754 | 0.14402 | 17.15631 | 17.98551 | 0.13093 |
| `short` | 3000 | 1 | 80.87527 | 30.00083 | 28.69662 | 96.75718 | 37.97837 | 37.14719 |
| `error` | 4 | 1 | 102.23327 | 24.88458 | 1.54027 | 90.20996 | 28.38172 | 1.72106 |
| `bggoto` | 10 | 1 | 0.61950 | 0.42131 | 0.42398 | 0.27880 | 0.32176 | 0.31923 |
| `bglineedit` | 32 | 257 | 0.50769 | 0.13948 | 0.14263 | 0.14886 | 0.15322 | 0.15913 |
| `bgshort` | 3000 | 1 | 0.28733 | 0.28750 | 0.16002 | 0.29399 | 0.28363 | 0.18173 |
| `bgerror` | 4 | 1 | 14.60983 | 13.99373 | 0.71169 | 13.89152 | 14.07207 | 0.79886 |

### Interpretation

- `goto` jumps near the end of 100,000 mixed LF and CRLF lines plus a final unterminated row. `cold` times one jump without explicitly completing the index first. It is an in-memory experiment. `jumpedit` has 6,144 line breaks and 64 preceding replacements. `index` isolates the line-number lookup. `page` adds a form feed 100 lines before the end and queries `PG_LINE`.
- The other tasks start on the second line after 1,024 bytes and CRLF. `first` skips 8,192 spaces. `line` retrieves 16 KiB. `word` consumes 220 bytes, `short` consumes three and `error` advances over 256 KiB and checks the VM exception. The `edit` suffix denotes 128 replacements **before** the target row. Each old per-byte lookup traversed the preceding pieces. This is a stress case for repeated traversal. The word or line itself is contiguous in the timing fixture.
- `bg` indicates staged background access. Its line reads and indexed jumps already used the document APIs. The control series below repeats these two tasks with four rotations of the full permutation set. On the N150, ten staged jumps still take about 0.02 ms longer than in the original. On the M1, 32 background reads are about 0.001 ms slower than phase 21. Short foreground words changed little relative to phase 21.

### Background controls

| Task | Calls | Pieces | M1 original | M1 P21 | M1 P22 | N150 original | N150 P21 | N150 P22 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `bggoto` | 10 | 1 | 0.61273 | 0.40919 | 0.40912 | 0.30123 | 0.32529 | 0.32136 |
| `bglineedit` | 32 | 257 | 0.50727 | 0.13956 | 0.14071 | 0.16009 | 0.16303 | 0.15720 |

## Verification on each machine

- 1,080 result digests matched both references across 180 documents, three storage layouts and two execution paths. Each group exercised valid and invalid line jumps and 15 probes covering line text, index, column, indentation, delimiters, cursor and selection. Cases included empty text, embedded NUL, missing final EOL, isolated CR, LF, CRLF, mixed endings, original data, add-buffer-only data and interleaved pieces.
- 288 additional jumps checked exact offsets in a nonuniform 105,001-row fixture with and without a prebuilt index, including overshoot. Four jumps started without an exact line count.
- 288 UTF-8 word cases covered Latin, Cyrillic, CJK, combining marks, emoji and different separators sharing a leading byte. Another 264 cases exercised multibyte words and split delimiters near the VM limit. All 28 ASCII length checks passed. The [document probe](MRDocumentSearchProbe.cpp) fails on the original and passes here. Link it against the native core objects and libraries in place of the application entry point.
- ASan and UBSan passed the 1,080 digest groups, 288 UTF-8 word cases and 28 ASCII length checks with leak detection disabled.
- Staged macros read and reinserted `Größe` in two-window sessions with 260,000 and 420,000 repeated rows. Saved bytes matched. Adoption delivered all 55 messages in order. Conflicting edits preserved live text and delivered none. Independent timer, repeated close and analog clock checks passed.
- 39 terminal views with minimap matched phase 21. Large-file end, start and end navigation, word movement and repeated double-click selection passed. The working M1 executable also passed the terminal word tests for CRLF, LF and CR.
- Native builds, cursor probe and MRMac v1 suite including the compile sweep passed. On M1 the linker reported libraries built for macOS 26 against a macOS 15 deployment target (12 editor and 24 suite warnings). The N150 build had no compiler or linker warnings. PulseAudio refused the build notification in the headless session.

These tests cover the operations above. Other macro column commands keep their existing byte and visual column conventions. Whole-editor equivalence remains unverified.
