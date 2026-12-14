# Sequencer, rhythm and transport (0.1.14)

The original Sequencer, Stop, Start and Tempo switches are now connected.
Together with the already wired Rhythm/Bank/Number controls, the firmware
plays preset and initialized user patterns, programs and plays rhythm-track
chains, and records external MIDI into melodic tracks and rhythm Track 8.
No host-side pattern scheduler replaces the original CPUs.

## Panel operation

- **Rhythm**, then Bank/Number, selects a pattern. Start plays it; Stop stops it.
  P-11–P-48 are presets; P-51–P-88 are writable user slots. The tested fresh
  P-88 slot contains the firmware's initialized 13-hit template.
- **Ctrl/Cmd-click** holds **Stop**, **Tempo**, or **Enter** down and outlines the held cap
  in cyan. Click it again to release, or Ctrl/Cmd-click another holdable cap to move
  the hold. Other caps send their usual taps.
- Hold **Stop**, then click **Start** for Reset Start. Stop releases automatically.
- Hold **Tempo**, then click **Start** for metronome alone. Tempo releases automatically.
- Hold **Tempo** and use Value buttons/slider for tempo, 40–250 BPM in steps of 2.
  With Tempo held, Lower selects rhythm level and Upper selects metronome level.
  Release Tempo after editing. An unchanged physical slider value does not
  create movement; move it when entering a parameter at the same end position.
- Hold **Enter**, then click **Sequencer** for ROM Play. Enter releases automatically.
- **Sequencer** opens song/track mode. INT/CARD arms the rhythm track; Bank
  buttons arm melodic tracks. The firmware keeps its original record/play menus.

Held caps are released on editor close, ROM reload and the editor's boot/reset
actions. Normal panel taps, including mode changes, use the worker's live input
queue without restarting the host audio generation. All 39 caps are now wired, including MIDI and Data Transfer (0.1.18 onward).

### External MIDI recording

Use the original external-recorder workflow, rather than ordinary keyboard
track recording: Sequencer → Edit → Display Up four times → External REC →
Enter → time signature → Enter → select Part8 or Rhythm for Track 8. Then
Start, send MIDI on the parts' matching channels, and Stop. Reset Start
plays the recording. This is the owner's manual Vol.2 pp.172–174 workflow;
**External REC replaces the existing sequencer performance**, as on hardware.

The regression records simultaneous notes on channels 1 and 2 plus a channel-10
kick, then replays them with no further host MIDI. It verifies separate melodic
owners, the drum on Track 8, note identity, and a roughly 250 ms recorded gate.
The separate rhythm-track regression records P-11 followed by P-48, then checks
that Reset Start plays the programmed pattern chain.

## Clock correction and evidence

The earlier bring-up scheduler assumed 4 MHz for C. Rhythm playback exposed a
120 BPM eighth-note interval of about 312.5 ms, equivalent to 96 BPM. Service
Notes p.17 identifies the C-board 10 MHz crystal. Hitachi's HD64180 User's
Manual (October 1985), section 2.14, printed p.93 specifies a divide-by-two
system clock: C therefore executes at 5 MHz. A/B remains at 12 MHz.

[Manufacturer clock-generator reference](https://www.bitsavers.org/components/hitachi/64180/HD64180_Users_Manual_Oct85.pdf)

The linked scheduler now advances C with a 12:5 rational ratio, retaining its
fractional phase after each instruction/interrupt step. PRT, CSI/O, instruction
bodies and the firmware's tempo algorithm are unchanged. Runtime P-11 eighth
intervals measure approximately 750.29, 250.07 and 120.15 ms at displayed
40, 120 and 250 BPM; metronome quarters are approximately 500 ms at 120 BPM.
Existing cold/warm boot, MIDI and audio regressions also pass with this clock.
This corrects the nominal frequency, not all physical bus-cycle timing.

## Original metronome voices

A/B dispatches clicks through the rhythm owner with internal keys 22 and 23.
D0C0 slot words contain special values 8000/8001, rather than ordinary rhythm
setup offsets. CB10 points to firmware tone buffers D105/D1FB. Observed start
assembly writes CBC0, CB80, CBA0, CB20 then CBE0 at A/B PCs 667E–6692.
The old ordinary-drum range check correctly excluded external out-of-range
notes, but also excluded these two firmware-only click cases.

The observer now accepts only those special key/sentinel pairs, copies the
actual firmware tone and C9C7 metronome level, and tags the event. The renderer
uses two independent click tone/cache/temp records, dry routing and an amplitude
flag that bypasses rhythm-part gain. It does not manufacture a click sound or
repurpose a user drum slot. Rhythm level zero leaves metronome audible;
metronome level zero suppresses new clicks. Stop and host reset clear playback.
Exact gain and click characteristics still need physical hardware comparison.

## Validation and current boundaries

The private-ROM regression checks real firmware pattern audio, 40/120/250 BPM,
user-slot playback, Stop/resume, Reset Start, metronome timing/level isolation,
mode switching while rhythm and melodic notes play, default song rhythm playback,
rhythm-chain programming/playback, and external MIDI multitrack recording/replay.
The JUCE processor regression also drives pattern Start/Stop without host MIDI
at 48/96 kHz and checks audible output, stable audio generation, no lost MIDI,
no underruns and no further note starts after stopping. UI tests exercise actual
Ctrl/Cmd mouse events, unlatched taps, and held-key cleanup.

```sh
python3 -m tools.transport_probe --firmware-dir "..." --wave-dir "..." \
  --reverb-rom "/path/to/r15179879-hn623257pz20.ic33"
```

The reverb argument is optional. The existing sound/voice clock, parameter
bridge and host queues are reused. Original firmware determines pattern-change
and stop scheduling; no artificial instant-stop or host-side quantization is
added. Tests allow the current pattern/measure to settle before asserting Stop.

**Song/track recordings are currently temporary.** Host state saves ROM references, A/B battery RAM, temporary melodic sounds, master volume and an optional
floppy snapshot; C-board sequencer RAM/live position are not directly serialized.
Native floppy Save/Load and full host SysEx are implemented. Save a Song/All
to the floppy before project save, then load it through the original panel
after restore. On-screen keyboard input is connected through the native scanner
since 0.1.34. Automatic DAW tempo/transport synchronization remains future work. Rhythm-pattern editing with the physical keyboard and a complete hardware
recording workflow need separate validation. Native-file persistence round trips retain separate acceptance. Listening and project behavior in Logic must be
accepted by the user; processor tests do not replace host testing.
