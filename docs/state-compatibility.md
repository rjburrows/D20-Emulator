# Opening older D-20 projects

Keep a backup of your original project, standalone settings and external files.
Open a copy and check the sounds, volume, floppy and host routing before saving.
For a mix that must sound exactly the same later, also export audio. Restoring
D-20 memory does not freeze the synthesis engine, reverb, host or sample rate.

## Recovering a session

- **Missing ROMs** — Select the firmware and preset/reverb folders in Config.
  The emulator checks the ROMs and retries the stored memory. Only the D-20
  A/B 1.12 and C 1.11 firmware profile is supported. ROMs are never embedded.
- **Missing floppy** — The project includes a private disk image. Use
  **Floppy → Save Floppy As** to link a new file. Opening a project does
  not write to the old path or reconnect a physical drive.
- **A failed manual file import** leaves the running sound and source file
  intact. For a readable file with missing ROMs, select the folders in Config.
  While that import is unresolved, Save As uses the running sound.
- **A pending or failed DAW restore** preserves the supplied bytes on save
  up to 512 KiB. This also applies to damaged and unknown formats. Larger
  payloads cannot be retained. An empty response is returned in that case.
  Do not overwrite the original project. A DAW may replace its stored copy.
- **Standalone resume** leaves the previous settings entry intact during a
  pending or failed restore. Automatic resume follows the explicit launch
  preference. Choosing the startup default skips automatic recall.
- **Unsupported or damaged state** — Open the original backup with the
  version that saved it or a newer compatible release. If you decide to
  abandon recovery, use **Config → Discard Unresolved State** and confirm.
  This enables future saves of the current instrument. It cannot repair
  corrupt data. The button appears after the load finishes.

## Compatibility contract

Application and state versions are independent. The current writer still
uses UTF-8 D20Session XML, version 1, profile AB1.12-C1.11. Manual standalone
files use the same bytes. Standalone settings store a JUCE MemoryBlock
encoding under `filterState`. A standalone save adds a millisecond timestamp.
The older D20-SHELL-1 marker (including its trailing zero) has no memory
and is ignored.

| Saved data | Restore rule |
| --- | --- |
| Firmware and preset folders | Paths up to 4,096 bytes each. Relink after moving a library. |
| Master volume | 0–1023. Missing volume defaults to 1023. |
| Save time | Optional. Older standalone resume uses the settings modification time when available. Manual imports display the filename. |
| Battery RAM | Optional 32,768 bytes with SHA-256. Keeps written patches and settings. |
| Temporary edits | Optional 2,048 bytes with SHA-256. Eight parts with 10 timbre and 246 tone bytes each. Requires battery RAM. |
| Floppy | Optional 239,616 bytes with SHA-256, original path and write protection. Absent protection defaults to writable. |
| User Default | Separate 64 KiB maximum. One enable byte and a dated v1 sound state followed by a SHA-256 digest covering both. No media or paths. |

Builds 0.1.52–0.1.56 did not store temporary edits. Firmware reconstructs
the working sounds from the saved memory. Starting with 0.1.57, project
recall includes the temporary edits and a shared User Default is available.
Older versions may silently discard those fields on re-save. Use a copy
when downgrading. Sequencer position, held keys, CPU state and in-flight
transfers are outside this format. Save songs and patterns to disk separately.

The [startup preferences](startup-defaults.md), shared ROM locations, audio
buffer preference, MIDI ports and editor options stay local. DAW projects
take precedence over the startup bank. The instrument exposes one stereo
bus named Output, no audio inputs and no custom automation parameters. The
DAW owns track routing, automation assignments and device connections.

## Release checklist

1. Compare the new writer with the [frozen synthetic inputs](../tests/compatibility/README.md).
   Preserve every reader, historical default and field limit. Use the oldest
   representation that can store the populated fields. Extend migrations
   and fixtures before introducing a new schema. Never regenerate baselines
   as part of testing.
2. Build both plug-ins and standalone on each platform. Run
   `ctest --test-dir build/release -C Release -L compatibility --no-tests=error --output-on-failure`
   and the complete suite. Both installer jobs require the state and bundle
   checks independently before packaging.
3. Preserve AU aumu/Dtwe/Rmid and the org.rolandmidi.d20emulator bundle
   identifier. Preserve both VST3 class IDs, parameter IDs and ordering,
   MIDI directions, channel layouts and bus order. Validate the generated
   bundles and open older DAW projects privately on macOS and Windows.
4. Exercise save during load, relinking, damaged and oversized input,
   standalone restart, default selection, cancellation and private disks.
   Check firmware readback and host routing separately. Keep private sessions,
   banks, ROMs and user paths out of the repository.

## 0.1.61 safeguards

Standalone automatic resume checks the engine and transfer status before
encoding and again before replacing preferences. A pending restore, fault,
active input, partial frame, stopped input, queued file or physical write can
block the save. A missing engine cannot replace an existing session. Stop
the sender, reset input, resend the whole transfer and wait for the queue to
clear. Resetting alone cannot undo data already accepted by the firmware.
The emulator cannot detect a missing final message between otherwise complete
independent dumps. Keep backups.

DAW saves retain unresolved project bytes separately. A discard confirmation
applies only to the request that opened it. The state format, startup modes,
User Default and ROM-location preferences remain unchanged. Native AU and
VST3 automated tests exercise immediate retention of an unresolved historical
bank. A host project save, quit and reopen with working ROMs remains a manual
acceptance check.
