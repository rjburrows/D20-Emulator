## Roland D-20 emulator

![D-20 Emulator standalone app with the front panel, LCD and keyboard visible](docs/images/d20-standalone.png)

An independent, firmware-driven Roland D-20 emulator. **Version 0.1.61 is an experimental preview**, with Standalone and VST3 builds for macOS/Windows and
an AU build for macOS. The original firmware drives the panel, sound selection,
MIDI handling and sequencer. The adapter connects it to LA synthesis, optional
BOSS reverb and modern audio hosts. This preview is intended for personal
exploration and demonstration. The project has no affiliation
with, endorsement from, or sponsorship by Roland Corporation.

**_I currently own (and have owned) multiple Roland D-20 hardware synthesizers, 
so this is my love letter to my first and favorite synth._**

**No Roland ROM images, factory sound dumps, or original manuals are supplied
or downloaded.** You supply the supported
A/B 1.12, C 1.11, preset and PCM dumps. The optional BOSS program ROM enables
reverb. The emulator identifies ROMs by size and SHA-256. See the original
filenames, hashes, and setup in [installation](docs/installation.md#required-roms).

**Credit for the original Roland D-20 instrument, firmware, factory sound data,
and documentation belongs to Roland Corporation and the respective rights
holders. Roland, D-20, and BOSS identify the original equipment and technology.
The emulator's source code and third-party components have separate authors
and licenses. See [copyright and licenses](docs/licensing.md).**

### AI Coding Assist Note: 
This code was produced by myself co-engineering with AI tools (specifically Codex).
However, this is **not** a 'vibe-coded' application. I have a technical background as both a 
programmer an technical system builder.  As much as possible I have tried to ensure CPU/RAM efficiency,
robust code deployment and secure and reliable operations.  I did not write every line of code 
by hand myself, but I have taken every care possible in its build and operational testing.
That said - nothing is perfect. So as you find issues - please log issues with the error and steps to reproduce.

### Origins and thanks

This project grew out of a [VCFed forum discussion about decoding the
mysterious Roland D-20 floppy format](https://forum.vcfed.org/index.php?threads/roland-d-20-decoding-the-mysterious-floppy-format.1243226/).

Special thanks to [David Given](https://github.com/davidgiven) and
[FluxEngine](https://github.com/davidgiven/fluxengine), which makes it possible
to read and write data on D-20 floppy disks.

And a heartfelt thanks and eternal gratitude to
[Trond Gribbestad](https://github.com/trondl909) for keeping the dream alive when
it felt like I might be the only person in the world who still cared about the
mysterious ways of the D-20.

Credit goes to the Di-111 project for its Roland D-110 emulation work.
The D-20 emulator adapts Di-111's MCS-96 CPU interpreter, originally derived from MAME,
and its Munt-based LA32 renderer with BOSS reverb support.
[Di-111 on GitHub](https://github.com/luginf/Di-111-synth) |
[Source and license credits](docs/licensing.md)

## Download installers

[D-20 Emulator 0.1.61 pre-release](https://github.com/rjburrows/D20-Emulator/releases/tag/v0.1.61) · No GitHub account required.

- [macOS universal installer (.pkg)](https://github.com/rjburrows/D20-Emulator/releases/download/v0.1.61/D20Emulator-0.1.61-macOS-universal.pkg) for Apple silicon and Intel
- [Windows x64 installer (.exe)](https://github.com/rjburrows/D20-Emulator/releases/download/v0.1.61/D20Emulator-0.1.61-Windows-x64-Setup.exe)

For manual installation ZIPs and SHA-256 checksums, expand **Assets** on the
pre-release page. The source archives contain code only. Supply your own ROMs.

## Logic Pro and SysEx

For recorded dumps, route an External MIDI track to a dedicated IAC bus and
select that bus in the AU under **SysEx → SysEx MIDI In**. The AU ignores
host SysEx while a direct input is selected. Choose **None** for host SysEx.
Notes and controllers still play through the instrument track.
[Logic Pro setup](docs/sysex-input.md#logic-pro-au-playback-through-iac)

## First sound

Use the installer or manual ZIP for your OS and CPU. Install the standalone
application, or AU/VST3 in a compatible host; Logic Pro uses AU. Close hosts
before updating. Open Config, select the firmware and preset/reverb folders,
then select an audio output and MIDI input in the standalone audio settings.
The on-screen keyboard can also play the instrument.

To start new AU and VST3 instances with your own sounds, load your bank,
select a patch and choose **Config → Save Current State as Default**.
Standalone normally resumes its previous session. Select **On launch: Use
startup default** to use the same starting bank. Existing projects keep
their saved sounds. See the [startup guide](docs/startup-defaults.md) and
[opening older projects and recovering saved states](docs/state-compatibility.md).

The end-user installation needs no Python, JUCE SDK or developer tools. Some
floppy-image operations additionally need a separately installed [FluxEngine](https://github.com/davidgiven/fluxengine) CLI.
Current development packages are not publicly signed/notarized. See
[installation, updates and removal](docs/installation.md) for all requirements.

## Diagnostics and recovery in 0.1.61

Use
**Tools → Diagnostics** or **Config → Copy diagnostics** to identify the Git
revision and check audio, ROM, media and transfer status. Let transfers finish
before quitting. [Session recovery](docs/state-compatibility.md) explains how to
protect the last good resume. See the [multi-instance measurements](docs/instance-performance.md)
and [release policy](docs/packaging.md#version-policy).

## Audio stability in 0.1.60

The default latency is unchanged. If you hear dropouts, try **Config → Extra
stability buffer (+1 block)**. Restart audio or reload the plug-in to apply
the change. The emulator remembers the preference for new instances. It adds
one maximum host block of latency, about 11.6 ms at 44.1 kHz with 512 frames.
The plug-in reports the extra delay to the host. Live playing still feels
that delay. Turn the option off and restart audio to return to normal.

On macOS the render thread requests membership in the host's audio workgroup
when supplied. See [audio diagnostics](docs/testing.md#endurance-and-real-time-diagnostics)
for ways to investigate dropouts.

## Current features and limits

- Eight melodic parts and a rhythm part, native Performance/Multi modes,
  panel editing, playable local keys, firmware-driven part activity and zoom.
- LA synthesis and optional original-program BOSS reverb. Internal synthesis
  runs at 32 kHz; host output is resampled to the selected audio rate.
- Host MIDI, selectable direct SysEx ports, bounded ordered SysEx reception,
  optional DT1 pacing, capture/import and diagnosed input faults.
- [DAW project recall](docs/session-persistence.md) includes written sounds,
  temporary timbres and tones for all eight melodic parts, ROM references
  and a private floppy snapshot. Warm reset retains battery RAM only.
- Virtual floppy management, original sequencer/rhythm operations, native-file
  inspection, Song/pattern MIDI export and experimental D-110 sound export.

This is not yet a hardware-accuracy or cross-platform acceptance claim.
Physical D-20 comparisons, clean-machine installation, Intel execution and
older-OS testing remain open. Version 0.1.38 fixes the previously unbounded JUCE
SysEx assembly path using a private, checked source integration; see
[native MIDI boundary](docs/native-sysex-boundary.md). Physical-port acceptance
remains separate. Exact CPU/peripheral timing and LA voice completion
retain approximations. Song state is not a complete running-machine snapshot:
use native floppy Save/Load for sequence restoration. The on-screen bender is
currently decorative. See [known limitations and release gates](docs/release-readiness.md).

## Documentation

Browse the [documentation guide](docs/README.md) for the shared approach, model-specific design and validation records.

| Topic | Documentation |
| --- | --- |
| ROM selection and setup | [Installation](docs/installation.md) |
| Persistence and recovery | [Session persistence](docs/session-persistence.md), [restore/audio restart](docs/restore-audio.md) |
| MIDI and SysEx | [MIDI/SysEx](docs/sysex-midi.md), [incoming SysEx](docs/sysex-input.md), [Logic Pro IAC routing](docs/sysex-input.md#logic-pro-au-playback-through-iac) |
| Sequencer and disk | [Sequencer transport](docs/sequencer-transport.md), [virtual floppy](docs/virtual-floppy-plan.md) |
| Export tools | [Tools](docs/tools.md), [D-110 export](docs/d110-export.md), [Performance mapping](docs/performance-export.md) |
| Architecture and evidence | [Machine API](docs/machine-api.md), [validation audit](docs/validation-audit.md) |
| Work remaining | [Development plan](docs/development-plan.md), [release review](docs/release-readiness.md) |
| Earlier versions | [Development history](docs/history.md) |

## One build workflow for both platforms

Maintainers can start a build from **Actions → Build installers → Run workflow**.
The same commit is built and tested on macOS and Windows. Download
**D20Emulator-installers** for the universal macOS PKG, Windows x64 Setup.exe,
manual ZIPs and checksums. The workflow also validates pushes to main and pull
requests. It does not automatically publish a GitHub Release.

Each package contains instructions, license notices and matching project source,
with ROM/user-data exclusion checks. See [packaging](docs/packaging.md) for local
builds, deployment targets, signing and adapting paths. Hosted Windows builds
have passed and the standalone app has run on Windows. Clean-machine and
physical Windows audio acceptance remain open.

## Build and test

Requires CMake 3.22+, Python 3.10+, a C/C++17 toolchain, and JUCE 8.0.15 for the
app/plug-ins. The public test suite needs no ROMs. For a core-only build:

```sh
cmake -S . -B build/core -DD20_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build/core --config Release --parallel 4
ctest --test-dir build/core -C Release --output-on-failure
```

For the app, plug-ins and actual processor tests:

```sh
cmake -S . -B build/juce -DCMAKE_BUILD_TYPE=Release \
  -DD20_JUCE_SOURCE_DIR="/absolute/path/to/JUCE"
cmake --build build/juce --config Release --parallel 4
ctest --test-dir build/juce -C Release --output-on-failure
```

Use the platform-specific configuration in [packaging](docs/packaging.md) for
release binaries; it sets the architecture and deployment target explicitly.
The existing Make workflow remains available on Unix-like systems.
[Testing](docs/testing.md) separates public unit/component tests, optional
owned-ROM integrations, sanitizers, historical coverage and manual acceptance.
**Tests and documentation do not establish complete behavioral coverage.**

## Contributing and licensing

Read [contributing](CONTRIBUTING.md) before proposing changes and
[security reporting](SECURITY.md) for sensitive findings. Do not attach ROMs,
private projects, patches, floppy images or credentials to issues or commits.

Project code is licensed under [AGPL-3.0](LICENSE). Imported CPU, renderer and
Tools code retain their own notices; see [upstream sources and licenses](docs/upstream.md).
The required JUCE source is obtained separately for building. ROMs, device
firmware and user media are not covered by the project's source license.

### Standalone application icon

The standalone app uses its model-specific front-panel icon in Finder and the macOS Dock, including when minimized. Dock display was verified manually on macOS.
