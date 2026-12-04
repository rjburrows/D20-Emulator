# Optimization and validation audit — 0.1.24

Reviewed 2026-11-14. This pass changes resource use, error handling and validation,
with no additional product features. Original A/B 1.12 and C 1.11 ROMs and CPU
instruction behavior remain authoritative. Python is not an acceptance oracle.
CPU instructions, voice allocation rules, tone data, synthesis gain/envelopes,
floppy geometry and saved-state schema version are unchanged.

## Findings and changes

| Finding | Correction | Validation |
| --- | --- | --- |
| A small state could declare a huge allocation in JUCE's length-prefixed base64, despite the outer 512 KiB limit. | Check exact expected decimal length, encoded length and alphabet before decoding; keep exact size/hash checks. | Hostile positive/negative/overflow declarations, missing/truncated/invalid payload, wrong size/hash, outgoing invalid paths/volume/media, legacy defaults and valid complete state round trips. |
| Large by-value firmware results inflated the worker stack. ASan reported stack-use-after-scope failures during synthetic worker/ROM tests. | Return owned immutable firmware pointers from bounded loading; keep large results off the machine-worker stack. | Original failing Debug sanitizer suites pass after correction; timeout/cancel/relink/restore/independent-instance tests retained. |
| Host sample-timeline gaps left the generation permanently muted. | Recover/re-anchor transport when an audio-block error leaves the Machine healthy; preserve sound RAM and genuine sticky CPU faults. | Gap followed by successful stereo output and identical retained RAM; existing saturation, stale generation, stop/restart and large-block cases. |
| Scheduling loops copied the full Machine snapshot merely to read ticks. Tools captured its full RAM/ROM payload twice. | Owner-only lightweight `ticks()` and one immutable `toolsMemory(generation)` capture. | Clock equals diagnostic snapshot; capture identity/default generation; existing no-tick/no-RAM/no-generation-change firmware comparisons. |
| Small integer reads allocated temporary vectors; successful slices/DT1 writes eagerly formatted error messages, including one per byte. | Direct bounded integer reads and lazy diagnostic construction on failure. | Existing parser/report/export malformed and full-range tests; before/after native-file report equality and focused benchmark. |
| Floppy image/extracted-file reads trusted stale size metadata. | Bound actual read allocation and byte count, detecting an extra byte. | Exact limit, oversize/missing file cases; native image/CLI round trips. |
| Refresh could follow a linked native folder/index before mirror validation. Index parsing was unbounded. | Reject links before reading/importing/mounting; bound index to 64 KiB and validate its root. | Linked folder/index, corrupt/oversize index all fail with identical external bytes and unchanged mounted snapshot. |
| Waiting for CLI exit before reading stdout/stderr could fill the pipe and produce a timeout. | Drain during execution, cap at 1 MiB, and run a deadline watchdog for blocking reads. Keep argument-array execution. | Controlled executable emits 128 KiB (above pipe capacity), excessive output, a failing exit, silent timeout and literal shell metacharacters; real [FluxEngine](https://github.com/davidgiven/fluxengine) regression. |
| A full/stopped floppy-management queue could silently discard an automatic save request. | Surface rejection with project-snapshot recovery guidance. | Stopped queue rejection; existing concurrent image conflict/locking tests. Queue capacity remains eight. |
| Historical notes contradicted current implementation. | Reconcile current Machine/state/interface/part/rhythm/sequencer descriptions; explicitly label historical checkpoints. | Cross-reference documented addresses/contracts against implementation and existing original-ROM assertions; verify repository-relative documentation links. |

## Native All fixture discrepancy — resolved in 0.1.25

The original audit found that the 43,008-byte firmware-save fixture was rejected
by Tools' 49,152-byte fixed layout. The 0.1.25 original-ROM save/extract/load tests
now resolve this: event length and section offsets vary. Short and long saves
round-trip Sound/Rhythm records and Song playback. Tools also follows the original
compacted buffer after Load and no longer mistakes native 41 for the logical event
origin. See [native All layout, field corrections and regression evidence](native-all-layout.md).
The 0.1.24 measurements below remain historical; current coverage is in
[test coverage](test-coverage.md). Dense score-versus-MIDI scheduling retains its
separate documented fidelity limit.

## Measured efficiency

Local Apple Clang, C++17, `-O2`, same private native All input, 200 `inspect()`
operations: approximately **1,139.43 ms before / 14.85 ms after**. Both produce
8,386,000 covered bytes across the loop. Full generated JSON reports also compare
byte-for-byte. This is a parser microbenchmark, not a claim of a 77-fold whole
plug-in or audio CPU improvement. It excludes file I/O, rendering and report
formatting from the timed section; machine load and compiler can change timing.

Compiler `-O0 -fstack-usage` reports `HostSession::work` at **725,264 bytes before /
198,896 bytes after** (without sanitizer redzones). This supports the Debug ASan
failure investigation; it is not a measurement of every thread's peak stack.
The fixed SPSC queues and MIDI/sample-clock behavior are unchanged.

## Memory and function cross-reference

A/B addresses below are CPU-visible for the verified A/B 1.12 profile; battery
offsets are flat within its 32 KiB retained image. C normal RAM references use
CBAR=`C8`, CBR=`18`, BBR=`18`; physical addresses must not be confused with C
logical addresses or ROM file offsets. Descriptive function names are inferred
operations, not original Roland symbol names.

| Mapping / function | Implementation and evidence |
| --- | --- |
| A/B fixed ROM `1000..7FFF`; bank window `8000..BFFF`; battery banks `20/21`; preset banks `28..2F` | `MainBoard::read/write`, loader B-even/A-odd assembly, Machine/boot tests. Unmounted card banks `30/31` read `FF` and discard writes. |
| A/B fixed RAM `C000..FFFF`, 16 KiB; C physical RAM `20000..37FFF`, 96 KiB | Board bus and `SequencerMmu::translate`; immutable Machine capture. Reset is a fresh execution state, not a full CPU snapshot. |
| Retained tones at bank20 `8080`, flat battery `0080`, 64 × 246 bytes; DT1 area08 uses 256-byte stride | `tools_snapshot.cpp`, original RQ1 comparisons at multiple records. Ten reserved bytes are padded in the canonical area model. |
| Retained timbres battery `4000`, 1,024 bytes; patches `4400`, 4,864 bytes | Areas05/07, live snapshot and original RQ1 comparisons. |
| Temporary tones `C1E4`, eight contiguous 246-byte records | `VoiceBridge`, `tools_snapshot.cpp`; area04 size 1,968, original RQ1 at second/third tone offsets. Do not apply retained tone stride here. |
| Pattern records battery `5740`, 32 × 294 bytes; rhythm selections `7C00`, 502 bytes; setup `7E00`, 340 bytes | Live adapter/native payload definitions; user/factory pattern playback comparisons. These records do not represent all volatile C recording/edit state. |
| Part records `C000+16p`, effective controls `CA00+16p`, normalized MIDI volume `CA94+16p` | `PartBridge`, `p=0..8`; eight melodic plus rhythm. Bend high-byte completion `CA0B+16p`; signed LA pitch units. Part/controller and rhythm firmware tests. |
| Master Tune `C994`; effective signed result `D100/D101`; routine `3A52` | `MasterTuneBridge`: `floor((value−64)×171/64)`, emit after high byte. Retained byte `7F80` and tuning/restore checked by firmware tests. |
| Reverb `C995..C997`; reserves `C998..C9A0` | Seven-bit effective values; reverb type8 is OFF, time/level0..7; nine reserve values sum≤32. Dedicated bridge/renderer firmware regressions. |
| Voice context tables `CB20`, `CB80`, `CBA0`, `CBE0`; physical slot status `CC40`, owner `CC81` | `VoiceBridge`/`La32Preview`; 32 contexts are not 32 independent four-partial voices. Natural feedback at original `214E` boundary includes generation/owner checks; whole-Poly completion is still an approximation. |
| Rhythm tone pointer `CB10`; slot/setup table `D0C0`; clicks keys22/23 with sentinels8000/8001 | `rhythmTone` and `VoiceBridge`; actual compressed/uncompressed tone source, special metronome level `C9C7`; no hard-coded external drum remapping. |
| C Song header `B4BA` → physical `234BA` → native offset20; stable event origin `B451`; allocator tail `B4DB` | Live adapter uses `B451` for event origin; original recording/replay comparison catches tail misbasing. Native index283 and event payload1A00 are bounded. |
| Saved initial tempo native36 ↔ C `B4D0`; callbacks `418A/41A1` and scaler `4561` in normal C view | `40+2×code`, code0..69. Root research map agrees with runtime adapter; original replay timing tests. No unsupported timed-tempo event grammar is inferred. |
| C timer `4B11`, CSI/O `0995`, ASCI0 `0870`; A/B Timer Overflow `1F84` | Existing boot/timer/panel maps and device tests. Current A/B:C clocks are 12:5 MHz; older 4 MHz C captures are historical. CSI/O internal receive nominal 2,560 cycles = 512 µs at 5 MHz, plus firmware overhead. |
| C floppy portsE0..E3, GCR symbol ROM offsetF5AD (32 bytes), ID offsetF5CF (156) | `FloppyController::codec/read/write`, original firmware Save/Load/Delete/Format/protection/no-media tests. MCU firmware handles GCR decoding and the filesystem; `.img` stores 78×12×256 decoded sectors (239,616 bytes). |
| C floppy helpers `5FDB` (MMU readback), `5F62` (ASCI1 retained RDR), `5E34` (DMA setup) | Existing original-ROM traces in `virtual-floppy-plan.md`; board/MMU/UART/DMA implementation and native-operation regression. Disk-bank PC references require their bank context. |

The project-root `firmware-function-map.md` was cross-read as a research reference.
Its most recent normal-view Song dispatch/serializer audit and explicit unknowns
are consistent with this exporter: notes, controllers, programs and bend are
supported; channel-pressure/SysEx/timed-tempo storage is not guessed. Older
sections in that research map retain their own historical/candidate qualifiers.
The map is not duplicated or silently rewritten inside the emulator. This pass
does **not** establish an exhaustive whole-ROM call graph or independently
re-disassemble every previously catalogued function. Native mode/channel
remapping and exact hardware drum gates remain BETA evidence limits.

## Documentation reconciliation

Reviewed README and every document in `docs/`; current runtime bindings were
cross-referenced with their source and associated tests. The historical timer,
display, panel, host-input, dry-audio and early JUCE checkpoints now explicitly
point here instead of implying their old capability counts still apply.

Corrected current state bound (512 KiB, not 96 KiB), optional media inclusion,
publication on audio/idle work, ordinary audible playback, all 39 physical caps,
two sliders, four top-level menus, rhythm part observation, optional reverb,
bidirectional SysEx, and native floppy Save/Load. Current C clock is 5 MHz;
old captures remain historical measurements. Whole-project coverage and physical
fidelity are not inferred from individual 100% helper coverage results.

## Validation scope and remaining limitations

See [measured coverage](test-coverage.md) for exact totals and reproducible commands.
Public unit/component, private firmware/processor and ASan/UBSan results are
reported separately. The sanitizer runtime on this Mac does not support leak
checking; `detect_leaks=0` is explicit, so this is not a leak-clean certification.
A Debug ROM-test outer wait was raised from 3 to 20 seconds for instrumented CPU
execution; production ROM-read deadlines remain unchanged.

The CLI is a user-selected trusted executable. The watchdog terminates the
immediate process; a program that creates descendants retaining the output pipe
is outside the tested single-process CLI contract. File operations are bounded
in allocation, not universally cancellable OS I/O. Filesystem preflight/hash/lock
checks reduce accidental conflicts; they do not claim resistance to an adversary
replacing directory components between every syscall. These residual boundaries
are explicit rather than a claim of complete security or realtime isolation.

The host MIDI output buffer may allocate, Machine/renderer work can still allocate
on its worker, and published battery state still copies 32 KiB at work boundaries.
Changing these ownership contracts without measured benefit is deferred. No
synthesis/envelope/voice-stealing changes were justified by this pass. Physical
LA32 timing/output fidelity, DAW Tools acceptance, native musical-data persistence
acceptance and actual Windows execution retain their existing status.

## Completed release verification

- 23 public CTest suites pass; the owned-ROM case explicitly skips without inputs.
- Separate original-ROM processor and MIDI-output/Tools integration runs pass,
  including real FluxEngine and the new metadata protections. CoreMIDI server
  absence remains an explicit skip; no direct-port/DAW acceptance is inferred.
- ASan+UBSan: 22 core suites and the JUCE component suite pass, with leak
  detection explicitly unavailable. Make/device/Python checks pass.
- LLVM: 40 measured runtime files; public-only 67.33% lines / 54.20% branches;
  combined 90.05% lines / 76.27% branches. Source fingerprints match all 102
  current C++ source/header files; no nonzero profile/source mismatch.
- 0.1.24 AU, VST3 and Standalone bundles build and pass strict ad-hoc signature
  checks with six license notices. Normal release AU has no LLVM profile runtime.
  No plug-in is installed into the user's host directories by this pass.

The 0.1.24 audit did not count native All round trips as accepted. That finding
is superseded by the separate 0.1.25 original-ROM validation linked above.
