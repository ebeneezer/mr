# Phase 7 — Column blocks

The original column code rebuilt the line table after each target row.
Phase 7 walks the destination once per text version. A 256-row copy on
the N150 fell from 133.39 to 13.24 ms. Sliding a single row one cell
to the right went from 4.03 to 3.39 ms.

## Command timings

Each entry gives the median in milliseconds for nine paired runs on the
[native systems](benchmark-editor.md). The baseline is phase 6
(`afb135d`). Its block engine is unchanged from `astra-63-test`.
Both drivers use the same surrounding editor objects. This isolates the
block command from earlier changes to the rest of the application.

| Operation | Block rows | M1 before | M1 after | Speedup | N150 before | N150 after | Speedup |
|---|---:|---:|---:|---:|---:|---:|---:|
| Copy | 256 | 186.462 | 9.303 | 20.04× | 133.389 | 13.245 | 10.07× |
| Move | 256 | 175.483 | 11.871 | 14.78× | 145.258 | 19.007 | 7.64× |
| Copy past EOF | 128 | 82.632 | 4.285 | 19.28× | 66.571 | 6.295 | 10.57× |
| Shift right one cell | 1,024 | 112.899 | 99.633 | 1.13× | 175.420 | 157.060 | 1.12× |
| Copy | 1 | 2.803 | 1.542 | 1.82× | 3.203 | 1.929 | 1.66× |
| Move | 1 | 3.593 | 1.743 | 2.06× | 5.047 | 3.123 | 1.62× |
| Shift right one cell | 1 | 2.957 | 2.422 | 1.22× | 4.028 | 3.388 | 1.19× |

The [126 measured pairs](benchmark-column-blocks.csv) include process
peak RSS in KiB. Phase 7 finished sooner in 125 pairs. One single-row
shift on the M1 took longer. A 48.70 ms phase 7 M1 copy is included in
the median. Peak memory varied in both directions. For example, the
N150 median for a 256-row move rose from 23,112 to 23,140 KiB.

The temporary native driver ran each command in a fresh process, alternating
order after one excluded warmup pair per case. The timer covered
`runBlockOperation`, including preparation, application, cursor and block
updates. It excluded process startup, loading, terminal redraw, saving and
verification. Within every timed pair the output length, hash, cursor,
selection, undo depth, document version and resulting rectangle matched.
Undo restored the entire input. These inputs use ASCII to measure the
same operation and output on both builds.

Each input contains 8,192 copies of the following 79-byte line, starting
with a CRLF terminator and alternating with LF. The extension case uses
4,096 copies.

```text
abcDEFGHIJKL-0123456789-abcdefghijklmnopqrstuvwxyz-0123456789-abcdefg0123456789
```

The rectangle starts on row 2 and covers columns 4–12, inclusive.
Copy and move start at column 16 on row 4,097. Extension starts at column
16 on row 4,095. The horizontal shift targets column 5 on row 2.
All cases use insert mode with `DELETE_SPACE`.

## Correctness

- A deterministic driver exercised 7,200 cases per machine with copy,
  move, cross-window transfer, horizontal overlap, indent, undent and
  delete. It covered both gap policies and editing modes, reversed and
  single-row selections, read-only destinations, tabs, short rows, UTF-8,
  LF, CRLF, CR and mixed endings. Some fixtures split CRLF and UTF-8 across
  document pieces. Command success and error results agreed, and undo
  restored the original bytes in both windows.
- Refreshing 6,100 visible rectangles changed their row or column bounds
  2,993 times in phase 6 and zero times in phase 7 on each host. This is a
  count in the generated cases, not an estimate of user incidence.
- Corrected results intentionally differ from phase 6. A short line ending
  before the rectangle retains its prefix. A rightward overwrite that
  closes the source gap marks the actual output columns. A control build
  using the old fixed-byte projection matched the old algorithm with just
  these two corrections in all 7,200 cases on each machine.
- Internal transfers retain whole UTF-8 characters and trailing combining
  marks that TVision reports as zero-width. Tabs and partially covered
  wide characters still project to spaces. The system clipboard and PDF
  export retain their existing fixed-byte projection. The transfer tests
  do not establish full grapheme support.
- The native command driver and block engine passed AddressSanitizer
  and UndefinedBehaviorSanitizer with leak detection disabled. The rest
  of the linked editor used the normal build.
- Each native build passed 24 terminal scenarios with a four-column
  minimap. Checks covered keyboard and mouse, the existing refusal of
  overlapping mouse drops, reversed selection, typing, splitting a row,
  undo, joining lines above the last row, and saved bytes under UNIX and
  legacy text settings. A separate engine check combined a real last row
  with an explicitly virtual endpoint. Three more terminal sequences
  compared 39 views per host with phase 6, including both minimap sides,
  scrolling, editing and undo.
- The cursor probe and MRMac v1 suite passed. Two accepted background
  sessions per host delivered all 55 deferred messages in order. Two
  conflicts per host delivered none. Saved files matched expectations.

## Focused regression check

[MRColumnBlockProbe.cpp](MRColumnBlockProbe.cpp) exercises the public
window commands and rectangle refresh. It fails with the phase 6 block
object and passes with phase 7. Use a UTF-8 locale where the combining
acute accent has width zero. The unconfigured POSIX locale on the Linux
test host did not meet this precondition.

After a native build, run the following in the repository root with GNU
Make. The probe executable lives in the system temporary directory.

```sh
out=$(mktemp -d)
make -s -f Makefile -f - column-probe OUT="$out" <<'MAKE'
column-probe:
	$(CXX) $(CXXFLAGS) -I. -o "$(OUT)/column-probe" regression/MRColumnBlockProbe.cpp $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(LDFLAGS)
MAKE
LC_ALL=C.UTF-8 "$out/column-probe"
rm "$out/column-probe"
rmdir "$out"
```
