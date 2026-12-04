# Boot display and CSI/O reverse mapping

**Historical checkpoint:** version-specific observations and measurements below
are retained as history. Current implementation/contracts and corrections are
summarized in [the validation audit](validation-audit.md).

Profile: A/B 1.12 and C 1.11. Addresses below belong to the C ROM in its
normal runtime mapping unless noted. These operational descriptions are
inferred from instructions; Roland's original symbol names are unavailable.

## Discovery process

1. Compare the linked timer capture with the C service loop at `0x0373`.
   LCD refresh is split between `0x09EA` and the clocked serial ISR, rather
   than being driven solely by the programmable timer added previously.
2. Inspect the original setup: `0x00A3–0x00A5` writes `0x64` to CNTR `0x0A`.
   The manufacturer manual identifies EIE + RE + speed select 4, an internally
   clocked eight-bit receive at a divide ratio of 320.
3. Follow the IM2 table word at `0x004C` to `0x0995`. The handler reads TRDR
   (discarding its contents), checks LCD completion, occasionally scans the
   panel, and writes `0x64` to restart reception.
4. Model only the evidenced receive path and repeat real reset. Both CPUs
   continue running, but no additional LCD DMA transfer occurs after glyph
   setup. Inspect the actual renderer state rather than injecting an idle
   screen or clearing its flags.
5. Read `0x88FE = 0x0A` at the six-second endpoint and inspect `0x0AD8`.
   Its bit-3 branch retains the hold. Separately test original LCD helpers
   with an explicitly seeded buffer to verify the downstream refresh path.

Avoid linear disassembly across embedded strings around `0x0230–0x0250`
and `0x0590–0x05B1`: these are data, and treating them as instructions can
misalign nearby entry points. Use exact branch/call targets as code starts.

| ROM address | Observed behavior | Meaning / confidence |
| --- | --- | --- |
| `0x027C–0x0283` | Compare reply to `0x1F`, clear `0x885C` if equal | Startup handshake reply; observed branch and write. |
| `0x0368–0x0372` | Calls `0x1AFC`, `0x0CCC`, then `0x19D2` | Post-handshake startup path. |
| `0x0CCC–0x0CD3` | Sets bits 1 and 3 at `0x88FE` | Explicit display-mode setup. |
| `0x0995–0x09B8` | Reads TRDR, conditionally calls `0x0B9D`, divides visits by six, rearms CNTR | Clocked receiver interrupt drives LCD completion polling and panel cadence. |
| `0x09BA–0x09E4` | Reads active-low panel input; cycles five banks, writes selector and LED output | Panel scan routine; button identities not mapped here. |
| `0x0AD8–0x0B05` | Tests mode flags including bit 3; hold path masks/stores mode and returns | Natural boot's current display gate; reason no release command arrives is unresolved. |
| `0x0B58–0x0B6A` | Records HL source, initialises row/driver flags, selects first LCD row | Queue a two-row transfer. |
| `0x0B40–0x0BD9` | Advances row/state; programs channel-1 DMA; polls completion via ISR helper | Firmware-owned display update pipeline. |

## Device behavior and limits

Zilog's **1991 Z80180/Z180 Technical Manual**, printed pp. 34–36, defines
CNTR/TRDR, completion flags, byte transfers, divider selection and restart.
At the historical bring-up C clock of 4 MHz, CNTR `0x64` completes one eight-bit receive in
2560 clocks (640 µs). Interrupt-handler and re-arm execution adds to the
observed interval. PRT0/1 precede CSI/O, which precedes ASCI1.

[Archived manufacturer manual](https://bitsavers.trailing-edge.com/components/zilog/z180/1991_Z80180_MPU_Microprocessor_Unit_Technical_Manual.pdf)

Only internally clocked receive is implemented. A high input level yields
`0xFF`, which this ROM's handler immediately discards. This establishes the
interrupt-driven service behavior, not the physical RXS wiring or an external
peripheral. Transmit, external-clock and active speed changes fail explicitly.
Bus phase and DMA request timing remain outside this diagnostic.

## Verification

`make test` covers all seven internal clock selections, exact completion
boundary, EF read-only behavior, RE clear/rearm, EIE masking, TRDR
acknowledgement, cancel, invalid modes and cycle chunking. A synthetic CPU
case dispatches CSI/O at IM2 offset `0x0C` and then delivers the still-pending
ASCI1 request after TRDR acknowledgement.

`make startup-probe` retains the old independent, unclocked-CSI banner,
glyph, battery-RAM and no-disk checks. After those pass, the distinct
`verifyLcdRefresh` diagnostic seeds `0x89A0` with `LCD PIPELINE OK ` and
`FIRMWARE ACTIVE `, calls ROM `0x0B58` and `0x0B40`, and enables clocked
receive interrupts. Both 16-byte rows must match, channel-1 DMA must transfer
32 bytes, and driver state `0x88FF` must return to zero. This fixture does
not inject text into the natural linked boot or claim normal idle acceptance.

`make link-probe` runs both original reset vectors with CSI/O enabled. At six
emulated seconds it records 6,314 CSI/O completions/accepted IRQs/acks,
623 timer IRQs/acks, 222 A/B → C bytes and 165 C → A/B bytes. The LCD remains
the startup banner, with 64 DMA bytes from original glyph upload and mode
`0x88FE = 0x0A`. Capture checks allow at most one interrupt awaiting its
acknowledgement if the budget ends inside a handler.

The next investigation should locate the original writers that clear
`0x88FE.bit3`, trace their command producers and delivery, and establish the
missing hardware/input condition before implementing the next device.


Scoped LLVM coverage for `src/sequencer_csio.h` is 100% of executable lines,
regions, functions and branches: 23 lines, 31 regions, 4 functions, 22 branches.
This does not measure whole-emulator correctness or physical timing fidelity.

```sh
clang++ -std=c++17 -Isrc -fprofile-instr-generate -fcoverage-mapping tests/sequencer_csio_test.cpp -o build/csio-coverage-test
LLVM_PROFILE_FILE=build/csio.profraw build/csio-coverage-test
xcrun llvm-profdata merge -sparse build/csio.profraw -o build/csio.profdata
xcrun llvm-cov report build/csio-coverage-test -instr-profile=build/csio.profdata src/sequencer_csio.h
```


## Resolved: A/B Timer 1 enables the original display producer

The hold investigation above describes the previous checkpoint. It is now
resolved by the A/B Timer 1 overflow peripheral patch, documented in
[boot-timer1-mapping.md](boot-timer1-mapping.md). The original A/B handler
unlocks its LCD producer, which sends `F6` row payloads terminated by `F5`.
The trace records the actual ASCII Part1 and AcouPiano1 bytes across the
inter-board link. C mode transitions `0x2A` → `0x02` at `0x0B2E`, releasing
the hold through the existing renderer. Six-second natural boot ends at
the expected Part1 display with 320 LCD DMA bytes. The seeded refresh test
remains a separate test and supplies no text to natural boot.

## Current clock clarification

The runtime C system clock is 5 MHz (10 MHz crystal divided by two), not the
old diagnostic's 4 MHz. The same 2,560-cycle CSI/O receive takes nominally
512 microseconds before interrupt/rearm overhead. The earlier boot counts and
640-microsecond figure above describe that historical configuration. See
[sequencer clock evidence](sequencer-transport.md).
