# D-20 Performance to D-110 Patch export (0.1.29)

The D-110 does not name a mode Performance. Its eight-part Patch architecture
can reproduce the D-20's two-tone split/layer arrangement. The export writes
D-110 Patch memory, not a Di-111 extension or a host-side MIDI remapper.
Select the resulting Patch on the D-110 after importing a bank to apply it.

## Arrangement

| D-20 key mode | D-110 Part 1 (Upper) | D-110 Part 2 (Lower) |
| --- | --- | --- |
| Whole (raw 0) | Full range | OFF |
| Dual (raw 1) | Full range | Full range |
| Split (raw 2) | Split note through 127 | 0 through the note below the split |

The D-20 stores split point 0–61 relative to MIDI note 36, so stored value 24
means a split at MIDI 60. Incoming 59 reaches Lower; incoming 60 reaches Upper.
These raw key-mode and split semantics were measured through the original D-20
A/B 1.12 + C 1.11 firmware; ambiguous OCR labels are not used as the oracle.
Both enabled parts use the same user-selected MIDI channel. Parts 3–8 and
Rhythm have MIDI channel OFF (raw 16), zero level and zero reserve. A source
OFF tone is also disabled. Two active parts reserve 16 partials each; one
active part reserves 32. A fully silent arrangement has no reserves.

Each part receives its source Tone group/number, key shift, fine tune, bender
range and assign mode. Pan is centered. D-20 global Patch reverb mode/time/level
are copied. Output Assign is explicitly MIX (0), as in the existing converter;
D-20 individual reverb switches are not reproduced. Physical routing/reverb
listening equivalence remains unverified.

The source Patch Level and Upper/Lower Balance are converted to the effective
part levels observed in the original D-20 firmware. A 101-entry fixed-point
response matches **every one of the 10,201 valid level/balance combinations**;
it is not a linear balance approximation. The diagnostic also checks both
Upper and Lower outputs. Whole retains the Upper level, with Lower disabled.

The D-20 has 128 stored Performance Patches and the D-110 has 64 Patch slots.
Export produces two separate banks. Load one at a time:

| Output bank | Source Performance records | Destination D-110 slots |
| --- | --- | --- |
| Performance-A-1-64 | 1–64 | 1–64 |
| Performance-B-65-128 | 65–128 | 1–64 |

Loading B replaces the same destination slots as A. Patch names are shortened
from 16 to 10 characters; names with the same first ten characters can collide,
but bank/slot identity is preserved. Selecting Tones exports all 64 internal
Tone slots separately. Without that file, referenced internal tones must
already be present on the D-110. Patches refer directly to Tone assignments;
the separate permanent Timbre export is not a prerequisite for Performance.

## Complete destination initialization

Every output record starts with a complete, measured 128-byte D-110 Patch
baseline from the original v1.10 firmware's factory initialization. Its factory
name is replaced with spaces; the source name then overlays those ten bytes.
The baseline's SHA-256 with the name blanked is:

`9d493cba34f4c54929f122ddea8b267412fe265a69b93ec5ebb1f1fc91ffd80c`

All allocation, channel, level and key-range fields are explicitly set before
mapped source parameters are applied. No destination state is inherited.
The baseline contains parameter values, not firmware instructions, PCM samples
or an included factory sound bank. A verified complete baseline was established
before enabling Patch conversion; the earlier unverified-default restriction
has therefore been resolved for this mapping.

Each D-110 record contains:

| Byte offsets | Contents |
| --- | --- |
| 0–9 | Ten-character name |
| 10–12 | Reverb mode, time, level |
| 13–21 | Nine partial reserves |
| 22–30 | Nine MIDI channel assignments |
| 31–126 | Eight twelve-byte part records |
| 127 | Rhythm output level |

The bank is 8,192 bytes at SysEx area `06 00 00`, sent in 32 DT1 frames of
256 bytes. One raw bank file is 8,512 bytes. Standard MIDI output contains
these messages with transfer pacing; it does not transmit them from the plug-in.
System memory and the receiver's unit/control-channel settings are not written.

## Firmware acceptance and reproducibility

Public tests cover Whole/Dual/Split, boundaries, OFF tones, selected categories,
missing/corrupt values, initialized inactive parts, two-bank mapping, file formats
and cancellation. UI tests check actual hit targets at all eight zoom settings.

`tools/d20_export_mapping_probe.cpp` boots the original D-20 firmware without
a renderer or instruction/RAM patches. It verifies:

- The Whole/Dual/Split boundary behavior through original MIDI input.
- Complete export of a genuinely initialized current instance.
- All 10,201 level/balance combinations against original effective part levels.
- Incoming channel 5 still records to physical Track 1 after changing its receive
  channel; stored track identity is not the incoming MIDI channel number.

Build against the native libraries and supply the privately verified packed
main/C/preset input (64 KB + 64 KB + 128 KB); the optional output folder must
not already exist:

```sh
c++ -std=c++17 -O2 -Isrc tools/d20_export_mapping_probe.cpp \
  build/juce/libd20_tools.a build/juce/libd20_machine.a -o build/export-mapping-probe
build/export-mapping-probe /path/to/verified-control-payload.bin build/new-d110-fixture
```

`tools/d110_performance_firmware_probe.cpp` uses the external bus/LCD fixture
described in [the D-110 export evidence](d110-export.md). It sends every bank
byte through the original D-110 firmware UART, then selects all 64 slots using
physical panel button input. It checks the resulting names, eight part records,
MIDI channels, reserves and reverb values. No synth engine or direct parameter
injection is involved.

```sh
c++ -std=c++17 -O2 -Ithird_party/di111 -Ibuild/d110-validation \
  tools/d110_performance_firmware_probe.cpp \
  build/d110-validation/d110_bus.cpp build/d110-validation/msm6222b.cpp \
  third_party/di111/mcs96_cpu.cpp -o build/d110-validation/performance-probe
build/d110-validation/performance-probe /path/to/d110-firmware.bin \
  /path/to/d110-presets.bin /path/to/Performance-A-1-64.syx
```

Both A and B banks pass with original D-110 v1.06 and v1.10, using both varied
generated patches (including reverb OFF) and the actual initialized D-20 memory.
All stored bytes and all 64 applied patches in each run match; UART overruns
are zero. This is emulated-firmware acceptance. Physical-unit read-back,
power-cycle retention and listening remain outstanding. In particular, do not
infer identical sound/reverb, extreme MIDI-note folding, or mixer response from
parameter/read-back equivalence alone.
