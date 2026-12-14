# Session persistence — version 1

Host state contains firmware/preset folder paths, all 32 KiB of A/B battery RAM,
temporary timbres and tones for parts 1–8, master-volume position, and an optional mounted floppy snapshot with remembered
path/protection. Proprietary ROMs, active voices, CPU/peripheral registers,
volatile C-board sequencer RAM and playback position are excluded. Restore
boots the firmware with retained RAM and then restores the eight sound buffers.
A hardware-style warm or cold reset still discards temporary edits.

In Logic, wait for the dump to finish, save the project and reopen it with
playback stopped. The sounds should already be present before the MIDI regions
play. A panel Write is only needed to store a sound in a D-20 memory slot.
AU and VST3 report sound changes to the host even with the editor closed.
Older saves without temporary sound data use the firmware's startup sounds.
Re-send any missing temporary dumps once and save a new project copy.

Use native Song/All Save to capture unsaved sequencer material onto the floppy
before saving a DAW project. After restoration, native Load recovers it from the
embedded image. A/B pattern records present in battery RAM are retained, but
this does not serialize the complete C-board recording/editing state. Full
Song/user-pattern/rhythm-chain round-trip acceptance remains separate.

## Saving and startup defaults

Standalone provides manual state-file save, load and reset through its window
menu and normally reopens its last saved session. AU and VST3 save and recall
their instance state through the DAW project. Fresh instances use remembered
ROM locations and the [configured startup sound](startup-defaults.md).
A Logic template with saved instrument state takes precedence.

The private file `Defaults/D20-AB1.12-C1.11.defaultstate` sits beside the
[ROM location configuration](interface-and-rom-loading.md). This build
supports one firmware profile. A separate `Defaults/start-with-default`
marker controls standalone launch only. Neither preference is serialized
into DAW projects. Do not redistribute saved sound data.

The 64 KiB file limit covers one enable byte, a versioned D20Session payload
and a SHA-256 digest of both. The payload requires the matching firmware profile,
timestamp, battery RAM and temporary sounds. ROM paths and mounted media
are excluded. Writers acquire a nonblocking lock, validate a temporary copy
in the same directory and atomically replace the destination.

## Ownership and callbacks

The worker can share concurrent ROM reads, then reads the startup sound
independently per instance. It checks the request generation before and
after boot. Host restoration supersedes provisional startup and keeps its
own recoverable data if ROMs are missing. Manual default recall prepares a
replacement before swapping machines. Config reads the summary when opened
and after operations. Explicit saves encode an immutable snapshot on the
message thread. Audio processing performs no default storage operations.

The worker publishes immutable state after completed control, audio and idle
work. `getStateInformation` encodes that published state without reading a live
Machine or accessing files. During a queued Restore, the requested state is
immediately available to a subsequent save. Every processor owns its data.
Saving during an unfinished operation captures its previous published boundary;
wait for the firmware response before saving an edit.

`setStateInformation` validates the buffer then queues Restore, superseding
pending controls. The worker reads verified ROMs and runs six emulated seconds.
Audio stays silent during this boot; ordinary playback is implemented. A valid
state with unavailable ROMs remains recoverable, including its RAM and paths.
Malformed state is rejected before replacing working state.

Changing ROM folders uses a different transactional path: validate and boot a
replacement before replacing working RAM/media/paths. Failed or cancelled folder
selection preserves the current instance. Selecting folders again can recover a
project whose ROMs moved. Shared defaults apply to fresh instances; explicit
project references stay authoritative. See [ROM loading](interface-and-rom-loading.md).

## Format and validation

XML root `D20Session`, `version="1"`, `profile="AB1.12-C1.11"`. Additive fields
retain compatibility with earlier valid version-1 saves. Input is bounded to
**512 KiB**; saved paths are capped at 4,096 UTF-8 bytes. Battery RAM, sound edits and floppy
images use JUCE's custom length-prefixed base64 encoding and SHA-256 checks.
RAM must be 32,768 bytes and a floppy 239,616 bytes. The optional sound block
contains eight 10-byte timbres followed by eight 246-byte tones (2,048 bytes). Both the declared size and
encoded payload length/alphabet are checked **before** JUCE allocates storage.
Master volume must be 0..1023; older projects default to 1023. Floppy protection
is 0 or 1. Unknown profiles/versions, malformed XML, bad encodings/sizes/hashes
and invalid volume/protection are rejected. The old `D20-SHELL-1` marker is
ignored because it contains no recoverable data.

A restored floppy is private and is not automatically linked for writes to its
remembered external path. Save Floppy As publishes/links a new image. Duplicate
tracks receive independent machine RAM and floppy snapshots; direct SysEx port
selections are not duplicated. See [floppy management](virtual-floppy-plan.md).

## Verification and acceptance

Public tests exercise round trips, escaping, legacy defaults, malformed and
oversize states, hostile allocation declarations, truncated/invalid encodings,
size/hash failures, pending restore and missing-ROM recovery. Private processor
tests verify retained tones/mode/volume, independent instances and mounted-image
restoration without external overwrites. Logic Performance-mode restoration and
subsequent ROM/configuration checks have user acceptance. Processor tests do
not replace DAW project save/reopen or native musical-data persistence acceptance.
