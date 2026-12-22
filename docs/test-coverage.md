# C++ test coverage measurements

## Latest measurement — 0.1.60 local testing

Apple LLVM on macOS measured the same 67 project-owned runtime files before
and after adding the recovery and envelope regressions. The public suite
passed 32 tests. The firmware MIDI test ran separately with private ROMs.
The combined measurement includes that test and the ROM-backed processor run.

| Phase | Lines | Regions | Functions | Branches |
| --- | ---: | ---: | ---: | ---: |
| Public before | 78.35% | 76.81% | 78.54% | 65.57% |
| Public after | 81.18% | 78.41% | 80.25% | 67.36% |
| Combined before | 86.73% | 85.93% | 85.62% | 75.18% |
| Combined after | 89.18% | 87.30% | 86.99% | 76.81% |

Combined coverage rose from 6,543 to 6,728 of 7,544 lines. FloppyManager.cpp
branch coverage increased from 46.6% to 67.6% and underrun_trace.h from
65.4% to 92.3%. Timing-dependent branches can vary between runs.

The new [TVA and recovery tests](testing.md#0160-recovery-and-envelope-regressions)
exercise real envelope code with synthetic data. Third-party code remains
outside the coverage percentages. Scheduling and drive fixtures simulate
the host and hardware. Windows, live CoreMIDI, real FluxEngine and physical
instrument validation remain separate.

## Historical measurement — 0.1.55

Measured 2026-12-08 Pacific time with Apple LLVM on macOS. Both runs cover the
same 52 project-owned runtime files in `src/` and `plugin/`.
The public run passed 27 CTest entries and skipped the firmware MIDI entry
that requires owned ROMs. The combined run adds successful ROM-backed
processor and firmware MIDI runs. Native CoreMIDI and real FluxEngine checks
were skipped. The floppy shutdown and retry tests use a simulated drive.

| Phase | Lines | Regions | Functions | Branches |
| --- | ---: | ---: | ---: | ---: |
| Public unit and component tests | 77.96% (4668/5988) | 74.60% (5680/7614) | 76.13% (558/733) | 63.52% (3956/6228) |
| Public plus owned-ROM integration | 88.73% (5313/5988) | 86.38% (6577/7614) | 85.54% (627/733) | 75.88% (4726/6228) |

The new regressions exercise a port change while a direct SysEx send is blocked,
consecutive undersized host MIDI buffers, and a partially written floppy that
retains its recovery image and rejects a retry against the changed disk. In
this scope, branch coverage reached 91.18% for direct SysEx output, 100.00%
for the host MIDI buffer, and 45.16% across floppy management operations.
Windows-specific branches require a separate run.

## Historical public-only measurement — 0.1.37 review

Version 0.1.38 adds the native boundary correction and separate parser tests.
The percentages below remain the measured 0.1.37 scope, not a new measurement
of the changed 0.1.38 source or private JUCE integration.

Measured 2026-11-22 using Apple LLVM on macOS, after correcting mixed-language
CTest object selection. Scope: 47 project-owned runtime files represented in
the test binaries under `src/` and `plugin/`. Dependencies, Python tests,
command-line utilities, ROM instructions and hardware fidelity are excluded.

| Phase | Lines | Regions | Functions | Branches |
| --- | ---: | ---: | ---: | ---: |
| Public unit/component tests; no owned ROM arguments | 74.66% (3020/4045) | 72.79% (4649/6387) | 70.85% (435/614) | 62.91% (3284/5220) |

26 public CTest entries pass; one optional firmware entry skips. The Python
suite passes 20 tests but is not an LLVM binary input. This is not complete
coverage, and no fresh combined-ROM percentage is claimed. The older combined
measurement below uses a different source scope and must not be compared as
though it were the same denominator. The actual current owned-ROM processor
run passed separately without coverage instrumentation.

See [testing and reproduction](testing.md) and the [public-readiness review](release-readiness.md),
including the newly confirmed pre-adapter JUCE SysEx assembly gap. Public tests
of the adapter's partial timeout do not establish that a native backend forwards
partial callbacks. Instrumentation cannot prove untested dependency behavior.

## Historical measurement — 0.1.25

The following percentages and uncovered-branch counts describe that earlier
source revision, not the current 0.1.37 implementation.

Measured 2026-11-14 with Apple LLVM 21 on macOS. **Coverage is not 100%.**

The repeatable workflow instruments project-owned C++ and reports the union of
40 runtime files present in the selected test binaries under `src/` and
`plugin/`. JUCE, the upstream CPU/LA32 implementations, test code and unbuilt
utilities are excluded from these totals. This does not measure executed ROM
instructions, hardware fidelity, Windows branches or in-DAW acceptance.

## Overall results

| Test phase | Lines | Regions | Functions | Branches |
| --- | ---: | ---: | ---: | ---: |
| Public unit/component tests; no owned ROM arguments | 67.68% (2358/3484) | 63.96% (3312/5178) | 64.30% (326/507) | 54.99% (2305/4192) |
| Public plus owned-ROM/processor/FluxEngine integration | 90.56% (3155/3484) | 86.96% (4503/5178) | 84.22% (427/507) | 77.98% (3269/4192) |

The public run passes 23 suites; its 24th test explicitly skips without owned
ROM arguments. The combined run then executes the actual processor and firmware
MIDI/Tools tests with verified private ROMs and [FluxEngine](https://github.com/davidgiven/fluxengine). The unavailable
CoreMIDI server is explicitly skipped; physical ports and DAW routing are not
counted as accepted. Concurrency scheduling can slightly vary some branch hits.

## Tools detail

| Component | Unit lines | Unit branches | Combined lines | Combined branches |
| --- | ---: | ---: | ---: | ---: |
| Parser, reports and MIDI exporter | 100.00% | 93.08% | 100.00% | 93.59% |
| Background Tools worker | 98.53% | 81.52% | 98.53% | 88.04% |
| Read-only current-instance adapter | 100.00% | 88.46% | 100.00% | 88.46% |
| ROM SHA-256 identifier | 100.00% | 100.00% | 100.00% | 100.00% |
| State codec | 98.57% | 88.46% | 98.57% | 91.03% |
| Bounded floppy/metadata read | 100.00% | 90.00% | 100.00% | 90.00% |
| CLI pipe/deadline helper | 100.00% | 81.25% | 100.00% | 81.25% |

The original parser/exporter unit baseline was **96.46% lines / 60.89%
branches**. The 0.1.23 result reached 100% / 93.55% by adding tests. This release
also optimizes parser implementation and adds bounds checks; branch denominators
changed, so small percentage changes do not imply lost coverage of the same paths.

The previous 0.1.23 whole measured scope was 38 files: 66.78% lines / 53.88%
branches in public tests and 89.80% / 76.18% including firmware integration. The
current 40-file scope adds bounded file and CLI helpers and updated runtime code.

Line coverage alone is particularly weak for the compact source layout. LLVM
branch/region counts are included, but shared validation helpers also mean that
a covered error helper does not prove every individual failure scenario.

## Added validation

- Reports: independent expected System/Patch/Timbre/Tone/Rhythm values, assigned
  tones, temporary-tone stride, PCM names, signed/bias displays, invalid values,
  partial coverage, JSON control escaping and CSV quote/newline escaping.
- Archival inputs: complete/split/escaped SysEx in MIDI, running status,
  extended headers, malformed lengths/statuses/VLQs, missing or conflicting data,
  native mirrors, missing interval boundaries, invalid notes/indexes/tempo/setup
  and pattern lengths, long metadata, input/frame/event resource limits.
- Snapshots: retained versus temporary data, capture identity, bad event origins,
  valid/invalid tempo and rejection of incomplete data.
- Worker: controlled blocking readers, timeout/retry, cancellation, stale-result
  isolation, four-reader quota/release, prompt destruction and busy/stopped
  rejection. Test readers are injected dependencies; production retains its
  ordinary reader and ten-second default.
- Real file failures: unavailable sources/folders, permission-denied reads and
  temporary writes, output overwrite protection, invalid ROM hashes, preserved
  source bytes and retained previous results. Permission tests ran on this
  non-root macOS user; they explicitly skip if permissions cannot be enforced.
- Actual firmware: background current-instance export obtains its already-loaded
  owned ROM, decodes all 64 factory/user patterns into separate two-track SMFs, and leaves
  RAM, ticks and generation unchanged. Existing RQ1, pattern audio-dispatch and
  sequencer MIDI OUT comparisons remain separate acceptance assertions.
- Five existing timer/ADC/panel tests previously run through Make are now also
  registered with CTest and included in the coverage workflow.

## Hardening found during the audit

The worker now catches unexpected non-standard exceptions instead of allowing
them to terminate its thread. Failed jobs preserve the previous document, report
and preview as one coherent result. A captured mounted-floppy inventory remains
selectable even when the first native file cannot be decoded. No firmware or
MIDI decoding rules were altered by this coverage work.

## Optimization-pass regressions and sanitizers (0.1.24)

Additional tests cover hostile encoded-size declarations before allocation,
outgoing malformed state, bounded actual-byte reads, exact limits and missing
files, timeline-gap recovery with unchanged retained RAM, capture identity and
lightweight clock equivalence, unsafe/malformed/oversize floppy indexes and
symlinks with unchanged mounted/external media, and rejected external-save
queue reporting. A controlled CLI fixture covers output above pipe capacity,
output-limit rejection, nonzero exit diagnostics, a silent timeout and literal
argument handling. Real FluxEngine integration verifies the ordinary workflow.

A separate Debug ASan+UBSan build passes all **22 core suites** and the actual
**JUCE component suite** (23 public suites total). The initial sanitizer run
exposed excessive worker-stack use in the by-value firmware loading path; owned
firmware results reduce the unoptimized worker frame from 725,264 to 198,896 bytes
and the failing tests pass. The ROM fixture's outer completion wait permits
instrumented CPU execution; production read deadlines are unchanged. LeakSanitizer
is unsupported by this Mac runtime, so `ASAN_OPTIONS=detect_leaks=0` is explicit.
These tests do not establish leak freedom or sanitizer-clean physical/DAW runs.

The new bounded-read and CLI helper files each reach 100% executable lines.
Unreached branches still include a mid-stream OS read error, process/thread
creation failure, and a child that does not terminate after its output closes.
The codec's post-decoder size guard is retained even though the preflight now
makes an inconsistent decoded size unreachable with the current JUCE decoder.
No guards were removed merely to raise the coverage percentage.

See [the audit](validation-audit.md) for changes, memory/function cross-references,
measured parsing/stack improvements and limitations.

## Remaining gaps

The native All fixture finding is resolved by the 0.1.25 variable-layout and
buffer-source corrections. Original-ROM tests now cover 43,008-byte and 52,224-byte
All save/extract/load, Sound/Rhythm identity, 1,602 recorded notes, live capture
before Save/after Load and original MIDI OUT comparisons. Unit tests cover
variable extents, page alignment, partial/no padding, long intervals, invalid
source/gap pointers and staged/recording buffers. Both the parser and snapshot
adapter have 100% executable lines; branch coverage remains incomplete. See
[native All evidence and dense timing limits](native-all-layout.md).

The largest combined gaps are:

| File | Uncovered branch outcomes |
| --- | ---: |
| `plugin/PluginEditor.cpp` | 273 |
| `src/host_session.cpp` | 143 |
| `src/floppy_controller.h` | 29 |
| `plugin/FloppyManager.cpp` | 49 |
| `src/la_renderer.cpp` | 55 |
| `plugin/PluginProcessor.cpp` | 48 |
| `src/d20_tools.cpp` | 50 |
| `src/machine_boards.h` | 41 |

These include file-picker and management-button callbacks, additional floppy
controller and transport recovery combinations, renderer failure conditions,
snapshot/factory-future timeouts, source streams failing/changing mid-read,
thread/allocation failures and final output-publication failures. Some guarded
factory-pointer failures cannot be reached through the accepted fixed ROM hash.
Guards were not removed or excluded merely to reach 100%.

I deferred the in-DAW checks for this run. Further GUI/platform/hardware work
must be reported separately; the higher combined percentage is not unit-only
coverage and is not a claim that all native hardware behavior is proven.

## Reproduce and inspect

```sh
python3 -m tools.coverage --juce-source /path/to/JUCE

python3 -m tools.coverage --juce-source /path/to/JUCE \
  --firmware-dir /path/to/firmware \
  --preset-dir /path/to/preset-and-PCM \
  --fluxengine /path/to/fluxengine
```

The isolated `build/coverage` configuration does not instrument the normal
release bundles. `--no-build` is only for already-current matching instrumented
binaries. Sources are fingerprinted and changes during collection abort the
report rather than presenting stale coverage.

Generated outputs:

- `build/coverage/reports/unit/{summary.json,summary.txt,html/index.html}`
- `build/coverage/reports/combined/{summary.json,summary.txt,html/index.html}`
- Timestamped public/private test logs and profiles under
  `build/coverage/profiles/`.

Apple LLVM emits unused-inline mapping diagnostics with hash zero when merging
several test executables. Logs are preserved and LLVM deduplicates those mappings
against their real records. The workflow rejects nonzero profile/source hash
mismatches, separates diagnostics from JSON, and records source SHA-256 values.
The measured files and counts are available in each summary; dependencies are
not silently added to the denominator.

## Sanitizer reproduction

```sh
cmake -S . -B build/audit-sanitize -DD20_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Debug \
  '-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer' \
  '-DCMAKE_C_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer' \
  '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined'
cmake --build build/audit-sanitize -j4
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir build/audit-sanitize --output-on-failure

cmake -S . -B build/audit-sanitize -DD20_BUILD_PLUGIN=ON \
  -DD20_JUCE_SOURCE_DIR=/path/to/JUCE
cmake --build build/audit-sanitize --target D20ShellTest -j4
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir build/audit-sanitize -R '^juce_shell$' --output-on-failure
```

## Input parser fuzzing

The opt-in libFuzzer harness in `tests/input_fuzz.cpp` exercises the session
codec, MIDI/SysEx parsing, and the Tools native file parser. On macOS, set
`d20_juce_modules` to the `d20-juce-source/modules` directory in a configured
plug-in build and use Clang with libFuzzer, ASan and UBSan available.

```sh
clang++ -std=c++17 -O1 -g -DNDEBUG -fno-omit-frame-pointer \
  -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined \
  -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_USE_CURL=0 \
  -Iplugin -Isrc -I"$d20_juce_modules" \
  tests/input_fuzz.cpp plugin/StateCodec.cpp src/d20_tools.cpp \
  "$d20_juce_modules/juce_core/juce_core.mm" \
  "$d20_juce_modules/juce_core/juce_core_CompilationTime.cpp" \
  "$d20_juce_modules/juce_cryptography/juce_cryptography.cpp" \
  -framework Cocoa -framework Foundation -framework IOKit -framework Security \
  -o /tmp/d20-input-fuzz
ASAN_OPTIONS=detect_leaks=0 /tmp/d20-input-fuzz -runs=20000 -max_len=524289
```

To seed deeper paths, supply a corpus directory containing synthetic fixtures
prefixed by a single selector byte. Use 0 for a saved-state XML document, 1 for
a SysEx stream, and 2 for a native floppy file payload. Keep generated corpora,
ROMs, and private sessions outside the repository.
