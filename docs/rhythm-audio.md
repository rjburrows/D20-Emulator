# Firmware rhythm audio (0.1.8)

The ninth original-firmware part now reaches the existing dry LA renderer.
External MIDI channel 10 uses the same paced C-board input as melodic notes;
there is no host-MIDI-to-synth shortcut. The Rhythm switch (SWS3/SWD3, SW11)
is enabled and enters Pattern Play. Display Up opens Manual Drum; Edit opens
Rhythm Setup. Synth returns to melodic play. This does not enable Start,
Stop, Tempo, the keyboard or the sequencer engine's host integration.

## Evidence and selection

| Original-firmware data | Use |
| --- | --- |
| CB20 + context, high nibble 8 | Rhythm voice owner; melodic parts remain 0..7. |
| CB80/CBA0/CBE0 + context | Firmware key, curved velocity, and start/release. |
| CBC0 + context | First hardware slot's even byte offset, 0..62. |
| D0C0 + that offset | Word offset into the 85-entry rhythm setup (4 bytes per key). |
| C090 + setup offset | Assigned tone, per-key level, pan and reverb switch. |
| CB10/CB11 | Firmware-selected rhythm tone header pointer. |
| Preset 1200..3FFF | Compressed preset rhythm headers and enabled partials. |
| Bank-20 battery RAM, 8000..BFFF | Uncompressed user-memory rhythm tones, including first tone at 8080. |
| Fixed work RAM | Uncompressed edited tone snapshots when the firmware selects one. |

Original-ROM checks establish MIDI 36 -> tone 79 (r16, BassDrum 2), MIDI 38
-> tone 82 (r19, SnareDrum1), closed hat 42 -> firmware key 1, and open hat
46 -> firmware key 0. A closed-hat event produces the original firmware's
release write for the open-hat context. That key/release is preserved; the
adapter does not apply Munt's unrelated MT-32 timbre-70/71 hat rules.

The setup covers keys 24..108, matching the Owner's Manual Volume 2 Rhythm
Setup section, printed pp.80–85 (PDF pp.118–123). Preset tones contain a
14-byte common header and 58 bytes for each stored partial; muted partials
repeat the preceding partial. User-memory and edited work-RAM tones contain
all 246 bytes. The source pointer and assignment come from executing firmware,
not a hard-coded kick/snare/sample-name map. No reference images or ROM bytes
are bundled with the plugin.

## Renderer and state

A D-20-only rhythm entry point accepts the selected immutable tone snapshot,
original setup key, firmware synthesis key, velocity and per-key level/pan.
Each key has persistent tone/cache storage inside its own synth instance;
active partials never point into a temporary stack snapshot. The renderer is
activated even if drums are the first/only notes played. Part gain, expression,
modulation and bend observation now includes the ninth part, retaining the
original firmware's receive gating. Host voice clearing includes rhythm
controllers and partials.

Melodic and rhythm voices share the 32-partial preview renderer. Detailed
hardware allocation and completion timing remain approximate, as recorded
in the dry-audio and part-parameter notes. Reverb switches are captured and drive the optional verified BOSS path; see
[reverb integration](reverb-integration.md). This is drum synthesis from original tone/PCM data,
not a claim of measured hardware audio equivalence or sequencer completion.

Rhythm edits remain volatile until the original Write workflow is completed
for the selected key. From Manual Drum, Edit opens the setup page; Write,
Enter, Write (lift protection once), Enter commits the selected key. The
native test edits and writes C4's setup, then warm-restores the battery RAM
and checks its tone, level and pan. Since 0.1.34, click the on-screen keys to select the setup note through the
original local-keyboard path. Click and hold plays a note; release or drag away
sends its release. Dragging between keys releases the old key before pressing
the new one. Hiding the keyboard, opening modal pages, losing focus or closing
the editor releases the held key. The 61 keys cover MIDI 36–96; the full 85-key
setup range is not exposed by this physical-keybed view. The plugin
continues to save battery RAM plus ROM paths, rather than volatile edit
buffers. A DT1 input is used in the owner-thread native test to prepare setup
fixtures through firmware; host SysEx transport is now implemented; see [SysEx MIDI](sysex-midi.md).

## Verification

The ROM-free rhythm test covers compressed partial expansion, memory/edit
sources, pointer bounds, immutable metadata, slot-to-setup selection and
firmware key-0 release. Original-ROM tests cover audible/different kick and
snare, hi-hat choke, per-key pan/level, user-memory tones, protected setup
Write/restore, 64 rhythm hits with a melodic chord, release tail and panel
navigation. Unsupported external rhythm keys are outside the supported setup
range; no out-of-range setup access is sent to the renderer.

Build `d20_rhythm_rom_test`; run the existing hash-checked
`python3 -m tools.panel_controls_probe` wrapper with
`--runner build/juce/d20_rhythm_rom_test` and the private firmware/wave paths.
The JUCE test also exercises channel-10 drum-only audio through actual host
callbacks and verifies silence after stop/restart, plus the actual Rhythm
and Synth button callbacks. Neither test requires physical audio hardware.


## Local scanner and part feedback (0.1.34)

The existing MB63H149 window now receives bounded, serialized key events at
0D7C (physical key 0–60) and 0D7D (bit 7 = on, low seven bits = velocity).
Each event raises the dedicated HSI0 interrupt: original A/B ISR 1E84 enqueues
it, bank 2 routine 873F consumes it and maps physical key zero to MIDI 36.
The original A/B-to-C notification selects the Rhythm Setup key. Neither LCD
text, selected-key RAM, sound RAM nor renderer state is patched by the UI.
Events are ten milliseconds apart; original velocity 100 is used for clicks.

Performance Split/Upper/Lower and LOCAL follow original firmware. LOCAL OFF
mutes internal key-triggered voices but retains MIDI transmit output. Incoming
MIDI remains independent. Tests select, edit, Write and warm-restore a non-default
rhythm key; validate white/black/end keys, repeated releases, split routing,
transmit channel changes and LOCAL OFF; and use the actual JUCE editor callback.

Part activity is a presentation overlay on the existing hardware LED feedback:
number 1–8 and Rhythm flash green for 180 ms after a firmware-confirmed voice
start. Counts come from VoiceBridge part ownership, rather than MIDI channel
numbers, so reassigned parts, dual layers and local drums follow the actual
routing. Metronome events do not flash Rhythm. The overlay never writes the
emulated LED latches and clears on restart.
