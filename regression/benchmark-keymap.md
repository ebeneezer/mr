# Phase 18 — Keyboard input and keymap profiles

The [raw measurements](benchmark-keymap.csv) compare `astra-63-test` (`80aa105`), phase 17 (`f3d23e3`) and phase 18. All 264 same-host triples produced matching controls. Phase 18 finished ahead of both earlier builds in all 240 triples for changed paths and in 9 of the 24 control triples for direct trie lookup.

The times cover batches of in-process operations. The edit batch ends at resolution and excludes command execution, document mutation, terminal I/O and redraw. On the N150 the median fell from 62.662 to 4.614 ms per 16,384 inputs, a saving of about 3.54 microseconds per input against the original.

## Results

Each table reports median milliseconds over 12 triples. Speed ratios divide each baseline median by the phase 18 median. The last column counts phase 18 wins against phase 17.

### Apple M1, macOS

| Batch | Original | Phase 17 | Phase 18 | vs original | vs phase 17 | Wins |
|---|---:|---:|---:|---:|---:|---:|
| Decode 8,192 events | 17.867 | 18.876 | 1.353 | 13.21× | 13.96× | 12/12 |
| Parse 32,768 tokens | 25.740 | 25.701 | 3.297 | 7.81× | 7.80× | 12/12 |
| Resolve 16,384 edit keys | 34.374 | 33.677 | 2.992 | 11.49× | 11.26× | 12/12 |
| Resolve 42,496 profile tokens | 32.007 | 24.130 | 15.657 | 2.04× | 1.54× | 12/12 |
| Direct trie lookup ×32,768 | 2.630 | 2.567 | 2.564 | 1.03× | 1.00× | 5/12 |
| Rebuild trie ×12 | 5.790 | 5.987 | 2.508 | 2.31× | 2.39× | 12/12 |
| Validate 2,048 bindings | 15.969 | 16.248 | 0.488 | 32.75× | 33.32× | 12/12 |
| Canonicalize 2,048 bindings | 18.127 | 18.085 | 0.644 | 28.13× | 28.06× | 12/12 |
| Canonicalize bundled profiles ×100 | 6.677 | 6.663 | 1.757 | 3.80× | 3.79× | 12/12 |
| Load settings text | 73.248 | 73.505 | 29.900 | 2.45× | 2.46× | 12/12 |
| Emit MRMac source ×12 | 20.254 | 20.254 | 3.538 | 5.73× | 5.73× | 12/12 |

Median process peak RSS for the load trial in KiB, in build order, was 16,640.0, 16,768.0, 16,304.0.

### Intel N150, CachyOS

| Batch | Original | Phase 17 | Phase 18 | vs original | vs phase 17 | Wins |
|---|---:|---:|---:|---:|---:|---:|
| Decode 8,192 events | 30.087 | 29.603 | 1.711 | 17.58× | 17.30× | 12/12 |
| Parse 32,768 tokens | 32.188 | 31.262 | 4.459 | 7.22× | 7.01× | 12/12 |
| Resolve 16,384 edit keys | 62.662 | 58.507 | 4.614 | 13.58× | 12.68× | 12/12 |
| Resolve 42,496 profile tokens | 41.087 | 30.262 | 20.953 | 1.96× | 1.44× | 12/12 |
| Direct trie lookup ×32,768 | 3.875 | 3.844 | 3.864 | 1.00× | 0.99× | 4/12 |
| Rebuild trie ×12 | 6.298 | 6.236 | 3.451 | 1.82× | 1.81× | 12/12 |
| Validate 2,048 bindings | 27.969 | 27.301 | 0.689 | 40.57× | 39.60× | 12/12 |
| Canonicalize 2,048 bindings | 29.944 | 28.031 | 1.096 | 27.33× | 25.58× | 12/12 |
| Canonicalize bundled profiles ×100 | 10.992 | 11.163 | 3.391 | 3.24× | 3.29× | 12/12 |
| Load settings text | 55.412 | 53.337 | 11.726 | 4.73× | 4.55× | 12/12 |
| Emit MRMac source ×12 | 17.043 | 16.700 | 6.029 | 2.83× | 2.77× | 12/12 |

Median process peak RSS for the load trial in KiB, in build order, was 19,052.0, 19,070.0, 18,742.0.

The direct lookup code was unchanged. The N150 control median rose by 0.021 ms per batch against phase 17. There was no consistent gain in this control on either system. RSS includes setup and output verification in the same process. The numbers cannot isolate the storage cost of one operation.

