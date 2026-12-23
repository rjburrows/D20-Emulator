# Development plan

**Current build: 0.1.61, experimental preview.** This document retains chronological checkpoints;
older “pending” statements apply to their named versions. Current contracts,
review findings and memory/function cross-references are in
[the validation audit](validation-audit.md). AU on macOS is also a release target.

## Current status

The runtime implements audio, local keys/panel, MIDI/SysEx, native sequencer
operations, virtual floppy management, state restoration and Tools exports.
The installer workflow builds both platforms from one commit and checks all
public tests. Current entry points are [installation](installation.md),
[testing](testing.md), [packaging](packaging.md) and the
[public-readiness review](release-readiness.md).

The milestone table below describes the original acceptance goals, not a claim
that all have passed. M0/M1 boot viability is evidenced; M2–M4 have substantial
implementation and automated checks but retain physical/host acceptance gaps.
M5 has verified hosted macOS universal and Windows x64 installer builds.
I confirmed installation and launch on Windows with the public preview.
Intel execution, older macOS installations, VST3 validator checks and physical
MIDI and disk exchange remain separate acceptance checks. The 0.1.25 coverage
figures are historical. The public-only 0.1.37 run measured 74.66% line coverage
and 62.91% branch coverage.

The 0.1.37 review confirmed stock JUCE assembled SysEx before the adapter's bounds
and did not forward partial progress. Version 0.1.38 corrects that layer using
fixed storage, streaming translation and a checked private JUCE source build.
See [native boundary](native-sysex-boundary.md). Public source
can be presented as an experimental preview with these limits.
See the review for resolved documentation/testing defects and remaining work.

## Original milestone plan and chronological evidence

**Release targets are VST3 and Standalone from one JUCE build**, with Bitwig on
macOS as the first VST3 acceptance host. Both run the same firmware machine
and Di-111-derived audio integration. The first machine profile uses the
8097BH main-board A/B 1.12 PROMs and the Z180-family sequencer/disk board
C 1.11 PROM. The firmware owns panel behavior, sequencing, and bulk transfers.

## Reuse and integration boundaries

- Keep both CPU cores and D-20 devices behind a host-independent machine
  interface. Reuse the Di-111 8097BH core and integrate a Z180-family core
  with native opcode coverage. Preserve each core's instruction decoder.
  Test CPU-specific instructions, interrupts, and bus timing explicitly.
- Reuse Di-111's JUCE target setup, processor/editor lifecycle, MIDI queues,
  block scheduling, panel/LCD view conventions, and state callbacks where
  they fit. The D-20 supplies its own panel map, parameter/voice bridge,
  firmware sequencer, media devices, and versioned state schema.
- Feed firmware voice events into Di-111's munt renderer. Convert host
  sample offsets to emulated time without drift across block boundaries.
  Keep file access, media commits, device discovery, and large state
  transfers off the audio callback. Each plugin instance owns its machine
  and mutable state.
- Keep firmware MIDI TX/RX independent of JUCE's host and device transports.
  Test VST3 SysEx in Bitwig before choosing whether to expose a direct
  CoreMIDI route in the plugin. Standalone provides direct OS MIDI I/O.

| Milestone | Implementation | Unit and integration tests | Acceptance criterion |
| --- | --- | --- | --- |
| M0. ROM and CPU viability | Validate the six external dumps by size and hash. Assemble the B-even/A-odd program image and the PCM image in memory. Import the Di-111 8097BH interpreter and run a bounded A/B routine on a minimal bus. | Test bad length, same-length corruption, missing files, and lane order with synthetic data. Execute a synthetic CPU program against the test bus. Run the real-ROM check separately. | On A/B 1.12, ROM execution populates all 32 pointer entries and all 32 rhythm slots with the expected spacing and content. Both assembled images and the C ROM pass hash checks. |
| M1a. Real reset traces | Run both original reset vectors independently. Implement the first evidenced memory mappings and record the first missing device access with the issuing PC. | Test the A/B bank window and stack, C-board internal I/O reset values, and representative Z180-only instructions. Re-run M0. | Both real ROMs execute from reset to repeatable checkpoints. A trace identifies the next required hardware on each board. |
| M1b. Coupled cold boot | Map the remaining bus, MMU, timers, serial, and panel devices. Schedule both CPUs deterministically and model the inter-board registers and interrupt edges. | Test bank selection, timer rollover, serial pacing, queue ordering, IRQ transitions, and deterministic interleaving. | Both original reset vectors run together and reach the stock idle LCD. A panel button changes the display. Repeat from clean state with the same trace. |
| M2a. JUCE integration | Create one Di-111-derived JUCE target for VST3 and Standalone with a unique product identity and shared machine adapter. Add a versioned state format for firmware RAM, settings, and media references. | Test sample-offset conversion across block sizes, processor lifecycle, state round-trip, missing ROM/media handling, two isolated instances, and audio-thread I/O boundaries. | Bitwig scans the VST3, opens its editor, and can save/reload two independently configured instances. Standalone uses the same machine and state contract. |
| M2b. Sound and panel | Connect the D-20 tone, rhythm, and voice events to Di-111's munt-based LA renderer. Add the D-20 panel controls, LCD, battery RAM, and MIDI input. Verify the reverb chip and program ROM separately. | Test parameter and voice-event translation, preset lookup, polyphony and release, panel scan, and state persistence. Compare representative dry synth/PCM/drum renders and reverb modes with a physical D-20. | The original panel selects and edits sounds in Performance and Multi Timbral modes. MIDI notes play and release in Bitwig and Standalone, rhythm notes use the correct sounds, and edits survive power cycling. Record any measured sound differences. |
| M3. Bidirectional SysEx | Wire firmware MIDI TX and RX to supported host and OS MIDI transports. Exercise documented RQ1/DT1 and one-way and handshake bulk operations with original device ID and write protection. | Test framing, checksum rejection, device ID, byte pacing, ACK/error/timeout cases, and whether Bitwig passes both directions of VST3 SysEx. | A physical D-20 and the emulator exchange Sound, Rhythm, and MIDI All dumps in both directions in Standalone and via a verified route while the VST3 is running. A supported RQ1 gets the correct DT1 response. |
| M4. Disk and sequencer | Implement virtual media at the controller interface with the firmware handling its own disk workflow. Use read-only flux captures to derive disk fixtures, then enable writes on copies. | Test command/status transitions, read/write/format/delete, media errors, disk-full and write protection, and persistence across remount. Compare file payloads and playback against captured hardware results. | Mount a captured disk and load `TESTSONG.222` through the D-20 menu. Compare melodic playback and the P-87 to P-88 transition with hardware. Save and remount all four disk file types. Load an emulator-written disk image on a real D-20 using a verified transfer path. |
| M5. VST3 and Standalone release | Package both JUCE targets and document host-specific MIDI routing and media persistence. | Re-run the acceptance suite from a fresh install in Bitwig and Standalone with user-supplied ROMs. Check the VST3 with the SDK validator and verify release contents and build instructions. | Both builds can boot, play, exchange SysEx through a verified route, and load and save disk images. Release archives contain source and licenses as required and exclude proprietary ROMs and user media. |

## Test workflow

- Keep `make test` runnable without Roland files. Use synthetic fixtures for
  the build and unit tests.
- Run `make reset-probe` and `make startup-probe` with private local ROMs. Keep original flux captures
  read-only. Use copies and separately labeled captures for disk-write tests.
- For hardware comparisons, record firmware revision, initial state, test
  inputs, and output timestamps. Compare MIDI and native file payloads
  byte-for-byte where the format is deterministic. Compare timing and audio
  separately against explicitly stated tolerances.

## First experiment

Start with the A/B rhythm initialization path because it has known inputs and
a substantial, observable RAM effect. A synthetic reset-vector jump enters
the original instructions at `0x187F`. Stop at `0x18C3` after the pointer table
and pattern slots have been initialized. Check all pointer values and compare
all slot bytes with the ROM record and its terminator. This experiment
isolates CPU and ROM-lane behavior from the C board and peripherals.

**M0 passed.** The six chip dumps and both assembled images matched their
expected hashes. The CPU executed 31,110 instructions including the synthetic
entry jump, wrote all 32 expected pointers, and populated all 9,408 pattern
RAM bytes.

**M1a passed.** `make reset-probe` verifies both original reset vectors in
separate CPU runs with no reset overlays.

| Board | Instructions through checkpoint | First unmodeled access |
| --- | --- | --- |
| A/B 1.12 | 32,737 from `0x2080` | Write `0x00` to memory `0x05C2` at PC `0x83D5` after selecting ROM bank 3. |
| C 1.11 | 11 from `0x0000` | Write `0x00` to port `0x00C0` at PC `0x0096` after programming internal control registers. |

The libz180 probe exercises IN0, OUT0, and MLT. Opcode and timing validation
continues as new firmware paths run, with SLP flagged until its behavior is
modeled if required.

**M1b in progress.** `make startup-probe` interleaves both CPUs in bounded
diagnostic slices. The A/B firmware routine at `0x83D4` initializes the
`0x05C0–0x05C3` registers and the voice tables at `0x04C0–0x04FF` and
`0x0540–0x057F`. The probe retains and checks those writes. Voice synthesis
and the timing of the two boards are separate work.

The C firmware initializes the panel I/O at `0xA0` and `0xC0`. The model
assumes no panel buttons are held. The C firmware sends commands to
`0x80` and data to `0x81` to draw the original two-line startup banner.
The model implements the startup LCD command subset and the C-board MMU
mappings observed in firmware, including three independent 32 KiB RAM
banks and the alternate disk ROM window. The firmware passes the RAM
checks and enters the floppy initialization routine.

| Board | Instructions through checkpoint | First unmodeled access |
| --- | --- | --- |
| A/B 1.12 | 32,950 | Write `0x2E` to memory `0x0280` at PC `0x20CE`, after 92 voice-register writes. |
| C 1.11 | 1,031,210 | Write `0x08` to floppy-controller port `0xE3` at PC `0x6A12`. The trace shows `0x08E3` because the Z180 puts A on the upper I/O address lines for this OUT instruction. |

The startup probe now passes those two accesses. A/B stores the
`0x0280` value and the subsequent writes to `0x0800` and `0x0900` in
write-only latches. Their device effects still need verification. The C
board's M60012-0110 model retains the observed control, setup, and
drive-select writes. It reports no disk through bit 6 of port `0xE2`,
as shown by the ROM branch from `0x6A6E` to the Insert Disk path. A separate
ROM probe enters that routine with a synthetic return address and verifies
the error code and carry flag. Media transfers through `0xE0` remain
unmapped. The C board also records Timer 0's `0x0516` reload value.

| Board | Instructions through current checkpoint | First unmodeled access |
| --- | --- | --- |
| A/B 1.12 | 33,016 | Write `0x0B` to `0x0D7F` at PC `0x80C2`, in the keyboard-scan address range. |
| C 1.11 | 1,092,911 | Write `0x9B` to DMA source-address port `0x20` at PC `0x73AE`. |

The A/B firmware now initializes the keyboard scanner's CPU-visible RAM
window at `0x0C00–0x0DFF`. The probe checks the first 256 bytes against the
bank-3 ROM table at logical `0x81E3` and the final control value `0x08`
at `0x0D7F`. The window follows the D-10 mapping, corroborated by the
D-20 ROM's writes. The scanner's timed key events and interrupt behavior
are outside this model.

The C board now executes DMA channel 0's forward and reverse
memory-to-memory burst transfers. DMA operates on physical RAM, bypassing
the CPU's MMU. The ROM seeds `0x37FEF` from `0x2349B`, then repeats
overlapping reverse copies to fill all 2,000 bytes at `0x37820–0x37FEF`
with `0xFF`. It copies four of those bytes back to `0x2343C`. The probe
checks both ranges and counts 2,004 bytes transferred. The diagnostic
model completes each burst atomically. It has no cycle timing, request
line, or DMA interrupt support.

| Board | Instructions through current checkpoint | First unmodeled access |
| --- | --- | --- |
| A/B 1.12 | 164,274 | Read `0xBFFE` at PC `0x69CB` in bank `0x21`. The ROM checks a persistent RAM signature here. |
| C 1.11 | 1,094,312 | Write LCD command `0x40` to port `0x80` at PC `0x0C32`, the start of custom character setup. |

The A/B board now maps battery RAM banks `0x20` and `0x21` independently
of its fixed work RAM. Preset ROM banks `0x28–0x2F` map the external,
hash-checked D-20 preset image. On a cold boot, firmware `0x69C8` checks
the signature in bank `0x21`, initializes the persistent data, writes
`55 AA`, loads factory tone data from the preset ROM, and reaches the
main service loop. A second board instance receives that battery RAM
snapshot. Its real reset path reaches the same loop while preserving the
first initialized tone and skipping the factory-initialization branch.
This validates retention across simulated boots. File and DAW state
serialization remain part of M2a.

The LCD model now supports all 64 bytes of character RAM, address
wrapping, and switching between character RAM and display RAM. The
firmware's channel 1 DMA transfer uploads the original glyph table at
ROM `0x0C6E` to LCD port `0x81`. All 64 bytes match the ROM after the
transfer. This diagnostic completes the transfer atomically, with
request-line and cycle timing still to implement. The C board records
the ASCI configuration and models an empty transmitter status. That independent checkpoint leaves the serial cable disconnected; the newer
linked diagnostic below enables ASCI1 and interrupts.

