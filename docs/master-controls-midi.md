# Master controls and MIDI menu (0.1.15)

## Operation

- **TUNE/FUNCTION** opens Master Tune. Value buttons or the Value slider adjust
  the original setting; Exit returns to play. The renderer now applies the
  firmware's master pitch offset, including during sustained notes. The setting
  is retained in sound battery RAM and survives project/warm restoration.
- **VOLUME** now controls the complete stereo output, including BOSS reverb and
  metronome. Minimum is silent; maximum preserves the preceding build's gain.
  The physical pot position is saved independently in project state and survives
  editor reopening and cold/warm boot. Old projects default to maximum/unity.
- **MIDI** opens the original mode-specific menu. Display buttons select pages;
  Value buttons/slider edit them; Exit returns to play. In Multi Timbral mode,
  Part1–Part8 and PartR channels can be set from 1 to 16. There is no OFF channel
  on these Multi pages (Owner's Manual Vol.2 p.10).
- In Performance mode, the menu includes Receive/Transmit/Rhythm channels,
  Local, Bender, Modulation, Rx Volume, Hold, Program Change, Tx All Notes Off,
  Exclusive Unit Number and Patch Dump. Incoming notes and tested controller
  filters follow the original firmware settings; no host-side remapping is used.

Since 0.1.18, host MIDI OUT, SysEx receive/transmit and DATA TRANSFER are
connected. All 39 physical caps are active, with two sliders. See
[SysEx operation, port routing and validation limits](sysex-midi.md).
Since 0.1.34, on-screen keys use the native local scanner path, including
Performance Split routing, configured transmit channel and LOCAL OFF behavior.
Automatic host synchronization remains later work.

## ROM and schematic evidence

Original A/B 1.12 firmware stores Master Tune at C994 (low seven bits), with a
retained copy at battery offset 7F80. The routine beginning at 3A52 loads C994,
multiplies by 171, subtracts 2AC0, arithmetic-shifts right by six, and stores the
signed word at D100–D101. This gives -171 at value 0, 0 at 64, +2 at 65 and
+168 at 127, in LA pitch units (4096/octave). The observer waits for the high
byte D101, validates the raw/derived pair and emits an immutable timestamped
update. It never patches ROM, running firmware RAM or the firmware computation.

The worker renders up to each tune event before applying it and restores the
current tune snapshot at every host stream start. A dedicated D-20-only Munt
entry point updates the master pitch delta; no extra per-part fine tuning or
MIDI pitch bend is introduced. The existing PCM master-tune flag behavior is
retained. Owner's Manual Vol.1 p.31 says tuning survives power-off and warns
that PCM tones may not tune correctly through Master Tuning.

The hardware Volume slider controls the analogue output path (Service Notes
p.19; Owner's Manual Vol.1 p.7), rather than an ADC parameter. Its software
counterpart scales the full rendered output after reverb/rate conversion, with
squared slider travel and a maximum 5 ms full-range gain ramp. This taper is an
approximation, not a measured reconstruction of the physical potentiometer.
There are no allocations, CPU resets or note retriggers in the volume path.

## Validation

- Master-tune observer: completed-word ordering, signed endpoints, bookkeeping
  bit, immutable snapshots, duplicate suppression and invalid-pair rejection.
- Private original-ROM/audio regression: tune endpoints and measured relative
  pitch, sustained-note retuning without retrigger, retained tune restoration,
  output mute/recovery/taper, Multi receive channels 1/2/16, rhythm channel
  reassignment, Performance receive channel and Bender/Rx Volume filters,
  receive-channel restoration and navigation through both MIDI menus.
- Actual JUCE editor/processor: both sliders and MIDI button reach their
  handlers, volume survives a new processor/state restore, old state defaults
  to unity and malformed volume values are rejected. At 48/96 kHz, a held organ
  mutes/reappears through the master output without new note-ons, underruns,
  dropped blocks or audio-generation changes, including the loaded BOSS mix.
- Existing transport, reverb, state, processor and device regressions are run
  alongside these checks. Physical pitch/output calibration and Logic listening
  acceptance remain separate from automated integration checks.

Reproduce the private-ROM regression with the existing hash-checking driver:

```sh
python3 -m tools.panel_controls_probe --firmware-dir "..." --wave-dir "..." \
  --runner build/juce/d20_master_controls_rom_test
```

This analysis uses dynamic original-ROM traces and instruction decoding, not a
new Ghidra analysis pass. Song persistence and disk work are unchanged.
