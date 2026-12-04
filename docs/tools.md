# Tools exports (0.1.33)

Tools offers **Export Rhythm**, **Export Song**, and **D-110 Export**. Rhythm
and Song share the MIDI Export tab; D-110 has its own tab. Reports, report
refresh and report saving have been removed. The old diagnostic report code
is a separate CLI/test library and is not linked into the plug-in.

## MIDI sources

Open a native All (.111), Song (.222), Sound (.333) or Rhythm (.444) file;
select a native file from a mounted floppy snapshot; or capture Current instance.
A loaded instance is captured automatically when first opening Tools without a
source. Source captures are immutable: click Current instance again after edits.
The mounted-floppy operation reads a private image copy through [FluxEngine](https://github.com/davidgiven/fluxengine);
it does not write the running disk. Source files remain unchanged.

Note export needs native sequencer data: Song/All for Song, and Rhythm/Song/All
or a current-instance snapshot for patterns. A SysEx sound backup contains no
native Song events. Invalid pointers, extents, pattern lengths and malformed
events fail before output is published. See [native layout evidence](native-all-layout.md).

## Export Rhythm

Choose Specific pattern, All patterns P-11–P-88, User patterns P-51–P-88,
or Rhythm chain only. Specific choices identify their ROM/User source:

| Pattern range | Source | Count |
| --- | --- | --- |
| P-11–P-48 | Verified preset ROM | 32 |
| P-51–P-88 | User patterns in the selected native file/current-instance capture | 32 |
| P-11–P-88 | Both ranges | 64 |

All patterns always includes every slot from 11 through 88, including empty
user patterns. It requires the loaded preset ROM or explicitly supplied owned
factory Tone ROM. User patterns only needs no preset ROM. The exporter never
silently omits preset slots when All patterns is selected.

Each pattern is a separate Type-1 Standard MIDI file containing a conductor
track and one rhythm track, named P-11.mid through P-88.mid as appropriate.
Each has its own time signature and preserves its duration and silent bars.
All/User exports open a folder picker and create a new D20-Rhythm folder (or
numbered sibling); previous exports are not replaced. Specific pattern alone
uses a normal file save picker. Selecting Also export rhythm chain creates
Rhythm-Chain.mid as a separate file in the same new folder, including when
exporting one specific pattern. Validation/cancellation removes an incomplete
batch folder. Rhythm chain only saves one MIDI file with the entire sequence.

A **D-20 tempo: N BPM** readout above the MIDI controls follows the current
instance tempo through the existing editor refresh. It stays visible when
overriding the export BPM and shows unavailable when no valid loaded tempo
exists. Reading this display does not request a full export snapshot.

The Tempo field defaults to **D-20** (empty or 0): every export reads the
current system tempo afresh from the loaded instance, even if its source was
captured earlier or opened from an external file. Enter 4–300 BPM to override
it; clear the field to return to automatic mode. Without a loaded D-20, use
the source Song/All tempo, or 120 BPM for a standalone Rhythm file. A whole
pattern batch uses one captured tempo for all files. Rhythm channel and Rhythm gate remain
selectable. The gate is 1–96 ticks at 96 PPQ, not a claim of original hardware
drum-note lengths.

## Export Song

Select one, several or all of Track 1–Track 8 and Rhythm. Select all and Clear
selection work on the nine checkboxes. Zero selected tracks disables export.
The output is one Type-1 Standard MIDI file, with a conductor track plus exactly
the selected melodic tracks and, if chosen, the expanded rhythm chain. Selected
empty melodic tracks retain their named SMF track. Rhythm-only does not require
valid melodic event pointers. Unsupported stored track IDs fail rather than
being silently labelled as one of the eight physical tracks.

Track identity was checked with original External REC after assigning Part 1
MIDI channel 5: its recorded notes still occupy stored track 1, while track 2
remains independent. Selection therefore follows physical stored tracks, not an
incoming-channel filter. Existing event decoding and provisional output-channel
numbering are retained; unrecorded initial programs are not invented. Recorded
program changes, supported controllers, pitch bend, notes and timing remain.
Tempo defaults to the current D-20 system tempo at export time, with the same
override and source fallback rules as Rhythm export. Rhythm gate and Rhythm channel appear when
Rhythm is selected. They affect generated rhythm notes only; melodic note
lengths and exported channels retain the existing decoder behavior. Existing BETA musical-timing limits remain documented.

## D-110 Export

This always captures **stored memory from the currently loaded instance afresh**
on the worker. It does not use a previously opened external MIDI source or an
old capture. Write unsaved Tone/Timbre/Performance edits into their appropriate
D-20 memories before exporting. Select any combination of:

- Tones: all 64 internal user Tones.
- Timbres: all 128 permanent Timbres.
- Rhythm Setup: all 85 key assignments.
- Performance Patches: all 128, converted to two D-110 banks of 64.

Choose Standard MIDI (.mid, the default) or raw SysEx (.syx), the target unit ID,
and the common Performance MIDI channel. Export selected opens a folder picker.
A new D20-D110 folder (or numbered sibling) contains one file per selected
category, with two files for Performance. Existing folders/files are not
replaced. Validation or cancellation removes the newly created incomplete
batch folder. No MIDI is sent, no original ROM/source file is changed, and
no Python or Di-111 runtime is required.

Load Tones first when included, then Timbres/Rhythm Setup, then one Performance
bank. The A and B Performance banks target the same D-110 slots; load them
separately. After import, select the relevant Patch on the D-110 to apply its
arrangement. See [common D-110 mapping](d110-export.md) and
[Performance mapping/firmware evidence](performance-export.md).

## Export activity

The status window shows timestamped information-level events while a job runs,
then scrolls to the latest result. MIDI summaries include selected tracks,
note counts, tempo, length, file size, rhythm settings when applicable, and the
saved path. Controller, program-change and pitch-bend counts appear when present.
D-110 summaries show selected categories, target settings, progress through the
files, record/SysEx-message counts, sizes, destination and conversion notes.
Failures and cancellations are recorded alongside earlier results.

History is limited to 48 entries and 32,000 characters for the current instance;
it is not saved in the DAW project. No firmware ticks, memory generations or
debug traces are added to this window. Work and log formatting stay on the
background worker; the UI polls updates independently of job completion.

## Boundaries

GUI work only requests jobs; reads/conversion/writes run on the bounded native
worker. Current-instance capture crosses the machine-owner boundary without
reset, live RAM edits, panel presses or CPU-state serialization. Export jobs
preserve the previous valid source after failure. This does not replace the
original Data Transfer menus or selected direct SysEx port controls.
