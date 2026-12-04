# Panel switch, warm boot and internal-battery input

**Historical checkpoint:** version-specific observations and measurements below
are retained as history. Current implementation/contracts and corrections are
summarized in [the validation audit](validation-audit.md).

Profile: A/B 1.12 + C 1.11. This records the evidence used to close the
functional coupled-boot/panel milestone. Exact hardware timing remains
separate fidelity work.

## Switch mapping

The D-20 Service Notes printed p. 20 shows SW13, **MUL/PERF**, in the
five-row/eight-column panel matrix. Follow its row wire to SWS3 and column
to SWD5. Printed p. 17 shows the corresponding C-board latch/buffer path:
selector bits drive the SWS lines and the buffer returns SWD bits.

The original C scanner at `0x09BA–0x09E4` reads active-low port `0xC0`,
cycles the selector from ROM table `0x09E5`, and processes panel state.
The scan sequence is `EF FE FD FB F7`. SW13 is SWS3/SWD5: selector `F7`
and, with that switch held alone, input `DF`. A matrix input is a hardware
level; no MIDI bytes or decoded button events are injected.

The panel diagnostic verifies that the Part1 page is present, presses SW13
at t=4.000 s and releases it at t=4.120 s. Original firmware produces the
inter-board mode command and the display becomes:

```text
I-A11 SPLIT C4
<Initial Patch>
```

The actual LCD rows include padding to 16 characters. The linked runner
checks both exact rows after the test. This is a timed input test from a
fresh reset, not a continuously running UI session. The matrix models all
40 electrical positions; the panel drawing has 39 numbered switches.

## Battery warning investigation

The earlier warm experiment retained RAM and skipped factory initialization,
but still showed the warning. That ruled out fresh RAM alone as its cause.
Runtime tracing of message routine `0x2A97` selected message index 1 with
return address `0x8B4B` in bank 2. Disassembly showed the upstream battery
predicate at fixed `0x416B`.

| Firmware location | Observed behavior |
| --- | --- |
| A/B bank 2 `0x8B43–0x8B4B` | Call `0x416B`; on carry, call the check-message producer `0x2A97`. |
| A/B `0x416B–0x417D` | Read `0xF50E`, compare to `0x70`; return carry/message index 1 below threshold. |
| A/B `0x1EBB–0x1EF9` | ADC IRQ extracts channel and result high byte; channels ≥2 update `0xF50A + channel` when sufficiently changed. |
| Filtered byte `0xF50E` | Channel 4 value used for the internal battery predicate. |
| Main-board schematic p. 19 | BATT goes through IC4b voltage follower, RA23, then IC16 ACH4. Vref is +5 V. |

The native CPU port supplied zero to every ADC conversion. The source MAME
core has an analogue-input callback and shifts its sample into the upper
ten result bits. The local patch restores an optional ten-bit callback,
with saturation at 1023. Busy/channel metadata, the existing completion
deadline and IRQ path are unchanged. Unbound callbacks still produce zero.

A nominal 3 V / 5 V-reference battery gives sample 614, and the firmware sees
high byte 153 (`99h`), above the `70h` threshold. The low-battery fixture uses
2 V, sample 409 and high byte 102 (`66h`). These are idealized input levels,
not measured hardware voltages or a complete analogue circuit simulation.
Other ADC inputs remain at their previous default pending implementation.

Healthy cold and warm runs issue no battery-warning requests. The 2 V
fixture issues the original warning, displays `Check` / `Internal Battery`,
then reaches Part1. No firmware branch or warning string is suppressed.

References: Roland D-20 Service Notes,
[MAME i8x9x analogue input implementation](https://github.com/mamedev/mame/blob/master/src/devices/cpu/mcs96/i8x9x.cpp).

## Coupled warm reset

`--warm` first runs both CPUs through a full cold boot, captures all 32 KiB
of A/B battery RAM, then starts new CPU/device instances with that snapshot.
The second coupled boot must skip factory initialization, preserve the first
246-byte initialized tone record and reach Part1 without a battery warning.
Volatile C-board RAM is initialized by its original firmware again. This
proves in-memory retention across reset; saving/loading host files or DAW
state remains part of the shared machine/JUCE work.

## Reproduction and acceptance

```sh
make test
make panel-probe FIRMWARE_DIR="..." WAVE_DIR="..." > build/panel-boot.jsonl
make warm-probe FIRMWARE_DIR="..." WAVE_DIR="..." > build/warm-boot.jsonl
make battery-probe FIRMWARE_DIR="..." WAVE_DIR="..." > build/low-battery-boot.jsonl
```

The native harness adds **Test Multi/Perf** and **Warm Boot**. Each starts
its named diagnostic. Replay LCD shows the captured sequence, including the
panel transition at about 4.08 s. The monitor exposes battery ADC and factory
initialization counts. Low-battery injection is available through the
headless diagnostic only.

| Case | Acceptance |
| --- | --- |
| Healthy cold boot | Part1/AcouPiano1 by about 2.14 s, ADC byte 153, one factory initialization, zero battery warnings. |
| Panel | Part1 first; press/release logged; Performance display after SW13; no battery warning. |
| Warm | Prepares a real cold-boot snapshot; second run has zero factory initializations, retained tone record, normal Part1 and no battery warning. |
| Low battery | ADC byte 102, warning request and original warning LCD, final Part1. |

`panel_matrix_test` covers all 40 positions, row selection, polarity, release,
multiple keys, invalid coordinates and instance isolation. LLVM reports
100% line, region, function and branch coverage for `src/panel_matrix.h`
(12 lines, 16 regions, 3 functions, 10 branches); this is not whole-emulator
coverage. `mainboard_adc_test` executes synthetic CPU code for all eight
channels, result layout, busy/completion IRQ, reset, unbound default,
saturation, healthy/low battery samples and instance isolation. Existing
CPU/timer/CSI/O/LCD/no-disk probes remain required.

Functional M1b acceptance is met. Next extract a reusable machine adapter
for JUCE Standalone/VST3, retaining these diagnostics. Additional panel
buttons/knobs, detailed ADC behavior, disk I/O, audio, physical comparisons
and UART/DMA timing remain to complete the emulator.


## Persistent harness correction

The original GUI invoked the one-shot diagnostic on each click. It now uses
`--interactive` and preserves the backend after boot. A `tap` command presses
SW13 for 120 emulated ms, advances two emulated seconds and reports `ready`.
`quit` or EOF closes the session. The protocol follows the fixed-size verified
ROM payload on stdin; no ROM bytes are embedded in control messages.

This exercise exposed a second, firmware-side blocker: C code `0x431C`
enqueues ASCI0 MIDI OUT bytes, and `0x4320` waits if its ring is full. ASCI0
TX was previously passive. The diagnostic now handles TDR0 `0x06`, TDRE in
STAT0 `0x04`, TE/TIE gates, provisional 1280 C-cycle byte completion and IM2
vector IL + `0x0E` → `0x0870`. Its IRQ precedes ASCI1. Bytes go only to an
internal counter; FIFO/bit timing and external MIDI transport remain open.

The real-ROM regression `tools.live_controls_test` verifies three presses in
one instance: Part1 → Performance → Part1 → Performance, exact times of
6/8/10/12 emulated seconds, stable factory-init count, one reset and clean
quit. It passes from both cold and warm starts. The matrix and CPU decoders
are unchanged by this GUI correction. Ready snapshots can be replayed without
closing or resetting the backend; UI input is disabled during replay.
