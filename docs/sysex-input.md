# Incoming SysEx playback — 0.1.36

Baseline: clean main, version 0.1.35, commit fffdc99. Firmware, CPU instructions,
retained-memory format and the original per-key Write workflow are unchanged.

**0.1.38 native boundary correction:** the checked JUCE integration bounds
assembly before callbacks, forwards partial progress/errors and clears the
client's assembly on **Reset input**. It fixes the stock-JUCE limitation found
in 0.1.37. See [native MIDI boundary](native-sysex-boundary.md) for the exact
limits, recipe and tests. Stop the sender before resetting/replaying.

## Input priority

In the **Audio Unit**, selecting a direct **SysEx MIDI In** port makes it the
only live SysEx source. The AU ignores host copies and fragments before they
can consume MIDI event slots or stop a direct transfer. Select **None** to
receive host SysEx again. Allow a transfer to finish before switching ports.

Host notes, CCs, program changes and pitch bend continue normally. File loads,
capture and MIDI Out are independent of this choice. Run file imports separately
from live dumps. In standalone and VST3, use one live SysEx route at a time.

## Selected MIDI port

Open **SysEx**, select the source (for example a Logic virtual MIDI source),
and leave **Safe incoming SysEx pacing (120 ms)** enabled for recorded D-20 DT1
playback. Complete packets are buffered in arrival order and serialized at the
original MIDI wire rate, with a minimum 120 ms processing gap after each D-20
DT1 packet. RQ1 and handshake packets receive no added gap. Faster replay can
accumulate latency. Disabling safe pacing relies on the sender's packet gaps.
Host-buffer SysEx retains host timing; this switch applies to the selected port.

The selected-port FIFO is bounded to **1 MiB or 4,096 packets**, whichever comes
first, with **4,096 bytes per packet**. It replaces the old use of the eight-file
import quota and control-command queue. Whole frames enter the wire queue
atomically, preventing host notes from interrupting F0/F7 payloads. File imports
also use complete frames instead of 256-byte fragments. Ordinary host MIDI
continues through the shared, serialized wire queue.

Status shows queued packets/bytes, estimated queued wire/pacing time, packets
sent to UART and rejections. Its tooltip provides queue peak, partial-frame size,
checksum/framing/overflow/receiver counters and the last Roland header. Match the
device byte to the original MIDI Exclu Unit# setting. **Config → Copy diagnostics**
includes counters and fixed recovery guidance. Raw error text stays local. UART delivery is not firmware
acceptance or proof that data was saved.

## Load a SysEx dump from a file

Open **SysEx → Load SysEx file** and choose a raw `.syx` dump or a Standard
MIDI file (`.mid` or `.midi`). The file is read and checked in the background. The importer extracts complete SysEx messages
and sends them through the same paced firmware path as a raw dump. Notes and
other musical events are skipped. MIDI file timestamps determine message order
for simultaneous tracks. The emulator applies its regular file-import pacing.

Select the firmware receive mode appropriate to the dump and check memory
protection and the MIDI Exclu Unit# first. Bulk dumps and individual patch or
timbre dumps retain their original addresses. Files are limited to 1 MiB.

## Background transfers

You can change foreground windows or close the plug-in editor during a transfer.
A queued file import or direct-port transfer continues while the instance stays
loaded. Keep the sending track or device running until it finishes sending.
For MIDI sent through the host, incoming data depends on continued host delivery.
Resetting or removing the instance interrupts the transfer. Changing the direct
input port during a transfer also interrupts it. **Reset Input** can cancel
a file that is still being read.

## Logic Pro AU playback through IAC

A hardware synth receives SysEx from a MIDI output port. For the D-20 AU,
an IAC bus supplies that port connection inside the Mac. Logic can show
SysEx events in a Software Instrument region even when playback on that
track does not deliver them to the AU. This was reproduced with a recorded
D-20 Timbre Dump. The same dump loaded successfully when Logic sent it over
IAC to the emulator's direct SysEx input.

