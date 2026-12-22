# Virtual floppy operation

The physical-drive features were introduced in 0.1.53.

Open **Floppy** in the toolbar or right-click anywhere on the front-panel
floppy tray and drive. Both menus
offer the same commands in the same order, with the keyboard visible or
collapsed. The front-panel status reflects what is mounted. It shows
**No Floppy Inserted**, **Floppy Inserted : filename.img**, or
**Floppy Inserted : drive:0 via capture.img** (or **drive:1**) for a captured physical disk.
The Floppy page shows operation progress and errors.

In virtual mode, click anywhere in the disk slot or on the eject button
to choose an `.img` when the drive is empty or confirm ejection when
a disk is inserted. Cancel leaves the drive unchanged. The shortcut is
inactive during disk operations and in physical mode. Right-click
anywhere on the tray, slot or eject button for the full menu.

## Floppy commands

| Command | Requires FluxEngine? | What it does |
| --- | --- | --- |
| **Create Floppy…** | No | Saves a blank, formatted D-20 `.img`. It works with an empty drive and leaves the drive empty. Existing files are protected from overwrite. |
| **Insert Floppy…** | No | Mounts a D-20 `.img` you select. The emulator's ROMs must be loaded. Choose the image again to reload it after an external change. |
| **Eject Floppy** | No | Unmounts the current image and leaves the drive empty. |
| **Save Floppy As…** | No | Saves a copy of the mounted floppy to a new `.img` and links the mounted floppy to that new file. |
| **Specify FluxEngine Location…** | Setup | Select a compatible CLI executable or its installation folder. The emulator validates support for the D-20 format before enabling native-file commands. |
| **Refresh Floppy** | Yes | Rereads the linked image and applies additions, edits, renames and deletions from its `.img.files` folder. |
| **Export native files…** | Yes | Copies individual files from the mounted image into a folder you choose. |
| **Import native file…** | Yes | Puts one selected native file into the mounted, writable floppy. The mounted image updates immediately. Run Refresh only for later external edits. |
| **Show native-file folder** | Yes | Opens the linked floppy's `.img.files` folder in Finder or File Explorer. This command changes no disk data. |

Create, Insert and setup remain usable with an empty drive, subject to ROM
availability for Insert. Eject, Save As and the native-file commands require a
mounted floppy. The original D-20 **DATA TRANSFER** panel can Save, Load, Delete
and Format a mounted floppy without FluxEngine. It follows the firmware's
write-protection and confirmation rules.

## Image and companion folder

A `.img` is the virtual disk. The emulator creates the Roland D-20
`rolandd20` format directly. It is a 239,616-byte headerless sector image with
78 tracks, one side, and 12 sectors of 256 bytes per track. The blank image is
tested byte for byte against a FluxEngine-formatted reference.

