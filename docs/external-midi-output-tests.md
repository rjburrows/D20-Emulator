# External MIDI OUT regression

`tests/midi_output_test.cpp` exercises the original firmware UART and the actual
compiled plug-in processor, without a DAW or physical MIDI device. No production
transport or firmware changes are needed for these tests.

| Operation | Assertions |
| --- | --- |
| Multi Timbre Dump | OFF suppresses automatic SysEx; ON plus panel timbre selection emits temporary timbre and tone DT1; disabling suppresses the next selection again. |
| Performance Patch Dump | Same OFF/ON/OFF sequence; ON emits the selected program change and temporary patch plus both tone DT1 messages. |
| Automatic dump integrity | Exact frame count, destination addresses, sizes, device/model/command bytes, seven-bit payload and Roland checksum. Processor payloads equal original UART output byte for byte. |
| External REC/playback | Record distinct channel-1/channel-2 notes, velocities and note-offs through original External REC; replay without further MIDI input. |
| Track mute routing | Both internal; track 1 external; both external; track 2 external; both internal again. Check local voice start counts, output channels, exact note/velocity counts and release gates. |
| Stop | Allow the original measure-boundary stop to settle, then verify no more channel messages. |
| Processor transport | Repeat at 48/96 kHz; all events have valid block sample offsets; compare channel-message order/values against firmware UART; no queue losses, receive overruns, framing errors, underruns or unexpected stream resets. |
| Direct SysEx sink boundary | Captured selected-output callback payload equals host SysEx output; ordinary sequencer notes never enter that SysEx-only callback. |

For the initial two-note recording, each unmuted track plays internally without
external note output. Its Number button changes it to external playback: internal
sound stops and the recorded note-on/off appears on MIDI OUT. This test preserves
that original firmware routing; it does not implement host-side MIDI Thru.

The expected dump address/length pairs are `03 00 00`/10 and `04 00 00`/246 for
Timbre Dump, and `03 04 00`/38, `04 00 00`/246, `04 01 76`/246 for Patch Dump.
The MIDI parser handles interspersed active sensing/realtime separately.
The test waits through the original selected-value LCD blink before checking
ON/OFF. Prepared processor fixtures receive continuous host callbacks; pausing
one for another fixture's test would deliberately exercise suspend recovery
rather than uninterrupted MIDI playback.

## Running

Build with the same JUCE configuration as the plug-in:

```sh
cmake -S . -B build/juce
cmake --build build/juce --target D20MidiOutputTest -j 4
build/juce/plugin/D20MidiOutputTest \
  "/path/to/firmware-folder" "/path/to/preset-and-PCM-folder"
```

The existing loader verifies owned ROMs. Test settings use an isolated temporary
path and do not modify the user's remembered ROM paths. Without folder arguments,
the executable returns 77 and the public `midi_output_firmware` CTest explicitly
reports **Skipped**, rather than claiming firmware coverage without ROMs.

This checks firmware and processor message delivery, not the AU/VST3 wrapper's
DAW routing or a physical cable/device. The existing optional CoreMIDI loopback
test covers selected-port plumbing when a CoreMIDI server is available. Actual
Logic/Bitwig-to-hardware routing and a physical D-20 receiver remain separate
acceptance checks. The selected **SysEx MIDI Out** port remains SysEx-only;
sequencer channel messages use the plug-in's host MIDI output.
