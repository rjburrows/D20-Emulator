# Dry LA32 audio integration (0.1.5 preview)

**Historical checkpoint:** version-specific observations and measurements below
are retained as history. Current implementation/contracts and corrections are
summarized in [the validation audit](validation-audit.md).

This records the original audio checkpoint. Current part/controller mapping
and remaining renderer limits are in [the 0.1.7 parameter bridge](part-parameter-bridge.md);
current panel capability is in [the panel notes](front-panel-preview.md).

## Scope and evidence

The worker owns the coupled original-firmware machine and an instance of the
Di-111-derived Munt renderer. Host MIDI is delivered through C-board ASCI0,
not sent to a parallel synthesizer. A/B RAM writes identify voice events;
the adapter uploads the actual 246-byte tone-temp snapshot before note-on.
The preset's 256 four-byte PCM entries at 0x0900 and the separately hash-checked
1 MiB PCM image drive the renderer. No Roland ROMs are bundled.

A/B 1.12 observations (CPU-visible addresses):

| Data | Address | Meaning |
| --- | --- | --- |
| Tone temp | C1E4 + part × 246 | Common parameters and four partials |
| Part/context | CB20 + context | Part number in high nibble |
| Key | CB80 + context | Firmware-selected note |
| Velocity | CBA0 + context | Firmware velocity curve output |
| Release/start | CBE0 + context | Bit 6 releases; fresh start follows key/velocity/part writes |
| Slot flags | CC40 + 2 × slot | Observed allocated 20, releasing PCM 40, inactive 80 |
| Slot/context | CC81 + 2 × slot | Allocated hardware-slot owner |
| Context slot chain | CBC0 + context | Completion chain; bit 7 ends reuse wait |
| LA32 status | Read 0400 | Slot + 1 modulo 32, consumed by EXTINT handler |

Two missing peripheral behaviours were identified experimentally:

- P1.2 must change levels for the waits at 671E/6721. The preview supplies
  a provisional 32 kHz square wave, with the same nominal phase as P0.4.
- Voice reuse waits at 68CB/68D0 need LA32 dispatch acknowledgement. The
  preview finds an allocated/releasing slot for the waiting context and
  raises EXTINT. Original ISR 778D reads 0400; the original bank-3 handler
  at 98C0 updates the CBC0 chain. No CPU PC, firmware RAM or opcode patch
  releases the wait. Falling edges separate successive status interrupts.

The dispatch acknowledgement follows Di-111's hardware-status stub approach,
using D-20-specific addresses confirmed by traces. It is an explicit preview
approximation, not a cycle-accurate LA32 ramp/envelope completion model.

## Host transport

Input and timestamped stereo output use bounded SPSC queues. Firmware and
DSP run on the worker; the real-time callback does not take a mutex, read
files, allocate a renderer, or wait. Missing/late samples are silent and
underrun frames are counted. Queue saturation triggers automatic transport
recovery while retaining sound RAM. A 32,768-frame stereo buffer tracks
generation and stream IDs at timeline boundaries so old audio cannot enter
a replacement or restored stream.

On macOS the host is told a fixed latency of max(2048, 2 × prepared maximum block)
samples. On Windows the latency is the larger of 10 ms and 1.5 × the
prepared maximum block, rounded up to whole samples. Supported preview formats are integral 8–192 kHz and up to 8192
frames per block. Explicit offline mode waits for a worker completion ticket;
real-time mode never waits. Stream changes clear renderer voices/resampler
history and send All Notes Off through the original firmware. The plugin
reports a conservative ten-second tail.

## Limits

This checkpoint is dry melodic audio. Reverb, rhythm voice translation,
full firmware-to-renderer patch/system/controller parameter mapping and
hardware audio/timing comparisons remain pending. The renderer uses its
preview defaults for tuning, gain, pan, voice allocation and analogue output;
these are not claims of matching the D-20 output circuit. The 39-button
front panel still enables only the verified Multi/Perf switch.

The Di-111 Munt import and local changes are recorded in
[the renderer notice](../third_party/di111-munt/NOTICE.md). Bundles include
its author/license notices before signing.

## Reproduction

Configure with the existing local JUCE checkout, then build D20ShellTest,
d20_sound_probe and the CTest targets. The private-ROM shell test takes the
firmware directory and preset/PCM directory as its two arguments.

`python3 -m tools.sound_probe --firmware-dir FIRMWARE --wave-dir PRESET_PCM`
hash-checks all six dumps, feeds them to the offline probe, and writes
build/first-dry-note.wav. It checks a firmware-generated two-note chord,
explicit and zero-velocity note-off, finite/nonzero audio, silence before
note-on, and decay after release.

## Verification

The initial dry render and 48 kHz plugin audio passed. Synthetic tests cover
voice-event assembly, immutable snapshots, duplicate/steal/release handling,
status/IRQ slot matching, fixed output latency, stream isolation, offline
completion and failure muting. The real-ROM JUCE integration passes repeated notes across 48/44.1/96 kHz
streams, explicit offline callbacks, release to silence and zero underruns.
The slot-owner byte is CC81 (not the adjacent CC80 modulation byte), verified
by A/B's store at 66DB and by context-1 reuse through the original ISR.
Held-note stop/restart isolation also passes. Full make tests and all six
CTest suites pass. AU, VST3 and Standalone bundles pass version/signature/
license-resource checks. Logic live playback/bounce and hardware sound/timing
equivalence remain unverified.
