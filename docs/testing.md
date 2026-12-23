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

### AU direct SysEx input

The processor suite simulates an open AU port, malformed host fragments and
more duplicate packets than the host block can hold. It checks channel MIDI,
returning to None, checksum enforcement and the standalone and VST3 policies.
Run just this check with `D20ShellTest --au-sysex`.

For the optional local recording test use
`D20ShellTest --au-recording FIRMWARE_FOLDER PRESET_FOLDER RECORDING.mid`.
The fixture must contain the six DT1 messages in the Roland D-20-Bulk track.
The test fragments the direct messages, injects host echoes, runs both pacing
settings and compares original firmware RQ1 replies with the complete writes.
It simulates port delivery. Verify the installed AU separately in Logic with
a dedicated IAC bus. Keep recordings and ROMs outside the source tree.

## Startup defaults

The shell test uses a temporary ROM settings directory. Its public checks cover
the file size limit, truncation, digest and firmware rejection, confirmation
guards, and preservation of a valid file after failed verification.
Run the additional instrument tests with your own ROM folders.

```sh
./plugin/D20ShellTest --user-default "$FIRMWARE_DIRECTORY" "$PRESET_DIRECTORY"
```

This exercises standalone, AU and VST3 processor modes with a single isolated
Defaults folder, including bank/number selection, gain, a firmware RQ1 reply,
manual restore, launch preferences, DAW precedence and damaged-copy recovery.
Set `D20_DEFAULT_SCREENSHOTS` to an empty private directory to render Config at
75% through 250%. Screenshots can show local paths. Keep them outside Git.
For live acceptance, reopen a saved Logic project after changing the default
in standalone. Compare its saved patch with a freshly inserted AU.

## Project regressions (0.1.57)

Run `ctest -R '^project_regressions$' --output-on-failure` in a plug-in
build directory. The test uses synthetic firmware, an isolated settings
folder and generated memory patterns. It blocks startup after the default
read, queues competing project restores, checks a duplicate's complete
sound memory, and exercises writer contention and failed file replacement.
It also checks cancellation and late Config callbacks, route changes with
pending SysEx, and ordinary notes without a project-change notification.

The owned-ROM `--user-default` test additionally checks notification
coalescing, a panel edit with the editor closed, and retention of a mounted
floppy when applying a default. Physical CoreMIDI and Logic mouse delivery
remain separate acceptance checks.

## Multi-instance playback and memory checks

Run the optional stress test with locally owned ROMs. Supply absolute folder paths.

```sh
D20ShellTest --stress "/path/to/firmware" "/path/to/sound-roms"
```

The test makes 100 independent copies of an unchanged project state and restores
each playback instance twice. It renders three seconds of repeated chords per
pass with 64, 128 and 256 frame blocks. Eight processors run at 44.1 kHz, then
16 run at 48, 96 and 48 kHz. Each must produce finite, non-silent output with
no reported firmware faults, dropped blocks, dropped MIDI or underruns.

The final 48 kHz pass makes it easier to compare memory use after a rate change.
macOS reports resident memory for the whole process, including a source instance.
The three one-second editor checks service JUCE timers with a visible, hidden
and closed editor. They do not measure a DAW's window compositor. Compare timings
on the same machine with the same build settings. On Windows the C runtime
clock measures elapsed time. Offline rendering can wait for the worker, so
test real-time track capacity and audio latency separately in the target DAW.

The audio transport test fills all 64 input slots, wraps the shared payload
pool and checks release retries. Ordinary short MIDI events stay inline.
The pool reserves 512 KiB per instance and first touches its pages as larger
messages arrive. The DAW state cache retains one encoded snapshot per instance,
which can include a mounted floppy. Standalone saves still record a fresh time.

## Endurance and real-time diagnostics

Run the extended test separately with local ROMs.

```sh
D20ShellTest --endurance "/path/to/firmware" "/path/to/sound-roms"
D20ShellTest --callback-timing "/path/to/firmware" "/path/to/sound-roms"
```

