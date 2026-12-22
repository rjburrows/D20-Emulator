# Startup default

## Prepare a starting bank

1. Open **D-20 Emulator** standalone. In **Config**, select both ROM folders
   and wait for the instrument to finish starting.
2. In **SysEx**, choose **Load SysEx file** and select your own D-20 bank
   (`.syx`, `.mid` or `.midi`). Follow the [firmware receive instructions](sysex-input.md)
   for that dump. Wait for the transfer and any front-panel Write to finish.
3. Check the rhythm setup, voice reserves, MIDI assignments and effects.
   Write edits you want stored in instrument memory.
4. Select the desired mode, starting patch or timbre and master volume.
5. Choose **Config → Save Current State as Default**. Confirm **Replace**
   if a copy already exists. The date and time identify the saved copy.
6. New AU and VST3 instances now start with **User Default State**.
   For the same behaviour every time you open standalone, select
   **On launch: Use startup default**.
7. To return to normal firmware startup, select **Initialised Memory (AcouPiano1)**.
   The saved copy remains available. This selection affects future starts.
   Cold boot initializes the current instrument and discards unsaved edits.

## What changes immediately?

| Config control | Effect |
| --- | --- |
| Initialised Memory | Stops automatically loading the saved copy. |
| User Default State | Enables automatic loading for new instances. |
| Save Current State as Default | Saves this instance's sound and volume, then enables automatic loading. |
| Restore User Default | After confirmation, replaces this instance's sound and volume even when automatic loading is off. |
| Clear Default | After confirmation, deletes this firmware's copy. Running instruments keep their current sounds. |

Standalone starts with **On launch: Resume previous session** selected.
If there is no previous session, it uses the startup choice. Explicitly
opening a saved file takes priority over the startup preference. If a previous
restore is unresolved, [recover or discard it first](state-compatibility.md). Saving a default from AU or
VST3 works the same way as saving one from standalone.

A project, duplicated track or host preset recalls its own state when the
host supplies it. A new default never updates existing projects retroactively.
To use the default in an existing track, restore it in that instance and
save the project. Reopen Config to refresh a change made in another instance.

## What is stored?

The copy includes D-20 battery RAM, the eight melodic parts' temporary
timbres and tones, and master volume. This covers written patches and tones,
rhythm assignments, mode, selection and instrument settings retained by
the firmware. It excludes floppy images, unsaved sequencer work, live notes,
ports, routing, zoom, key holds and ROM files. Use native disk saves for songs.
The D-20 has no emulated PCM expansion slots.

Look for **Loaded User Default**, **Initialised Memory** or **Loaded Previous state**
in the status line. If a default fails validation, startup uses initialized
memory and shows a warning. Clear the damaged copy or replace it from a known
good instance. A failed manual restore preserves the current sounds.
See [session persistence](session-persistence.md) for storage and compatibility.
