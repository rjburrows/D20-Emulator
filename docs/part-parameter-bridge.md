# Firmware part parameters (0.1.7)

The original A/B 1.12 firmware supplies the melodic part settings. The adapter
observes completed work-RAM writes and immutable note snapshots; it never
routes raw host MIDI directly into Munt. C-board routing and receive-enable
switches therefore remain authoritative, including Performance-mode MIDI
controller gates. The bridge covers eight melodic parts and the ninth rhythm part.

## Observed map

Addresses below are CPU-visible, with `p` in 0..8 (8 is rhythm) and a 16-byte stride.

| Address | Parameter | Evidence / representation |
| --- | --- | --- |
| C002 + 16p | Key shift | Panel Timbre edit increments 24 to 36 for +12 semitones; firmware note key remains 60. |
| C003 + 16p | Fine tune | Panel Timbre edit, 50 neutral, 100 = +50 cents. |
| C008 + 16p | Patch/part level | 100 after Multi cold boot; initial Performance Split sets both active parts to 84. Separate from MIDI volume. |
| C009 + 16p | Pan | CC10 endpoints produce 0 and 14. Roland ordering is R7 to L7, not GM's left-to-right order. |
| CA94 + 16p | Normalised MIDI volume | CC7: 127 -> 100, 100 -> 78, 64 -> 50, 0 -> 0; independent of C008. |
| CA08 + 16p | Normalised expression | CC11: 127 -> 100, 64 -> 50, 0 -> 0. |
| CA07 + 16p | Modulation | CC1 passes 0..127. |
| CA06 + 16p | Hold pedal | CC64, pressed at >=64. |
| CA0A/CA0B + 16p | Effective bend | Signed little-endian word, already scaled by original Bender Range handling; observed endpoints -4098/+4097 for a 12-semitone range. |

The key-shift/fine-tune interpretation also follows Owner's Manual Volume 2,
Timbre editing, printed pp.96–100 (PDF pp.134–138). The gain/pan placement is
shown in its Timbre parameter signal diagram, printed p.98. Service-note
board wiring remains the source for input/output devices. Address assignments
above were checked by original-ROM input traces, not taken from D-110 RAM
addresses by analogy.

The bridge waits for the high-byte write before emitting a bend update; the
8097 interpreter completes word stores low byte then high byte. It filters
invalid parameter ranges and suppresses unchanged snapshots. A note-on also
contains a complete parameter snapshot, so a new renderer stream receives
current settings even if no controller changed after the stream reset.
Reset retains callback wiring; no handlers or parameter state are global.

## Renderer application

Key shift is applied once in the renderer, since the observed firmware note
key does not contain the Timbre shift. Bend is transferred in LA pitch units
(4096/octave), without applying another bend range. Fine tune and pan use the
existing LA parameter representations. Split and Dual note/part selection
remain entirely firmware-owned: the initial Split sends low notes to part 2
and high notes to part 1; changing Key Mode to Dual emits both parts.

Patch level, normalised MIDI volume and expression remain three separate
gain stages. The experimental D-20 renderer uses Munt's logarithmic level
table for these values at the partial amplitude input. It neutralises those
stages inside the tone envelope to avoid applying them twice. This lets live
volume/expression move down and back during attack/decay without restarting
or trapping the tone envelope. A short per-partial logarithmic smoothing
step limits abrupt gain changes. Ring-modulating slave gain follows the
same exclusion as Munt's existing TVA gain calculation. Other profiles retain
their original envelope/gain path.

The transfer curve, smoothing and timing remain renderer approximations
pending physical D-20 comparison. They are not a measured LA32 ramp model.
Bend, modulation, pedal and gain update held voices; pan and Timbre key/fine
tuning use Munt's note-start caches. Seamless held-note pan/tuning edits are
not claimed. Global tuning/output level, assignment/reserve handling, completion feedback,
reverb and rhythm translation are now implemented; see [master controls](master-controls-midi.md),
[voice allocation](voice-allocation-fidelity.md), [reverb](reverb-integration.md)
and [rhythm](rhythm-audio.md). Aftertouch and exact hardware behavior retain
their separate evidence/acceptance limits.

Pedal state reaches Munt along with firmware-generated key releases. Omitting
it would start the renderer's release envelope while the original firmware
still considers the note held. No extra synthetic note-on is used on pedal
or volume recovery.

## Validation and reproduction

`d20_part_bridge_test` is ROM-free: address/part isolation, effective values,
immutable snapshots, signed word completion, deduplication and invalid-range
rejection. It runs through both Make and CTest.

Build `d20_part_parameters_rom_test`, then use the existing hash-checked ROM
wrapper with `--runner build/juce/d20_part_parameters_rom_test`, the private
`--firmware-dir` and `--wave-dir` paths. It checks:

- MIDI volume and expression change audio energy, including zero volume.
- Pan endpoints reach the correct output side; part 2 controls do not alter
  part 1.
- The actual +12-semitone Timbre edit doubles the dominant pitch, without
  changing the firmware note key. +50-cent fine tune raises it about 2.93%.
- Bend uses the original effective range, rather than scaling it twice.
- Protected Timbre Write, retained-RAM warm restore and a separate untouched
  instance preserve the expected settings independently.
- Original Split and Dual routing produces the expected parts and audio.
- Sustain holds an organ after key release, then releases on pedal-up.
- Volume down and back recovers a held organ without a new note-on.
- Modulation changes the render of an actual firmware-selected organ versus
  a matched no-modulation render, beyond baseline renderer variation.

The JUCE real-ROM integration additionally sends host CC7 to an already
playing organ through the normal audio callback/worker/firmware path. It
requires audible initial/recovered windows, a quiet zero-volume window, no
extra note-on and no lost blocks or offline underruns. Existing project
state tests retain the full battery RAM, validate independent instances and
missing-ROM recovery. Current state additionally retains master volume and an optional floppy image;
volatile MIDI controllers and unsaved edit buffers are not serialized. See
[session persistence](session-persistence.md).
