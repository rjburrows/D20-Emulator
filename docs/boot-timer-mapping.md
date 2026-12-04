# C-board timer reverse mapping

This document records the earlier timer-only checkpoint. Current integrated
boot/panel results are in [panel-and-battery-mapping.md](panel-and-battery-mapping.md).

Scope: D-20 C ROM revision 1.11 with A/B 1.12, using the private images
validated by `tools.probe`. Addresses below are C logical addresses under
the normal runtime MMU mapping. No CPU decoder changes or patched ROM bytes
are involved.

## Evidence and procedure

1. Run the linked reset with ASCI1 connected. The first unmodeled read is
   internal I/O `0x10`, issuing PC `0x5D3F` (post-instruction PC `0x5D42`).
2. Import the unmodified 64 KiB C image in Ghidra with `z180:LE:16:default`,
   binary base `0x0000`, and disassemble the caller and adjacent helper.
3. Inspect the timer IM2 table entry: IL is `0x40`; the PRT0 offset `0x04`
   selects the little-endian handler pointer at `0x0044` → `0x4B11`.
4. Disassemble that handler. The counter at `0xB40A` is incremented; the
   handler reads TCR then TMDR0L before restoring registers and returning.
   This matches the documented interrupt acknowledgement sequence.
5. Implement the documented device, retaining firmware ownership of counter
   setup, interrupt service and acknowledgement. Repeat the linked reset
   and record accepted interrupts, acknowledgements, serial traffic and LCD.

| C address | Observed instruction behavior | Interpretation |
| --- | --- | --- |
| `0x5D3F–0x5D49` | IN0 from `0x10`; clear bits 0 and 4; OUT0 to `0x10`; RET | Disable PRT0 counting and its interrupt. |
| `0x5D4A–0x5D63` | Call disable helper; read reload ports `0x0E/0x0F`; write counter ports `0x0C/0x0D`; set TCR bits 0 and 4 | Reload the stopped timer, then enable counting and interrupt. |
| `0x0044` | IM2 table word `0x4B11` | PRT0 handler selected by IL `0x40` plus offset `0x04`. |
| `0x4B11–0x4B23` | Save alternate registers; increment word at `0xB40A`; read `0x10`, then `0x0C`; restore, EI, RETI | Original timer tick handler and interrupt acknowledgement. |

These are operational descriptions inferred from the instructions and register
map, rather than recovered Roland symbol names. The semantic purpose of
`0xB40A` beyond this handler's tick accumulation is not established here.

## Device contract

The Zilog **Z80180/Z180 Technical Manual (1991), printed pp. 37–38**, documents
the PRT register map, divide-by-20 clock, read latch and acknowledgement.
Its Figure 77 shows a counter value of zero for one tick before reload and
interrupt assertion. Thus a reload value N has a period of N+1 timer ticks.
The D-20 startup reload is `0x0516`; at the diagnostic's nominal 4 MHz C
clock, its steady period is 1303 × 20 / 4 MHz = 6.515 ms.

[Archived manufacturer manual](https://bitsavers.trailing-edge.com/components/zilog/z180/1991_Z80180_MPU_Microprocessor_Unit_Technical_Manual.pdf)

| Ports | Behavior implemented |
| --- | --- |
| `0x0C/0x0D`, `0x14/0x15` | Counter low/high; low read latches high byte; writes accepted only with counting disabled. |
| `0x0E/0x0F`, `0x16/0x17` | Reload low/high; power-on value FFFF. |
| `0x10` | TDE0/1 counting gates, TIE0/1 interrupt enables, read-only TIF0/1; TCR then counter read acknowledges its channel. TOC bits retained without driving a physical pin. |

Clock advancement includes CPU-reported instruction and interrupt-response
cycles and preserves the divider phase across calls. IRQ priority is PRT0,
PRT1, then ASCI1. CPU interrupt masking and EI delay remain in libz180.
This does not establish physical bus-cycle accuracy, DMA timing or UART baud.

## Reproduction and acceptance

```sh
make test
make link-probe FIRMWARE_DIR="..." WAVE_DIR="..." > build/timer-boot.jsonl
python3 -m tools.trace_capture build/timer-boot.jsonl --html build/D20-Boot-Monitor.html
```

Observed at six emulated seconds: 3,442,744 A/B and 2,795,827 C execution
steps (the C total includes interrupt-response steps), 222 A/B → C bytes,
166 C → A/B bytes, and 625 PRT0 interrupts with 625 acknowledgements. The
first timer interrupt enters original code at `0x4B11`. The linked runner
requires timer activity and matching acknowledgements. The LCD remains
`* Roland  D-20 *` / ` LA Synthesizer `; full idle-screen acceptance is open.

`tests/sequencer_timer_test.cpp` tests register gates, reset, clock boundary,
zero dwell/reload, zero reload, interrupt acknowledgement, high-byte latching,
channel isolation/priority and invariant results across clock batch sizes.
`reset-probe --self-test` also runs the CPU IM2 path with simultaneous timer
and serial requests. Prior cold/retained-RAM boot and no-disk tests still pass.

Measured LLVM coverage for `src/sequencer_timer.h`: **100% lines, regions,
functions and branches** (69 lines, 69 regions, 5 functions, 48 branches).
This is scoped timer-model coverage, not whole-emulator or timing-fidelity
coverage. Reproduce it with:

```sh
clang++ -std=c++17 -Isrc -fprofile-instr-generate -fcoverage-mapping tests/sequencer_timer_test.cpp -o build/timer-coverage-test
LLVM_PROFILE_FILE=build/timer.profraw build/timer-coverage-test
xcrun llvm-profdata merge -sparse build/timer.profraw -o build/timer.profdata
xcrun llvm-cov report build/timer-coverage-test -instr-profile=build/timer.profdata src/sequencer_timer.h
```

## Physical C clock correction (0.1.14)

The 4 MHz figure above is historical bring-up timing. Service Notes p.17
shows a 10 MHz crystal; HD64180 User's Manual section 2.14 divides that by
two to a 5 MHz system clock. The linked machine now uses 12:5 A/B:C master
clock conversion with retained fractional phase. At reload 0516 the nominal
PRT0 period is 1303 × 20 / 5 MHz = 5.212 ms. The firmware's actual 40/120/250
BPM output is measured in sequencer-transport.md; instruction/interrupt
overhead and remaining bus timing are still distinct fidelity questions.