The test restores and destroys 100 independent processors, then simulates device
restarts at 44.1, 48, 96 and 48 kHz with buffers of 64 through 1024 frames.
After a missed deadline the endurance driver schedules the next callback from
the current time to avoid an artificial burst. It schedules 300 callbacks per configuration and reports underruns and recoveries.
Scheduling depends on the OS and test load. This does not exercise a physical
driver. The final stage renders 30 minutes of simulated playback in one-minute
passes, alternating paced and unpaced synthetic SysEx transfers and saving
project state after each pass.

In **Config**, copy diagnostics after reproducing an audio problem. Render p95
and p99 are upper bounds in 50 microsecond bins for the last completed group
of 256 real-time blocks. Zero means there is no complete group yet. The final
25,600 microsecond bin includes longer times. Peak callback jitter measures
the largest deviation in block submission intervals from the preceding block's
duration. Over-budget counts blocks whose queue wait plus rendering exceeded
one block duration. Buffering can absorb a late block, so also check underrun
frames. A stalled worker warning indicates queued work with no recorded
progress for over 500 ms. Restart audio and retain the diagnostics if it recurs.

The separate `--callback-timing` test compares that pacing with a driver
that catches up immediately after a missed deadline. It tests 44.1 kHz/512
and 96 kHz/1024 with the original latency and one extra block, injecting
0, 30 or 55 ms of delay. Run it alone for a baseline. An intentional
catch-up burst may exhaust the buffer. Compare lost frames separately from
driver misses and dropped input blocks. These simulated runs cannot verify
a particular DAW, device or macOS audio workgroup.

Late and short intervals exceed 150% or fall below 50% of the previous
block duration. The last eight loss records show the first missing sample
and missing frame count. For matched blocks compare time available before
the loss with queue wait plus wall-clock render time. A short available
interval can indicate host catch-up. A large gap between wall and worker CPU
time can indicate scheduling delays. Windows CPU timing can round to zero.
The worker matches against 256 recent blocks. Details may lag or overflow
under load, so use the total underrun counter for the full stream.
A workgroup request indicates that the host supplied a group. JUCE does
not confirm whether macOS accepted membership.

## 0.1.60 recovery and envelope regressions

- **Floppy** — The test CLI simulates companion-folder recreation, renamed
  files, conflicting edits and interrupted extraction. Tests compare saved
  image bytes after shutdown and after simulated disconnects during preflight,
  writing and verification. Permission checks depend on the test account.
- **State** — Four simulated AU/VST3 processors restore different sessions
  concurrently. Other tests close during a blocked ROM read, reopen standalone
  settings after interruption and reject stale discard confirmations.
- **Audio** — A test scheduling hook counts repeated attach/detach transitions
  during buffer changes. The suspended-stream test deliberately submits an old
  MIDI block after panel activity changes the generation. The expected result
  is one rejected block, a generation increase of two and a successful restart.
  This reproduces a symptom. It cannot establish the cause of an earlier
  intermittent restart or verify live macOS workgroup membership.
- **TVA** — The D-20 synth runs dry with synthetic oscillator partials and
  zero-filled test storage. Tests compare zero and nonzero level 3, time
  key follow, velocity, short and sustained notes and independent partials
  across two parts. The 2 ms RMS windows guard the current renderer's
  response to the synthetic input. They are not a physical D-20 reference.

## 0.1.61 compatibility checks

Run CTest on the complete build. On macOS `native_state_AU` and
`native_state_VST3` load the local binary factories directly, without installing
them. They use AU ClassInfo and VST3 component streams for a synthetic bank.
The processor suite separately checks missing ROMs, malformed states, the full
memory arrays, standalone resume, User Default, interrupted input, stale
confirmations and repeated Config/Floppy navigation. Run
`ctest --test-dir build/juce -R d20_state_compatibility --repeat until-fail:10`
for repeated recovery checks. Confirm normal startup and failed relinking
manually as well. See [performance procedure](instance-performance.md) and
[the release checklist](release-readiness.md).
