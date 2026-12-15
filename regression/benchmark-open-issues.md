# Phase 29 — Modeless focus, first launch and the Darwin debugger

## Fixed in MR — Tab traversal

A modeless window owns one content group. The tree and table belong to that group. Window-level Tab traversal never moved between these children in the [phase 27 investigation](benchmark-modeless.md). The window now sends traversal to the control owner, after checking explicit macro button bindings. The terminal Ctrl-I representation follows the same Tab binding. Shift-Tab selects the preceding child. The minimized path and control callbacks keep their existing ownership.

### Regression procedure

Start the shipped [tree and table demo](../mrmac/macros/utils/MmpTreeTableDemo.mrmac) in a 120 × 56 terminal. Use a fresh instance with the table selected. Check the callback text at each step.

| Input | Expected event |
|---|---|
| Down, Enter | Table row: syntax row 2 |
| Tab, Down, Enter | Tree node: app row 2 |
| Shift-Tab, Home, Enter | Table row: core row 1 |
| Double-click Commands | Tree node: commands row 3 |

Resize to 132 × 60 and restore. Verify the event log, current row and selection colors. Run a second time with a button bound to `<TAB>` and a callback that writes a distinct marker to the log. Tab must trigger the assigned button. Both machines passed the sequence, including two matching sets of 12 screen captures each and a separate explicit binding run.

Adjacent checks passed on M1 and N150. The analog clock continued ticking after another timer window closed. Repeated close produced a log entry. Automatic division-by-zero errors stayed out of the display. Background edits published 55 ordered messages after adoption and none on a version conflict for both LF and CRLF inputs. Foreground resume, cancellation, cursor navigation, save, backup, seven folding views, 39 minimap views and early jumps in enwik9 passed on each host.

## Located — M1 first execution after linking

The uninstrumented working checkout reached the full [modeless chart](ModelessProbe.mrmac) in 930.799, 164.650 and 162.346 ms on three consecutive runs. A separate copy without its adjacent runtime assets failed to reach the chart and was excluded. The diagnostic builds ran alongside the normal runtime assets.

Four separately linked native executables recorded the monotonic clock at the first statement of main. The parent recorded the same clock before launching the process and when reading the committed chart marker from the terminal. The temporary builds included distinct timestamp labels. [All 12 timings](benchmark-first-launch.csv) are in milliseconds.

| Sample | Launch to main | Main to chart | Launch to chart |
|---|---:|---:|---:|
| First execution of each link, median of 4 | 683.702 | 125.035 | 807.370 |
| Two further executions each, median of 8 | 44.453 | 119.785 | 165.227 |

Almost all additional latency precedes main. The interval includes process creation, loading and static initialization. The experiment cannot assign a cost to each component. No production timer or launch workaround was added.

## Open — Darwin GDB

The [native qualification](native-gdb-assertions.py) passed C and C++ on N150, including the mixed condition and thread selection. Both M1 fixtures ran directly. The experimental Darwin GDB again accepted the breakpoint but delivered no first breakpoint stop to the [MR session probe](MRNativeGdbProbe.cpp). In two additional standalone runs GDB requested a breakpoint at main with shell startup disabled. Both required termination after ten seconds. An initial trap was visible in the Darwin trace, followed by another wait without a breakpoint hit. No usable stop or frame reached MR.

The independent [LLDB-DAP checks](apple-dap-assertions.py) passed C and C++ on M1. The [phase 17 thread fallback](benchmark-bento.md) remains in place. Darwin GDB conditional assertions remain unqualified. No platform restrictions, backend selection or security settings changed.
