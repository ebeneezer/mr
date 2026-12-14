# Phase 19 — Settings, profiles, workspace and themes

The [raw results](benchmark-settings.csv) compare the original `astra-63-test` (`80aa105`), phase 18 (`a7e1337`) and phase 19. For startup settings with 12 compiler and 12 file extension profiles, the N150 VM median fell from 63.50 to 36.47 ms. The M1 median fell from 47.21 to 30.13 ms. These times exclude process launch, file reads, normalization and painting the first frame.

All 312 main triples agreed on their result checksums and iteration counts within each host. Phase 19 had the lowest median in all 26 host and operation combinations. It finished ahead of the original in 311 triples and ahead of both earlier versions in 310. Two M1 VM runs took 43.84 and 55.71 ms, slower than phase 18 in those rounds. All three builds showed timing variation. A separate M1 VM repeat favored phase 19 in all 24 triples. The cause of the outliers remains open. The repeat does not replace any main run.

## Measurements

Times are medians in milliseconds for the entire batch. The ratios divide each baseline median by the phase 19 median. Wins count triples in which phase 19 finished first. The final column gives the median process peak in KiB in original, phase 18 and phase 19 order. It includes setup, verification and allocator overhead.

| Host | Operation | Calls per batch | Original | Phase 18 | Phase 19 | Original / 19 | 18 / 19 | Wins | Peak KiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| M1 | parse | 32 | 20.1636 | 20.2272 | 5.9660 | 3.38× | 3.39× | 12/12 | 15056 / 15088 / 14976 |
| M1 | classify | 160 | 14.7241 | 14.4873 | 6.6478 | 2.21× | 2.18× | 12/12 | 14632 / 14680 / 14568 |
| M1 | defaults | 15 | 13.3024 | 13.1158 | 10.1825 | 1.31× | 1.29× | 12/12 | 15040 / 15112 / 14992 |
| M1 | normalize | 2 | 5.3849 | 5.3158 | 1.9375 | 2.78× | 2.74× | 12/12 | 15504 / 15504 / 15176 |
| M1 | compiler | 1 | 12.8182 | 12.6875 | 1.4394 | 8.91× | 8.81× | 12/12 | 14944 / 15112 / 14880 |
| M1 | edit | 1 | 7.4709 | 7.4497 | 3.8782 | 1.93× | 1.92× | 12/12 | 15912 / 15832 / 15552 |
| M1 | vm | 1 | 47.2061 | 41.8083 | 30.1328 | 1.57× | 1.39× | 10/12 | 16752 / 16712 / 16536 |
| M1 | profiles | 30 | 8.0274 | 6.1446 | 2.9334 | 2.74× | 2.09× | 12/12 | 16720 / 16608 / 16504 |
| M1 | snapshot | 80 | 6.0642 | 6.0396 | 2.8200 | 2.15× | 2.14× | 12/12 | 15408 / 15496 / 15144 |
| M1 | workspace | 4 | 42.4683 | 42.1860 | 1.7721 | 23.96× | 23.80× | 12/12 | 15800 / 15952 / 14896 |
| M1 | diff | 8 | 6.4358 | 6.4269 | 3.4735 | 1.85× | 1.85× | 12/12 | 15296 / 15352 / 15168 |
| M1 | identical | 8 | 6.4729 | 6.4243 | 0.0164 | 394.80× | 391.83× | 12/12 | 15224 / 15256 / 14560 |
| M1 | theme | 60 | 26.0503 | 26.1384 | 18.1415 | 1.44× | 1.44× | 12/12 | 15144 / 15152 / 15152 |
| N150 | parse | 32 | 28.7347 | 28.9229 | 8.7365 | 3.29× | 3.31× | 12/12 | 18296 / 18250 / 18176 |
| N150 | classify | 160 | 17.4371 | 18.1956 | 9.3708 | 1.86× | 1.94× | 12/12 | 18310 / 18306 / 18200 |
| N150 | defaults | 15 | 9.5539 | 9.6818 | 6.0990 | 1.57× | 1.59× | 12/12 | 18304 / 18250 / 18180 |
| N150 | normalize | 2 | 9.7269 | 9.8626 | 2.7447 | 3.54× | 3.59× | 12/12 | 18362 / 18396 / 18156 |
| N150 | compiler | 1 | 26.8398 | 26.1214 | 2.1198 | 12.66× | 12.32× | 12/12 | 18386 / 18288 / 18188 |
| N150 | edit | 1 | 14.1631 | 14.3398 | 8.2621 | 1.71× | 1.74× | 12/12 | 18520 / 18472 / 18368 |
| N150 | vm | 1 | 63.4954 | 55.7015 | 36.4693 | 1.74× | 1.53× | 12/12 | 19540 / 19506 / 19506 |
| N150 | profiles | 30 | 12.2062 | 9.6216 | 5.0350 | 2.42× | 1.91× | 12/12 | 19552 / 19580 / 19484 |
| N150 | snapshot | 80 | 6.2951 | 6.3275 | 3.7959 | 1.66× | 1.67× | 12/12 | 18322 / 18380 / 18292 |
| N150 | workspace | 4 | 14.6067 | 13.8149 | 2.5966 | 5.63× | 5.32× | 12/12 | 18594 / 18574 / 18210 |
| N150 | diff | 8 | 9.0700 | 9.0487 | 5.8549 | 1.55× | 1.55× | 12/12 | 18510 / 18486 / 18388 |
| N150 | identical | 8 | 9.1990 | 9.0841 | 0.0173 | 532.36× | 525.71× | 12/12 | 18568 / 18544 / 18142 |
| N150 | theme | 60 | 5.8890 | 5.9343 | 4.1972 | 1.40× | 1.41× | 12/12 | 18440 / 18500 / 18286 |
| M1 | vm repeat | 1 | 45.7975 | 40.2412 | 28.3320 | 1.62× | 1.42× | 24/24 | 16704 / 16656 / 16504 |

