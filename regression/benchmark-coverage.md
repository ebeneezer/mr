# Phase 31 — Runtime coverage of the native editor

At `2e0c3a5`, the editor reached **226 of 247** Makefile C and C++ translation units on each host. Running the probes and additional component checks reached the remaining **21**. All 55 units without execution evidence in the [phase 28 inventory](benchmark-runtime-reads-audit.csv) ran on each host, 37 through the editor and 18 through additional checks.

The [per-unit counts](benchmark-coverage.csv) distinguish execution from changes to the source. Of the 247 inputs, 111 changed directly since `astra-63-test` and 136 retained their original contents. This measurement changes no runtime source. See the [native benchmarks](benchmark-final.md) for timings.

## Measured coverage

| Host | Workload | Units | Functions | Lines | Branch outcomes | Regions |
|---|---|---:|---:|---:|---:|---:|
| M1 | Editor | 226 | 3,694 | 41,770 | 19,824 | 33,341 |
| M1 | Combined | 247 | 4,330 | 51,067 | 25,855 | 42,536 |
| M1 | Mapped | 247 | 7,200 | 107,357 | 78,986 | 98,346 |
| M1 | Combined share | 100% | 60.14% | 47.57% | 32.73% | 43.25% |
| N150 | Editor | 226 | 3,703 | 41,883 | 19,709 | 33,435 |
| N150 | Combined | 247 | 4,333 | 51,119 | 25,699 | 42,597 |
| N150 | Mapped | 247 | 7,239 | 108,153 | 79,262 | 99,695 |
| N150 | Combined share | 100% | 59.86% | 47.27% | 32.42% | 42.73% |

One entered function and one executed line suffice to reach a unit. Coverage can therefore be shallow. The update installer exercised the unprivileged rejection path, the build continuation check rejected a request without a debugger action, and the snippet check used an editor without a registered snippet. No installation, privileged file operation or live debugger session was required. The counts leave extensive untested paths and cannot establish full functional equivalence.

## Workloads

Each group in the CSV denotes at least one entered function in that unit. Groups overlap. The combined column uses the union of the profiles.

| Group | Checks |
|---|---|
| `editor` | Native executable in pseudoterminals with isolated settings. Open the 1 GB XML input with coloring, bracket pairing, folding and minimap. Exercise scrolling, resizing, menus, help, search, replacement, comparison, wrapping, block indentation, undo, save, backup, hex editing and Unicode word navigation. Run cursor, keymap, drawing and modeless timer macros. |
| `probes` | Repository probes for BASIC, column blocks, cursor lines, document search, file saves, fold selection, keymaps, settings and workspace context. Run the MRMac v1 staging and compile checks against the instrumented objects. BASIC used executable fixtures for command construction. |
| `dialogs` | Dispatch editor commands, cancel modal dialogs, reject a discard confirmation and run an empty replace-all session. |
| `views` | Follow help history, change selection case in both directions and navigate an adopted two-window comparison while checking both source buffers. |
| `runtime` | Execute five MRMac debugger steps with variable snapshots. Check delayed message playback, a stale pane result, workspace codec round trips, offline MI quoting, inactive session state, terminal rendering, outline output, sidekick editing and the rejection paths above. |
| `operations` | Multi-file collection, repeated indentation, reflow, edited piece tables, file and PDF output, macro compilation, events and string execution. |
| `panes` | Exercise 200 cases each for file comparison, diagnostics and hex projection. Check cancellation, snapshot stability, offline variable and watch display, six hex pane roles and binary saves. |

The terminal comparisons matched the optimized build in 88 indentation views and 39 minimap views per host. The XML viewport matched the phase 30 fingerprint. Multi-file replacement saved the expected bytes under both UNIX and legacy text settings. Repeated timer close produced a log entry and the closed window's counter stopped advancing.

Four cross-host hex projection digests differed. The inspector displayed signed half-precision NaNs differently. A separate comparison of all 65,536 half-precision bit patterns in the native builds matched `astra-63-test` on each host. Only the 1,023 negative NaN encodings differed across hosts, displayed as `nan` on M1 and `-nan` on N150.

## Measurement and audit

1. Verify the 247 Makefile source inputs and 180 project headers against Git on each host. Build isolated native objects with Apple Clang 21.0.0 on M1 and Clang 23.1.5 on CachyOS N150. Append `-O0 -fprofile-instr-generate -fcoverage-mapping -fprofile-update=atomic` and link with `-fprofile-instr-generate`.
2. Link probes and temporary drivers with those same objects except `mr.o`. Compile driver entry points separately without profiling. Start with empty profile directories. Use a distinct `LLVM_PROFILE_FILE` prefix per group and `%m` for compatible counter merging. Exclude exploratory profiles. No timing data came from these runs.
3. Use `llvm-profdata merge -sparse` per group and again over all accepted profiles. Export each with `llvm-cov export -summary-only` against the instrumented editor. Retain only the 247 source paths. Exclude headers, probe code and libraries. Check the full export for executed functions beyond compiler-generated initialization in every unit. The final profiles produced no mismatch warnings.
4. The CSV has one row per host and source path. Filter `phase_28_m1` to `miss` for the historical gap list. The value `outside` marks units outside that earlier sample. Filter `functions_editor` to zero for the 21 additional units. For each host and metric, divide the sum of `*_combined` by the sum of `*_total`. Platform-specific compilation and toolchains yield different denominators.

Both instrumented builds succeeded. The N150 build had no warnings. The M1 build reported one unused function, `cleanHeaderComment`, and 12 linker warnings about dependencies built for a newer macOS target. The CSV preserves the measured counts. Temporary drivers and raw profiles are outside the repository.
