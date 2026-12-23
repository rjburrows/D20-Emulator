# Installing D-20 Emulator

The release contains the standalone application, VST3 instrument, and (on macOS)
AU instrument, plus instructions, licenses and matching project source. No ROM
images, personal settings, patches, songs or floppy images are distributed.
Python, JUCE and compiler tools are needed only for building, not for running.

## Download installers

[D-20 Emulator 0.1.61 pre-release](https://github.com/rjburrows/D20-Emulator/releases/tag/v0.1.61) · No GitHub account required.

- [macOS universal installer (.pkg)](https://github.com/rjburrows/D20-Emulator/releases/download/v0.1.61/D20Emulator-0.1.61-macOS-universal.pkg) for Apple silicon and Intel
- [Windows x64 installer (.exe)](https://github.com/rjburrows/D20-Emulator/releases/download/v0.1.61/D20Emulator-0.1.61-Windows-x64-Setup.exe)

For manual installation ZIPs and SHA-256 checksums, expand **Assets** on the
pre-release page. The source archives contain code only. Supply your own ROMs.

## Choose a build

Read `Documentation/Build-info.json` in the ZIP for its architecture, minimum
OS and source revision. Those are build properties, not a guarantee of testing
on every OS version. Current recipes target macOS 11 or later and Windows 10
1607 or later, 64-bit. Apple Silicon needs arm64 or universal; Intel Macs need
x64 or universal. On Windows, use an x64 host with the x64 plug-in. Native
Windows ARM64 and 32-bit installers are not provided by this recipe.

Use an OS version supported by your DAW and audio/MIDI drivers as well. A newer
build cannot be made compatible with an older OS by changing installer checks.
See [building packages](packaging.md) to change deployment targets and rebuild.

## macOS installer

1. Save your work and quit the emulator and all audio hosts, including Logic.
2. Open the `.pkg`. Use **Customize** to choose Standalone, AU and/or VST3.
3. The app goes into `/Applications/D-20 Emulator.app`; AU and VST3 go into
   `/Library/Audio/Plug-Ins/Components/D-20 Emulator.component` and
   `/Library/Audio/Plug-Ins/VST3/D-20 Emulator.vst3`. This is an all-users install
   and needs administrator authorization. Documentation/source are installed in
   `/Library/Application Support/D20Emulator/`.
4. Open the app from Applications, or reopen your DAW and rescan the instrument.
   Logic Pro uses the **D-20 Emulator Audio Unit**.

Development packages are ad hoc signed and their installer is unsigned unless
a maintainer signs it. For a package from a source you trust, macOS may offer
**System Settings → Privacy & Security → Open Anyway** after blocking it.
Public releases should be Developer ID signed and notarized. Do not disable
Gatekeeper globally. Installer success does not establish DAW validation.

### macOS manual / current-user installation

Extract the ZIP with Finder (preserving bundle structure and executable bits).
Copy only the components you need:

| ZIP item | Current-user destination |
| --- | --- |
| `Standalone/D-20 Emulator.app` | `~/Applications/` |
| `AU/D-20 Emulator.component` | `~/Library/Audio/Plug-Ins/Components/` |
| `VST3/D-20 Emulator.vst3` | `~/Library/Audio/Plug-Ins/VST3/` |

Create missing folders. Keep Documentation with your downloaded release. These
paths need no administrator access. Close hosts and replace the whole bundle
when updating; do not merge its contents. Keep a backup of the previous bundle
until the new version works. Avoid keeping both a per-user and an all-users
copy of the same plug-in, since a host may load the older one.

If Logic does not list the AU, use its Plug-in Manager to reset/rescan the
D-20 entry. Fully quit and reopen Logic after replacing a loaded plug-in.

## Windows installer

1. Save your work and close the standalone and every DAW.
2. Run `D20Emulator-…-Setup.exe` and select Standalone and/or VST3.
3. The default app folder is `C:\Program Files\D-20 Emulator`.
   The default plug-in folder is `C:\Program Files\Common Files\VST3`.
   Both can be changed during installation. This installer needs administrator
   authorization. It also installs documentation/source and an uninstaller.
4. Launch from the Start menu, or restart your DAW and rescan its VST3 folder.

The release recipe links the Microsoft C/C++ runtime statically into the app
and plug-in, so a separate Visual C++ Redistributable download is unnecessary.
Windows system components and audio/MIDI device drivers are still supplied by
Windows or the device vendor. The build does not enable the optional ASIO SDK;
use the audio devices/backends offered in the standalone audio settings.

Unsigned development builds may show an unknown-publisher prompt. Public
releases should be Authenticode signed; see the maintainer guide.

### Windows audio response

For live playing in Standalone, try **Windows Audio (Low Latency Mode)** if
your device offers it. Start with 256 or 512 samples when available and
increase the buffer if you hear crackles. A VST3 uses the audio device and
buffer selected in its host. Device and driver buffering adds to the
emulator's own pipeline, shown in **Config → Copy diagnostics**. At 48 kHz
with a 480-sample Windows buffer, the pipeline adds 720 samples (15 ms).
The diagnostics report peak time waiting for the audio worker, peak render
time, input queue depth in blocks and rendered output depth in stereo frames.
The current stream counters reset when the audio device restarts. Copy diagnostics
reports whether an audio error occurred and separates MIDI rejects by invalid input,
capacity, unavailable processing, output and direct input. On Windows,
they also show whether the render worker obtained MMCSS Audio scheduling.
The activity LED reports the firmware's response and can light before buffered audio
reaches the output.

### Windows manual / portable installation

Extract the ZIP. Run `Standalone\D-20 Emulator.exe` directly; no installation
is needed for standalone use. For VST3, copy the **entire**
`VST3\D-20 Emulator.vst3` folder into the host's VST3 scan folder. The standard
shared folder is above. Some hosts also support
`%LOCALAPPDATA%\Programs\Common\VST3`; check that your host scans that location
before using it. Keep Documentation alongside the application. The app saves
preferences in the user profile, so portable here means no installer, not that
all settings travel with the executable.

## First launch: supply your ROMs

Keep your own compatible ROM dumps in stable, local folders outside the
application and plug-in bundles. Open **Config**, select **Firmware ROM folder**
and **Presets/Reverb ROM folder**, and let the emulator boot. The loader scans
the files directly inside each selected folder and identifies them by size and
SHA-256. Any filename or extension works. If you keep the ROMs in subfolders,
select those folders directly.

### Required ROMs

| Config folder | ROM | Original dump filename | Bytes | SHA-256 |
| --- | --- | --- | ---: | --- |
| Firmware | Main program A, v1.12 | `D-20 A 1.12 27C256.BIN` | 32,768 | `e33738439c4da248db1b34939fca6917fcf7eb89d0c670ca4fd5798bebc103be` |
| Firmware | Main program B, v1.12 | `D-20 B 1.12 27C256.BIN` | 32,768 | `abbfdf7919f067d682fa36e600f425e9e518ea2472fe363bc189b85c50a5109d` |
| Firmware | Sequencer C, v1.11 | `D-20 C 1.11 27C512.BIN` | 65,536 | `7c8d2aecbb74bf939661d3fd904c691a4c7c749a374cb804c0247b64b649e1c2` |
| Presets/Reverb | Factory presets | `r15179904-00-lh5310dj-full-3.BIN` | 131,072 | `ae4aa5a80b5e5aba9584db6906707ea9d74fb04936a917e6e62585a4529782a1` |
| Presets/Reverb | PCM wave bank 1 | `r15179878-3.BIN` | 524,288 | `913cafa6a33943d1c29acaaf6eabff70b6293487601a16ac2465c93971174eb9` |
| Presets/Reverb | PCM wave bank 2 | `r15179880-3.BIN` | 524,288 | `312e6be3259ed3c9fa57cec401e431c8478c52a7543813d00ab1d23d9ee30176` |

### Optional BOSS reverb ROM

Put the 32,768-byte IC33 program dump in **Presets/Reverb**. An original
dump name is `r15179879-hn623257pz20.ic33`. Its SHA-256 is
`19bf91923bb3145839183fe84976032d336e85a1ee3fd693c1232904d9096099`.
Without this ROM, the emulator plays dry. Supply dumps you are entitled to use.

In the standalone audio/MIDI settings, select an available output device and
your MIDI input. Match the audio device's sample rate; 44.1 or 48 kHz is suitable.
Plug-ins use the DAW's audio setup and MIDI routing. The optional selected MIDI
port for direct SysEx is configured inside the emulator; avoid sending the same
stream through both the host and direct port. For Logic Pro, see **Logic Pro AU playback
through IAC** in `Source/docs/sysex-input.md` in the release documentation.
That guide also covers safe pacing and input errors.

## Personal startup sounds

Choose **Config → Save Current State as Default** after preparing the sounds
you want in new instances. Standalone resumes the last session unless you
choose **On launch: Use startup default**. See the [startup guide](startup-defaults.md).
Keep your private Defaults folder when updating the application.

## MIDI sustain

Send MIDI CC64 on the same channel as the notes for the part. Values 64–127
engage Hold and values 0–63 release it. The original firmware's controller
settings still apply.

## Virtual floppies and optional FluxEngine setup

The menu layout and physical-drive features below apply from 0.1.53.

**Create Floppy**, **Insert Floppy**, **Eject Floppy**, and **Save Floppy As**
work directly with D-20 `.img` files. Create saves a formatted image and leaves
the drive empty until you insert it. The D-20's own DATA TRANSFER operations
also work on mounted images without an external CLI.

**Refresh Floppy**, **Export native files**, **Import native file**, and
**Show native-file folder** require a compatible
[FluxEngine](https://github.com/davidgiven/fluxengine) CLI. Use
**Floppy → Specify FluxEngine Location** to select it. With the CLI configured,
the emulator can mirror the image's native files into an adjacent `.img.files`
folder. Without the CLI, the emulator creates and saves the `.img` alone.

See the [Floppy command guide](virtual-floppy-plan.md) for the full menu,
physical drive selection, right-click access, and when to use Refresh versus
Import. In an installer or
manual ZIP, the guide is at `Documentation/Source/docs/virtual-floppy-plan.md`.

## Update, rollback and removal

Back up DAW projects and floppy images before upgrading. Install over the same
locations with hosts closed. Installers replace program files without resetting
the emulator, editing projects, or modifying your external ROM folders. Keep
the old installer/ZIP to roll back, and test a copy of an important project.

On Windows use **Installed apps → D-20 Emulator → Uninstall**, or remove the
files you copied manually. On macOS remove the installed app and the two named
plug-in bundles; the optional documentation folder can also be removed. Remove
only D-20 items, not the shared VST3/Components folders. macOS package receipts
are installation records, not an uninstaller. Neither removal process deletes
user projects, ROMs or user-profile preferences. Leave preferences in place
unless you deliberately want to reset them.

## Checking an upgrade

Close the app and DAWs, back up sessions and keep the previous installer.
Install to the previous locations, then check plug-in discovery, user defaults,
ROM folders, project recall and gain. Manual ZIP users should replace the
entire bundle at its existing destination. Avoid duplicate plug-in copies.

In 0.1.61, **Tools → Diagnostics** displays
the same information as **Config → Copy diagnostics**. The report uses counters
and fixed descriptions. Paths, port names, raw errors, LCD text and patch data
are excluded. Re-select both ROM folders if unavailable. For a missing disk,
save the embedded image to a new location. For interrupted physical writes,
save the recovery image before retrying. See [recovery](state-compatibility.md).
