# D-110 export: hardware target and validation

Version 0.1.29 exports selected categories from a fresh current-instance
stored-memory snapshot: Tones, Timbres, Rhythm Setup and Performance Patches.
Reports and conversion-report saving are removed from the plug-in build.
Select any categories, choose Standard MIDI or raw SysEx, and choose an output
folder. A new batch folder contains one file per category; Performance creates
two banks of 64. Existing output is protected and no MIDI is transmitted.

Only the selected common memory areas are required/validated. Performance
conversion and its verified complete baseline are described in
[Performance export](performance-export.md). Device ID remains raw hexadecimal
00–7F, default 10 (unit 17). The Performance channel is independently selected.

## Hardware map

These addresses target the Roland D-110's DT1 protocol, not an emulator API.
The format is `F0 41 device 16 12 address payload checksum F7`; address bytes
are seven-bit Roland addresses, and address plus payload plus checksum sums
to zero modulo 128. Blocks contain at most 256 payload bytes.

| D-20 source | D-110 destination | Emitted data |
| --- | --- | --- |
| Permanent user Tones, area 08 | Tone Memory, 08 00 00 | 64 records at 00 02 00 address stride; 246 active bytes copied and 10 padding bytes zeroed |
| Permanent Timbres, area 05 | Timbre Memory, 05 00 00 | 128 eight-byte records; first six fields copied, output explicitly MIX (0), dummy explicitly 0 |
| Rhythm Setup, area 09 | Rhythm Setup bulk-transfer area, 03 01 10 | 85 four-byte records for MIDI keys 24–108; tone/level/pan copied, output explicitly MIX (0) |

The Rhythm payload is split at 03 01 10 (256 bytes) and 03 03 10 (84 bytes).
The total is 70 DT1 messages, 17,748 payload bytes and 18,448 file bytes.
This total describes the three common categories together; they are now split
into independent files. Selecting Performance additionally emits Patch memory
at 06 00 00. No System, temporary Tone, rhythm pattern, rhythm chain, or sequencer
blocks are emitted. Permanent user Tones include all four partials, including
muted ones; active parameters are range-validated before output is published.

D-20 per-Timbre/per-key reverb switches do not mean D-110 Output Assign. The
conversion replaces them with an explicit MIX baseline and notes that change in
the export summary.
The original D-110 v1.10 firmware displays both raw 0 and raw 1 as MIX; raw
2–7 display individual outputs 1–6. This check establishes the displayed
routing selection, not equivalent reverb behavior or a verified factory INIT
snapshot. Hardware output/reverb listening still needs validation.

## Sources and independent checks