| Board | Instructions through current checkpoint | Result |
| --- | --- | --- |
| A/B 1.12 | 444,261 on cold boot | Reaches the second visit to the service loop at `0x214E` after initializing factory state. A second boot with the retained RAM skips initialization. |
| C 1.11 | 1,213,223 | Reaches the second visit to the service loop at `0x0373` after uploading all eight LCD glyphs. |

The probe deliberately stops at these service-loop checkpoints. The
LCD still shows the startup banner, so M1b's stock idle-screen and panel
acceptance criteria remain open. Next, connect the inter-board serial
and interrupt paths, with timer and DMA request timing, and verify that
the firmware exchanges its startup messages.

Evidence used for the bus probe includes the Roland D-20 Service Notes
schematics on pp. 17 and 19, and the Hitachi HD64180Z hardware manual's
MMU chapter. The DMA controls were cross-checked against the
[Zilog Z8018x Family MPU User Manual](https://www.zilog.com/docs/z180/um0050.pdf).
The instruction ranges above were checked against A/B 1.12 and C 1.11
with the bank selected by each firmware.


## M1b previous checkpoint: linked boards and visual diagnostics

The coupled diagnostic now routes the native A/B UART to C-board ASCI1
and back, preserving receive-ready and transmit-empty status across
interrupt-enable writes. ASCI1 requests its IM2 vector through IL + `0x10`.
The original CPU instruction sets and upstream decoders remain intact.
Synthetic tests cover receive consumption, transmit delivery, read-only flags,
receive IRQ enable gating, and IM2 vector dispatch to a known handler.

A/B and C are interleaved at nominal 12 MHz and 4 MHz clocks. UART delivery
uses a provisional 320 µs byte interval, and receive backpressure avoids
loss during this diagnostic. Native A/B UART timing, actual baud selection,
overrun behavior, and timed DMA requests remain to validate. This is a
functional startup exchange, not cycle-accurate link acceptance.

With the private validated ROMs, firmware exchanges 42 A/B-to-C bytes and
9 C-to-A/B bytes. After 1,119,775 C instructions, execution stops on a timer
control read at port `0x10`, PC `0x5D3F` (post-instruction PC `0x5D42`).
The LCD remains the original startup banner. M1b remains open.

The native macOS diagnostic has separate boot-trace and firmware-LCD windows,
Boot / Reset, LCD replay, live PCs, bank, instruction totals, and serial counts.
The LCD renders the captured 32 display bytes and all 64 uploaded glyph bytes.
Explicit log foreground/background colours keep the log readable in dark and
light macOS appearances. I verified that both windows run on my desktop.
A portable HTML recording also provides replay, a scrubber, and an LCD pop-out.
Native GUI launch from the automated execution environment is restricted;
compilation and headless integration checks remain available.

| Diagnostic acceptance | Evidence / remaining work |
| --- | --- |
| Both directions carry original firmware traffic | 42 / 9 bytes from a fresh linked reset; no injected startup messages. |
| LCD reflects firmware memory | JSON snapshots contain both 16-character rows and 64 CGRAM bytes. |
| Missing hardware is visible | Trace and status name timer control `0x10`; no claim of normal idle. |
| Captures are reviewable | JSONL captures and offline HTML replay; validation rejects malformed rows, truncated capture, and backward timestamps. |
| Original independent boot remains stable | Re-run `make test`, original reset, and cold/retained-RAM startup probes. |

Next implement the C timer control/status register, reload/counter timing,
clear-on-read semantics, and timer IM2 interrupt scheduling. Add timer gate,
rollover, acknowledgement, and clock-ratio tests. Re-run the linked capture
and compare trace/LCD changes; then advance to the stock idle screen and a
firmware-handled panel button. The diagnostic frontend remains separate from
the eventual shared JUCE VST3/Standalone machine adapter.


## M1b previous checkpoint: timer-driven execution

Implemented both Z180 programmable reload timers with shared divide-by-20
clock phase, 16-bit counters/reloads, read-only interrupt flags, enable gates,
low/high read latching, and TCR-then-counter acknowledgement. Pending PRT0,
PRT1 and ASCI1 interrupt priority is resolved at instruction boundaries.
The original firmware handles its own timer interrupt at `0x4B11`.

The linked boot now reaches the full six-second diagnostic budget with no
unmapped-access stop. It exchanges 222 bytes A/B → C and 166 C → A/B, and
handles and acknowledges 625 timer-0 interrupts. Both native and browser
monitors expose timer counts, and the trace marks the first original timer
handler entry. The startup banner remains; M1b is still incomplete.

| Timer acceptance | Verification |
| --- | --- |
| Reset and register behavior | Both channels reset to FFFF; reserved ports rejected; counter writes require counting disabled; interrupt flags cannot be set by software. |
| Clocking and rollover | 19/20-cycle boundary, zero dwell before reload, reload-zero periodic behavior, frozen counters when disabled, and bulk/single-cycle advancement equivalence. |
| Reads and acknowledgement | Latched high byte across low-byte rollover; TCR followed by low or high counter read clears only the selected channel's flag. |
| Interrupt routing | PRT0 precedes PRT1 and ASCI1; synthetic CPU dispatch verifies IM2 vectors and serial delivery after timer acknowledgement. |
| Original firmware integration | Six-second deterministic linked boot; all 625 accepted timer interrupts acknowledged; old reset, startup, retained-RAM, glyph and no-disk tests retained. |

The timer model is instruction-boundary accurate with respect to the CPU's
reported cycles. Bus-cycle phase, DMA wait/request timing, the physical
A18/TOUT output and UART baud/overrun behavior remain outside this checkpoint.
Scoped LLVM coverage for the new timer model is 100% of lines, regions,
functions and branches. This does not measure whole-emulator coverage or
hardware fidelity. Detailed firmware addresses and the reverse mapping procedure are in
[boot-timer-mapping.md](boot-timer-mapping.md).

Next trace the startup serial-message decoder and readiness flags on both
boards to determine which remaining interrupt/input dependency prevents
normal idle-screen selection. Capture the firmware branch and its data inputs
before implementing additional hardware. Then verify stock idle LCD and one
firmware-handled panel button. Reuse the existing machine/backend boundaries
when moving into the planned JUCE VST3 and Standalone targets.


## M1b previous checkpoint: CSI/O panel/LCD interrupt and display hold

Added the internally clocked CSI/O receive path that C 1.11 arms with
CNTR `0x64`. A byte completes after 8 × 320 C-clock cycles; RE clears, EF
sets, and EIE gates an IM2 interrupt at IL + `0x0C`. The original handler
at `0x0995` reads TRDR, polls LCD DMA completion, scans one panel bank every
six handler visits, and re-arms reception. PRT0/1 precede CSI/O, which precedes
ASCI1. No firmware bytes or CPU instruction decoders were changed.

The six-second linked capture now records 6,314 CSI/O completions, interrupts
and acknowledgements, 623 timer interrupts, and 222 / 165 inter-board bytes.
All counts and the trace repeat identically across fresh runs. The native
and browser harnesses now expose CSI/O IRQ and LCD DMA counts as well as
timer counts. The normal LCD remains the startup banner and LCD DMA remains
64 glyph bytes during natural boot.

The startup handshake reply reaches `0x027C` and clears `0x885C`. Later
initialization at `0x036B` calls `0x0CCC`, setting display-mode bits 1 and 3
at `0x88FE`. The linked capture ends with `0x88FE = 0x0A`. Renderer code at
`0x0AD8` takes its bit-3 hold branch and does not queue a normal refresh.
This narrows the remaining task to the firmware transition releasing that
hold; its cause is not yet established.

| Acceptance | Verification |
| --- | --- |
| Clocked receive semantics | All seven internal rates, exact byte boundary, RE/EF, EIE mask, TRDR acknowledgement, rearm, cancel, unsupported-mode rejection and chunking tests. |
| IRQ integration | Synthetic CPU test dispatches IL + `0x0C`, preserves pending ASCI1 after acknowledgement; original ROM enters `0x0995` in linked boot. |
| LCD service viability | After independent boot assertions, seed a 32-byte test buffer and call the original queue/service helpers. Both rows match the fixture, all 32 DMA bytes transfer, CSI/O runs, and the driver returns idle. This is a distinct diagnostic, not stock idle-screen acceptance. |
| Existing checkpoints | Preserve strict reset, cold/retained-RAM, glyph upload, timer and no-disk assertions. Independent startup leaves CSI/O unclocked until those banner checks finish. |
| Reviewable results | Capture reports IRQs, DMA byte count and actual display-hold bit; normal boot never injects the seeded test strings. |

The new CSI/O model has 100% measured LLVM line, region, function and
branch coverage (23 executable lines, 31 regions, 4 functions, 22 branches).
This is scoped device-model coverage, not whole-emulator coverage.

The CSI/O implementation supplies a high receive level because this firmware
handler discards TRDR; actual peripheral wiring, sampled pins, transmit and
external-clock modes remain unimplemented. Unsupported active modes fail
explicitly. Timing is at CPU instruction boundaries; DMA remains atomic.

Next identify the original command or input path that clears `0x88FE.bit3`.
Trace its producer, decoder and readiness flags, implement the evidenced
missing hardware if required, and verify a normal idle screen followed by
one panel-button action. M1b remains open.


## M1b previous checkpoint: original firmware reaches Part1 display

Root cause found: the imported 8097BH peripheral model did not schedule
Timer 1 overflow interrupts. ROM vector `0x2000` points to `0x1F84`, which
decrements the LCD-enable countdown in register `0xAE` and sets `0xB6.bit7`
at zero. Bank-3 code `0x82EF` then transmits the queued display payload.
The C board decodes it and releases the hold through its original display
routines. No opcode implementations, firmware bytes or boot display flags
were patched.

The core now schedules Timer 1 overflow every 24 × 65536 oscillator clocks,
sets IOS1.5, raises the level-0 request when IOC1.2 enables it, and resets
Timer 1 phase relative to CPU reset. The D-10-family Port 0 reference model
also supplies battery-OK and sample-clock levels; D-20 physical input and ADC
fidelity still need validation. All local changes to the imported peripheral
source are recorded in its notice; generated CPU decoders remain unchanged.

Natural six-second boot reaches `Part1      CH 01` / `I-A11:AcouPiano1` at
about 3.45 s. Totals: 45 A/B timer overflows, 40 original timer-handler entries,
623 C timer IRQs, 6,314 CSI/O IRQs, 302 / 165 serial bytes and 320 LCD DMA
bytes. Repeated cold runs produce identical JSON traces. The linked runner
requires the final Part1 display and a released display hold before reporting
success. The harness shows A/B timer counts and a successful boot status.

| Acceptance | Current evidence |
| --- | --- |
| Timer 1 edge, masking and status | Synthetic 8097BH program tests the rollover boundary, real vector dispatch, IOC1 and CPU mask gates, IOS1 read-clear and repeated overflow. |
| Reset and integration | Tests reset at a nonzero global CPU time, batch/step equivalence and per-instance isolation. Cold/retained-RAM and seeded LCD checks still pass. |
| Natural normal-display checkpoint | Original reset vectors reach the expected Part1/AcouPiano1 screen; no injected text or flag clear. |
| All CPU instructions retained | Only peripheral timer state/scheduling changes; generated decoder/opcode files unchanged. |
| Full M1b panel acceptance | Still open: one physical panel input must change the display through original firmware. |

The fresh-RAM capture briefly shows `Check` / `Internal Battery` before
settling on Part1. Treat this as an observed unresolved cold-boot/input issue,
not a fully accurate battery simulation. Coupled warm boot and persistent
storage remain to test. Instruction-boundary timing, atomic DMA and provisional
UART pacing still limit hardware fidelity. Detailed addresses, manufacturer
references and the reverse mapping process are in
[boot-timer1-mapping.md](boot-timer1-mapping.md).

Next map one front-panel button from the service schematic and scanner table,
add a timed press/release to the diagnostic, and verify original firmware
changes the LCD. Then validate coupled warm boot with retained RAM and the
battery-message cause before closing M1b and starting the shared JUCE adapter.


## M1b functional acceptance passed: panel input, warm boot and battery ADC

Implemented the five-row/eight-column active-low switch matrix at C port
`0xC0`. The schematic and original ROM scanner establish SW13 Multi/Perf at
SWS3/SWD5 (select `0xF7`, read `0xDF` when held alone). The diagnostic holds it
for 120 ms at t=4 s, after checking that the normal Part1 page is present.
Original scanning and inter-board commands select the Performance display:
`I-A11 SPLIT C4  ` / `<Initial Patch> `. Press and release are traced.

The battery-warning investigation is resolved. Fixed A/B `0x416B` checks the
filtered ACH4 high byte at `0xF50E` against `0x70`. The main-board schematic
connects BATT through IC4b to ACH4; the imported core had zero for every ADC
sample. An optional ten-bit ADC callback restores input sampling without
changing opcode decoding, result layout or conversion completion scheduling.
A nominal 3 V battery with 5 V reference produces sample 614/high byte 153;
a 2 V fixture produces 409/high byte 102. Healthy cold and warm boots have no
warning requests; the low-battery fixture still invokes the original warning.
The normal cold display now appears by about 2.14 s.

A full coupled cold boot now supplies a battery-RAM snapshot to a second
coupled reset. The warm boot must skip factory initialization, preserve the
first 246-byte tone record and reach Part1 without a battery warning. File
and DAW state serialization remain M2a. The diagnostic does not claim that
stopped captures continue running between button clicks.

| M1b acceptance | Evidence |
| --- | --- |
| Both original reset vectors reach normal display | Healthy cold and warm captures reach Part1/AcouPiano1 without patched display text or flags. |
| One panel button changes the display | Original SW13 scan changes Multi to Performance at about 4.08 s; capture includes press and release. |
| Repeatable interleaving | Fresh diagnostic runs compare identical JSON event/state sequences. |
| Warm retention | Coupled second boot reports zero factory initializations and preserves the retained tone record. |
| Battery behavior | Healthy ADC suppresses warnings; low ADC retains the original warning and still reaches normal display. |
| Unit checks | All 40 electrical matrix positions, active-low selection and release, ADC eight-channel metadata/alignment, busy/completion IRQ, saturation, reset and instance isolation. Existing CPU/timer/LCD/disk checks retained. |

The native monitor adds **Test Multi/Perf** and **Warm Boot** beside Boot / Reset
and Replay LCD. These run bounded repeatable diagnostics. The matrix has
100% LLVM line/region/function/branch coverage; no whole-emulator 100% claim
is made. Detailed schematic and firmware mapping is in
[panel-and-battery-mapping.md](panel-and-battery-mapping.md).

**Next: M2a shared machine adapter and JUCE integration.** Extract the current
board/device ownership and scheduler into a reusable machine API, retain the
headless acceptance probes, then wire a Di-111-derived JUCE Standalone/VST3
target. First acceptance remains Bitwig scanning/opening two isolated plugin
instances and restoring versioned RAM state. Audio rendering is M2b. Keep
UART baud/overrun, DMA request timing, other analogue inputs, additional panel
controls and physical D-20 comparisons tracked as fidelity work.


## Harness correction: repeated mode presses on one machine

The earlier Test Multi/Perf button replayed a fresh boot and one press each
time. The harness now keeps its backend alive and sends panel commands into
the retained CPU/RAM/device state. It pauses at a ready boundary between
commands, then advances two emulated seconds per 120 ms press/release.
Only Boot / Reset and Warm Boot restart it. Replay uses captured states and
cannot send a panel input until it finishes.

A true return-mode test also exposed the unmodeled ASCI0 MIDI OUT transmitter.
The C firmware queues output during the mode transition and waits for its
ring to drain at `0x4320`; without transmit completion/IRQ it can stop
processing subsequent panel commands. ASCI0 now clears/reasserts TDRE,
completes bytes at provisional MIDI pacing and requests IM2 offset `0x0E`,
prior to ASCI1. An internal sink counts completed bytes; no external MIDI
port is opened.

`tools.live_controls_test` now requires Multi → Perf → Multi → Perf on a
single backend instance from both cold and retained-RAM warm starts. It
checks exact LCD rows, clocks 6/8/10/12 s, stable factory-init count, one
original reset event, MIDI output progress and clean quit. Unit checks cover
ASCI0 completion, TDRE, vector/priority/masking and complete ready snapshots.
The old one-shot panel fixture remains useful but no longer drives the GUI.
The shared machine extraction is completed below; JUCE integration remains next.


## M2a first step passed: shared machine core

Extracted the CPU/bus/device ownership and deterministic coupled scheduler
from the CLI into a reusable C++17 machine implementation. `src/machine.h`
provides per-instance firmware ownership, absolute-tick execution, cold and
retained-battery-RAM resets, panel switch input, copied LCD/status snapshots
and sticky fault reporting. The existing harness/probe uses the same extracted
scheduler with its detailed diagnostic callbacks; stdin, JSON output and
firmware acceptance assertions remain in the probe. Both CPU instruction
sets and generated decoders remain unchanged.

| Machine-core acceptance | Evidence |
| --- | --- |
| Independent ownership | Synthetic tests modify the caller's ROM buffers after construction; machines keep executing their own copies. A second real-ROM instance retains its Multi display while the first changes modes. |
| Deterministic scheduling | Synthetic irregular tick chunks and real-ROM 250,000-tick chunks match a single absolute run target, including CPU step totals, final master time and real-ROM battery RAM. |
| Reset and persistence | Actual cold/warm/cold resets initialize once/zero times/once; warm reset preserves the initialized tone and the Performance mode selected before reset. This is battery retention, not full DAW state serialization. |
| Input and failure behavior | Invalid matrix coordinates are rejected; unsupported I/O becomes a sticky fault, stops further execution and clears on reset. |
| Existing visual progress | Native harness builds; original cold/warm startup checks and repeated Multi/Perf control regression remain available against the shared scheduler. |

Run `make test` without proprietary files. Run `make machine-probe` with the
usual private firmware/wave directories for the new public-API acceptance
fixture. See [machine-api.md](machine-api.md) for ownership, tick boundaries,
fault semantics and current integration limits. The API is single-threaded;
reset and diagnostic queues can allocate and are not audio-callback safe.

**Next M2a step:** add the Di-111-derived JUCE Standalone/VST3 build shell
using the shared machine, external ROM loading and a basic LCD/control editor.
Then implement sample-clock conversion, bounded cross-thread/event transport
and a versioned state format. Acceptance remains two isolated instances
scanned/opened in Bitwig with successful save/reload. No JUCE binary, audio,
external MIDI/SysEx or virtual disk transfers are claimed at this checkpoint.

## M2a next checkpoint: host worker passed; JUCE shell sources added

Added a bounded command/copy-snapshot adapter (`HostSession`) with one machine
owner thread per processor instance. Real-ROM tests pass two simultaneous
sessions, three consecutive mode toggles without reset, retained Performance
mode across warm reset and fresh Multi mode after cold reset. Synthetic
worker tests cover missing ROMs, faults, command order, copied snapshots and
isolation; these now run under `make test`. CPU decoders are unchanged.

Added a CMake build for the shared core and an optional JUCE Standalone/VST3
target, adapting Di-111's target/lifecycle pattern with a separate D-20 identity.
The basic editor loads hash-checked external A/B/C/preset ROMs, displays LCD
rows and queues boot/reset/panel controls. The worker preserves the existing
bounded diagnostic timing; the audio callback only clears audio and MIDI.
State currently has a shell marker only. Full glyph rendering, versioned RAM
state, host sample-clock scheduling and MIDI/audio integration remain open.

**Build limitation:** CMake and JUCE are not installed, and shell downloads
fail at DNS resolution. The worker is compiled/tested through Make, but the
CMake/JUCE sources are uncompiled. No new app/plugin binary, Bitwig scan or
host save/reload acceptance is claimed. The existing native harness remains
available. See [JUCE shell build and contract](juce-shell.md).

**Next:** obtain build dependencies, compile both formats and exercise
Standalone plus two Bitwig instances. Fix integration issues, then implement
and test versioned state restoration. M2a remains in progress.

## M2a first JUCE binaries passed

CMake and the user's JUCE 8.0.15 checkout are now available. The shared
CMake build produces macOS Apple Silicon Standalone and VST3 binaries with
the D-20 identity. Both bundles pass strict signature verification; a local
post-build ad-hoc signature seals the Standalone app after resources are
assembled. Fixed editor member shadowing, deprecated JUCE APIs and UTF-8
literal display artifacts found in the first offscreen render.

Added `D20ShellTest` against the actual compiled processor and ROM loader.
CTest passes machine, worker and JUCE shell fixtures. Real-ROM integration
passes exact A/B assembly hash, two processor instances, original firmware
boot, three persistent mode presses, editor close/reopen without a machine
reset, and warm reset preserving Performance mode without factory init.
The shell's audio callback stays silent at three sample rates/four block
sizes and does not advance the paused machine. Missing/wrong-hash ROMs are
rejected; editor creation/painting/destruction and shell-marker handling pass.
An offscreen image shows the real editor with Part1 / AcouPiano1.

This completes the first compiled shell checkpoint, not all of M2a. The
VST3 manifest is generated and the local bundle signatures verify; Bitwig
scanning/opening and interactive GUI behavior still require host validation.
The shell state marker does not preserve RAM or paths. Audio, external
MIDI/SysEx, full glyph/panel rendering and disk transfers remain unfinished.
Next validate both instances in Bitwig and implement versioned session
restoration. Build/test commands and output locations: [juce-shell.md](juce-shell.md).


## Logic Pro compatibility target

Added AU to the shared JUCE target on macOS so Logic Pro can load the D-20
shell; VST3 and Standalone remain the primary cross-platform targets. AU uses
the same CPU/device/worker implementation and the distinct D-20 identity.
The user must copy the `.component` to their Components folder for Logic's
scan and Apple's `auval` discovery. Logic/AU runtime acceptance remains open
until the installed component is validated. See [Logic installation](juce-shell.md#logic-pro-audio-unit-installation).

## M2a persistence checkpoint (0.1.1)

I verified that the AU opens in Logic and the original firmware boots to
Part1/AcouPiano1. Implemented versioned host session state for ROM folder
references and all 32 KiB of battery RAM, including retained tones and mode.
The worker loads/hash-checks ROMs and boots original firmware with imported
RAM. State callbacks use immutable ready snapshots; audio remains silent.
Pending restores survive immediate re-save. Missing ROMs preserve RAM and
can be relinked; invalid/unsupported/corrupt state leaves working data intact.
The editor retains folder references across reopening and notifies the host
when a user command completes. No ROMs or in-flight CPU/media state are saved.

Core/worker and JUCE tests cover imports, serialization, corruption rejection,
worker I/O ownership, two independently restored modes, edited tone retention,
missing-ROM preservation and recovery. All three formats use the same codec.
See [state format, limits and Logic acceptance](session-persistence.md).
I verified that the updated AU restores Performance mode in Logic after saving and reopening a project. This passes the single-instance
Logic persistence checkpoint. Two-instance Logic restoration and Bitwig
scanning/restoration remain host acceptance items. Next implement
sample-clock/event transport for audio and MIDI integration.

## M2a host clock/MIDI foundation and panel preview (0.1.2)

Added an integer host-sample clock and bounded lock-free audio-to-worker block
transport. The audio callback schedules short MIDI messages at their sample
offsets; the worker advances the same coupled machine. External MIDI enters
C-board ASCI0 through a paced byte queue with receive/status/interrupt handling.
Original firmware changes the selected tone in response to Program Change
and consumes note on/off, producing voice-register writes. Additional voice
registers are captured as latches; no audio renderer is connected yet.

I added the complete schematic panel with its button groups, LCD,
knobs, disk, bender and 61 keys. Only verified Multi/Perf is active/clickable;
unwired physical controls remain visible and disabled. Diagnostic utilities
stay outside the hardware depiction. Tests cover the button inventory and
actual two-way Mode click path. See [panel preview](front-panel-preview.md).

ROM-free tests cover rational clocks across rates/block sizes, queue limits,
concurrent ordering, stale-stream/reset rejection and ASCI receive behavior.
Real-ROM tests cover MIDI-driven LCD/tone changes and note-register writes.
The JUCE callback fixture verifies 400 ms at 48 kHz with event offsets, eight
consumed bytes and no overruns/lost blocks. Previous boot, repeated mode and
state-restoration checks remain in the suite. See [transport contract and
limits](host-midi-transport.md).

Audio is still silent; MIDI OUT/SysEx, stop/overflow note cleanup, renderer
buffering/latency and physical timing validation remain work before audible
acceptance. The next main step is the Di-111-derived voice/audio bridge and
safe renderer integration. Logic's existing Performance-mode project restore
is user-verified; the new panel/MIDI build needs in-host acceptance. Bitwig
scan/restore remains unverified.


## Front panel hardware finish (0.1.3)

I verified 0.1.2 and chose a more realistic
console. Reworked native painting with matte surface grain, physical button
wells/bevels, ribbed knobs, a recessed drive/LCD window, chassis edges/screws,
and sculpted keys/bender. Green lens indicators retain the connected-control
convention; unwired controls stay disabled. Panel layout and all 39 button
bindings remain unchanged. Existing JUCE/real-ROM tests and actual editor
render review cover the change. No CPU, MIDI or state behavior changes.
Audio rendering and host acceptance items remain as recorded above.


## First dry audio preview (0.1.5)

Connected original-firmware note/tone events to the pinned Di-111 Munt engine.
The PCM loader now validates all six private chip files. The renderer uses
an explicit D-20 wave-map profile and actual firmware tone snapshots, with
no D-110 control ROM or host-MIDI bypass. P1.2 clock edges and a bounded
LA32 dispatch/status-IRQ preview model let original firmware commit/reuse
voices; no opcode or work-RAM patch skips those waits.

Stereo output is timestamped through a worker-to-audio queue with reported
host latency, stream/generation isolation, silence on underrun/failure, and
explicit offline-mode completion waits. Resampling, note release, state
restoration and the existing panel stay on the same per-instance machine.
Only Multi/Perf remains clickable. This is experimental dry melodic audio:
rhythm, reverb, full patch/controller translation and hardware comparisons
remain pending. See [the audio contract and evidence](dry-audio-integration.md).

Validation: full `make test` and six CTest suites pass. Real-ROM processor
integration passes 48/44.1/96 kHz audio, explicit/zero-velocity release,
resampling, repeated notes, offline rendering, held-note stop/restart
isolation, state restoration and panel behavior. The offline two-note dry
render is finite and nonzero, with a zero final tail. All three 0.1.5 bundles
built, carry license notices, and pass strict signature verification. Logic
live playback/bounce and physical D-20 sound/timing comparisons remain
user/hardware acceptance checks.

## Panel control and LED integration checkpoint (0.1.6)

I tested 0.1.5 audio in Logic. The next increment connects 31
physical switch positions and the Value ADC, preserving the original edit,
Compare and protected Write paths. It also replaces capability-marker lamps
with C-board output capture, checks the original Panel Board schematic's
SLR55VC3F red and TLGS126 red/green assignments, and makes the Sequencer cap
blue. The schematic has no blue LED and does not put an LED on every switch.
See [the panel mapping and limitations](front-panel-preview.md).

Original-ROM checks cover Bank 2 / Number 3 (ElecOrgan3) versus Bank 1 /
Number 2 (AcouPiano2), different rendered audio, parameter navigation,
Value Down/Up, Compare, Value ADC endpoints, protected internal Tone Write,
retained written memory after warm boot, Multi/Performance red lamp changes
and the Partial 1 green output. Native tests cover LED scan retention,
red/green bit mapping and inactive outputs; synthetic host tests check that
live panel inputs leave the output generation and audio block stream intact.
The JUCE test invokes real Number and slider callbacks as well as Mode.

Release validation passed: the full Make test suite, all eight CTest suites,
the hash-checked original-ROM panel/audio/Write probe, and the JUCE real-ROM
editor/state/audio tests (44.1/48/96 kHz, stop/restart and no offline underruns).
The actual editor render was inspected. AU, VST3 and Standalone 0.1.6 bundles
and the replacement AU copy passed strict signature/version/license checks.
On 2026-11-13 the user reported that the 0.1.6 build works perfectly in
Logic. This records user acceptance of the build, without claiming separate
hardware-equivalence or exhaustive per-feature testing. Unsaved edit-buffer
restoration and card media remain outside this increment; written battery
RAM uses the existing state codec.


## Next increment selected after 0.1.6 review

Prioritize the firmware-to-renderer part/patch parameter bridge within M2b.
The selected 246-byte Tone reaches the renderer, but `LaRenderer` currently
emits only tone uploads and note on/off. Renderer defaults still supply
part/system behavior. Additional visible controls should follow verified
sound behavior rather than expose settings whose audio effect is missing.

First trace the original firmware's effective part level, pan, key shift and
fine tuning, in Multi Timbral and Performance modes. Establish addresses,
ranges and update timing from firmware traces, with service/manual evidence;
keep uncertain interpretations labeled. Translate confirmed effective values
into the renderer without bypassing firmware MIDI handling or applying a
pitch/velocity transformation twice. Check Performance split/layer routing
and part isolation while doing this. Preserve existing voice reuse and
release behavior.

Acceptance for the increment:

- Changing a part's level, pan or pitch settings changes rendered audio in
  the expected direction and affects only the intended part.
- Settings and written tones restore through the existing project state,
  including two independently configured instances.
- Sustain, pitch bend and modulation have explicit firmware-to-audio probes;
  identify which already work and implement missing translation only where
  evidence supports it. Do not infer failure merely from the note-only
  renderer interface, since firmware may handle some behavior itself.
- Existing panel, LED, note release, stop/restart and offline audio tests pass.

Rhythm/drum translation follows this work, then reverb and broader panel
functions. Bidirectional SysEx and virtual disk/sequencer remain M3/M4.
No implementation of this next increment is included in this review.

## Firmware part/controller audio checkpoint (0.1.7)

Implemented the selected first part-parameter increment. Original firmware
work-RAM traces distinguish Timbre key shift/fine tune, patch level/pan,
normalised MIDI volume/expression, modulation, pedal and already range-scaled
bend. Immutable note snapshots and timestamped live part updates feed the
worker-owned renderer. No raw-host-MIDI synth bypass or firmware patch was
added. Split/Dual routing remains the original C/A/B firmware's decision.

The renderer now keeps patch level and MIDI volume separate. D-20 gain uses
Munt's logarithmic transfer table at the partial amplitude input so moving
volume to zero and back works throughout the envelope without retriggering.
This gain/timing model remains a preview, not hardware equivalence. Pan and
Timbre tuning still use note-start caches. Global master parameters, assign
modes, rhythm and reverb remain unfinished. See
[the map, evidence, reproduction and limits](part-parameter-bridge.md).

The expanded real-ROM probe passes frequency, energy, channel isolation,
protected Timbre Write/restore, split/layer, sustain and modulation checks.
The actual JUCE callback test passes live volume reduction and recovery on
an existing organ note, with no extra note-on or dropped audio. Release
validation passed: full Make tests, nine CTest suites, original-ROM part and
panel probes, plus actual JUCE state/audio/controller tests at 32/44.1/48/96
kHz. AU, VST3 and Standalone 0.1.7 bundles and the replacement AU copy passed
strict signature/version/license checks. The user has not yet tested 0.1.7
in Logic.

## Rhythm and uniform panel checkpoint (0.1.8)

After reviewing 0.1.7, I chose uniform button sizing for the next rhythm build. All 39 physical
caps are 50 x 24; Upper/Lower are centered between Value and Display. Rhythm
is the 32nd enabled switch. No unwired transport/keyboard control was enabled.

The original ninth-part voice path supplies rhythm setup key, assigned tone,
firmware synthesis key (including 0/1 hi-hats), velocity and per-key level/pan.
Preset, user-memory and edited tone sources use the firmware's selected
pointer. Munt's D-20 entry point uses persistent rhythm tone/cache storage,
activates drum-only rendering and preserves original hat releases without
MT-32 remapping. Part observation and stream clearing include rhythm.

Original-ROM checks pass kick/snare audio, hat choke, per-key level/pan,
user tones, protected C4 setup Write/restore, 64 drum hits with held melodic
notes, and release. The uniform layout render was reviewed. See
[rhythm evidence and limits](rhythm-audio.md). Host SysEx, sequencer controls,
physical keyboard selection, reverb and hardware timing comparisons remain
unfinished. Release validation passed: full Make tests, ten CTest suites,
original-ROM rhythm/part/panel probes, and actual JUCE state/audio/controller
checks including channel-10 drums and restart silence. AU, VST3 and
Standalone 0.1.8 bundles and the replacement AU copy passed strict
signature/version/license checks. The actual uniform-button editor render
was inspected. No Logic acceptance of 0.1.8 is claimed yet.

## Panel silkscreen and alignment checkpoint (0.1.9)

I checked channel-10 playback in 0.1.8 and verified the transport combinations against the original Roland D-20 and Owner's Manual Volume 1, pp. 23 and 28.
Stop + Start is Reset Start; Tempo + Start is Metronome. Added their paired
brackets/legends and tooltips, retaining disabled transport. Moved all physical
button legends centrally above blank caps. Upper/Lower align with upper
Value/Display, while the lower navigation row has enough room for labels.
Physical cap size, large LCD, control wiring, audio and persistence are unchanged.

After this presentation update, the selected next sound increment is reverb:
verify the D-20 reverb program against the imported Di-111 BOSS path, trace
firmware type/time/level and tone/rhythm send switches, then validate dry/wet
routing, tails and written-state restoration. Do not enable an unverified
MT-32 substitute as a D-20 hardware-matching effect. Sequencer/disk and full
host SysEx remain later milestones. Release validation passed: the actual
editor render was inspected, all ten CTest suites and the JUCE real-ROM
state/panel/audio checks passed, and AU/VST3/Standalone 0.1.9 bundles plus
the replacement AU copy passed strict signature/version/license checks.
No Logic acceptance of 0.1.9 is claimed yet.

## Close-up panel reference correction (0.1.10)

I compared the editor with the original Roland D-20 front panel. Corrected function
legends and printed red/blue ink, restored Rhythm/Bank and Synth/Number row
alignment, boxed lower digits, partial markers/rules, TRACK/RHYTHM secondary
legends and the section bracket. Kept uniform caps, centered above-cap
legends, navigation alignment and the oversized LCD. See the panel notes for
the intentional software layout adaptations. This is a presentation-only
increment. Reverb remains the next sound milestone. Release validation passed: the
actual editor image was inspected, all ten CTest suites and the JUCE real-ROM
state/panel/audio checks passed, and AU/VST3/Standalone 0.1.10 bundles plus
the replacement AU copy passed strict signature/version/license checks.
No Logic acceptance of 0.1.10 is claimed yet.

## Left-side panel spacing checkpoint (0.1.11)

Matched the latest left-panel close-up: transport beneath sliders; paired
transport combination brackets; Value/Display names and arrows between
their button pairs; Lower/Upper names below with cursor arrows above. This
explicitly supersedes the earlier above-cap convention for six navigation
controls. Kept uniform caps, enlarged LCD and the right-side panel layout.
Presentation only; reverb remains the next sound milestone.

Validation passed: inspected the actual editor render, all ten CTest suites
and the real-ROM JUCE state/panel/audio checks passed, and AU/VST3/Standalone
0.1.11 bundles plus the replacement AU copy passed strict signature, version
and license checks. No Logic acceptance of 0.1.11 is claimed yet.

## LCD clearance checkpoint (0.1.12)

Matched horizontal cursor arrow dimensions to the vertical arrows. Trimmed
the LCD surround while retaining its face and text, moved the complete right
control group 12 pixels right, and aligned the Key Transpose lamp with its
label and bracket top. Presentation only; no wiring/audio/state changes.

Inspected the actual plugin render for clearance and alignment. All ten CTest
suites and real-ROM JUCE state/panel/audio checks passed. AU/VST3/Standalone
0.1.12 bundles and the replacement AU copy passed strict signature, version
and license checks. No Logic acceptance of 0.1.12 is claimed yet. Reverb
remains the next sound milestone.

## Original-ROM reverb checkpoint (0.1.13)

User accepted the 0.1.12 layout. Connected original A/B firmware effective
reverb Type/Time/Level/OFF to the inherited BOSS interpreter, with melodic
timbre and per-key rhythm send switches. TUNE/FUNCTION is verified and wired
at panel row 0, column 2. Global settings and protected timbre Write retain
correct reverb values on warm restore. Worker-timed parameter events and
initial/restart snapshots preserve the existing audio ownership model.

Service Notes IC33 identifies a separate R15179879 / HN623257PZ20 program.
I located a 32 KB dump of the original Roland reverb ROM. The dump
matches known SHA-1/MD5 and its SHA-256 is now the production loader check.
The loader searches the selected preset folder then its sibling D10roms,
without changing external files. Missing optional ROM retains dry audio;
a corrupt named file is rejected. No MT-32 reverb fallback is enabled.

All 12 CTest suites, the Make regression suite, private-ROM reverb regressions
with synthetic and original programs, original-ROM impulse tests, and actual
JUCE state/panel/audio tests passed. Eight distinct original responses show
level-zero mute, increasing level energy, time response and wet tails.
Tone/drum dry-only routes match the original program's no-input baseline.
Host restart clears every program history and deactivates until another
voice; raw resets are silent and resampled silence has only a ~1e-34 floor.
Original-ROM JUCE playback at 44.1/96 kHz releases and restarts without
underruns. The actual editor render was inspected. See reverb-integration.md
for evidence, commands and precise validation limits.

Next acceptance is listening and project save/reopen in Logic, then physical
D-20 comparison of mix gain, decay timing, program changes and idle noise.
Sequencer/transport, disk support and full host SysEx remain later milestones.

AU, VST3 and Standalone 0.1.13, including current third-party notices and
the replacement AU copy, passed version/license and strict signature checks.
No original ROM data was copied into version control or bundled.

## Sequencer and rhythm transport checkpoint (0.1.14)

User accepted reverb in Logic on 0.1.13. Wired Sequencer, Stop, Start and
Tempo (37 active physical caps). Ctrl/Cmd-click latches a matrix hold for
original button combinations and releases on another click, editor close,
reload or editor reset. Mode clicks now share the live panel queue without
audio-generation resets. The original CPUs schedule all patterns and notes.

Fixed the C clock from the bring-up assumption of 4 MHz to the schematic's
10 MHz crystal / HD64180 divide-by-two = 5 MHz. Linked scheduling retains
a fractional 12:5 ratio against 12 MHz A/B. Original P-11 playback now measures
approximately 750.29/250.07/120.15 ms eighths at displayed 40/120/250 BPM.
The old 4 MHz assumption produced 312.5 ms eighths at displayed 120 BPM.

Traced and connected original metronome keys 22/23 with D0C0 sentinels
8000/8001, CB10 tone buffers D105/D1FB and level C9C7. Independent renderer
cache/temp records avoid overwriting drum keys and bypass rhythm-part gain.
Tests verify quarter timing, independent level and zero-level silence.

Original-ROM tests pass for preset and initialized P-88 user pattern audio,
Stop/resume/Reset Start, metronome, live mode changes, default song rhythm,
programmed P-11→P-48 rhythm chains and the manual's External REC workflow.
External recording replays two melodic MIDI channels plus channel-10 rhythm
Track 8, with note identity and gate preserved. Keyboard-based recording
and comprehensive rhythm editing remain separate validation.

Validation passed: all 12 CTest suites, the Make regression suite, the private
transport and original-ROM reverb/impulse regressions, and the actual JUCE
processor/editor suite. Host-driven pattern Start/Stop at 48/96 kHz produces
audio with no incoming MIDI, underruns, drops or generation reset. Actual
Ctrl/Cmd mouse gestures and release cleanup pass. The real editor render
was inspected. AU/VST3/Standalone 0.1.14 and the replacement AU copy passed
strict signature/version/license checks with current third-party notices.

The shared firmware map is reconciled with this pass's dynamic evidence
and the prior reverb checkpoint, preserving earlier static-analysis questions.
See sequencer-transport.md for references, operating instructions and limits.
Song recordings remain temporary because current host state excludes C-board
sequencer RAM. Next: Logic acceptance, then disk loading/saving for native
SONG/ALL/RHYTHM material; full host SysEx and automatic DAW sync remain later.

## Master controls and MIDI menu checkpoint (0.1.15)

Completed the panel gaps selected before disk work: Master Tune consumes the
firmware's signed D100 pitch offset; the Volume pot controls dry/wet master
output and is saved with project state; MIDI opens the original settings menu.
Original-ROM tests cover both modes' receive channels, rhythm reassignment and
Performance bend/volume receive filters. External MIDI/SysEx transmit and dump
workflows remain unfinished; DATA TRANSFER remains disabled. See
master-controls-midi.md for ROM addresses, tests, original manual references
and fidelity limits. No song/disk persistence is added at this checkpoint.

Validation passed: all 13 CTest suites, Make/device/Python checks, the new
private-ROM master/MIDI regression, prior transport and original BOSS reverb
regressions, and the actual JUCE processor/editor integration suite. AU, VST3
and Standalone 0.1.15 passed strict signature and license/version checks. The
shared firmware map includes the dynamic tuning calculation and MIDI results;
physical calibration and Logic acceptance remain pending for this version.

## Voice allocation and release checkpoint (0.1.16)

Prioritized ROM Play listening fidelity before file/disk support. Instrumented
original dispatch versus actual Munt allocations: eight matched excerpts
requested 1,327 starts, but 0.1.15 allocated only 1,243. Connected effective
C005 assignment modes and C998..C9A0 reserves, retained busy-ramp starts for
bounded retries, and mapped releases to firmware contexts rather than keys.
A sustain regression distinguished valid-key reuse from invalid-key clearing.
All 1,327 starts now allocate in those excerpts, without expanding the
32-partial pool; maximum measured native wait is 8.75 ms. Same-key releases,
pedal behavior, muted contexts, old controllers, reverb and sequencer remain
covered. Actual JUCE demos at 48/96 kHz have no expired starts or underruns.

Fourteen CTest suites, Make/device/Python checks, native original-ROM tests and
the actual processor/editor suite pass. See voice-allocation-fidelity.md for
reproduction and limits. Full physical partial-slot/IRQ equivalence and
complete-song listening comparisons remain unverified. Disk/SysEx milestones
are unchanged; this is not a full LA32 chip-model replacement.

## Natural voice-completion checkpoint (0.1.17)

Mergatroid exposed a remaining integration error: an ended renderer voice
left firmware hardware slots busy until forced recycling. Return generation-
checked Poly completions via original 0400/EXTINT processing at the firmware
idle boundary; do not patch RAM. Interleave host CPU/render work at <=1 ms
and coalesce output packets to preserve the supported block/rate limits.

First-25-second Mergatroid gates shorter than 10 ms fell from 57 to 5 on
Clavitroid; the piano's median gate rose from 6.3 to 368.8 ms. All 526 starts
are accounted for. A 90-second capture starts 1,716 / 1,716 notes, with no
expired/pending requests and <=32 partials. All eight demo excerpts account
for 1,334 / 1,334 starts. Actual JUCE demos 2/3/7 pass at 48/96 kHz without
underruns; the new 8 kHz/8,192-frame packet test passes. Original sustain
with completion feedback, controllers, master/MIDI, sequencer, BOSS reverb,
Make/device/Python and fourteen CTest suites pass.

This handles whole-context completion. Per-physical-partial ramps, legacy
forced-recycle acknowledgements, analogue calibration and hardware waveform
equivalence remain fidelity work. Objective comparisons against two published
hardware recordings support further investigation, not exact equivalence.
See voice-allocation-fidelity.md. Disk, persistence and SysEx work is unchanged.


## SysEx and external MIDI checkpoint (0.1.18)

User selected bidirectional SysEx before virtual floppy support. Original C
ASCI0 completion now emits bytes at 1,600 cycles / 5 MHz; complete host SysEx
is received and firmware MIDI OUT returned with latency/generation handling.
All 39 panel caps are active, including DATA TRANSFER. Optional direct SysEx
input/output selectors and one-way .syx import/capture/save are available.

Original All dump has 166 valid frames and round-trips a changed stored tone
byte-for-byte through the confirmed loader. Sound/Rhythm dumps have 87/78
frames. Original bidirectional handshake All completes with 168 frames/replies
and EOD/ACK. RQ1/DT1, checksums, unit changes and original bulk protection
confirmation pass. File replay needs packet spacing: 120 ms avoids the original
MIDI Buffer Full error. Direct DT1 stored writes are accepted outside the bulk
protection dialog, matching observed firmware behavior.

Fifteen CTest suites, Make/device/Python and actual processor/editor regressions
pass, including 48/96 kHz two-instance SysEx and large-file import and the
8 kHz/8,192-frame delayed MIDI case. CoreMIDI loopback is explicitly skipped
when the execution environment reports no server connection (-10833); direct
ports, actual Logic/Bitwig routes and physical-D-20 transfers still require
acceptance. Lost ACK/error/disconnect fidelity remains open. An unanswered
WSD leaves the original Waiting screen after 15 seconds; no invented timeout
or payload is added. See sysex-midi.md for operation and remaining limits.

Virtual disk support remains next after this acceptance. SysEx Rhythm includes
patterns/track/setup, but SysEx All does not include melodic sequencer songs.
Disk SONG persistence and automatic host synchronization remain unfinished.

## Virtual disk contract and initial safety correction

User selected FluxEngine-compatible D-20 `.img` as the external format, with
[FluxEngine](https://github.com/davidgiven/fluxengine) installed separately and used only for creation/external file
operations. Provide a configurable CLI location, dependency-gated operations,
Create/Insert/Eject/Refresh/Save As, an external image library, accessible native
file views, and embedded project disk snapshots. User clarified that no default
or fallback disk is needed: empty/ejected drives must preserve the original
firmware absent-media response and remain responsive. Virtual disks first;
physical/SCP later; MIDI-file SysEx conversion stays parked.

The installed CLI successfully formats/lists an empty 239,616-byte image and
round-trips a native Sound file byte-for-byte through putfile/getfile. A separate
native menu regression reproduced the apparent no-disk hang as an unmapped Z180
BBR read (39 at PC 5FDB), before the actual disk check. MMU readback is corrected;
all four disk menu branches now remain responsive with native absent-media
errors and Exit recovery. Fifteen CTest suites also pass. See virtual-floppy-plan.md
for verified evidence and the unimplemented controller/UI/snapshot boundaries.

## Virtual floppy and concurrent-instance checkpoint (0.1.19)

The virtual floppy controller and host workflow are implemented: configurable
separate FluxEngine CLI, Create/Insert/Eject/Refresh/Save Floppy As, native-file
get/put and a companion native-file folder. External edits use explicit Refresh;
conflicting image/folder changes are retained. No dummy/default floppy is
inserted. Firmware LCD strings remain original; all new host wording is floppy.

The original C firmware reads GCR headers/data and completes native Sound Load,
All Save, Delete and Format through the controller. It retains memory-protect
and media write-protect behavior. Empty RDR1 latch reads and RAM DMA mode 00 are
implemented where the complete native workflows require them. FluxEngine can
list/extract the saved native All file; pre-existing Sound data stays exact.
DAW state embeds the mounted image and restores it without writing the external
source. Explicit Save As publishes a new linked copy. See virtual-floppy-plan.md.

A shared sound-engine ROM-table sentinel was a first-use initialization race;
std::call_once now publishes the complete tables. Rhythm cache storage is
initialized, including its metronome flag. Host queue exhaustion resynchronizes
transport and silences stale voices while retaining loaded sound RAM, avoiding
a required cold boot. Eight first-use processors and eight simultaneous restored
track duplicates are covered, including a real stored-tone SysEx write/query,
concurrent playback and isolated later edits. Shared external floppy saves use
OS locks and hash validation; only one competing writer succeeds.

Original-firmware channel-10 tests cover positive/negative/centre pitch bend
with changed rendered output, CC7 volume, CC11 expression, CC1 modulation,
CC64 hold and CC121 reset. The firmware's small centre quantization is retained.
A stock-tone pitch-bend failure was not reproduced; the user's specific historic
sequence, receive settings and tone bender switches still need Logic acceptance.
This is not a claim that every possible hardware/DAW concurrency case is proven.

Duplication boundary: sound battery RAM is preserved automatically. Volatile
C-board user patterns/rhythm tracks/songs need native All/Song floppy Save/Load;
they are not direct CPU/sequencer snapshots in this release.

## Management dialogs and ROM-load resilience (0.1.20)

Replace the management toolbar with Config/SysEx/Floppy entry points and a
compact floppy status. Editor-owned JUCE modal pages contain all previous
controls and diagnostics; the physical front panel/LCD retain their dimensions.
Pages use asynchronous modal state, permit another editor's events, and close
with Close/Escape or editor destruction. No nested blocking event loop or
native OS settings sheet is used. Windows-specific FluxEngine discovery accepts
fluxengine.exe and normal Windows locations; actual Windows validation remains.

The user's intermittent Logic/file-picker hang is not reproduced or attributed.
ROM selection now avoids UI-thread folder probes and uses a non-native async
browser. A module-wide picker guard prevents overlapping/replaced choosers,
with callback-safe deferred cleanup. Folder relink is transactional: validate,
construct and boot a replacement before changing the existing instance. A bad
folder/checksum/exception leaves working sound RAM, mounted floppy and saved
paths intact. Project Restore continues to preserve requested state with missing
ROMs. Reader waits have cancellation, a ten-second bound, and at most four
outstanding readers. Late results cannot apply after cancel/retry; OS reads are
not forcibly killed. Module retention protects outstanding readers on unload.

Seventeen CTest suites and Make tests pass. ROM tests cover timeout/cancel,
exceptions, shutdown and stale results. UI checks cover grouping, bounds,
Escape/editor cleanup and another instance remaining usable. Actual processor
checks cover failed live folder selection/retry plus existing eight-instance,
SysEx, floppy and audio regressions. AU binary loading/module retention and
Mac AU/VST3/Standalone builds pass. These checks do not prove the intermittent
Logic hang fixed. See interface-and-rom-loading.md for local acceptance steps.

## Accepted milestones and current path — user update, 2026-11-14

| Item | Status |
| --- | --- |
| Logic acceptance: ROM browsing, project reopen and duplication | **Done — user accepted.** Continue regression validation; reopen if a concrete issue returns. |
| Fidelity/controller validation, including rhythm controllers | **Done — user accepted for this stage.** Continue regression checks; this is not a new claim of measured bit-exact hardware equivalence. |
| Panel cleanup, red floppy activity LED, shared ROM locations | 0.1.21 implementation; verification below. |
| Song, user-pattern and rhythm-chain persistence round trips | **Next.** Verify native All/Song save/reload and subsequent DAW restoration workflow. |
| Physical floppy / FluxEngine hardware and SCP exchange | **After persistence checks.** Preserve native firmware operations and use external CLI for physical exchange. |
| Standard MIDI file to .syx conversion | I deferred this conversion. |
| D20Tools in a new Tools drop-down | **0.1.22 implementation.** Reports and BETA Song/pattern MIDI export from files, mounted floppy and owner-thread current-instance snapshots; automated validation below. In-DAW acceptance deferred by user. See [Tools](tools.md). |

## Cleanup and shared ROM-location defaults (0.1.21)

Remove only the vertical stroke from the Key Transpose legend. The floppy-drive
indicator is now red and follows original controller motor/busy state plus host
floppy operations. Completed short host operations hold the LED briefly so they
remain visible; merely discovering/probing FluxEngine does not light it.

Verified ROM locations are remembered per user/computer in a small atomic XML
configuration under the platform application-data directory. AU/VST3/Standalone
use the same location pair. New instances read defaults asynchronously through
the existing bounded reader path, validate all ROM hashes and initialize their
own CPUs/RAM/renderer. They do not share sound RAM, MIDI routes or floppy media.
Explicit host project Restore supersedes default startup and retains its own
paths and saved RAM. A valid restored project can seed a missing configuration;
it never overwrites an existing default choice. A validated explicit folder
selection updates defaults for future instances without changing running ones.
Invalid selections leave defaults intact. Settings write errors are non-fatal
and appear in Config. Test preferences are isolated from real user settings.

0.1.21 verification: seventeen CTest suites and Make/device/Python checks pass.
Actual processor checks cover automatic defaults, explicit project precedence,
retained independent RAM, non-invasive default changes, missing-default seeding,
bad-config recovery and non-fatal settings write failure. Existing eight-instance,
SysEx, audio and floppy integration checks also pass. Panel inspection confirms
the revised legend. AU, VST3 and Standalone packages were prepared for further testing.

## External MIDI output regression — 2026-11-14

Added firmware-backed tests for automatic Patch Dump and Timbre Dump OFF/ON/OFF,
including DT1 frame counts, addresses, lengths, checksums and program selection.
Original External REC records two independent melodic tracks; replay verifies
that Number-button muting routes each track to MIDI OUT while suppressing its
internal voice, and unmuting restores local playback. Note channels, velocities,
counts, release gates and settled Stop are checked. Actual processor runs at
48/96 kHz match firmware UART payloads and short-message order, with valid host
sample offsets and no lost MIDI, overruns, underruns or generation resets.
The direct SysEx callback matches host SysEx exactly and excludes channel notes.
This is test/documentation work; no plug-in behavior or release version changes.
Physical ports and host-wrapper routing retain separate acceptance requirements.
See [external MIDI output tests](external-midi-output-tests.md) for reproduction.

## Tools implementation (0.1.22)

Implement items 1–4: Tools drop-down and asynchronous dialogs; shared native
C++ inspection/reports; Type-1 Song/All and pattern/chain MIDI export; immutable
owner-thread snapshots for the current instance. Mounted inputs are extracted
through FluxEngine from a private image copy. Python is not a runtime dependency
or the acceptance oracle: ROMs/instruction behavior decide correctness.
Firmware RQ1 validates retained sound memory and 246-byte temporary-tone layout.
Live External REC export is checked against original MIDI OUT notes/order/gates
and relative timing at 48/96 kHz. Use the C-board's B451 origin, not its changing
B4DB allocator tail. Unknown fields/routing remain explicit BETA limits rather
than guessed defaults. Reports include known raw/decoded fields and separate
retained/temporary/effective state. See [Tools operation and validation](tools.md).

I deferred the in-DAW checks. The existing persistence round-trip
acceptance and physical floppy milestones retain their separate status. Later
Tools slices remain search, conversion, D-110 export and selected-record loading.

0.1.22 verification: 18 public CTest suites pass; the owned-ROM MIDI/Tools test
is explicitly skipped in the public invocation and passes when run with the
verified private ROM folders. The full private actual-processor run also passes,
including eight-instance duplication, source retention, original controllers,
ROM demos, SysEx and mounted-Floppy Tools extraction/selection. User/factory
pattern exports match original playback, including the firmware velocity curve
through a separate MIDI receiver. Historic Song and All exports are readable
96-PPQ five-track SMFs. Make checks pass. AU/VST3/Standalone bundles build,
contain six license notices and pass strict ad-hoc signature verification.
CoreMIDI loopback remains explicitly skipped where its server is unavailable;
Logic/AU, other DAW/VST3 and Windows host acceptance remain deferred.

## Measured coverage and Tools error recovery (0.1.23)

Add an opt-in LLVM configuration and reproducible unit-only/combined reports.
Register the five existing timer/ADC/panel tests with CTest. Expand archival,
report, bounded-reader, cancellation, permission and export tests. Actual
firmware integration verifies live/background export of all 64 patterns using
the already-loaded owned ROM, with unchanged RAM/ticks/generation. Unexpected
Tools exceptions are caught and failed jobs retain a coherent previous result.

Public tests pass 23 suites, with the owned-ROM test explicitly skipped in the
public invocation and run separately with the private ROMs. The measured runtime
scope is 66.78% lines / 53.88% branches for public unit/component tests and 89.80%
lines / 76.18% branches including private integration. Tools parsing/reporting
has 100% lines / 93.55% branches in units; the snapshot adapter reaches 100% lines
and branches in the combined run. This is not full whole-project coverage,
ROM-instruction coverage, hardware equivalence or in-DAW acceptance. See
[test coverage](test-coverage.md) for scope, reproduction, diagnostics and gaps.

## Optimization and validation pass (0.1.24)

No new product features. Harden encoded-state allocation, bounded floppy/index
reads, early symlink rejection and CLI pipe draining/output/deadlines. Surface
external-save queue rejection. Recover healthy-Machine host timeline failures
without rebooting retained sounds. Remove repeated clock-only diagnostic copies,
duplicate Tools memory capture and successful-parser diagnostic/allocation work.
Move large firmware results off the machine-worker stack after Debug sanitizer
failures exposed excessive stack use. CPU instruction and synthesis rules stay
unchanged. Cross-reference current memory/function bindings and reconcile stale
historical capability/state/clock descriptions; see [the audit](validation-audit.md).

Public tests pass 23 suites with the owned-ROM suite separately supplied verified
inputs. ASan+UBSan pass 22 core suites plus the actual JUCE component suite;
leak checking is unsupported by this Mac runtime. Combined measured runtime
coverage is 90.05% lines / 76.27% branches; public-only is 67.33% / 54.20%.
The bounded-read/CLI helpers and Tools parser each have 100% executable-line
coverage, with remaining branches explicitly described in [coverage](test-coverage.md).
In-DAW and physical acceptance remain separate; existing native musical-data
persistence acceptance is still the next functional milestone.

Validation priority from this audit: trace the 43,008-byte emulator-generated
All fixture through native Save/extract/reload and compare with Tools' supported
49,152-byte historic layout. Establish valid size/payload rules before changing
parsing or save logic. This is part of persistence fidelity, not a new feature.

## Queued after Tools: keyboard, pitch bender and modulation

User priority: immediately after the Tools work. Do not implement while closing
Tools/All-save validation. First add read-only note/bend/modulation feedback for
MIDI and firmware playback. Then add playable keys and interactive controllers,
using bounded input through the original firmware rather than direct renderer
calls. Define channel focus, key range/velocity, sustain/overlapping-note visuals,
mouse capture, bend spring return, focus-loss/editor-close cleanup, and AU/VST3
host behavior. Rough initial estimate: 1–2 sessions for visuals, 2–4 more for
interaction through the existing MIDI path, subject to validation.

Before interactive implementation, distinguish MIDI-input controls from true
local keyboard emulation. The latter requires keyboard-scanner hardware/ROM
tracing and may be necessary for the native local-keyboard recording workflow.
Do not claim that MIDI injection implements that local path. Keep the on-screen
bender/modulation silkscreen centered now as a cosmetic change; its input behavior
stays decorative until this stage.

## Native All extent and buffer correction (0.1.25)

Resolve the All-save fixture finding using original C 1.11 instructions and
fresh native save/extract/load cases, not Python layout assumptions. Song event
length is variable; page alignment determines following Sound/Rhythm offsets.
Native 41 is the allocator tail, not the stable origin; source/free-space fields
recover that origin. After Load, capture the compacted upper events rather than
stale low recording RAM. Remove the old 8 KiB event and 49,152-byte extraction
assumptions. Keep source bytes and firmware floppy operations unchanged.

Fresh empty/two-note/1,602-note All saves produce 43,008/43,008/52,224-byte files.
Original reload preserves all Sound/Rhythm records and recorded Song notes.
Tools/live/native data and original MIDI OUT count/order agree; pre-save versus
post-load output timing is checked separately from ideal score timing. Dense-case
scheduling differs from the ideal grid and remains a documented fidelity limit.
See [the native layout evidence](native-all-layout.md).

Also align Multi/Performance LEDs with separate label rows and centre modulation/
bender legends over the lever housing. These remain cosmetic; playable keyboard/
bender work is queued immediately after Tools as specified above. No separate
system-settings export is added.

0.1.25 closeout: public 23 suites, separate private firmware/processor tests,
Make checks and 23 ASan/UBSan suites pass. Source-matched LLVM results are
67.68% lines / 54.99% branches in public tests and 90.56% / 77.98% including firmware
integration. Tools parser and snapshot adapter each have 100% executable lines.
Remaining branches and fidelity/DAW limits stay explicit in the coverage report.


## Incoming MIDI keyboard feedback and compact view (0.1.26)

I chose to start by observing validated host MIDI
input in the existing processor callback and paint depressed/highlighted keys.
The existing 61-key bed maps MIDI 36–96 (C2–C7, with octave numbering dependent
on the host). Aggregate all 16 channels, retaining per-channel key-down bits so
one channel's note-off cannot release another channel's key. Note-on velocity
zero is note-off; CC120/123 clear that channel, system reset and stream lifecycle
clear all notes. Sustain does not keep a physically released key depressed.
A short note remains visible for one UI refresh (15 Hz); this is input activity,
not a sample-synchronised voice/partial or sustained-audio display. Notes outside
the visible range are tracked without folding or transposition. Repeated note-ons
for the same channel/pitch represent a held key, not a voice reference count.
Internal sequencer/ROM-play notes, bend/modulation feedback and clickable controls
remain queued. No MCU, renderer, MIDI routing or firmware state is changed.

A bounded lock-free atomic array transfers state to the editor; there are no new
audio-thread queues, locks, allocations, callbacks or GUI calls. Closing an editor
does not stop observation; reopening discards historic short-note flashes while
retaining currently held keys. The observer consumes no original MIDI events.

Config's **Show keyboard and bender** toggle hides the bottom keybed and bender,
retains the front panel/floppy drive, and reduces editor height from 590 to 450.
Settings/Tools dialogs temporarily use the full height to avoid clipping and
restore the selected view when closed. Preference belongs to this processor
instance and survives editor reopening; it is not serialized in DAW projects.
There is no new global preference or firmware/session-state format change.

Config also offers fixed zoom from 75 through 250 percent in 25-percent steps,
without screen-size restrictions. Scale the editor artwork and each top-level
component together, retaining the logical layout and transformed hit testing.
Host DPI/content scaling remains independent; do not overwrite its editor
transform. Compact view and dialogs use the same zoom. The setting survives
editor reopen for this instance, without changing serialized firmware state.

2026-11-14 continuation closeout: recovered the unfinished UI work from
“D20 - VST investigation” at base commit 917b206. Release AU, VST3 and Standalone
builds pass; all 23 public CTest suites pass. The optional firmware MIDI-output
suite reports a skip because owned-ROM inputs were not supplied for this run.
Component checks cover note/channel isolation, short-note visibility, stream
cleanup, all eight zoom levels, independent host scaling, transformed hit targets,
compact dialogs and editor reopening. Rendered highlighted/compact/75% Config
views were inspected. All three 0.1.26 bundles pass strict signature and version
verification. No DAW acceptance or new firmware/audio fidelity claim is made.

Next: user tests 0.1.26 in the DAW (incoming notes, Config hide/show, 75–250% zoom,
dialog access and editor reopening). These preferences last for the processor
instance only. Internal sequencer feedback, bender/modulation feedback and
interactive keys remain future work; preserve the original firmware input path
and distinguish MIDI injection from true local-keyboard emulation. Development
is local: this repository has no configured Git remote, and no cloud/GitHub
publication is implied.


## Explicit ROM folders only (0.1.27)

Remove the historical sibling `D10roms` lookup. The optional BOSS reverb
program is loaded only from the selected preset folder; firmware continues
to use only the selected firmware folder. Keep accepted filenames, exact size
and checksum validation, and dry operation when the optional ROM is absent.
A regression places a named invalid ROM in the sibling folder and verifies
that it is ignored, while invalid candidates in the selected folder still fail.

0.1.27 validation: Release build passes for AU/VST3/Standalone. All 23 public
CTest suites pass; the optional firmware MIDI suite is skipped without ROM
inputs. The replacement build/D20Emulator.component reports 0.1.27 and passes
strict signature verification. DAW testing remains user acceptance.


## Config view-control hit areas (0.1.28)

The Power and diagnostics label extended invisibly across the keyboard toggle
and zoom dropdown, intercepting clicks through their middle. Restrict the
heading to its own column and disable its mouse interception. Align the
keyboard checkbox and non-editable zoom dropdown in a 32-pixel row; JUCE's
checkbox painting centers the tick box vertically. Retain full-box dropdown
activation through the standard non-editable ComboBox. Regression checks
resolve the actual editor hit target across each control's interior at every
zoom level with independent host DPI scaling, catching overlapping siblings
that coordinate round-trip tests cannot detect.


## Tools sections and native D-110 export (0.1.28)

Separate Report, MIDI Export and D-110 Export tabs and menu entries. Keep
source selection shared and show only relevant controls. If no source exists
when Tools opens with a loaded instance, request an immutable owner-thread
capture automatically; reports/Refresh/Save then become usable. Show explicit
source instructions when no instance is loaded. Report and MIDI source handling
and firmware input/routing remain unchanged. D-110 review, file export and
conversion reports run on the existing bounded background worker. No Python
runtime, Di-111 runtime, direct MIDI transmission, or new host state is added.

The native converter uses complete permanent Tone/Timbre/Rhythm source areas,
validates active parameters including muted partials, initializes all output
bytes, uses MIX output assignment, and omits unsupported Patch/System/sequencer
conversion. A reviewed result is required before the D-110 Save button enables;
changing source/device invalidates it. Existing output files remain protected.
See [the mapping and validation evidence](d110-export.md).

Validation: component tests cover all three Tools sections and their actual
hit targets at 75–250% zoom with independent host scaling, automatic capture,
report refresh and text/JSON/CSV saving, conversion review and export, device
changes, and output protection. Native D-110 tests cover frame addresses,
checksums, padding, MIX/dummy bytes, bounds, missing data and cancellation.
A controlled fixture matches the previous tools converter byte-for-byte.
The original D-110 v1.06 and v1.10 firmware accepts all 70 emitted messages
through its emulated UART: all 17,748 destination bytes match, Patch memory
remains unchanged, and UART overruns are zero. Original v1.10 LCD behavior
confirms raw Output Assign 0/1 both display MIX, and 2–7 display outputs 1–6.
These are emulated-firmware checks, not physical hardware/listening acceptance.

0.1.28 closeout: AU/VST3/Standalone Release builds and strict bundle signatures
pass, with all 23 public CTest suites passing. The standard optional firmware
MIDI-output CTest remains skipped without its separate supplied inputs; the
D-110 v1.06/v1.10 original-firmware probe above was run separately with owned
ROMs. Deliberately damaged checksum/wrong-device messages were ignored by
both firmware versions. The Config and all three Tools page renders were
visually inspected. The working AU copy is build/D20Emulator.component.


## Export workflow revision (0.1.29)

Remove Report UI, refresh/save controls, worker analysis/report actions and
automatic full-report generation. Move diagnostic reports into d20_reports,
linked only by CLI/tests; the plug-in links the native parser/export library.
MIDI Export has Rhythm (specific/all 64 patterns, optional chain, chain-only)
and Song (one/multiple/all physical tracks 1–8 plus Rhythm). Selected empty
tracks are retained; all-64 patterns explicitly require the verified preset ROM.
Keep existing event grammar/channel qualification and avoid inventing initial
programs. Reassigned-channel original External REC confirms stored track identity.

D-110 export captures the current instance afresh, with independent Tone,
Timbre, Rhythm Setup and Performance selections. MIDI (.mid) and raw SysEx
(.syx) formats are available. Per-category files go into a new batch directory;
validation/cancellation cleans up its own incomplete output. SMF SysEx spacing
accounts for wire duration plus at least 50 ms. No direct transmission or new
ROM search path is added. Write unsaved edits before exporting stored memory.

Performance export uses a complete measured D-110 initialization baseline and
two parts on one channel: Whole Upper only, Dual both, Split Lower below the
split and Upper from it upward. Unused parts/Rhythm are OFF, silent and
unreserved. Effective level/balance agrees with original D-20 firmware for all
10,201 combinations. Names shorten to ten characters. Two separate banks
represent the D-20's 128 Patches in the D-110's 64 slots.

Both banks, both varied generated records and actual initialized D-20 memory,
pass original D-110 v1.06/v1.10 UART import and physical-panel selection of all
64 stored patches: names, part records, channels, ranges, levels, reserves and
reverb match, with zero overruns. Public regressions cover selection, missing
data/bounds, independent category validation, multi-file SMFs, output protection
and hit targets at every zoom. Original-firmware probes are reproducible in
[Performance export](performance-export.md); physical listening/read-back is
still separate. No running ROM or receiver RAM patch is used.

0.1.29 closeout: all 23 public CTest suites pass (the separate optional
firmware MIDI-output CTest is explicitly skipped without its supplied inputs).
Both original D-110 firmware versions additionally passed the common-category
UART test against actual D-20 initialized exports. AU/VST3/Standalone build
and strict signatures pass at version 0.1.29; report/text/JSON/CSV diagnostic
functions are absent from all three product binaries. Rhythm, Song and D-110
page renders were inspected. The working AU is build/D20Emulator.component.


## Export information (0.1.30)

Label MIDI rhythm-only controls Rhythm gate and Rhythm channel, with tooltips
explaining that melodic lengths/channels retain existing behavior. I verified Song export in Logic with 0.1.29.

Replace the single result preview with bounded, timestamped activity history.
Publish progress independently of completion, keep source summaries concise,
and show MIDI musical/file metrics and D-110 category/file/record/message
counts, destinations, conversion notes, failures and cancellation. Formatting
and publication run on the worker; no audio-thread processing changes.

Validation: all 23 public CTest suites pass; the separate optional firmware
MIDI-output suite remains skipped without its supplied inputs. Tests cover
actual MIDI metrics, D-110 batch summaries, output failures, cancellation,
busy progress, history bounds, activity-only UI refresh and existing hit zones
at every zoom. Song and D-110 layouts were visually inspected.


## Separate rhythm pattern files (0.1.31)

Clarify the firmware-backed 32 ROM slots P-11–P-48 and 32 writable user slots
P-51–P-88. All patterns explicitly covers P-11–P-88; add User patterns only
for all 32 user slots without requiring the preset ROM. Specific choices show
ROM/User labels. Batch output uses one independently metered SMF per pattern,
including empty slots, with the optional chain as a separate single SMF.
Song and chain-only remain single-file exports. New numbered batch folders
protect earlier exports; validation runs before publication and incomplete
batches are removed on failure/cancellation. Status history includes per-file
note counts, sizes, progress and the final folder.

Regression coverage checks all user filenames/slots, notes, empty patterns,
per-pattern meters, separate chain files, missing-ROM rejection, independent
batch directories and UI selection. The owned-ROM shell check now validates
64 separate two-track SMFs instead of the old combined 65-track file.

0.1.31 closeout: all 23 public CTest suites pass, with the optional MIDI-output
firmware suite skipped. The focused owned-ROM shell test passes all 64 separate
SMFs (32 ROM and 32 user) and confirms export leaves source RAM, transport and
firmware ticks unchanged. Rhythm layout inspected; AU/VST3/Standalone Release
builds and strict signatures verified at 0.1.31.

Reproduce the focused check after building:

```sh
D20_TEST_RHYTHM_FILES_ONLY=1 build/juce/plugin/D20ShellTest /path/to/firmware /path/to/presets
```


## Current system export tempo (0.1.32)

Default the MIDI Tempo field to automatic D-20 mode (empty/0), retaining explicit
4–300 BPM overrides. When exporting, capture the current C-board tempo B4D0
(40 + 2 * raw, raw 0–105) on the machine-owner thread, alongside the existing
preset snapshot. Apply that tempo to a private export-source copy, preserving
the previously selected source and its captured notes/patterns. This refresh
also runs when an explicit factory ROM was supplied. All files in a batch share
one tempo capture. No audio-thread work or live RAM writes are introduced.

The native exporter prioritizes current runtime tempo over saved Song tempo.
With no loaded instance, source tempo remains available; standalone Rhythm
files without tempo use 120 BPM. Export activity records the current BPM.

0.1.32 closeout: all 23 public CTest suites pass (the optional firmware MIDI
output suite remains skipped). The owned-ROM focused shell check changes the
original firmware tempo to 250 BPM after source capture, verifies the next
export uses 250, and verifies an explicit 80 BPM override wins. Core checks
cover Song/runtime priority, manual override and source-tempo fallback. Rhythm
UI render inspected. AU/VST3/Standalone Release builds and strict signatures
verified at version 0.1.32.


## Visible current export tempo (0.1.33)

Publish the validated C-board system tempo in the existing owner-thread machine
view and render it above the MIDI export controls at the editor's normal refresh
rate. This reads one existing RAM byte while building the copied view; no new
snapshot jobs, firmware writes or audio-callback work are added. Keep automatic
and manual export tempo behavior unchanged. Missing/invalid tempo displays
unavailable, and manual overrides never obscure the current system BPM.

0.1.33 closeout: all 23 public CTest suites pass (optional MIDI-output firmware
suite skipped). UI checks cover readout refresh, unavailable state and preserved
manual override, plus existing 75–250% hit zones. The owned-ROM test sets
firmware tempo to 250 and confirms both the published view and actual editor
readout show 250 BPM. MIDI current/override checks still pass. Rhythm render
inspected; AU/VST3/Standalone builds and strict signatures verified at 0.1.33.


## Local keyboard, part activity and rhythm export review (0.1.34)

Connect original keyboard scanner event registers/HSI0 interrupt with bounded
owner-thread input, 61-key mouse hit mapping, black-key precedence, drag
transitions and focus/hide/modal/editor cleanup. Reserve a queued release slot
under control-input pressure. Keep host MIDI separate from physical local input.
Count actual per-part firmware voice starts for green activity flashes; preserve
the original LED-latch display after the flash. No ROM or selected-key RAM patch.

Confirm the existing D-20 area 09 -> D-110 03 01 10 Rhythm mapping visually
against manual pp.117–118. The user's exact two-frame Rhythm file passes
original D-110 1.06 and 1.10 UART imports byte-for-byte. Clarify saved-key source
and destination in Tools, without changing a correct hardware address to work
around an unconfirmed Di-111 issue.

0.1.34 closeout: all 23 public CTest suites pass (optional firmware MIDI-output
suite skipped). The supplied original D-20 ROM regression additionally passes
scanner key selection, edit/Write/warm restore for C2, split Lower/Upper routing,
transmit channel 5 and LOCAL OFF with MIDI OUT retained. Actual JUCE processor
checks prove editor clicks select C2 and light Rhythm, and host MIDI lights
Part 1. The pressed-key/green-Rhythm render was visually inspected. AU/VST3/
Standalone Release builds and strict signatures verified at 0.1.34.

The Desktop D20-D110/Rhythm-Setup.syx receiver check passes both original
D-110 versions with all 340 bytes matching, including 63 bytes changed from
factory. No Rhythm export destination change was made. Di-111-specific failure
is not yet reproduced. Reproduce the local host test with
D20_TEST_LOCAL_KEYS_ONLY=1 build/juce/plugin/D20ShellTest FIRMWARE_DIR PRESET_DIR.
The D-110 probe also accepts a standalone 360-byte Rhythm-only .syx file.


## Saved Rhythm Setup workflow retained

I confirmed the C4=i55 edit was temporary and chose to retain the original D-20 behavior. The instrument commits the edit through Write.
Revert the uncommitted 0.1.35 active-map export proposal. Version 0.1.34 remains
the working release: Rhythm Setup export reads saved area 09; original native
Write commits each key. Document the C4=105/r42 export and the native-ROM
active54/saved105 -> Write -> saved54 reproduction. The local-keyboard and
part-activity work remains in the committed 0.1.34 baseline.


## 0.1.35 optimization and Config clarity

Remove repeated preset-ROM SHA-256 work within each MIDI batch. Owned-ROM
64-pattern conversion/SMF encoding falls from 43.3957 ms to 2.45487 ms median
(25 measured samples); all 247345 output bytes and concatenated SHA-256 match.
No audio, firmware execution or saved Rhythm Setup semantics change.

Stop unconditional editor/panel timer repaints, invalidate changed LCD/glyphs,
lamps, readiness, keys and floppy indicator regions, and skip keybed painting
for LCD-only clips. The offscreen LCD median is 0.883291 ms versus 1.32596 ms;
full-frame medians remain comparable. Partial LCD render differs by at most
one RGB quantization level, entirely inside the damaged rectangle, matching
the baseline JUCE clipped-gradient behavior. See optimization.md to reproduce.

Rename Config locations Firmware ROM folder and Presets/Reverb ROM folder,
including picker titles and path labels. Use two equal 338px columns with a
16px gutter, a dedicated keyboard/zoom row, and four equal power buttons.
Config controls are checked for pairwise overlap and dialog containment;
existing tests sweep dropdown/checkbox hit targets at every zoom from 75–250%.

Validation: 23 public CTest suites pass; optional firmware MIDI-output suite
skipped. Owned-ROM native keyboard, split/LOCAL/MIDI OUT, Rhythm Setup
edit/Write/restore, actual JUCE local keys/part LEDs, all 64 pattern files,
live tempo and RAM/tick preservation checks pass. AU/VST3/Standalone Release
builds are version 0.1.35. Strict signature checks pass.

## SysEx playback robustness and continued audit (0.1.36)

Continue from clean main at fffdc99. Selected-port input gains a bounded FIFO,
whole-frame wire delivery, optional safe DT1 pacing, sticky diagnostics and
explicit reset/cancellation. Host/file source collisions, malformed/checksum
input, partial timeouts, receiver errors and interrupted sources are diagnosed.
Original-ROM All load/dump and ordered processor write/query bursts validate
acceptance independently of synthetic transport tests. See [incoming SysEx](sysex-input.md)
for operation, reproduction and the remaining actual CoreMIDI/Logic limits.

Also bound actual SysEx file reads, account for pending scanner edges before
accepting local keys, and reduce SMF encoder payload copies/VLQ allocations.
The original firmware and saved Rhythm Setup/Write behavior are unchanged.

## Reverb OFF saved-state audio recovery (0.1.37)

Fix the adapter P1.2 clock being clamped by the original OFF boot latch. Native
OFF/warm/project restore and the owner's LUG memory reproduce the failure
before the correction. New CPU and actual processor regressions cover both
clock edges, all nine MIDI parts, rates/block-size changes, warm reset, saved
sound records and editor lifetime. Firmware and saved sound data are unchanged.
See [restore/audio validation](restore-audio.md) for measurements and limitations.

Live Logic Core Audio input changes close both the D20 and Apple Limiter
editors in the tested project; the D20 survives opening/closing Settings with
no applied change. The original input selection was restored. No D20-specific
editor defect or crash is established, so no speculative window fix is added.

## Native installers and portable packages (0.1.37)

Add macOS component PKG and Windows Inno Setup recipes alongside manual ZIPs.
Package Standalone/VST3/AU as applicable, instructions, dependency notices and
matching project source. Keep ROMs and all user data external. Staging rejects
known ROM hashes, private data extensions, archives and symlinks; native binary
versions and architectures are checked before packaging. Windows builds use a
consistent static MSVC runtime. A manually dispatched build workflow covers
macOS universal and Windows x64 without publishing or signing automatically.

See [installation](installation.md) and [maintainer packaging](packaging.md) for
editable paths, deployment targets, optional FluxEngine, signing, upgrades and
removal. Local packaging validation is on macOS; Windows installer execution and
clean-machine/older-OS installation remain acceptance checks on those systems.

Local validation: universal arm64/x86_64 Release build with minimum macOS 11.0;
26 public CTest entries pass and the optional no-ROM firmware entry skips.
All 18 Python tests pass, including nine packaging guards. Native PKG creation
and expanded component-payload audits pass. Intel execution, older-OS installs,
Windows compilation/installation and public signing/notarization remain unverified.

## Native SysEx assembly boundary and public readiness (0.1.38)

Correct the stock-JUCE pre-adapter assembly gap found in the 0.1.37 review.
Prepare a private, SHA-256-checked JUCE 8.0.15 source copy; use fixed 4096-byte
assembly, constant-size legacy streaming, native partial/error forwarding,
monotonic idle deadlines and synchronized Reset input. Partial messages now
count as active transfers for restart and competing-import diagnostics. Firmware,
valid packet bytes, sound RAM and native pacing/handshake rules are unchanged.
See [native MIDI boundary](native-sysex-boundary.md) and the
[updated readiness review](release-readiness.md).

Local validation: 27 public CTest entries pass, one optional firmware entry
skips; all 26 Python tests pass. The separate actual-JUCE boundary target passes
ASan/UBSan (LeakSanitizer explicitly disabled), including worker idle timeout,
malformed/oversized/interrupted input and reset/replay. Original-ROM processor
and MIDI-output/Tools integrations pass; physical CoreMIDI and optional
FluxEngine checks explicitly skip when unavailable. Universal macOS builds
include arm64/x86_64 with a minimum target of 11.0. Windows compilation/install,
Intel execution, older OS, real port/DAW acceptance and signing remain open.

The public README now separates current behavior from archived bring-up notes.
CTest includes all Python tests in core and JUCE configurations; LLVM coverage
selects native test binaries rather than Python. The shared workflow validates
main and pull requests as well as manual runs. Do not treat the measured
0.1.37 percentages as new 0.1.38 coverage. Local completion is requested before
creating a remote; no repository is published by this work.

## Front-panel holds (0.1.39–0.1.41)

- **0.1.39** restricted Ctrl/Cmd-click to Stop and Tempo, with one highlighted
  hold at a time. Ordinary caps continued to send taps.
- **0.1.40** added Enter as a hold for Enter + Sequencer to start ROM Play.
- **0.1.41** automatically released the held cap after the matching second
  button completed the gesture. The worker and firmware scanner synchronize
  the release for Reset Start, metronome and ROM Play.

See [sequencer transport](sequencer-transport.md) for the button combinations.

## Runtime and file handling (0.1.42–0.1.45)

- **0.1.42** reduced MIDI buffer and ROM loading work, tightened audio worker
  timing and publication, made ROM relinking transactional, and restricted the
  session XML structure before decoding. It also added input fuzz coverage and
  improved FluxEngine location and floppy handling.
- **0.1.43** hardened bounded reads and native-file index parsing, staged
  companion-folder updates with rollback, and refined startup audio underrun
  accounting.
- **0.1.44** reduced idle audio-worker wakeups, simplified MIDI transport
  counters, improved ROM picker diagnostics and passed the live sequencer tempo
  through to Tools export. Floppy replacement and rollback were tightened.
- **0.1.45** added a linked-image hash baseline so floppy saves and refreshes
  preserve concurrent external edits. It also improved queued save isolation
  and collision handling for Tools export folders.

## ROM discovery and Logic routing (0.1.46)

Required and optional ROMs can have different filenames when their contents
match the expected hashes and sizes. The installation guide lists the original
names. The front-panel version remains visible with the keyboard expanded or
collapsed. The [SysEx guide](sysex-input.md#logic-pro-au-playback-through-iac)
documents playback through a dedicated Logic external MIDI track, an IAC bus,
and the emulator's direct SysEx input.

## Saved-state reporting and runtime follow-up (0.1.47–0.1.51)

- **0.1.47** gave saved-state restore precedence over automatic ROM startup and
  added save-time reporting, including a fallback for older standalone settings.
- **0.1.48** reported the filename for manually loaded standalone states.
- **0.1.49** put the audio status first, followed by **Loaded Previous state**.
- **0.1.50** separated audio availability from message text, reworked firmware
  lamp handling for idle transport, and guarded native import against a change
  to the mounted floppy while the operation was underway.
- **0.1.51** waited for confirmed floppy insertion, handled cancellation
  during a session change, and kept the idle clock alive across slow rhythm
  lamp pulses and ROM Play.

## Public source and both installer platforms (0.1.52)

I published the experimental preview under [rjburrows/D20-Emulator](https://github.com/rjburrows/D20-Emulator).
MIDI Vintage is the plug-in manufacturer label. The README includes a
standalone screenshot, credits the original Roland hardware and documents
ownership, licenses and the ROMs users supply. The rendered audio queue moved
off the worker stack. Windows build fixes covered JUCE source preparation,
the MSVC opcode generator and product-version checks. GitHub Actions produced
both installer formats and manual ZIPs. I confirmed the Windows installer
and application worked.

## Floppy menus and physical drive support (0.1.53)

- **Create Floppy** works with an empty drive. It writes a formatted D-20
  image that can be mounted separately with **Insert Floppy**.
- FluxEngine setup moved to **Floppy**. The emulator uses an explicitly
  configured CLI for native-file operations, and the relevant menu commands
  show when it is unconfigured.
- The toolbar menu and full floppy-tray context menu offer the same floppy
  commands with the keyboard expanded or collapsed. The front-panel status
  shows the mounted filename, clears on eject and identifies the drive and
  temporary capture when physical media is mounted.
- A per-instance selector switches between virtual media and physical
  `drive:0` or `drive:1`. The original D-20 **DATA TRANSFER** controls run
  Load, Save, Delete and Format through FluxEngine in physical mode.
  Writes are read back for verification, and a failed write can leave a
  recovery image available to save.

The macOS and Windows automated suites and both installer builds passed.
ROM-backed checks covered virtual floppy operations using FluxEngine and
physical operations using a simulated drive. The ROM-backed audio test also
verified MIDI CC64 sustain. The [floppy guide](virtual-floppy-plan.md) covers
setup, status messages and recovery. See the
[0.1.53 installer build](https://github.com/rjburrows/D20-Emulator/actions/runs/47499201297).

## Audio response and file reliability (0.1.54)

- Reduced the Windows render pipeline to 15 ms at 48 kHz with a 480-frame
  callback, and wake the render worker as callbacks arrive. The existing macOS
  buffer policy remains in use.
- Added sample rate, callback length, recent render peak and transport recovery
  counts to diagnostics. The audio worker gathers machine snapshots before
  taking the publication lock and leaves MIDI capture counts to status readers.
- Offline rendering waits for a worker completion signal. Concurrent project and
  startup loads can share verification of the same ROM folders. Explicit relinks
  still verify the current files independently.
- Floppy shutdown completes queued image writes. A physical write pending at
  shutdown is preserved as a recovery image instead of starting a hardware
  write during teardown.
- SysEx file import reads and validates raw SysEx and Standard MIDI files in
  the background. The original firmware receives the extracted frames at the
  existing paced file-import rate.

## Idle audio and recovery (0.1.55)

- Audio workers on macOS and Windows sleep between callbacks whenever the
  firmware has no work scheduled. Incoming audio or commands wake the worker.
- **Config → Copy diagnostics** includes peak wait before rendering, peak input
  queue depth and counters for the current stream.
- Failed physical floppy writes save a separate recovery image immediately.
  **Open Recovery Folder** in Floppy opens the folder containing those images.
- Matching startup ROM requests share a job before claiming a reader slot.
  Explicit ROM relinks still verify the selected files independently.
- On Windows, live render workers request the MMCSS Audio scheduling profile.
  Offline rendering and long management work use normal scheduling. If Windows
  declines the request, playback continues and diagnostics indicate the fallback.
  During a queued audio backlog, rendering alternates with deferrable controls.

- Direct SysEx output uses an ordered, bounded sender. Overflow interrupts the
  direct route until the port is selected again. Host MIDI output uses prepared
  storage for live callbacks and reports events dropped when the host buffer
  has insufficient space.
- Physical writes preserve a recovery image before hardware I/O. Closing the
  emulator cancels preflight or verification. A write already underway gets
  two seconds to finish before the operation is interrupted. The physical disk
  remains unverified and the recovery image stays available.
- Verified firmware can be shared by concurrent machines. Diagnostics report
  input, rendered-audio and MIDI queue peaks. Queue capacities are retained
  while collecting burst and host data.

## Processor lifecycle and file handling (0.1.56)

- The processor tracks background file imports through UART delivery. Closing the
  editor during an import no longer removes the host state-change notification.
- Visible editors retain the 15 Hz panel refresh. Hidden editors poll at 4 Hz.
  The editor caches ROM locations, floppy labels and drive-control state.
- Host MIDI validation checks message lengths, data bytes and SysEx framing.
  The callback reuses output storage and the direct sender copies valid bytes.
- Disabling direct output releases its queue and worker after the active send.
  Shutdown waits up to 100 ms for the sender. A blocked driver retains its
  port and worker state until it returns. After overflow or a send exception,
  select None, reselect the output and repeat the complete transfer.
- Tools shares up to four file readers across instances. Idle readers retire
  after five seconds. Tools publishes individual exports with a same-volume
  operation that refuses to replace an existing destination.

## Shared startup sounds and DAW recall (0.1.57)

- [Startup default](startup-defaults.md) shares a private, firmware-specific
  sound and volume snapshot across standalone, AU and VST3. Standalone can
  resume its previous session or start with the configured default.
- [Project recall](session-persistence.md) preserves temporary timbres and tones
  for all eight melodic parts. The processor reports sound edits even when the
  editor is closed. Host state takes priority over asynchronous startup.
- Logic users can select a direct [IAC input](sysex-input.md) to avoid duplicate
  or incomplete AU host SysEx. Host notes and channel controls remain active.
- [macOS editor fixes](hosted-mouse.md) preserve the host's initial responder,
  reject foreign clicks and clear interrupted gestures.
- Public tests exercise competing default writers, project recall, delayed
  MIDI and editor lifecycle without private files. Packaging excludes user
  defaults and uses updated GitHub Actions for the Node 24 transition.


## Audio buffering and recovery (0.1.58)

- The stereo output queue now counts frames so short, variable DAW blocks can use its full capacity.
- Temporary sound changes use revision tracking. Idle SysEx processing and hidden editor updates do less work.
- Config diagnostics identify MIDI rejection reasons and the last audio fault. The Floppy page reports save errors and physical write timeouts.
- Windows Installed Apps now shows the same publisher as the U-110 and U-220 emulators.
- Regression coverage includes short callbacks, concurrent buffer wraparound, state recall, Tools tempo and floppy recovery.
- [Public preview downloads](https://github.com/rjburrows/D20-Emulator/releases/tag/v0.1.58) include installers, manual ZIPs and checksums.

## MIDI recovery, project snapshots and diagnostics (0.1.59)

- After a stream restart the firmware receives sustain-off and All Notes Off on each channel. Lost releases are retried on input and on host output. A gap in the outgoing MIDI byte stream resets frame assembly so a damaged dump cannot be joined to its continuation.
- A faulted SysEx input can settle while playback is suspended. Capture reserves a 1 MiB buffer at initialization, keeps whole messages and asks before saving an incomplete dump. Capture overflow is separate from direct output failures.
- Each instance reuses up to three battery buffers, comparing 1 KiB pages and copying changed pages. If all are in use, a separate snapshot preserves earlier saves. Repeated DAW saves can reuse the encoding of an unchanged snapshot.
- Physical floppy recovery images are read back before success is reported. Another write cannot replace pending recovery data.
- Config diagnostics include callback timing and render percentiles. The worker, settings pages and floppy operations have separate helpers. The macOS standalone app uses the native menu for options.
- See [testing](testing.md) for endurance checks and [public preview downloads](https://github.com/rjburrows/D20-Emulator/releases/tag/v0.1.59) for the installers.

## Audio scheduling and underrun diagnostics (0.1.60, experimental preview)

- Preserve default latency and offer one additional host block in Config.
  The next audio preparation applies the preference and reports the new delay.
- Request the host's macOS audio workgroup during real-time rendering when
  available. Keep the existing scheduling fallback and Windows MMCSS path.
- Correlate missing output with bounded render history and worker CPU time.
- Separate ordinary endurance pacing from deliberate catch-up bursts.
  See [timing tests](testing.md#endurance-and-real-time-diagnostics).

### Saved-state compatibility

- Freeze synthetic inputs for the battery-only and temporary-edit writers.
  Retain D20Session v1, shared default envelopes and the published plug-in IDs.
- Preserve bounded project bytes until the matching restore succeeds.
  Protect automatic resume and support explicit retry or confirmed discard.
- Boot a manual file candidate separately so failed imports retain live sound.
- Require state and bundle tests before both installer builds. See
  [state recovery and release checks](state-compatibility.md).

### Regression coverage

Added simulated disk failures, concurrent project recovery, MIDI suspension
and buffer restart checks, plus a ROM-free TVA envelope test. The existing
renderer and default latency are unchanged by these tests. See the
[coverage measurements](test-coverage.md).

### Virtual floppy shortcut

Click the slot or eject button to select an image for an empty virtual drive
or confirm ejection of the mounted image. Right-click still opens the full
menu. See [floppy operation](virtual-floppy-plan.md) and the
[0.1.60 downloads](https://github.com/rjburrows/D20-Emulator/releases/tag/v0.1.60).

## 0.1.61 experimental preview

- Let unavailable and faulted workers sleep while replacement commands still wake them.
- Guard standalone resume across serialization and SysEx interruptions.
- Add revision-aware, privacy-filtered diagnostics and a ROM discovery indication.
- Exercise Config and floppy navigation, native plug-in recovery, installer
  identity and published-version rejection.
- Record [two synthetic performance runs](instance-performance.md). The existing
  pipeline and optional stability buffer remain unchanged.

[0.1.61 downloads](https://github.com/rjburrows/D20-Emulator/releases/tag/v0.1.61)
