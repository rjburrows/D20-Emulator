# Development history through 0.1.37

See the [development plan and release checkpoints](development-plan.md) for the
chronological record through 0.1.54.

This is an archived set of bring-up and release checkpoints. Statements such as
“audio remains silent” describe the named earlier version, not the current app.
Start with the [current overview](../README.md), [installation](installation.md)
and [development plan status](development-plan.md) for present behavior.

## Install or package

See [installation and ROM setup](../docs/installation.md) for macOS/Windows
installers, manual ZIP installation, updates and removal. Releases include
Standalone and VST3 (plus AU on macOS), licenses and matching project source;
**ROM images are never included**. See [building packages](../docs/packaging.md)
for configurable native builds, signing and compatibility limits.
Maintainers can run **Actions → Build installers → Run workflow** once to build
both platforms and download **D20Emulator-installers** with all packages.

Version 0.1.37 fixes silent warm/project restores with System Reverb OFF.
The adapter synchronization clock now remains available independently of reverb
initialization, preserving loaded sounds and the OFF setting.
See [restore/audio restart validation](../docs/restore-audio.md).

Version 0.1.36 buffers selected-port SysEx in arrival order, adds safe DT1 pacing,
complete-frame delivery and persistent input diagnostics with explicit recovery.
It also bounds SysEx file reads, protects the local scanner under input pressure,
and removes per-event copies/temporary allocations from MIDI encoding.
See [incoming SysEx operation and validation](../docs/sysex-input.md).

Version 0.1.35 avoids unchanged panel repaints and validates the preset ROM
once per MIDI export batch. All 64 pattern MIDI files remain byte-identical;
the measured conversion/encoding median falls from 43.4 ms to 2.45 ms.
Config now labels the locations Firmware ROM folder and Presets/Reverb ROM folder.
See [optimization measurements](../docs/optimization.md).

Version 0.1.34 makes the on-screen keyboard playable through the original
D-20 local-key scanner, including key selection in Manual Drum/Rhythm Setup.
Part 1–8 and Rhythm LEDs flash for actual firmware note starts from incoming
MIDI, local keys and sequencer playback. Rhythm export status identifies the
D-20 saved-memory source and D-110 destination.

Version 0.1.33 shows the current D-20 system tempo above the MIDI export
controls, updating independently of source captures and manual BPM overrides.

Version 0.1.32 defaults Song, pattern and rhythm-chain MIDI exports to the
current D-20 system tempo, read afresh when exporting. The Tempo field shows
D-20 for automatic mode; entering a BPM retains the manual override.

Version 0.1.31 makes Rhythm pattern exports one MIDI file per pattern, with
explicit All patterns P-11–P-88 and User patterns P-51–P-88 choices. An optional
rhythm chain is a separate MIDI file in the same new export folder. Song and
chain-only exports remain single files.

Version 0.1.30 labels the rhythm-only MIDI controls **Rhythm gate** and
**Rhythm channel**. The Tools status window now keeps an information-level
activity history with export progress, musical/file metrics, destinations,
conversion notes, failures and cancellations.

Version 0.1.29 removes Reports from the plug-in and adds Rhythm/Song MIDI
export options, nine-track Song selection, and independent D-110 Tone, Timbre,
Rhythm Setup and Performance Patch exports. Performance maps Whole/Dual/Split
to D-110 parts 1/2 with matching ranges and disabled unused parts. The 128
source Performances produce two banks of 64. See [Tools](../docs/tools.md) and
[Performance mapping](../docs/performance-export.md).

Version 0.1.28 fixes Config keyboard/zoom click areas by removing the heading
overlap and vertically centering both controls in a 32-pixel row. Tools now has
separate **Report**, **MIDI Export** and **D-110 Export** sections. The first
opening captures a loaded instance automatically, enabling report generation
and saving. Experimental native D-110 export writes validated user Tones,
Timbres and Rhythm Setup to a .syx file, with a reviewable conversion report.
See [D-110 mapping and validation](../docs/d110-export.md).

Version 0.1.27 restricts ROM loading to the selected firmware and preset folders.
The optional BOSS reverb ROM must be in the selected preset folder.

Version 0.1.26 adds read-only incoming MIDI key feedback and **Config → Show
keyboard and bender**, plus fixed **Zoom** from 75–250% in 25% steps. The compact view retains the panel and floppy drive.
This observes host MIDI note-down state; it does not change synthesis or add
clickable keys. The view choice lasts for the current plug-in instance.