- [Roland D-110 Owner's Manual](https://cdn.roland.com/assets/media/pdf/D-110_OM.pdf),
  printed pp.117–118, parameter address map and tables 5-1, 5-3, 5-4.
- Previous D20tools conversion intent was reviewed at local commit
  `af4478ff4a5fa08e544a63577f1a39084004211d`. The plug-in implementation is
  native C++, shares its immutable document/report types and background worker,
  and does not bundle or invoke Python. A controlled generated fixture was
  converted by both implementations: all 18,448 output bytes agree.
- [Di-111's firmware/SysEx map](https://github.com/luginf/Di-111-synth/blob/main/docs/sysex_address_map.md)
  is a secondary cross-check. Its Utility import and emulated UART can provide
  additional application-level validation; the renderer is not the authority
  for D-110 parameter meanings.

The original D-110 manual pp.117–118 has now been rendered and inspected.
It confirms Rhythm Setup at 03 01 10, separate from the D-20's saved Rhythm
area 09. The two payload blocks remain 03 01 10 and 03 03 10. The exporter
already performs that remapping; no address change is needed.

A reported Di-111 import issue was checked against the actual Desktop
Rhythm-Setup.syx file: both checksums are valid, and original D-110 firmware
1.06 and 1.10 accept its two messages with all 340 bytes matching RAM
2090–21E3 and zero UART overruns. This confirms receiver addresses, not every
Di-111 UI/import/rendering path. Unsaved D-20 per-key edits are not part of the
stored-memory export. Exported Performance patches intentionally disable Part R;
that can silence rhythm even when the setup transferred correctly. The cause
of the reported Di-111 behavior is not yet reproduced or assigned. Reviewed
upstream Di-111 native-core constants also agree: kSysexRhythmTemp = 0x030110
and kRamRhythmTemp = 0x2090. Changing those export addresses would therefore
contradict both the hardware manual and that core mapping.

## Original-firmware acceptance

A separate headless diagnostic boots the supplied D-110 firmware with its
matching 128 KB preset ROM, using the existing MCS-96 interpreter and Di-111's
D-110 bus/LCD wiring as an external test fixture. No synth renderer, RAM mirror,
direct receiver-memory writes, firmware patches or Di-111 parameter builder is
used for the imported messages. Bytes are delivered through the emulated UART
at MIDI byte intervals, with a 51.2 ms gap between DT1 frames. The firmware
itself decides where accepted messages write RAM.

Both v1.06 and v1.10 accept the controlled exported fixture:

- 64 Tone records at RAM 4000–7FFF match the emitted payload.
- 128 Timbre records at RAM 2994–2D93 match the emitted payload.
- 85 Rhythm records at RAM 2090–21E3 match the emitted payload.
- All 17,748 destination bytes match; Patch RAM 0000–1FFF is unchanged.
- UART overruns are zero.

Both firmware versions also reject a deliberately damaged checksum and a valid
DT1 addressed to a different device. An additional diagnostic on both versions enters Timbre Edit through the firmware's panel
buttons and writes temporary Output Assign over MIDI. Reading the firmware's
own LCD character RAM confirms 0/1 -> MIX and 2–7 -> outputs 1–6. Only a
read-only LCD diagnostic accessor is added to the external test fixture; ROM
instructions and receiver memory writes are unchanged.

The external fixture is kept out of the plug-in build. Its source blob IDs are:

| File under Di-111 plugin/Source/native | Git blob |
| --- | --- |
| d110_bus.h | 22154a60c83490b8768986c334269fd7e5c2d5e0 |
| d110_bus.cpp | 00ec1ad5a41dcaa3454ba84c8b504c4ebbd2732a |
| msm6222b.cpp | 1217772010b5a5416704cdd10851e0855e2b3e6e |
| msm6222b.h | 7c94fcc2618355c22466c5f7e4a5320fb15367c4 |

Public native/component regressions additionally check missing-area rejection,
parameter bounds, reserved-byte initialization, device changes, cancellation,
source integrity, reports and output overwrite protection.

## Remaining acceptance

Export remains experimental. This demonstrates original-firmware acceptance
under emulation, not a physical D-110 load/power-cycle/bulk-dump/read-back test,
and not sound or reverb equivalence. Physical read-back and listening remain
outstanding. No Di-111-specific extension is emitted.

## Reproduction

`tools/d110_export_firmware_probe.cpp` contains the optional headless UART
probe. Supply the external bus/LCD files listed above in
`build/d110-validation/`; they are not plug-in dependencies. The public native
test can generate the controlled source/export pair:

```sh
mkdir -p build/d110-crosscheck
D20_D110_FIXTURE_DIR="$PWD/build/d110-crosscheck" build/juce/d20_tools_test
c++ -std=c++17 -O2 -Ithird_party/di111 -Ibuild/d110-validation \
  tools/d110_export_firmware_probe.cpp \
  build/d110-validation/d110_bus.cpp build/d110-validation/msm6222b.cpp \
  third_party/di111/mcs96_cpu.cpp -o build/d110-validation/probe
build/d110-validation/probe /path/to/d110-firmware.bin \
  /path/to/d110-presets.bin build/d110-crosscheck/native.syx
```

The base probe needs no LCD accessor. For the additional panel-label check,
add the read-only `characterRamForProbe()` accessor shown in the probe comment
to the external LCD fixture and compile with `-DD20_PROBE_LCD`. Neither path
modifies a ROM or writes supplied ROM files.

To compare the previous converter, run its `d20-tools d110` command on
`build/d110-crosscheck/source.syx`, writing a new reference `.syx`, then use
`cmp` against `native.syx`. That reference program is used only for testing.


## Saved versus temporary Rhythm Setup: resolved

The C4/i55 report was traced to the saved/temporary distinction. The supplied
Desktop D20-D110-2/Rhythm-Setup.syx contains C4 (MIDI 60) tone byte 105 (r42),
not byte 54 (i55); there is no i55 assignment in that file. The user confirmed
the edited key had not been committed with Write.

An original-ROM panel reproduction gives active C4=54 while saved C4=105;
completing the original Write workflow changes saved C4 to 54. Exporting saved
memory is the intended behavior. Temporary edits remain disposable; commit each
edited key before exporting its saved assignment. The proposed active-map export
change was withdrawn and reverted. No D-110 destination change or Di-111 fix
is required for this case.