With [FluxEngine](https://github.com/davidgiven/fluxengine) configured,
inserting an image, saving it under a new name, or writing to a linked image
can create or update its companion folder beside the image. For example,
`My Floppy.img` has a companion named `My Floppy.img.files`. It exposes the
individual `.111` All, `.222` Song, `.333` Sound and `.444` Rhythm files.
Without the CLI, the emulator works with the `.img` alone. Any companion
folder that was already on disk stays in place.

Use **Refresh Floppy** to apply companion-folder edits as a batch. For example,
deleting a song from the companion folder and choosing Refresh removes it
from the image. Use **Import native file…** for a single file you want to put
on the floppy. To move or rename the entire disk, move the `.img` and select
its new location with **Insert Floppy**.

## FluxEngine setup

Use **Floppy → Specify FluxEngine Location…** to select the separately installed
CLI. The emulator remembers an explicit selection as a chooser hint and
validates it when selected. Until then the page displays **Native File
Operations Disabled**. The right-click menu dims the affected commands and
appends **(FluxEngine not configured)**. The FluxEngine GUI alone is insufficient.

## Physical floppy through FluxEngine

Use **Floppy → Specify FluxEngine Location…** to configure a compatible
CLI, then choose **Use Physical Floppy drive:0** or **drive:1** in the Floppy
page or the drive’s right-click **Floppy Drive** submenu. Select the
drive number configured in FluxEngine and insert a readable native D-20 disk.
The selector does not detect hardware or test either address. To verify the
address beforehand, use FluxEngine directly. For example, list the contents of
a native disk on drive 0 with:

```sh
fluxengine ls -c rolandd20 -f drive:0
```

Use `drive:1` for the other address. A successful listing confirms that
FluxEngine can reach and read that disk. Verify physical writing separately in
FluxEngine with a spare disk before using it on important media.
The toolbar status identifies the physical drive once its disk is captured. Use the original D-20
**DATA TRANSFER** controls to choose the disk operation. Selecting a physical
drive parks the mounted virtual floppy. **Use Virtual Floppy** restores it.

| DATA TRANSFER operation | Physical drive behavior |
| --- | --- |
| **Disk Load** | FluxEngine captures the selected disk. The firmware browses and loads the file from that capture. |
| **Disk Save** | FluxEngine captures the disk before the firmware opens the save workflow. Confirm Save on the D-20. The firmware saves to a working image, which FluxEngine writes to the selected drive and reads back for verification. |
| **Disk Delete** | FluxEngine captures the disk. Choose and confirm the deletion in the firmware. FluxEngine writes and verifies the updated image. |
| **Disk Format** | FluxEngine captures the disk. Confirm Format on the D-20 and acknowledge the physical drive named by the emulator. FluxEngine writes and verifies the firmware-formatted image. |

The temporary image carries decoded disk sectors between the firmware and
FluxEngine. A physical read must report all 936 D-20 sectors as valid. A failed read leaves
the firmware at disk selection. Before
writing, the emulator rereads the selected disk and compares it with the
original capture. A different image stops the write. Keep the disk inserted
through verification. FluxEngine reads and writes run in the floppy worker.

The D-20 LCD continues reporting firmware filesystem errors. Read, write and
verification failures from the physical drive appear on the emulator's Floppy
page. If the drive reports write protection during a write, the status says
**Physical floppy is write-protected**. The firmware's **Complete** message
ends its work on the captured image. Wait for **Physical floppy write verified**
to confirm the hardware operation. The emulator saves an independent recovery
image before starting the write and removes that copy after successful
verification. On failure it displays the recovery filename. Use **Open Recovery
Folder** to find the image or **Save Recovery Image…** to save a copy elsewhere.
If automatic recovery fails, save the working image before closing the app or
plug-in. Closing cancels physical reads and gives an active write two seconds
to finish. An interrupted write or verification leaves the disk unverified
and keeps the recovery image.

The Floppy page reports a timeout if the firmware has not confirmed completion
within 90 seconds of emulated time. The emulator does not submit that incomplete
operation to the drive. If a completed write cannot enter the queue, use
**Save Recovery Image…** before closing. For a failed virtual image save, use
**Save Floppy As…**. The front panel continues to show which disk is inserted.

On normal shutdown, the worker finishes queued virtual-image writes. It
preserves an unstarted physical write or unsaved physical recovery image as
a uniquely named file in the `Floppy Recovery` folder beside the FluxEngine
preferences in the emulator's application-data directory.

Physical mode is selected per instance for the current session. Loading a
saved project never selects or writes to a physical drive by itself. Physical
drive I/O uses FluxEngine's [D-20 read and write profile](https://github.com/davidgiven/fluxengine/blob/master/doc/disk-rolandd20.md).
The automated tests use a drive fixture. Physical media acceptance requires
a compatible controller and drive.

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
I also verified in Logic that an original D-20 All dump restored sounds, patches, tones and rhythms.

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

MIDI-file-to-SysEx conversion remains parked. Hardware timing, damaged media
and physical-drive acceptance are not claimed.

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

## Pending physical writes

Only one physical write can be outstanding per instance. If a write fails
and a recovery image is pending, use **Save Recovery Image** before another
write. A failed export leaves the original image available for another attempt.
Verify the physical disk separately before relying on its contents.
