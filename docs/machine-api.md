# Shared firmware machine API

`src/machine.h` exposes the C++17 `d20::Machine` bring-up interface. It has
no JUCE, AppKit, JSON, stdin/stdout or filesystem dependency. `Firmware`
contains the assembled 64 KiB A/B image, 64 KiB C image and 128 KiB preset
image. Existing loaders validate private chip dumps before construction.
The machine copies these images and owns all mutable CPU/device state.
Copying and moving a machine are disabled because CPU callbacks reference
its internal board objects. Separate machines have separate RAM and clocks.

```cpp
d20::Machine machine(firmware);
machine.runUntil(6 * d20::Machine::ticksPerSecond);
auto screen = machine.snapshot();
machine.setPanelSwitch(3, 5, true); // Multi/Perf, SW13
machine.runUntil(73'440'000);        // Release after 120 ms
machine.setPanelSwitch(3, 5, false);
machine.runUntil(96'000'000);
```

## Execution contract

- Use one owner thread per instance. Queue UI actions onto that thread;
  concurrent method calls are not supported.
- Targets are absolute 12 MHz master ticks. A/B uses its reported oscillator
  cycles; C uses a 12:5 rational conversion (5 MHz), retaining fractional phase. The next board is always the
  one with the earlier clock, with A/B winning ties.
- `runUntil` stops when both boards have reached or passed the target.
  Instructions are atomic, so the returned clock may overshoot. Use absolute
  targets calculated from the caller's own timeline rather than adding each
  block to the returned clock. A past target is a no-op. Host sample-to-tick
  conversion and bounded block transport are implemented above this API.
- An unmapped access or unsupported emulation mode produces a sticky fault
  string in `snapshot()`. Subsequent runs stop until reset. Constructor/reset
  allocation failures and invalid switch coordinates can throw exceptions.
- `snapshot()` returns owned LCD RAM/glyph state, PCs, counters and fault text.
  Modifying or retaining a returned snapshot cannot affect execution.
- `reset(false)` clears volatile and battery RAM and recreates devices/clocks.
  `reset(true)` recreates execution while retaining battery RAM. Firmware may
  restore the previously selected Performance mode; a warm reset does not
  force Multi mode. Both reset variants release panel switches.
- `batteryRam()` returns a copy. `Machine(firmware, retainedRam)` copies a
  supplied battery-RAM image into a fresh machine before the original reset
  vectors execute. It restores power-cycle data, rather than in-flight CPU,
  active-note or sequencer state. Host serialization lives above this API.

## Shared implementation and verification

`machine_boards.h` holds the existing board bus/device implementations;
`machine_internal.h` holds `detail::LinkedMachine`, the common instruction
scheduler and serial link. The public API wraps that scheduler with lifecycle
and fault handling. `reset_probe.cpp` uses the same internal scheduler so its
existing detailed firmware assertions and JSON trace remain available to the
native harness. Probe-specific scripts, acceptance assertions and output stay
outside the public API. CPU opcode/decoder sources are unchanged.

`make test` checks synthetic execution, ROM copying, independent instances,
chunk equivalence, reset, input bounds and sticky unmapped-I/O faults, as well
as the existing board/device suite. `make machine-probe` uses validated private
ROMs to check cold/warm/cold boot, retained tone data, retention of Performance
mode, three panel toggles before and after warm reset, whole/chunked execution
agreement and isolation from a second running machine. Existing cold/warm
interactive harness tests remain separate regression checks.

## Host integration boundary (current)

The Machine is synchronous and must stay on its owner thread. Its callbacks,
serial queues, reset and snapshots can allocate; none belongs in the realtime
audio callback. `HostSession` supplies bounded SPSC transport, sample-clock
conversion, worker ownership and immutable state/view handoff. Normal realtime
`processBlock` does no Machine, filesystem or worker-mutex access. Explicit
host offline rendering can wait for completion. JUCE's host MIDI output buffer
may allocate when output events are added; the callback is not claimed to be
universally allocation-free.

`queueMidi()` accepts up to 4,096 queued bytes, serialized at 3,840 master ticks
per byte; an optional post-F7 gap supports paced file import. `setMidiOutputHandler`
observes original UART bytes. The host returns ordinary MIDI plus SysEx, while
an optional direct MIDI port sends SysEx only. Original firmware owns input
routing, sequencer playback and transfer protocols.

`toolsMemory(generation)` makes one immutable owner-thread capture of 32 KiB
battery RAM, 16 KiB fixed RAM, 96 KiB C physical RAM and 128 KiB preset ROM.
It records ticks/generation without stepping CPUs or changing RAM. It is an
inspection format, not a CPU restore format. `ticks()` returns only the current
owner-thread clock, avoiding a full LCD/diagnostic snapshot in scheduling loops.

`insertFloppy`, `ejectFloppy`, `floppyBytes` and dirty state expose owned media
through the register-level GCR-byte model. The firmware performs sector decoding
and filesystem operations. External `.img` files hold decoded sectors; see
[the floppy boundary](virtual-floppy-plan.md). Media changes are serialized on
the owner. Cold/warm reset retains mounted image/protection but recreates drive
state. The existing native harness and firmware tests remain available.

AU/VST3/Standalone share this Machine and worker. Logic boot, sound/controller
and retained-mode checks have user acceptance; current Tools DAW checks,
full musical-data persistence round trips, physical floppy exchange and Windows
host validation remain separate. See [the audit](validation-audit.md),
[host transport](host-midi-transport.md), [SysEx](sysex-midi.md) and
[state persistence](session-persistence.md).