## Workloads and timing boundaries

Native Clang builds used the project Makefile flags (`-O3`, GNU C++20) on Apple M1 and Intel N150. A temporary driver linked against each revision's core objects with the same version epoch (1796083376) and isolated home. Each version ran in a separate process. Each operation had one discarded warm-up triple, then two rotations through all six execution orders. The VM repeat used four rotations. The driver summed steady-clock intervals for each batch and read peak RSS with `getrusage`. It checked results outside those intervals except for accumulating key classifications. The CSV control column holds a checksum and iteration count. Paths and platform defaults can differ between hosts.

- **parse** reads a default settings source with 32 compiler profiles, 32 file extension profiles and 400 synthetic workspace records. Each pass includes a separate count of legacy edit profile directives. Each workspace path includes spaces and a doubled apostrophe.
- **classify** checks the key class and serialization flag for every canonical key, an unknown key, a padded mixed-case key and a repeated history key.
- **defaults**, **normalize**, **compiler** and **edit** run source normalization on canonical defaults, 16 profiles of each kind, 48 compiler profiles or 48 file extension profiles respectively. Compiler records define the profile and set flags, includes, target and version. File extension records define the profile, add an extension and set tab size, word wrap and line number position.
- **vm** resets the runtime model, compiles the canonical 12 + 12 profile source, executes it in startup mode, flushes staged keymap changes and clears the dirty flag. **profiles** reads both profile sets after startup. **snapshot** serializes a prepared snapshot with the same profile counts.
- **workspace** captures settings and preserves 512 existing workspace records per call in memory. The batch covers four calls. Disk writes and window restoration are outside the timing.
- **diff** compares the parse fixture with a modified version containing 31 profiles of each kind and 399 workspace records. **identical** passes the same string object twice. This best case isolates the equality shortcut and cannot predict the time for changed sources.
- **theme** parses the default theme into its assignment map and returns the upgrade flag.

## Verification

- On each host, 2,405 comparison outputs matched across all three revisions. Coverage included key classification, 240 normalization cases, 1,100 mutated source and change report cases, 140 additional workspace cases, 320 theme inputs, 500 compiler profile checks, startup VM state and 103 assignment sequences. A further 100 quote-heavy snapshots covered UTF-8, profile fields, dialog history and autoexec records.
- Isolated startup, save and restart checks exercised absent, empty, incomplete, older, duplicate, invalid and newer settings, version rejection, theme upgrades, clean and dirty saves, `SAVE_SETTINGS`, write failure with retry, explicit empty workspace replacement, and autoexec cleanup. The terminal tests checked each binary's own saved version. A path with an apostrophe and spaces reopened at line 2, column 2 with the same viewport behavior as phase 18.
- Outside startup, the VM rejected `MRSETUP`, logged the error and retained the setting. As in the original, the foreground runner returned success for the invocation. Its return value alone does not establish VM success.
- Both hosts passed the cursor probe, MRMac v1 suite, EMACS and WordStar restart checks, 39 minimap views with LF, CRLF and mixed endings, large-file jumps, the analog clock and a second timer with repeated close, and background adoption with 55 ordered messages on success and none on conflict.
- The comparison driver passed ASan and UBSan with 246 instrumented core objects per host and leak detection disabled. The driver uses a test executable in place of the application entry point. These checks do not cover every interactive or privileged startup path.
- Both native builds and nine incremental header dependency checks passed. The M1 clean build reported the existing unused `cleanHeaderComment` and 12 newer macOS library target warnings per link. Auxiliary macro links also reported duplicate TVision linkage. The N150 native build had no compiler or linker warnings. The audio signal could not connect to PulseAudio in the remote session. A temporary comparison fixture emitted an ignored trigraph warning on both hosts.

## Focused regression check

After the native build, run the following from the repository root with the same toolchain. The check covers workspace escaping and order, malformed input, legacy profile names, explicit field precedence and clearing a reused change report.

```sh
out=$(mktemp -d)
make -s -f Makefile -f - settings-probe OUT="$out" <<'MAKE'
settings-probe:
	$(CXX) $(CXXFLAGS) -I. -o "$(OUT)/settings-probe" regression/MRSettingsProbe.cpp $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(LDFLAGS)
MAKE
HOME="$out" XDG_CONFIG_HOME="$out" "$out/settings-probe"
```
