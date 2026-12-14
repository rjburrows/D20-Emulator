# Bidirectional SysEx and MIDI OUT (0.1.18)

Selected-port buffering, safe playback pacing and persistent input diagnostics
were added in 0.1.36. See [incoming SysEx playback](sysex-input.md) for current
limits, recovery and validation. Superseded implementation-limit bullets below
record the original 0.1.18 checkpoint.

The original C-board ASCI0 transmitter now returns its actual completed UART
bytes. Host MIDI input accepts complete SysEx frames; output contains the
firmware's messages rather than an echo of host input. RQ1/DT1, bulk selection,
unit IDs, checksums, acknowledgements and protection prompts remain original
firmware operations. Virtual floppy support is independent.

## Using it

**Direct MIDI:** choose a destination in the upper-right **SysEx MIDI Out**
selector, and optionally a source in **SysEx MIDI In**. None disables the
corresponding direct route. These selectors carry SysEx only; ordinary notes
continue through the host MIDI input. Device choices last for the processor
instance, including editor reopening, and are not restored from project state.
In the AU, a selected input takes exclusive priority over host SysEx.
Select **None** to restore host SysEx. See [Logic Pro IAC routing](sysex-input.md#logic-pro-au-playback-through-iac).
Reopen the editor to refresh the device list after connecting hardware.

**Host MIDI:** complete SysEx arrives through the ordinary plug-in MIDI input
and firmware MIDI OUT is returned through the host output buffer. This route
also includes the original clock/active-sensing and short messages. AU and
VST3 wrappers provide MIDI output, but the host must expose and preserve it.
For Logic Pro, see [AU playback through IAC](sysex-input.md#logic-pro-au-playback-through-iac)
for the verified direct-input route. Use one route to a destination to avoid
delivering a dump twice.

**Files:** Clear capture starts a fresh collection of complete firmware SysEx
frames. Save .syx writes that collection; it does not generate a synthetic dump.
Wait until the original dump finishes before saving. Load .syx queues complete
frames into the original receiver at MIDI speed, with a 120 ms pause after
each packet. Frame/checksum/ID interpretation remains the firmware's job.
Bulk files require the original receiver to be prepared as described below;
small direct parameter writes can work from the play screen.

The file route works with host audio stopped: the worker advances the original
machine on its idle clock. Direct ports also use that path. Host-buffer MIDI
output requires the host to keep calling the audio processor.

## Original bulk operation

Owner's Manual Vol.2 pp.195–199 (PDF pages 233–237) documents this sequence:

1. Set matching **MIDI Exclu Unit#** on both ends. Default displayed 17 is
   SysEx device byte 10 hex; model ID is 16 hex.
2. Press **DATA TRANSFER**, then Display Up three times for **One-way Bulk
   Sel**. Four times selects **H-shake Bulk Sel** instead. Disk/card menu
   entries remain the original firmware menus; virtual media is not connected.
3. Lower selects Dump; Upper selects Load. The next screen defaults to All.
   Lower or Upper confirms All. To select a smaller group, press Display Up
   once, then Lower for Sound or Upper for Rhythm.
4. On the receiving unit, Enter shows **Turn Protect off / once? Write/Exit**.
   Write confirms the one-time protection change; Enter then arms **Waiting**.
5. Clear capture on the sending emulator if saving a file. Enter starts the
   confirmed dump. Wait for Complete/return to play, then Save .syx.
6. To restore a one-way file, arm the matching receiving group first, then
   Load .syx. Handshake transfers require live connections in both directions;
   replaying a recorded handshake exchange is not a substitute for that peer.

Manual transfer groups:

| Group | Contents |
| --- | --- |
| Sound | 128 patches, 128 timbres, 64 user tones |
| Rhythm | 32 user patterns P-51–P-88, rhythm track, rhythm setup |
| All | Sound and Rhythm plus master tuning, Multi reverb, part pan and levels |

SysEx All is not a disk SONG file and does not preserve the eight melodic
sequencer tracks. Rhythm data can be transferred. Native floppy Save/Load and project-embedded
floppy snapshots are now implemented; direct serialization of volatile C-board
Song state remains outside the power-cycle restore contract. See
[session persistence](session-persistence.md). Project recall includes written sounds and
the temporary timbres and tones for parts 1–8. Capture files and port selections are not.

The original bulk-load UI protects its workflow with the Write confirmation.
A separate dynamic test shows direct DT1 writes to stored tones are accepted
outside that menu. This implementation preserves that distinction rather than
adding an invented global protection gate.

## Implementation and limits

- ASCI0 retains the transmitted byte until its 1,600-cycle completion at the
  C board's 5 MHz clock (nominal 320 us, 31.25 kbit/s). This replaces the old
  1,280-cycle provisional timer. Completion/status IRQs retain original priority.
  Callback timestamps are CPU instruction boundaries, not bit-level UART edges.
- Original UART output is assembled with running status and realtime handling.
  Clock/active sensing may interrupt SysEx without entering its payload. A
  malformed or >4,096-byte output frame is discarded and counted.
- Host input supports 128 messages and 8,192 total long-message bytes per block,
  up to 4,096 bytes per message. Its block ring is preallocated on the heap.
  The machine's 4,096-byte wire queue is paced at 320 us/byte; rejected input
  is counted. Large files are fed incrementally instead of filling that queue.
- A 32,768-byte SPSC output ring carries timestamped UART bytes across threads.
  The audio consumer assembles messages and applies the reported audio latency.
  Old generations/streams are discarded; late messages use offset zero. This
  avoids fixed-size-message queue exhaustion at 8 kHz/8,192-frame blocks.
  The transport is bounded; JUCE/host MIDI-buffer storage can grow when adding
  returned long messages. CPU execution, port sends and file I/O stay off the
  audio callback.
- Capture is bounded to 1 MiB. Import accepts up to eight queued files, each
  <=1 MiB, containing complete F0/F7 frames with seven-bit payloads. Unsupported
  framing is rejected before queuing; firmware validates Roland checksums.
  Overflow/rejection counters are visible. Never mix simultaneous bulk sources.
- Original one-way dump packet gaps measured approximately 97–188 ms, excluding
  each next frame's nominal wire time. Zero-gap file replay caused the original
  MIDI Buffer Full error despite receiving bytes without UART overruns. The
  120 ms file pause removes that error in the tested All round trip. Direct
  input uses the sender's delivery timing and does not add file pauses.
- With no handshake peer, one original WSD is sent and the display remains
  Waiting after 15 seconds; no payload is fabricated. Lost ACK, RJC/ERR,
  mid-transfer disconnect and hardware timeout equivalence need further tests.

## Validation

- Additional firmware/actual-processor regression covers automatic Patch Dump
  and Timbre Dump OFF/ON/OFF, two-track sequencer internal/external mute routing,
  note gates and Stop, with byte-exact UART/host output parity at 48/96 kHz.
  See [external MIDI output tests](external-midi-output-tests.md). These tests
  do not substitute for host-wrapper or physical-device routing acceptance.
- Fifteen CTest suites and Make/device/Python checks, including parser bounds,
  running status, interleaved realtime, malformed recovery and file framing.
- Original one-way All: 166 checksum-valid frames. A stored-tone name is changed
  in the capture, received through the original confirmed loader, then dumped
  again byte-for-byte. No MIDI Buffer Full or UART-overrun error remains.
- Original Sound: 87 valid frames; Rhythm: 78 valid frames. Bidirectional
  handshake All exchanges 168 sender frames and 168 replies, ending with
  EOD/ACK and both displays returning to play.
- Original RQ1/DT1, bad-checksum and wrong-ID rejection; a real MIDI menu edit
  changes both the accepted device ID and the response's ID byte.
- Actual processor tests at 48/96 kHz verify two-instance DT1 round trips,
  firmware output/capture identity, rejected checksum/ID, >4 KiB paced imports,
  no dropped MIDI/blocks, no receive overruns and no audio-generation reset.
  The 8 kHz/8,192-frame case retains delayed SysEx/realtime without overflow.
- Existing actual editor/audio, ROM demos 2/3/7, controllers and restart checks
  remain covered. AU/VST3/Standalone builds retain signatures and licenses.
- A real CoreMIDI virtual-source/destination loopback test is included, but is
  explicitly skipped when MIDIClientCreate returns kMIDINoConnection (-10833).
  That server connection is unavailable in this execution environment, so
  direct-port sends/receives and physical/DAW routing are **not yet validated**.

```sh
python3 -m tools.transport_probe --firmware-dir "..." --wave-dir "..." \
  --runner build/juce/d20_sysex_rom_test
```

The actual processor/optional CoreMIDI integration runs in D20ShellTest with
firmware/preset folder arguments. No proprietary ROMs or captured user dumps
are included in the repository or plug-in bundles.
