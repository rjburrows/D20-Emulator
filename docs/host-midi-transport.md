# Host sample clock and MIDI input (0.1.2 historical checkpoint)

**Historical checkpoint:** version-specific observations and measurements below
are retained as history. Current implementation/contracts and corrections are
summarized in [the validation audit](validation-audit.md).

For the current bidirectional SysEx transport, bounds and routes, see
[SysEx MIDI (0.1.18)](sysex-midi.md).

The processor now transfers short host MIDI messages and block timing to its
machine worker. Sound output remains zero; this checkpoint does not yet
connect a synthesizer renderer or return firmware MIDI OUT to the host.

## Timing and ownership

`SampleClock` converts integral sample rates from 8,000 to 384,000 Hz into
12 MHz master ticks using integer quotient/remainder arithmetic. Event sample
offsets use the same phase as block ends. Irregular block sizes do not add
rounding drift; CPU instruction overshoot never feeds back into the sample
clock. Invalid/nonintegral rates leave the processor unprepared and report an
error. Common 44.1/48/88.2/96/192 kHz rates are supported.

The audio callback clears audio and writes a fixed-size block packet into a
single-producer/single-consumer ring. It uses stack storage and lock-free
atomics, with no machine execution, filesystem access, heap allocation,
mutex or condition-variable notification. The worker polls at most every
2 ms while idle and continues to own both CPUs and all mutable device state.
This is asynchronous input transport, not an audio-output latency contract.
Offline bounce is not an acceptance target at this checkpoint; it can outrun
the worker and trigger the same counted queue limits.

There are 64 block slots and at most 128 short messages per block. Supported
messages are complete 1–3-byte MIDI messages with status bytes and offsets
inside the current block. Longer SysEx messages are rejected/counted until
M3's bounded bulk-message path is implemented. Queue saturation, stale blocks
and rejected messages are counted rather than silently overwritten. The panel
shows received MIDI bytes, lost blocks and rejected input. Wire-queue losses
are additionally exposed by `HostSession::View::droppedMidi`.

Each prepare/release changes the stream identity. Load, reset, restore and
panel commands invalidate the audio generation and take priority over queued
blocks. Frames from old streams/generations are discarded. The first ready
block anchors its host time to the machine's post-boot/post-control tick;
subsequent blocks advance absolute targets relative to that anchor. Initial
boot, controls and restoration preserve the earlier bounded diagnostic paths.
No autonomous wall-clock emulation occurs without host blocks or commands.

## Original-firmware MIDI path

The C board's ASCI0 is the external MIDI endpoint (Service Notes CPU-board
schematic, printed page 17). ASCI1 remains the inter-board connection.
`Machine::queueMidi` serializes input at a nominal 31.25 kbit/s: each byte
completes 3,840 master ticks (320 us) after its start. Its queue is capped at
4,096 bytes. The receiver-enable gate, RDRF, RIE, RDR consumption, overrun and
CNTLA EFR behavior are modeled. ASCI0 requests IM2 offset `0x0E`, ahead of
ASCI1 and after timers/CSI/O, preserving the existing interrupt hierarchy.
The current receive model retains one unread byte; detailed peripheral FIFO,
framing/parity and configurable baud-rate fidelity remain separate work.

Reference for ASCI register bits/error-reset semantics:
[MAME z180asci.cpp](https://github.com/mamedev/mame/blob/master/src/devices/cpu/z180/z180asci.cpp).

Actual ROM execution consumes channel-1 Program Change 1 (MIDI zero-based
value 1), changing the screen from I-A11/AcouPiano1 to I-A12/AcouPiano2. Note
on/off traffic reaches A/B voice-register writes. New note paths write
`0x0500` (PC `0x7163`) and `0x0440` (PC `0x71A3`). The diagnostic captures
writes in `0x0400–0x05C3`, retaining the earlier boot register checks. These
are write latches, not a synthesis implementation or a verified LA32 ramp
model. Unsupported reads/accesses still surface as faults. CPU opcode bodies
and generated decoders are unchanged.

## Verification and remaining work

The ROM-free suite checks seven sample rates over 61 seconds with irregular
chunks, invalid rates, ring saturation/wrap and 100,000 concurrent FIFO
entries. Worker tests check clock advancement and stale stream/reset rejection.
The reset probe tests ASCI receive gating, interrupt dispatch, RDR consumption,
overrun retention and EFR. Real-ROM machine tests require the program-change
LCD, all eight program/note bytes consumed, no overruns and additional voice
writes with no fault.

The actual JUCE processor test feeds 40 × 480-sample blocks at 48 kHz, placing
program/note events at offsets 240, 10 and 470. It requires exactly 4,800,000
master ticks of host time (400 ms), eight consumed MIDI bytes, zero overruns,
zero lost blocks, the AcouPiano2 display and note-driven voice writes. Existing
boot, mode, retained-RAM, session corruption/missing-ROM/relink and independent
instance checks remain in the suite.

Next connect the Di-111-derived audio/voice bridge and define output buffering
and reported latency. Before enabling audible output, harden note cleanup
when streams stop/restart or events overflow, expand MIDI/SysEx transport and
verify host behavior in Logic/Bitwig. Dropped note-offs are not yet repaired
with an automatic panic. VST3 host CC mapping and physical D-20 comparisons
also remain acceptance work. No hardware timing or audible-equivalence claim
is made by these transport tests.