1. In **Audio MIDI Setup → Window → Show MIDI Studio**, open **IAC Driver**,
   enable **Device is online**, and create or choose a bus for the dump.
   A dedicated bus makes the source and destination easier to match.
   See [Apple's IAC setup guide](https://support.apple.com/guide/audio-midi-setup/transfer-midi-information-between-apps-ams1013/mac).
2. In Logic, place the SysEx events on an **External MIDI** track and set
   its **MIDI Output** to that IAC bus. Set **MIDI Input** to **Off** for
   this playback-only track to avoid feeding the bus back into itself.
   **MIDI Out Channel** can be **All**. The dump's device ID and memory
   address determine which unit and temporary part receive the data.
3. Open the **D-20 AU** on its Software Instrument track. Set
   **SysEx → SysEx MIDI In** to the same IAC bus and leave
   **Safe incoming SysEx pacing (120 ms)** enabled. Leave **SysEx MIDI Out**
   at **None** for a one-way dump. The Logic track's **MIDI Input** selector
   feeds Logic's instrument-track path. The selector inside the AU opens
   the direct SysEx port. With that port selected, duplicate or truncated
   copies from Logic are ignored. If the bus was enabled after the editor opened,
   close and reopen the editor to refresh its device list. Port selections
   last for the current plug-in instance, so reselect the bus after
   reopening the project.
4. Keep notes and CCs on the Software Instrument track or on MIDI lanes
   that share that AU. Use **MIDI Out Channel → All** to preserve recorded
   note channels, or set each lane to the corresponding D-20 part channel.
   If the original MIDI file mixes SysEx and performance events, move
   only the SysEx to the External MIDI track. Keep the frames in order,
   start playback before the dump, and allow the SysEx queue to drain
   before the first notes.

For example, a front-panel Timbre Dump captured from Part 5 writes to that
part's temporary timbre and tone memory. With the matching **MIDI Exclu
Unit#**, replay the dump from the D-20 play screen. Look for the
**UART packets** count to advance in the SysEx panel and the new sound
name to appear on Part 5. Audition it in **Multi** mode on Part 5's
receive channel, normally channel 5. Use the original **Write** workflow
only if you want to retain the temporary edit.

## Errors and recovery

Malformed/oversized frames, invalid known D-20 DT1/RQ1 lengths or checksums,
queue exhaustion, a five-second incomplete-frame idle timeout, unavailable/restarting
instances, conflicting SysEx sources, and port changes during a transfer stop
the input stream. Observed UART overruns, original MIDI Buffer Full displays,
and original ERR/RJC replies are also reported. The first error remains visible
while subsequent callbacks are rejected.

The currently queued complete wire packet finishes. Further queued SysEx stops;
there is no silent continuation after a dropped packet, automatic resend,
invented ACK, deduplication or RAM patch. Stop the sender, press **Reset input**,
prepare the original native bulk-loader/protection workflow again if needed,
then replay the complete transfer. Reset cancels queued packets and file imports,
preserves RAM/audio generation, and retains diagnostic counters. Use one SysEx
source: selected port, host buffer, or file import.

The 120 ms default follows the earlier original-ROM bulk validation: zero-gap
wire-speed input overran the firmware software buffer despite zero UART
overruns. This is a tested default, not a claim of arbitrary musical
synchronization or unlimited receiver throughput. Original one-way/handshake
and protection steps remain in [SysEx operation](sysex-midi.md).

## Validation and reproduction

- Public FIFO tests cover 2,000-packet bursts, exact byte/packet limits,
  checksum/framing failures, safe DT1/handshake pacing, timeouts and recovery.
- Synthetic CPU/actual host worker tests record serial bytes across changing
  audio blocks, including a 600-byte frame beside host notes. They cover safe
  gaps, persistent errors, cancellation/new-stream admission and source changes.
- Actual JUCE processor/original D-20 ROMs receive 64 write/query pairs as one
  compressed burst. Every firmware reply matches in order, with changing block
  sizes and zero UART overruns. Overlapping sources outside the AU priority rule produce a diagnosis.
- The original confirmed All loader receives all **166** native dump packets
  at the selected-port adapter entry in one zero-gap burst. Native dump after
  native load returns every packet byte-for-byte, with zero UART overruns.
- Existing 48/96 kHz two-instance transfers, checksum/device rejection,
  >4 KiB file imports, long-block output, Sound/Rhythm dumps and 168/168-frame
  bidirectional handshake remain separate regressions.
- CoreMIDI loopback explicitly skips if its server is unavailable. The Logic IAC
  route above was confirmed in a live project with a two-message Timbre Dump.
  Logic tempo automation and physical hardware transfer remain separate checks.

```sh
cmake -S . -B build/juce -DD20_JUCE_SOURCE_DIR=/absolute/path/to/JUCE -DCMAKE_BUILD_TYPE=Release
cmake --build build/juce --target D20ShellTest d20_sysex_rom_test -j4
ctest --test-dir build/juce --output-on-failure
D20_TEST_SYSEX_INPUT_ONLY=1 build/juce/plugin/D20ShellTest FIRMWARE_DIR PRESET_DIR
python3 -m tools.transport_probe --firmware-dir FIRMWARE_DIR --wave-dir PRESET_DIR --runner build/juce/d20_sysex_rom_test
```

The adapter cannot detect valid packets lost before its callback, infer missing
sequence numbers from ordinary DT1 messages, or prove one-way firmware
acceptance. JUCE/CoreMIDI assemble fragments before complete-message delivery;
the stated allocation bounds apply to adapter-owned queues. Partial callbacks
are monitored, but upstream framework/driver allocations and every disconnect
case are not certified. Wrong IDs may be ignored by firmware; the last header
is exposed for diagnosis instead of guessing a different destination.

## Other audit corrections

SysEx file reads use the existing bounded-reader helper rather than stale file
metadata followed by a whole-file allocation. Local keyboard admission counts
both host commands and scheduled scanner edges, retaining release capacity;
previously a 130-event burst could overflow the scanner and mute its generation.
Sustained pressure/drain tests now preserve playback.

SMF encoding sorts references instead of copying every event payload and uses
a stack buffer for VLQs. Exact-byte tests cover stable ordering, unchanged
inputs and the 28-bit delta limit. `tools/midi_encoding_benchmark.cpp` measures
encoding only, including output comparison; no audio CPU improvement is inferred.

## Capture capacity and interrupted transfers

The SysEx page shows captured and remaining bytes. Capture holds up to 1 MiB
of complete messages. If the next message would exceed the limit, capture
stops and the warning remains until you clear the capture. Direct MIDI output
continues independently. **Save Partial Capture** saves only the complete
messages received before overflow. For a complete dump, clear capture and
resend in smaller batches.

If input stops after an incomplete message, stop the sender, reset input and
resend the transfer. A stopped queue alone no longer keeps the firmware clock
running while a DAW suspends audio. Resetting input and clearing output capture
are separate operations.

If a MIDI burst exceeds the event or firmware queue capacity, the emulator
retries lost note releases and sustain pedal lifts through the firmware MIDI
input. Repeated releases may be combined. The recovered release count covers
the lifetime of this instance. It counts messages queued for the firmware,
not proof that every original event arrived on time.

### Outgoing MIDI interruptions

If the outgoing byte queue fills, the plug-in discards the interrupted frame
and resets running status. It requests sustain release and All Notes Off on
all channels. If the DAW cannot fit a complete event, the plug-in counts the
rejection and retries lost releases when buffer space returns. Resend a lost
SysEx transfer in full. The plug-in does not automatically repeat it.
