# Phase 6 — Jumping to the end during indexing

On the Intel N150 the first screen that showed the cursor at EOF, the
correct line and column, and the complete minimap took 654 ms after
Ctrl+End, down from 1,175 ms with the phase 5 cursor fix. The Apple M1
median fell from 906 to 452 ms. Phase 6 reached this screen sooner in
all seven paired rounds on each machine.

## Results

The table gives medians in milliseconds from the keystroke. The original
is `astra-63-test` (`80aa105`). The phase 5 baseline includes the cursor
fix in `7371e38`. Phase 6 is the commit adding this report. The
[42 measured trials](benchmark-minimap-jumps.csv) use the same input
and terminal size on both [native systems](benchmark-editor.md).

| CPU | Build | Cursor and minimap | Exact indicator | All three | Settled |
|---|---|---:|---:|---:|---:|
| M1 | Original | — | 579.543 | — | 0/7 |
| M1 | Phase 5 with fix | 905.670 | 879.002 | 905.670 | 7/7 |
| M1 | Phase 6 | 39.793 | 438.930 | 451.651 | 7/7 |
| N150 | Original | — | 764.667 | — | 0/7 |
| N150 | Phase 5 with fix | 1,175.113 | 1,118.000 | 1,175.113 | 7/7 |
| N150 | Phase 6 | 48.778 | 630.771 | 654.161 | 7/7 |

The original updated the position indicator but lost the cursor from
view. No trial reached the combined target during the 2.25 s observation
window. A speedup against the original for that target is undefined.
Compared with the phase 5 fix, the time to all three fell by 50.1% on
the M1 and 44.3% on the N150.

## Measurement

Each process opened the 1,000,000,000-byte enwik9 file in a 120 × 40
pseudoterminal with XML coloring, automatic bracket pairing, a leading
folding gutter and a trailing minimap of width four. The driver sent
Ctrl+End as soon as it read the first `mediawiki` text. It rotated the
build order across rounds and excluded one warmup per build. File caches
were left warm. These times exclude startup before the key and reflect
terminal output read by the driver. They do not measure physical display
latency or the time for all background work to finish.

The driver replayed timestamped reads with pyte. Each timing column
records the first observation of its condition. Empty fields indicate
that the condition was never observed.

- `cursor_ms` requires the visible cursor after the trailing space on the
  last text row. The cursor can disappear again in the original.
- `minimap_with_cursor_ms` also requires the indexed reference image.
  The driver compared a SHA-256 prefix over all 102 body cells including
  their attributes, across 34 rows and three columns. The marker column
  is outside this comparison.
- `exact_indicator_ms` requires the displayed position `13147026:107`
  independently of the cursor or minimap.
- `all_ms` requires all three conditions on the same screen.
  `settled_ok` records whether the combined target was reached and the
  cursor and minimap matched at the end.

## Why the early view changed

An M1 sample showed multiple pattern workers counting lines through the
same unindexed prefix. For an unfolded view beyond the known index the
editor now passes the byte offset of the first displayed line to each
snapshot task. Workers walk locally to their packets. At EOF the cursor
sets the relative last row so an independent length estimate cannot add
blank lines. Folded and indexed views retain their indexed lookup.
Packet directions, core assignment and result ownership are unchanged.

The line number can still be provisional when the minimap first appears.
A change of anchor or index mapping retires the provisional patterns.
During a repaint a row may briefly be blank while a new packet arrives.
The renderer reuses a previous row only when the document, geometry,
rendering mode and sampled line interval match. This prevents the old
end of the file from appearing after a jump back to the beginning.

## Validation

On each machine six sessions sent 51 alternating Home and End commands
with Ctrl held, including bursts at target intervals of 45 to 110 ms.
All 18 checkpoints per machine matched the indexed view, covering the
last destination of each burst and two subsequent jumps. Replay found
no opposite-end minimap with a visible cursor at either endpoint. A later
command sometimes overtook an intermediate draw.

Each native run also passed the following checks.

- 21 navigation scenarios with LF, CRLF and mixed endings covered early
  jumps, selection, intentional scrolling away from the cursor, free
  cursor positions beyond EOF and pending line requests.
- 51 settled viewport comparisons matched the phase 5 fix, including
  cursor and cell attributes, both minimap sides, widths 4, 7 and 12,
  scrolling, editing, undo, reflow and resizing.
- A snapshot probe compared 686,348 rows in 16,800 packets with a byte
  split of the input. Cases included split CRLF, CR, LF, UTF-8, tabs,
  embedded NUL, long lines, unterminated tails and edits after capture.
  A second probe compared 2,772,480 row lookups with a linear scan of
  source intervals in both rendering modes. AddressSanitizer and
  UndefinedBehaviorSanitizer reported no errors in the instrumented
  drivers and minimap unit. Leak detection was disabled.
- The cursor probe and MRMac v1 suite passed. Two accepted background
  macros each delivered all 55 deferred messages in order. Two document
  version conflicts delivered none. Saved content matched in all four cases.

Both native builds succeeded. The M1 linker warned about 12 libraries
built for a newer macOS than the deployment target. The temporary macro
probe also linked TVision twice. On CachyOS the optional build sound could
not connect to PulseAudio. These checks cover the workflows above and
leave other application behavior unverified.