An independent, firmware-driven emulator for the Roland D-20. The targets are
VST3 and Standalone builds with the original panel, sequencer, disk menus,
and two-way MIDI SysEx. The current build includes firmware probes and a native macOS visual test harness.

Current JUCE builds provide AU, VST3 and Standalone with playable melodic and
rhythm audio. Version 0.1.13 connects the original reverb controls and adds an
optional, verified BOSS program-ROM path. The separate R15179879 program is
loaded only from the selected preset folder. Eight original
programs, send routing, level/time response and restart clearing pass automated
checks; physical D-20 sound comparison remains. Without that program, the
six-ROM set continues to play dry. See [reverb setup, evidence and validation limits](../docs/reverb-integration.md).
Version 0.1.14 adds original sequencer/rhythm transport, metronome, rhythm
pattern chains and external MIDI recording/playback. Ctrl/Cmd-click holds
buttons for hardware combinations. Song recordings need native floppy Save/Load for project restoration; see [operation and validation](../docs/sequencer-transport.md).
Version 0.1.15 connects Master Tune to synthesis, makes the Volume slider
control the full output mix, and enables the original MIDI settings menu.
Receive-channel routing and Performance bend/volume filters are verified;
external MIDI output/SysEx was added in 0.1.18. See [master controls and MIDI](../docs/master-controls-midi.md).
Version 0.1.16 fixes confirmed lost voice starts under allocation pressure,
connects firmware reserve/assignment settings and preserves context identity
for overlapping-note releases. The 32-partial pool is unchanged. See
[measured voice-allocation results](../docs/voice-allocation-fidelity.md).
Version 0.1.17 returns natural renderer voice completions to the original
firmware. Stale busy slots were causing premature stealing in Mergatroid even
when every note start was counted. Generation checks protect reused contexts;
the 32-partial limit remains. See the lifetime measurements in the same report.
Version 0.1.18 connects original firmware SysEx input/output, DATA TRANSFER,
optional direct SysEx MIDI ports, and .syx capture/import. One-way and handshake
bulk transfers run through the original firmware; see [SysEx operation and
validation limits](../docs/sysex-midi.md). DAW/hardware port acceptance remains.
Version 0.1.19 adds Create/Insert/Eject/Refresh/Save Floppy As, configurable
[FluxEngine](https://github.com/davidgiven/fluxengine) CLI, native firmware floppy operations, accessible native files and
project-embedded floppy snapshots. See [virtual floppy operation](../docs/virtual-floppy-plan.md).
Concurrent first-use ROM-table initialization is synchronized; transport queue
exhaustion recovers without resetting sound RAM. Eight simultaneous duplicated
processors preserve a SysEx-imported user tone and keep subsequent edits isolated.
Rhythm-channel pitch bend and supported controllers have dedicated ROM/audio checks.
Version 0.1.20 moves management into Config/SysEx/Floppy modal pages and
hardens ROM selection/loading with cancellation, bounded waits and preservation
of working state on folder-change failure. The intermittent Logic hang remains
unattributed. See [interface and ROM loading](../docs/interface-and-rom-loading.md).
Version 0.1.21 adds shared validated ROM-location defaults for fresh instances,
keeps explicit project paths authoritative, and adds a red floppy activity LED.
The Key Transpose legend's vertical stroke is removed. Logic acceptance and
controller/fidelity checks are user-accepted for this stage, with ongoing
regression testing. Native musical-data persistence checks are next.
The older checkpoint notes below describe the earlier bring-up stages.

Version 0.1.22 adds a **Tools** drop-down for read-only inspection/reports and BETA Song/pattern MIDI export from files, mounted-floppy snapshots and the current instance. It uses native C++ with firmware-backed mapping/timing checks; no Python runtime is required. See [Tools operation and evidence limits](../docs/tools.md). In-DAW acceptance is deferred.

Version 0.1.23 adds repeatable LLVM coverage, expanded failure-path tests and safer Tools error recovery. See [measured coverage and remaining gaps](../docs/test-coverage.md).

## Build and verify

Requires Python 3.10+, C11 and C++17 compilers, and Make. From the repository root:

```sh
make test
make startup-probe FIRMWARE_DIR="$HOME/Downloads/Roland D-20 firmware new mainboard 1.12(1.11)" \
  WAVE_DIR="$HOME/Downloads/Roland D-20 ROMS (w-o control)"
```

`make test` uses synthetic data. `make probe` checks the six original chip
dumps and executes an isolated A/B firmware routine through a synthetic entry
jump. `make reset-probe` runs that check, then separately runs both original
reset vectors to their first unmodeled device accesses. It validates the
expected checkpoint for each board. `make startup-probe` interleaves the two
CPUs from reset with the startup bus models and verifies the firmware-written
LCD banner, voice-register writes, keyboard-scanner table, and sequencer DMA
fill and readback. It loads factory state from the preset ROM into the two
battery RAM banks, checks a second boot with that retained state, and verifies
all 64 LCD glyph bytes uploaded by the firmware. Both CPUs reach their service
loops. It also runs the C firmware's media check and verifies its no-disk error.
The linked probe now exchanges inter-board serial traffic. The stock idle screen is verified; JUCE targets remain a later checkpoint.

- [Development plan](../docs/development-plan.md)
- [Upstream source and reuse](../docs/upstream.md)

This project is independent of Roland. Users supply their own ROMs and floppy
images. Keep them outside this repository. See [LICENSE](../LICENSE) for the
project license and [third-party notices](../third_party/di111/NOTICE.md) for the
imported CPU core.

## Visual boot harness (macOS)

Requires the Swift compiler supplied with Xcode Command Line Tools.

```sh
make run-harness FIRMWARE_DIR="$HOME/Downloads/Roland D-20 firmware new mainboard 1.12(1.11)" \
  WAVE_DIR="$HOME/Downloads/Roland D-20 ROMS (w-o control)"
```

The app opens two windows: a readable firmware event log and a 16×2 LCD
with live PCs, instruction counts, and serial byte counts. **Boot / Reset**
runs a fresh cold boot; **Replay LCD** replays the captured display states.
The display comes from firmware LCD writes, including its uploaded custom
glyphs. The log uses explicit light text on a dark background in both macOS
appearance modes. The app saves the latest capture to `build/last-boot.jsonl`.
It starts with the original banner and reaches the stock Part1 screen.
Multi/Perf and warm reset are available; playable notes and audio remain future work.

For a terminal capture and portable browser replay:

```sh
make link-probe FIRMWARE_DIR="..." WAVE_DIR="..." > build/boot-capture.jsonl
python3 -m tools.trace_capture build/boot-capture.jsonl --html build/D20-Boot-Monitor.html
open build/D20-Boot-Monitor.html
```

The browser monitor replays that recording, supports scrubbing, and can open
a separate LCD window. Recreate it after a new capture. It does not run the
emulator. Native UI smoke mode accepts `--repo PATH --smoke-test CAPTURE`
and writes window status and view images under `build/`; it requires a macOS
GUI session. The native app compiles here; interactive launch was blocked by
this execution environment. I verified that both windows run on my desktop.

Current linked-ROM result: a healthy-battery cold boot reaches
**Part1 / AcouPiano1** by about **2.14 seconds**, with no battery warning.
The root cause of the previous warning was the native core's zero-valued ADC
input. ACH4 now models a nominal 3 V internal battery. A 2 V diagnostic still
triggers the original warning, verifying the warning path remains functional.

**Multi/Perf** presses the switch on the existing machine. Repeated clicks
switch Multi → Performance → Multi without rebooting or losing machine state.
The backend stays alive between inputs, paused at a ready boundary. Each
click holds SW13 for 120 emulated ms and advances two seconds to service the
firmware transition. This diagnostic is not yet a wall-clock audio engine.
Only **Boot / Reset** and **Warm Boot** restart the machine.

**Warm Boot** prepares RAM through a full coupled cold boot, then starts the
interactive machine with that battery RAM retained. The second boot skips
factory initialization, preserves the first tone record and has no battery
warning. DAW/file persistence remains M2a work. **Replay LCD** replays the
session recording while the backend stays paused; the panel button is disabled
during replay. `build/last-boot.jsonl` updates at each ready boundary.

The C-board MIDI OUT transmitter now completes bytes and raises its ASCI0
interrupt, draining the firmware queue that otherwise blocks the return-mode
transition. Bytes are counted in an internal sink. External MIDI routing and
exact UART timing remain future work.

Headless equivalents are `make panel-probe`, `make warm-probe`, and
`make battery-probe`, using the same FIRMWARE_DIR/WAVE_DIR settings above.
See [panel and battery mapping](../docs/panel-and-battery-mapping.md) for schematic
coordinates, firmware evidence, tests and remaining limitations. Functional
M1b boot/panel acceptance is now met; next is the shared JUCE adapter for
Standalone and VST3. UART pacing, DMA timing and physical comparisons remain
open fidelity work.

See [A/B Timer 1 reverse mapping](../docs/boot-timer1-mapping.md) for the root
cause, patch scope, test evidence and remaining acceptance criteria.

See [timer reverse mapping](../docs/boot-timer-mapping.md) for firmware addresses,
device semantics, evidence, test coverage and remaining timing limitations.

See [display and CSI/O mapping](../docs/boot-display-mapping.md) for the new
interrupt path, LCD hold evidence, and seeded-buffer acceptance test.
The independent `startup-probe` keeps CSI/O unclocked until its original banner
checks finish, then enables it for the separate LCD refresh test. Use
`link-probe` or the native app for the coupled boot with CSI/O timing enabled.

For the persistent-control regression (requires private ROMs):

```sh
python3 -m tools.live_controls_test --firmware-dir "..." --wave-dir "..."
python3 -m tools.live_controls_test --firmware-dir "..." --wave-dir "..." --warm
```

Each checks three consecutive presses, unchanged factory-initialization count,
monotonically advancing time, a single reset event and a working MIDI OUT sink.
The older `panel-probe` remains a one-shot scripted input diagnostic.

## Shared machine core

The host-independent C++ API is in [src/machine.h](../src/machine.h).
It owns each instance's ROMs, CPUs, devices and scheduler, accepts panel input,
and returns copied LCD/status snapshots. Absolute 12 MHz tick targets preserve
execution across caller block boundaries. Warm reset retains battery RAM;
cold reset clears it. The diagnostic harness uses the same extracted scheduler.
See [the API contract](../docs/machine-api.md) for ownership and current limits.

`make test` includes synthetic machine lifecycle/isolation/fault checks.
`make machine-probe FIRMWARE_DIR="..." WAVE_DIR="..."` additionally verifies
real-ROM cold/warm reset, repeated Multi/Perf, deterministic chunks and two
isolated machines. ROMs remain external. JUCE/VST3 build status is recorded below; audio remains unfinished.

## JUCE Standalone/VST3 integration sources

A shared JUCE target and basic ROM/LCD/panel editor are now in `plugin/`.
The compiled/tested host-worker adapter runs each machine on its own thread,
with bounded commands and copied UI snapshots. Audio remains silent and
MIDI integration remains unfinished; version 0.1.1 saves ROM locations and
battery RAM with the host project. Standalone and VST3 now compile with JUCE 8.0.15; the actual processor and
editor pass headless lifecycle and real-ROM boot/panel tests. Bitwig scanning
and two-instance host project restoration remain unverified; the user
confirmed single-instance Performance mode restoration in Logic.
See [build instructions and current limits](../docs/juce-shell.md).

`make test` covers the host worker without JUCE. `make host-probe` with the
private ROM directories verifies two worker instances, repeated mode toggles
and warm/cold reset through the same adapter used by the plugin sources.


Session persistence saves ROM references and the 32 KiB battery RAM with the
host project, then restores via an original-firmware warm boot. Missing ROMs
retain the saved RAM for relinking; corrupt/unsupported state is rejected.
See [session persistence](../docs/session-persistence.md). I verified
the AU editor, firmware boot and Performance mode restoration after project
save/reopen in Logic.


## Host MIDI and front panel preview (0.1.2)

The plugin now transfers host sample timing and short MIDI messages to the
worker. Original firmware receives program/note events and updates the tone
LCD/voice-register latches. Audio remains silent pending renderer integration.
The schematic front panel shows all button groups; only verified Multi/Perf
is enabled. Other controls and the keyboard are visible but inactive.

- [MIDI timing, tests and limits](../docs/host-midi-transport.md)
- [Front panel controls and wiring](../docs/front-panel-preview.md)

Version 0.1.24 hardens encoded-state allocation bounds, floppy metadata/reads
and CLI output/deadlines; recovers host timeline faults without a reboot; and
removes repeated snapshot/parser work. No new product features. See
[the optimization and validation audit](../docs/validation-audit.md).

Version 0.1.25 fixes variable native All/Song layouts and current-instance Song
capture after native Load, with original-firmware save/extract/reload and MIDI
comparisons. It also corrects mode-LED and bender/modulation legend alignment.
See [native All layout and evidence](../docs/native-all-layout.md). Keyboard/bender
activation is queued after Tools; the controls remain decorative in this build.
