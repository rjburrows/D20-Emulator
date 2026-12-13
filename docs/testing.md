# Testing and evidence limits

The suite is substantial but **not complete behavioral coverage**. Public
synthetic tests, owned-ROM integrations, coverage measurements and manual
acceptance answer different questions. A passing public run cannot prove that
actual firmware renders correctly or that an installer works on another OS.

## Public unit and component tests

Requirements and core/app build commands are in the [README](../README.md).
Run CTest with the configuration explicitly specified on multi-config platforms:

```sh
ctest --test-dir build/juce -C Release --output-on-failure
python3 -m unittest discover -s tests -p 'test_*.py' -v
```

CTest registers the full Python suite for both core-only and JUCE builds.
Python tests cover ROM-input validation with synthetic bytes, trace capture,
relay/parser helpers, packaging exclusion/version/architecture guards, and
mixed-language LLVM coverage input selection. No Roland images are fixtures.

| Layer | What the tests exercise |
| --- | --- |
| Machine/devices | ROM ownership, reset/instance isolation, deterministic chunks, timers, ADC/ports, keyboard matrix, floppy status/protection/errors |
| Audio/MIDI worker | Sample clocks, transport queues, generations, timeline recovery, note/parameter bridges, bounded readers, cancellation and faults |
| SysEx | Frame/checksum/size checks, FIFO ordering, queue pressure, pacing, interrupted sources, timeouts, diagnosed stops/reset and host integration |
| Tools | Native/MIDI/SysEx parsers, malformed/resource-limited inputs, exports, mappings and output safety |
| Actual JUCE processor | Synthetic state codec, bad/missing ROM paths, lifecycle/editor, source queues, file/CLI failure paths and multiple instances |
| Packaging | ROM/user-data exclusion, source selection, executable architecture/version checks, manifest/ZIP behavior and macOS distribution generation |

With JUCE enabled, a public run currently has 28 CTest entries: 24 core C++
component suites, one Python suite, one JUCE processor suite, one native SysEx
boundary suite and one optional
firmware-MIDI entry. The last returns **77 / skipped** without ROM arguments;
it is not a firmware pass. Core-only registers the first 25 entries. C++ tests
use throwing checks, so validation remains active in Release builds.

## Optional owned-ROM integration

These tests read external, validated ROMs and create temporary test outputs.
Never commit the images or generated musical data. After building JUCE:

```sh
build/juce/plugin/D20ShellTest "/absolute/path/to/firmware" "/absolute/path/to/presets"
build/juce/plugin/D20MidiOutputTest "/absolute/path/to/firmware" "/absolute/path/to/presets"
```

For a Visual Studio build use the executable under `plugin/Release/` and append
`.exe`. `D20ShellTest` adds original-firmware boot, sound/MIDI, multiple-instance,
saved-state, Reverb OFF restoration and stream-change checks when supplied ROMs.
`D20MidiOutputTest` exercises firmware output and Tools comparisons. Optional
physical CoreMIDI/[FluxEngine](https://github.com/davidgiven/fluxengine) checks explicitly report unavailable dependencies.
Set `D20_TEST_FLUXENGINE` to an installed executable to include CLI integration.
Standalone audio hardware and a DAW are not exercised by these headless tests.

Further CPU/firmware, reverb, SysEx, rhythm and disk probes are built as separate
executables or invoked through the Unix Make targets and Python wrappers.
See the feature-specific evidence documents for their arguments and private
fixtures; they are not all silently counted in the default public CTest total.

## Coverage and sanitizers

[Coverage](test-coverage.md) documents reproducible LLVM measurement and
ASan/UBSan commands. The 0.1.55 macOS measurement over 52
project runtime files is **77.96% lines and 63.52% branches** for public tests, and
**88.73% lines and 75.88% branches** with owned-ROM integration. Earlier
measurements are kept with their original source scopes.
The coverage tool excludes Python interpreters from LLVM object inputs. It
does not measure upstream cores, executed ROM instructions or hardware fidelity.

The latest review runs are recorded in [release readiness](release-readiness.md).
Sanitizers only cover the configurations and paths actually executed. macOS
LeakSanitizer is disabled explicitly when unsupported; do not infer leak freedom.

## CI and manual acceptance

One [GitHub workflow](../.github/workflows/package.yml) runs Python and CTest,
builds native Windows x64/macOS universal binaries, packages without ROMs, and
collects both platforms. It runs manually, on pushes to main, and on pull
requests. A configured workflow is not evidence of a successful hosted run.

Before advertising tested binaries, verify clean install/upgrade/uninstall,
ROM relinking, standalone audio/MIDI, DAW scan/state recovery, repeated audio
device changes and direct-port SysEx on each supported platform. Test Intel
execution and the oldest macOS target separately. Physical D-20 audio/timing,
bidirectional hardware dumps and disk exchange remain separate acceptance work.
UI callbacks, OS read/process failures and timing/concurrency combinations are
not exhaustively covered. See the current development plan for remaining goals.
The stock-JUCE assembly gap found in the 0.1.37 review is corrected in 0.1.38.
The separate `D20MidiBoundaryTest` exercises the actual prepared parser classes,
idle worker timeout and reset/replay; see [native MIDI boundary](native-sysex-boundary.md).

### Idle processor measurement on macOS

Run `D20_TEST_IDLE_BENCH=1 build/juce/plugin/D20ShellTest` with a Release build.
The test uses isolated ROM settings and measures 1, 8 and 16 unloaded processors
without editors or audio callbacks. Each row reports CPU time over two seconds
and resident memory for the entire process. Compare runs on the same machine.
Use a DAW with loaded ROMs for playback and latency measurements.