## Method

- Temporary native C++ drivers used the corresponding MR core objects and the Makefile optimization flags. Each build ran in a separate process. After one discarded warm-up triple for each host and batch, the six possible build orders ran twice. No other MR test ran during timed trials.
- The three driver builds used the same persistence version (`MR_BUILD_EPOCH=1796083376`). Different version stamps initially changed the serialized output. Controls contain a result checksum and the count of tokens in the WordStar pass. Compare checksums within a host because standard library shuffles can differ between hosts.
- The decode batch cycles through 18 codes and seven modifier states, including unrecognized input. Token parsing mixes named keys, aliases, legacy modifier forms and invalid input. Edit input cycles through lowercase letters, a space and a period in the WordStar edit context. The profile batch feeds 256 passes of 166 tokens in binding order into the resolver, including pending state. Event and resolver batches include result checksums.
- The synthetic profile contains 2,048 unique four-key edit sequences beginning with `Ctrl+K`, followed by three base-26 letters. Action IDs cycle in catalog order. The bindings are shuffled with an MT19937 seed of 464. Direct lookup covers 16 passes. Validation, canonicalization and loading each process the profile once. The stock batch uses all three profiles in the supplied `wordstar.mrmac`.
- Load parses an in-memory MRSETUP string including untrusted canonicalization. Save generates executable keymap source. These measurements exclude the file dialog, version gate, filesystem and VM playback. Validation, canonicalization, load and save stop timing before output checks.

## Implementation and checks

- Decode the normalized TVision key once, append token text directly and use a compile-time action index while keeping catalog order. The resolver reads and updates context-specific sequences under the VM lock. Action dispatch follows lock release.
- Validation links identical context and sequence pairs in source order. Canonicalization indexes accepted rows while retaining original order, duplicate descriptions and the first conflicting row. Inserting sorted pointers can still shift many pointers in reverse order. Duplicate-heavy inputs can require a quadratic number of diagnostics.
- File and settings scans advance over borrowed text. The Key Manager checks versions before importing a draft and continues to apply it through the VM. Both output formats share payload escaping.
- On each host, 1,407 comparison groups matched both references, including 60,000 token mutations, five supplied files, 42 damaged inputs, 1,300 generated profile cases, 54 resolver cycles and four malformed pending states. Checks cover diagnostics and order, serialized text, trie decisions and resolver results. Another 17 checksum groups cover 65,536 raw codes under 16 modifier combinations and 65,000 additional mixed states.
- Version checks matched the previous dialog implementation on 2,048 inputs per host. Draft tests covered missing, older, current, future and malformed versions, both assignment forms, quoted text, profile switching, dirty flags and fallback to built-in keys.
- With isolated settings, terminal runs loaded the WordStar file, selected profiles, saved and restarted. Both builds agreed on Ctrl+E in WordStar and Emacs, WordStar two-key commands, Escape and invalid continuations. The edited document stayed byte-identical.
- Each host matched 39 phase 17 screen states including the minimap under LF, CRLF and mixed endings. Navigation in the 1 GB file passed. Background macros delivered 55 ordered messages after successful adoption and none on conflict. The analog clock kept running after the second timer window closed. Repeated close passed.
- Native builds, cursor and keymap probes, and the MRMac v1 suite passed on both machines. ASan and UBSan passed the comparison and event checks with instrumented MR objects and leak detection disabled.
- The M1 native link reported 12 macOS deployment-target warnings (target 15, libraries built for 26). The macro suite reported 24 and the keymap probe 12. Auxiliary macro drivers also reported duplicate TVision library arguments. The N150 build had no compiler or linker warnings. The PulseAudio build notification could not connect.

## Focused regression check

[MRKeymapProbe.cpp](MRKeymapProbe.cpp) checks first-conflict selection, duplicate updates, independent editor and dialog sequences, cancellation, invalid continuation and pending-state reset. Run after a native build with GNU Make.

```sh
out=$(mktemp -d)
make -s -f Makefile -f - keymap-probe OUT="$out" <<'MAKE'
keymap-probe:
	$(CXX) $(CXXFLAGS) -I. -o "$(OUT)/keymap-probe" regression/MRKeymapProbe.cpp $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(LDFLAGS)
MAKE
HOME="$out" XDG_CONFIG_HOME="$out" "$out/keymap-probe"
```
