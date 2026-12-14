# JUCE integration shell

The integration sources follow Di-111's pinned CMake/lifecycle pattern
(see `upstream.md`) and JUCE's official AudioPlugin CMake example. One shared
processor/editor target produces Standalone and VST3, plus AU on macOS, with a D-20-specific
bundle ID and plugin codes. The build does not install plugins automatically.

## Current implementation (0.1.38)

The shared processor implements melodic/rhythm audio and optional BOSS reverb,
original panel/sequencer workflows, host MIDI and bidirectional SysEx, native
floppy management and Tools inspection/export. Config, SysEx, Floppy and Tools
open asynchronous editor-owned dialogs. All 39 physical caps and two sliders
are connected; the keyboard now sends native local scanner events, while the
bender remains decorative. Part activity overlays use firmware voice ownership. The worker executes from
host sample timing, with bounded idle advancement after panel/SysEx activity.
Host state includes retained battery RAM, temporary melodic sounds, master volume and a private floppy
snapshot. Current contracts and limits are in [Machine API](machine-api.md),
[state persistence](session-persistence.md) and [the validation audit](validation-audit.md).
Ordered incoming SysEx and restored Reverb OFF audio corrections are described
in [incoming SysEx](sysex-input.md) and [restore/audio](restore-audio.md).
The older shell checkpoint below is retained as development history.

## Build prerequisites and commands

Requires CMake 3.22+, Python 3.10+, a C/C++17 toolchain and a local JUCE 8
source checkout. Use unmodified JUCE 8.0.15: the build creates a private checked
copy with the [bounded MIDI integration](native-sysex-boundary.md). An installed
prebuilt JUCE package cannot supply this correction. No automatic dependency
download is performed and the original checkout is not modified.

```sh
cmake -S . -B build/juce -DCMAKE_BUILD_TYPE=Release -DD20_JUCE_SOURCE_DIR=/absolute/path/to/JUCE
cmake --build build/juce --config Release -j4
ctest --test-dir build/juce -C Release --output-on-failure
```

For only the machine/worker tests, omit JUCE:

```sh
cmake -S . -B build/core -DD20_BUILD_PLUGIN=OFF
cmake --build build/core
ctest --test-dir build/core --output-on-failure
```

The existing Make workflow remains independent of CMake and JUCE.

## Historical 0.1.0–0.1.2 behavior

Open the editor and choose the A/B/C firmware folder and the preset ROM
folder. The loader checks exact lengths and SHA-256 values for the supported
A/B 1.12, C 1.11 and preset dumps, interleaves B-even/A-odd and queues a boot.
These are the same identities as `tools/probe.py`. No ROM bytes are bundled
or saved in host state. PCM ROMs will be required when synthesis is added.

The processor owns a `HostSession`, which owns a worker thread. That thread
is the sole owner/caller of its machine. Load, cold/warm reset and Multi/Perf
commands use a bounded eight-command FIFO. The editor reads copied snapshots
through a mutex; the audio callback never takes that mutex or calls the
machine, loader or filesystem. Closing/reopening an editor preserves the
processor's machine. Instance destruction joins its worker, dropping commands
that have not started and finishing the bounded command in progress.

Boot/reset advances six emulated seconds; each panel press holds SW13 for
120 ms then settles to two seconds. The machine pauses between commands,
matching the diagnostic harness rather than running from the host sample
clock. Multi/Perf acts on the current machine without rebooting. Cold reset
clears battery RAM; warm reset retains it and the firmware's selected mode.

The editor displays the real LCD character rows with a system monospaced
font. Rendering the original uploaded custom glyphs remains to integrate.
Missing/corrupt ROM errors are shown without replacing a running session.
Controls are disabled while a command is executing.

Audio output is deliberately silent. In 0.1.2, short host MIDI events and
sample-clock timing feed the worker and original firmware; MIDI OUT/SysEx
remain unfinished. See [host MIDI transport](host-midi-transport.md). Version 0.1.1
saves ROM folder references and battery RAM with the host project. Restoring
reloads validated external ROMs on the worker and performs a retained-RAM boot;
CPU clocks, active notes, sequencer position and virtual media are not saved.
See [Session persistence](session-persistence.md) for the contract and recovery.
I verified that Logic restores Performance mode after project
save/reopen. Two-instance Logic restoration remains to verify.

