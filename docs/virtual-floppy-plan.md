# Virtual floppy operation — 0.1.19 / 0.1.20

Management now lives in the **Floppy** dialog; [FluxEngine](https://github.com/davidgiven/fluxengine) location is in **Config**.
All new host controls use **floppy**. The original firmware LCD retains Roland's
original wording, including “Disk” and “Insert Disk.”

## Workflow

1. Use **Specify FluxEngine Location…** if the CLI is not discovered. Select
   its executable or installation folder. The separate GUI app is insufficient.
   Discovery checks the saved selection, `~/fluxengine/fluxengine`, PATH and
   common Homebrew locations. The choice is local to this computer.
2. **Create Floppy…** creates a new native image at your chosen library location
   using `fluxengine format -c rolandd20 -i <image>`. Existing files are never
   overwritten. Use **Insert Floppy…** to mount the resulting `.img`.
3. Use the original DATA TRANSFER panel's Save, Load, Delete and Format. The
   original firmware owns the filesystem operations, dialogs and protection
   checks. Native loading also needs the firmware's memory-protect confirmation.
4. Completed native writes update the mounted external image while idle. With
   FluxEngine available, `<image filename>.files/` contains ordinary native
   `.111` All, `.222` Song, `.333` Sound and `.444` Rhythm files beside the image.
   **Floppy Files…** also provides explicit getfile/export, putfile/import and
   **Show native-file folder**.
5. Edit native files externally, then use **Refresh Floppy** while idle. Added,
   changed and deleted native files are applied to a temporary image with
   FluxEngine CLI, then the refreshed image is mounted. Use uppercase names of
   up to eight characters; invalid native names are reported rather than ignored.
   Refresh also reloads an image edited through external FluxEngine commands.
6. **Eject Floppy** leaves no media mounted. There is no dummy/default/fallback
   image. The original absent-media error and Exit recovery remain available.

The external format is FluxEngine's headerless decoded-sector D-20 `.img`:
239,616 bytes, 78 tracks × one side × 12 sectors × 256 bytes, `rolandd20`
profile. The companion folder is a view of native files, not a separate floppy
format; its small synchronization index tracks safe updates. No FluxEngine
code is copied or bundled. All CLI execution and image I/O run off the audio
callback. Commands use argument arrays, without a shell, and bounded timeouts.

When the CLI is missing, Create Floppy and native-file tools are disabled with
location help. Existing-image insertion, project snapshots, eject and image-only
refresh remain available. Sound, DAW MIDI and SysEx do not depend on FluxEngine.
Filesystem read-only images are exposed to the original firmware as protected.

## Projects and concurrent instances

DAW state includes a hashed, size-checked snapshot of the mounted image plus its
source path and protection state. Restore mounts that snapshot independently
and disables automatic writes to its remembered external path. **Save Floppy
As…** publishes and links a new image without overwriting an existing file.
Unsaved sequencer recordings and C-board user patterns/rhythm tracks remain
volatile: use native Song/All Save to put them onto the mounted floppy before
saving the DAW project. After restore/duplication, load that native file through
the panel to recover those sequencer contents. Battery-backed imported sounds
are restored automatically; this does not serialize complete C-board runtime.

Each processor owns its CPUs, RAM, voice allocation, controller and mounted
image. Duplicating a track copies saved imported SysEx sound RAM and a floppy
snapshot; it does not share writable emulator memory or duplicate direct SysEx
port selections. Eight simultaneous duplicates have been exercised with a
stored-tone DT1 import, independent playback, and isolated later SysEx edits.
The user's historic All dump also restored sounds/patches/tones/rhythms in Logic.

Explicitly mounting the same external image in several instances is protected
by an OS file lock plus a hash check across each complete save transaction.
The first successful save wins; another instance retains its project snapshot
and reports the conflict. It can Save Floppy As or Refresh explicitly. Ordinary
external editors do not honor our lock, so hash checks also detect their edits.
If both the external image and companion files changed, Refresh retains both
and reports the conflict. Modified native files are never silently overwritten
by mirror updates. Symlinks are rejected for mirrored files/folders.

## Native path and measured evidence

The M60012 byte-stream adapter supplies headers and GCR sector data generated
from the original C ROM's symbol/ID tables. Original firmware decodes and checks
reads, and encodes writes; accepted writes must decode with valid original
checksums and marker. Track seeking models four phase positions per track with
nearest-track reads for the original retry offsets. This is a functional
register model, **not bit-accurate rotation, write splice or drive timing**.

Additional evidenced peripheral support:

- C PC `5FDB` reads Z180 BBR (`39`); MMU CBR/BBR/CBAR readback fixes the previous
  no-media menu fault without fabricating media-present status.
- C PC `5F62` flushes ASCI1 RDR (`09`) before re-enabling interboard reception.
  The receive register remains readable with its retained latch when empty.
- C PC `5E34` starts bounded RAM-to-RAM DMA in mode `00` during native Save.
  It uses the existing atomic transfer approximation, alongside boot burst modes.

Private-ROM regression cases cover native Sound Load (zero image writes), All
Save (204 accepted sector writes), Delete (12), Format (24), write protection,
completion and panel recovery, plus the separate no-media Save/Load/Format/Delete
checks. FluxEngine lists/extracts firmware-saved `A.111` (43,008 bytes); the
pre-existing `TESTSND.333` stays byte-identical, SHA256
`23ffd70297d0c5b3045ae848860882b63353b43468c9c1b352b0d4cab93e6bb6`.
It lists zero files after native Delete and Format.

FluxEngine discovery lists a candidate without starting it. Select the executable
or its installation folder in Config to enable native-file tools in that instance.

Actual processor/CLI integration covers create/non-overwrite, put/get byte
identity, native-folder edit/Refresh, embedded snapshot restoration without
external overwrites, missing CLI behavior and concurrent shared-image saves.

Run ROM-free checks with `make test` and CTest. Private checks require separately
supplied verified ROMs and disposable image fixtures, never committed captures:

```sh
D20_TEST_FLOPPY=/path/to/disposable.img D20_FLOPPY_TEST_MODE=load \
  python3 -m tools.panel_controls_probe --firmware-dir /path/to/firmware \
  --wave-dir /path/to/presets --runner build/juce/d20_floppy_rom_test
# Other modes: save, delete, format, protect. Optional D20_TEST_FLOPPY_OUTPUT
# writes a separate result for independent FluxEngine inspection.
```

For `D20ShellTest <firmware> <presets> [screenshot]`, set D20_TEST_FLUXENGINE to
a CLI executable to enable real CLI integration checks.

Physical drives, Greaseweazle/SCP and FluxEngine hardware exchange follow this
virtual-floppy stage. MIDI-file-to-SysEx conversion remains parked. Hardware
timing, damaged media and physical-drive acceptance are not claimed.

## Storage/controller boundary clarification (0.1.24)

The `.img` stores decoded 256-byte sectors, including native filesystem
structures. The MCU does not receive files from a host filesystem parser. The
M60012 model supplies GCR-encoded bytes through ports E0–E3, reconstructing
headers/data using C-ROM symbol table F5AD (32 bytes) and ID table F5CF
(156 bytes). Original C firmware decodes/checks reads and owns the filesystem.
For writes, firmware supplies encoded bytes; the adapter checks the original
checksum/markers and decodes them back into image sectors. This boundary is
a register/encoded-byte model, not raw flux transitions or precise rotation,
write splice, PLL or physical drive timing. FluxEngine is an external management
CLI; it does not replace firmware Save/Load/Delete/Format inside the emulator.

Refresh rejects linked native folders/indexes before importing or mounting.
Image/extracted-file/index reads enforce bounds on actual bytes read, not only
metadata. Malformed indexes are reported without applying them. CLI output
is drained during execution, capped at 1 MiB and watched for the existing
5/10-second deadlines. A rejected automatic-save queue request reports an
error; the private project snapshot remains available for Save Floppy As.
