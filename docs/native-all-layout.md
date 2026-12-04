# Native Song/All layout and round-trip validation — 0.1.25

The 43,008-byte emulator All-save fixture is a valid output of the original
firmware in our tested save/load path. The defect was Tools' fixed-layout
assumption, not a demonstrated loss of sectors by the floppy controller or
[FluxEngine](https://github.com/davidgiven/fluxengine). Original firmware now saves, reloads and replays both short and
long cases, with Tools reading the same musical data. Source files/images are
not normalized, padded or rewritten by inspection/export.

Native All (`.111`) is the firmware's Song + Sound + Rhythm composite. Native
Song (`.222`) uses the same variable Song portion followed by Rhythm. No separate
system-settings export or new backup format is introduced. Original floppy and
SysEx operations retain their own firmware-defined contents. MIDI export keeps
recorded events and score tempo; it does not manufacture configuration messages.

## Header and section extents

Offsets are zero-based, little-endian where applicable. This profile uses the
verified C 1.11 ROM SHA-256
`7c8d2aecbb74bf939661d3fd904c691a4c7c749a374cb804c0247b64b649e1c2`.

| File field | Meaning |
| --- | --- |
| `00..02` | Physical start of staged Song event data in C RAM. This is an address, so its low byte may itself be `F0`, and its high byte may be `02` or `03`. |
| `03..05` | Native header signature `F0 7F 03`. It is not a standalone SysEx frame. |
| `10` | Native container type: 1 = All, 2 = Song. |
| `11..12` | Saved C header length, `19C8` for this profile. Its bytes follow the initial 32-byte native header at file offset `20`. |
| `13..15` | Actual saved event-data byte count, not a fixed 8 KiB capacity. |
| `32..34` | Saved `B4CC..B4CE` free-space gap. Subtract it from field `00` to recover the logical event origin used by stored interval pointers. |
| `41..43` | Saved `B4DB..B4DD` allocator tail. **This is not generally the event origin.** Older specimens happened to contain the origin here. |
| `283` onward | Three-byte interval pointers, bounded by the saved header end `19E8`; padding is not an extension of the index. |
| `1A00` onward | Saved event data for this profile. |

Let `n` be the declared event length. The first following section starts at:

```text
next = (floor((0x1A00 + n) / 256) + 1) * 256
```

The firmware pads through the next 256-byte boundary, including a full page
when already aligned. All puts Sound at `next`, then Rhythm at `next+5500`.
Song puts Rhythm at `next`. Sound has `5500` bytes, Rhythm has `2900` meaningful
bytes. FluxEngine returns complete `C00`-byte filesystem allocations, so the
extracted file length is `ceil((rhythmStart+2900)/C00)*C00`.

Trailing allocation bytes are not additional Rhythm records. The old check
requiring a full 600-byte stale-buffer mirror was invalid when less padding
was present. Validation checks only the available portion, up to the existing
600-byte mirror span. Malformed headers, sizes, extents and interval pointers
still fail; neither the next section nor padding may be decoded as Song events.

| All case | Event bytes | Sound start | Rhythm start | Extracted length |
| --- | ---: | ---: | ---: | ---: |
| Fresh initialized Song | 2,000 (`7D0`) | `2200` | `7700` | 43,008 (`A800`) |
| Two recorded notes | 2,014 (`7DE`) | `2200` | `7700` | 43,008 (`A800`) |
| Historic reference | 8,194 (`2002`) | `3B00` | `9000` | 49,152 (`C000`) |
| Dense 1,602-note recording | 13,214 (`339E`) | `4E00` | `A300` | 52,224 (`CC00`) |

The historic fixed offsets were correct for that specimen, not universal.
Mounted-floppy extraction now permits native files up to the whole image bound
(239,616 bytes), replacing the unrelated 49,152-byte assumption. Actual reads
remain bounded and source media is never written by Tools.

## Original instruction evidence

C addresses marked **disk** use CBAR=`85`, CBR=`18`, BBR=`08`: logical
`5000..7FFF` maps to ROM file offsets `D000..FFFF`. Normal-view routines below
use CBAR=`C8`, CBR=`18`, BBR=`18`. Names describe operations inferred from the
instructions; original Roland symbols are not known. This pass decoded the
owned ROM directly and executed its real routines; it did not use Python's
reverse-engineered file library as an oracle or create a new Ghidra project.

| Routine/table | Instruction-supported behavior |
| --- | --- |
| Disk `5589..55A5`, table `5807..5813` | All list `01 02 03 04 00`; Song list `01 02 04 00`; Sound list `03 00`; Rhythm list `04 00`. Type dispatch, not guessed section scanning. |
| Disk `55DD..5614` | Set header DMA source to physical 234BA; copy initial 32-byte native header; subtract first-buffer data length BE0 from saved length 8011. |
| Disk `5854..585C` | Read 24-bit event length from 8013..8015 and test for zero. |
| Disk `5880..5889` | Select Sound length 5500 for class 3, Rhythm length 2900 otherwise. |
| Disk `588A..5894` | Write zeros and advance DE until its low byte becomes zero, including an initially aligned destination. |
| Disk `5BAE..5CAB` | Load header and event extents, align the next section and dispatch Sound/Rhythm using the same lengths. |
| Disk `5CDA..5CEB` | Restore event DMA destination from native header 8000..8002. |
| Normal `64FE..6530` | When the recording buffer has content, prepare compaction at physical 37FF0 and update `8000..8002` with the compacted start. |
| Normal `6531..658E` | Compute allocator tail minus stable B451, copy backward with DMA mode `16` and advance the compacted-buffer start accordingly. |
| Normal `658F..65BC` | Compute used recording length from B4DB−B451, subtract it from capacity and store the remaining gap at B4CC..B4CE. Together with the staged source this recovers the logical origin. |
| Normal `776F..778E` | Initialize stable B451 to physical 24E95 and capacity relative to physical 37FF0. |
| Normal `560A..561E` | Read B4CC gap when restoring buffer pointers; corroborates that gap and allocator tail are separate state. |

## Current-instance capture correction

The earlier adapter copied a fixed 8,194 bytes from low B451 RAM and substituted
B451 into native byte 41. That accommodated the historic decoder assumption,
but was not a faithful description of the native field. Byte `41` is now retained
as the captured allocator tail; the constructed inspection view has coherent
source/free-space fields instead.

After a native Load, the authoritative events can be in the compacted upper
buffer while the low recording buffer still contains old initialization data.
Capture follows the original staged source at 8000 when it and the free-space
gap agree with stable B451; its extent ends at the original 37FF0 limit. During
an unfinished recording without a coherent staged buffer, bounded low-buffer
capture uses the allocator extent, including the initialized 2,000 interval bytes.
Invalid/in-progress state fails validation rather than exporting guessed notes.
The snapshot does not step CPUs, compact memory, press Save, change RAM or
serialize CPU state. It remains an immutable inspection view.

## Regression evidence and limits

The private actual-processor suite now runs three original-firmware All
save→FluxEngine extraction→fresh-machine load cases: empty, two recorded notes,
and 1,602 notes across two lanes. The test uses ordinary panel inputs and external
MIDI recording; it does not write native records directly into firmware RAM.

Checks include all 64 retained tones, 128 timbres, 128 patches, all 32 user pattern
records, rhythm selections and setup. The tone name and rhythm setup are changed
through original DT1 handling before Save, so a default-to-default comparison
cannot pass accidentally. Load performs zero image writes. Tools agrees with
pre-save retained data and with live capture before Save and after Load, including
the long Song. Every exported note matches original sequencer MIDI OUT in count,
value and order. Original pre-load versus post-load playback is also compared.

The two-note case differs from ideal score timing by about 2.6 ms; its native
save/load playback difference is about 0.29 ms. In the dense stress case, score
versus emulated MIDI OUT timing differs by up to about 220.5 ms, while original
pre-save versus restored playback differs by about 5.85 ms. The stress scheduling
behavior already occurs in the source firmware execution; it is not silently
compensated by changing the score's timestamps or tempo. It remains a separate
firmware/emulation timing investigation, with no physical-hardware fidelity claim.
This pass establishes native data/round-trip parity, not universal playback timing.

Public tests cover variable Song/All extents, aligned and unaligned page ends,
partial/no trailing mirrors, maximum bounded lengths, malformed/truncated/extra
allocations, allocator tails differing from the origin, staging-source errors,
valid intervals beyond 8 KiB, compacted/loaded live sources and low-buffer fallback.
The fixed historic Song/All exports remain regression inputs. Existing unknown
mode/channel mapping and hardware drum-gate limits remain BETA.

Reproduce with verified private ROMs and a separately installed FluxEngine CLI:

```sh
cmake --build build/juce --config Release --target D20ShellTest d20_tools_test -j4
build/juce/d20_tools_test
D20_TEST_ALL_ONLY=1 D20_TEST_FLUXENGINE=/absolute/path/to/fluxengine \
  build/juce/plugin/D20ShellTest /path/to/firmware /path/to/preset-and-PCM
```

Without ALL_ONLY the same tests run alongside the full private processor suite.
All floppy fixtures and extracted data live in disposable temporary folders;
no original ROMs or generated native files are committed.