## Validation and remaining acceptance

`make test` includes synthetic host-worker tests for missing firmware,
command order, faults, copied snapshots and independent sessions.
`make host-probe FIRMWARE_DIR="..." WAVE_DIR="..."` uses validated private
ROMs to exercise the same worker with two simultaneous sessions, consecutive
Multi → Perf → Multi → Perf changes and warm/cold resets. Both pass locally.
The worker owns queued firmware until the machine has copied it.

The first macOS Apple Silicon build passed with JUCE 8.0.15 and CMake.
Both Standalone and VST3 compile; the VST3 manifest reports the separate
D-20 identity/version 0.1.0. Both bundles pass strict local signature checks.
A post-build step applies an ad-hoc signature to the assembled Standalone
bundle. No proprietary ROMs are bundled.

`ctest --test-dir build/juce --output-on-failure` passes machine, worker and
JUCE shell tests. The JUCE shell fixture tests the actual processor: stereo
output/no input, silent callback at 44.1/48/96 kHz and four block sizes,
missing/wrong-hash ROM rejection, versioned persistence, and editor
creation/painting/destruction. It can additionally test private ROMs:

```sh
build/juce/plugin/D20ShellTest \
  "/absolute/path/to/firmware-folder" \
  "/absolute/path/to/preset-folder" \
  "/absolute/path/to/editor-screenshot.png"
```

The optional screenshot argument captures an offscreen render of the real
editor at the firmware's Part1 display. The real-ROM fixture passes the
JUCE loader's B-even/A-odd hash, two processor instances, Multi → Perf →
Multi → Perf on one machine, retained mode after editor close/reopen, and
warm reset without factory initialization. This is processor-level testing;
Bitwig scanning, plugin-host editor behavior and host project restoration
remain unverified.

Build outputs are under `build/juce/plugin/D20Emulator_artefacts/Release/`,
in `Standalone/` and `VST3/`. Open the Standalone app and select the firmware
and preset folders to start a boot; no environment-specific paths are
compiled in. Builds are not installed automatically.

I verified that the AU opens in Logic and boots to Part1 with its editor.
I verified Performance mode restoration in Logic with version 0.1.1.
Next verify two-instance restoration in Logic and scan/open two instances in Bitwig. Sample-clock/event transport and audio/MIDI integration
remain separate work. The app pauses between commands; state callbacks use
the latest completed command's battery RAM (or an accepted pending restore).
A processor test does not replace a host project save/reopen test.


## Logic Pro: Audio Unit installation

Logic Pro uses the AU build (`.component`), rather than VST3. On macOS the
same shared processor/editor also builds as `D20Emulator_AU`:

```sh
cmake --build build/juce --config Release --target D20Emulator_AU -j4
```

Copy `build/juce/plugin/D20Emulator_artefacts/Release/AU/D-20 Emulator.component`
into `~/Library/Audio/Plug-Ins/Components/`, then quit/reopen Logic Pro.
Select D-20 Emulator in a Software Instrument track's AU instrument menu. If needed, select it in Logic Pro > Settings > Plug-in
Manager and use Reset & Rescan Selection. No plugin installation is performed
by this build. Apple AU validation requires component discovery after install:

```sh
auval -strict -v aumu Dtwe Rmid
```

The current AU includes audio, MIDI/SysEx, floppy management and Tools.
The same worker/codec is shared with VST3 and Standalone. Building and signature
verification do not establish host scan/validation success.


The 0.1.2 editor uses a complete schematic front-panel view. Only wired
Multi/Perf is active; other physical buttons/knobs/keys remain disabled. ROM
and reset utilities remain outside that view. See [front-panel preview](front-panel-preview.md).

For macOS editor attachment and suspended processing, see [hosted mouse tests](hosted-mouse.md).
