# A/B Timer 1: from startup banner to Part1

**Historical checkpoint:** version-specific observations and measurements below
are retained as history. Current implementation/contracts and corrections are
summarized in [the validation audit](validation-audit.md).

Profile: A/B 1.12 + C 1.11. A/B banked addresses below explicitly identify
the selected bank. Names describe observed operations; original Roland
symbols are not known.

## Reverse mapping and proof

1. The C boot trace ends with mode byte `0x88FE = 0x0A`. Renderer `0x0AD8`
   follows its bit-3 hold branch. Earlier tests already prove the downstream
   LCD/CSI/O/DMA pipeline with a separate seeded buffer.
2. Follow the internal decoder `0x11DB` and inspect original inter-board
   messages. The A/B board sends setup records, but no `F6` display rows.
3. On A/B, the main service loop calls bank 3 entry `0x8000`, which jumps to
   `0x82EF`. This producer returns while register `0xB6.bit7` is clear.
4. Locate its setter at fixed A/B address `0x1FA2`, within the handler at
   `0x1F84`. It decrements register `0xAE` and sets the LCD-enable flag when
   the countdown expires. ROM vector word `0x2000` contains `0x1F84`: this
   is the classic level-0 Timer Overflow interrupt.
5. Audit the imported native core. Timer 1 reads and HSO comparisons exist,
   but no Timer 1 overflow event ever sets IOS1 or raises IRQ_TIMER. Add the
   documented peripheral event, preserving all instruction decoding.
6. Repeat original coupled reset. Observe original handler entry, A/B row
   payloads, C hold release and original DMA output. No ROM bytes, display
   RAM, flags or final strings are patched in the natural boot.

| Location | Observed operation |
| --- | --- |
| A/B `0x2000` | Little-endian handler address `0x1F84` for Timer Overflow. |
| A/B `0x1F84–0x1FA2` | Update slow counters, decrement `0xAE`, set `0xB6.bit7` when it reaches zero. |
| A/B bank 3 `0x82EF–0x82F2` | Return until `0xB6.bit7` permits LCD work. |
| A/B bank 3 `0x8340` onward | Emit display command `F6`, row address and character payload through its existing output routine. |
| Inter-board bytes | `F6 00` + `Part1      CH 01` + `F5`; `F6 40` + `I-A11:AcouPiano1` + `F5`. |
| C `0x0B2E` | Existing renderer changes mode `0x2A` → `0x02`; bit-3 hold clears. |

Ghidra reproduction: load B-even/A-odd 64 KiB A/B assembly as MCS96, keep
fixed `0x1000–0x7FFF`, and map program-bank-3 bytes `0xC000–0xFFFF` at logical
`0x8000–0xBFFF`. Load C with `z180:LE:16:default` at zero. Start disassembly
at exact handlers/call targets; vector tables and text are data. Compare
against runtime PCs with the bank recorded, then confirm register effects
and delivered bytes rather than relying on labels alone.

## Peripheral contract and scope

Intel's **1990 16-Bit Embedded Controllers**, 8096BH Architectural Overview,
sections 5.1–5.3, specifies a 16-bit Timer 1 clocked once per eight state
times. With the imported core's three oscillator clocks per state, this is
24 oscillator clocks per timer count. Overflow sets IOS1.5. IOC1.2 enables
the Timer Overflow request, while INT_MASK bit 0 and global interrupt
control govern acceptance. IOS1 reads clear bits 0–5.

[Archived Intel manufacturer handbook](https://bitsavers.trailing-edge.com/components/intel/_dataBooks/1990_Intel_16-Bit_Embedded_Controllers.pdf)

The patch adds the next overflow deadline to the core's existing event
scheduler and accounts for elapsed periods without drifting. Reset establishes
a new Timer 1 base while leaving the diagnostic's global cycle counter
monotonic. Timer reads and HSO deadlines share that base. Status is recorded
even with the peripheral request disabled. Timer 2 overflow/external clock
behavior is not added by this patch.

`mcs96_cpu.cpp` and `.h` contain the local peripheral change. The generated
`mcs96_exec.hxx`, `mcs96ops.hxx` and `mcs96ops_decls.hxx` have unchanged Git
blob IDs, matching the pinned import notice. All CPU instruction sets remain
available. The provenance notice distinguishes original import IDs from the
locally modified files.

The bus also supplies Port 0 battery-OK and sample-clock levels using the
[D-10 family driver reference](https://github.com/mamedev/mame/blob/master/src/mame/roland/roland_d10.cpp).
At nominal 12 MHz, a 32 kHz square wave has a 375-clock full period. The
integer phase calculation has no floating-point drift. This is a family
reference model; D-20 physical battery/ADC and clock-pin fidelity still
require schematic/hardware validation.

## Acceptance and remaining work

The six-second cold trace is deterministic across fresh runs and records:

| Measurement | Result |
| --- | --- |
| A/B Timer 1 overflows / handler entries | 45 / 40; early overflows occur before firmware enables acceptance. |
| C timer / CSI/O handler entries | 623 / 6,314. |
| Inter-board bytes A/B → C / C → A/B | 302 / 165. |
| LCD DMA bytes | 320, including 64 original glyph bytes. |
| Normal final display | `Part1      CH 01` / `I-A11:AcouPiano1`, visible by about 3.45 seconds. |

`make test` includes `mainboard-timer-test`: exact first-overflow boundary,
actual CPU vector dispatch, IOS1 read-clear, IOC1 and CPU mask gates,
periodic reassertion, reset at nonzero global time, batch-versus-step event
equivalence and instance isolation. Synthetic mainboard checks exercise the
Port 0 levels through CPU stepping. Strict reset, isolated A/B initialization,
cold/retained-RAM startup, glyph DMA, no-disk and seeded LCD checks remain.
The linked runner requires the expected natural Part1 display before it
reports successful completion.

Reproduce with `make test`, then `make link-probe FIRMWARE_DIR="..."
WAVE_DIR="..." > build/idle-boot.jsonl`. The native harness displays Timer 1
counts and the successful checkpoint; LCD replay shows the captured sequence.

The fresh-RAM sequence briefly displays `Check` / `Internal Battery` before
Part1. Its cause is unresolved and must be checked against a coupled warm
boot and D-20 battery/ADC inputs. Reaching the normal display does not yet
close M1b: one mapped physical panel button must change it through original
firmware. Audio, precise UART/DMA timing and the JUCE adapter remain later
work.


## Later resolution: panel and battery acceptance

The cold-battery warning above describes the Timer 1 checkpoint. It is now
resolved by the ACH4 analogue-input hook: the source core's all-zero input
caused the warning. Healthy cold and coupled warm runs now reach Part1
without it; a low-battery fixture still triggers it. The SW13 Multi/Perf
matrix test changes the normal display to Performance through original
firmware. Functional M1b acceptance has passed. See
[panel-and-battery-mapping.md](panel-and-battery-mapping.md) for current
results, source schematics and validation.
