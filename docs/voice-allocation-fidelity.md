# Voice allocation and release fidelity

## Natural completion feedback (0.1.17)

User testing of Mergatroid after 0.1.16 still found missing or truncated parts.
Counting starts did not catch this: a full baseline capture dispatched and
started 1,714 notes, but the firmware was still cutting some gates very short.

The renderer could finish a one-shot while the CPU still considered its
hardware slots occupied. At approximately 720 ms in Mergatroid, context 0's
BassDrum2 was inactive in the renderer while physical slot 0 remained busy:
CC40 = 20, CC81 = 00. The old shim only acknowledged completion while firmware
waited at 68CB/68D0 to recycle a slot; natural ends never returned. Supplying
status 01 at 0400 with EXTINT let the original interrupt handler change CC40
to 80 (free). No firmware RAM write or ROM patch was needed.

The fix reports a Poly's final partial deactivation with context and dispatch
generation. A fixed array carries notifications back to the Machine. At the
original 214E idle boundary, after ownership writes have committed, the shim
finds still-allocated physical slots owned by that completed context and
reports `(slot + 1) & 31` through 0400/EXTINT. Generation and owner checks reject
stale completions, including a context replaced after its interrupt was queued.
The original firmware frees its own slots. Muted/cancelled/expired contexts
also complete; pending allocation cannot prematurely report completion.

The host interleaves CPU execution and rendering in at most 1 ms intervals so
natural feedback arrives before a later allocation pass. The worker writes up to 256 stereo frames at a time
to a preallocated 32,768-frame FIFO. Short callbacks use only the frames
they produce. Stream and generation changes mark new runs in the FIFO. Stream/reset clearing retains or
discards feedback according to whether the same Machine still owns the voices.

### Mergatroid measurements

Matched native first-25-second windows, including Start settling, using the
same private ROMs and original firmware. Gate duration means observed start
to firmware gate-off, not the length of the rendered release tail.

| Measurement | 0.1.16 | 0.1.17 |
| --- | ---: | ---: |
| Requested / started notes | 526 / 526 | 526 / 526 |
| Clavitroid gates shorter than 10 ms | 57 | 5 |
| Clavitroid median gate | 38.7 ms | 72.7 ms |
| Electric Piano median gate | 6.3 ms | 368.8 ms |

These are regression measurements, not a claim that every short gate is
incorrect or that the new lengths are exact physical-hardware timings.
The new 90-second capture accounts for **1,716 / 1,716** starts, with zero
pending/expired requests and at most **32 partials**. The additional completion
interrupts change CPU scheduling slightly; old and new captures compare to
their own firmware requests. Eight ten-second excerpts now account for
1,334 / 1,334 starts; longest measured wait is 9.094 ms.

The actual JUCE processor plays demos 2/3/7 at 48/96 kHz. Mergatroid runs
25 seconds before Stop, with 513 / 513 starts per rate, no expired starts,
underruns, dropped blocks or generation resets. Native and host Start
scheduling differ; the tests use their own request counts.

Two independently published hardware recordings were used for objective
timing, spectral-envelope and waveform comparisons:
[DearHoney's own D-20 recording](https://www.dearhoney.idv.tw/midi-music/collection-of-sound-module-demos/)
and [Avtandil's D-20 page](https://avtandil.narod.ru/d20e.html).
Their gain, analogue recording paths and mastering are not calibrated. Rhythm
transients align closely; low/mid spectral and envelope differences remain.
There is no subjective listening claim from these automated comparisons and
no EQ or gain change to force a match. Both builds can briefly exceed unity
in the floating-point mix (peak approximately 1.25); output calibration remains
open. The matching 101-byte logarithmic level table was found in A/B ROM at
flat offset D08D; there was no evidence to arbitrarily halve its gain curve.
Recordings and generated captures are ignored analysis files, not bundled.

### Validation and limits

Fourteen CTest suites pass, including stale-generation/IRQ/owner checks and
the 8 kHz/8,192-frame packet regression. Original-ROM tests cover full
Mergatroid, all demo excerpts, reverse same-key releases, 32-partial pressure,
muted contexts, original pedal hold/up with completion feedback, live
controllers, master/MIDI settings, sequencer and BOSS reverb programs/impulses.
Make/device/Python checks and actual editor/processor tests also pass.

```sh
python3 -m tools.transport_probe --firmware-dir "..." --wave-dir "..." \
  --reverb-rom "..." --runner build/juce/d20_completion_rom_test
```

Optionally set `D20_COMPLETION_CAPTURE` to a local output path for raw
32 kHz stereo float32 samples. Private ROMs remain external.

Both allocators still exist. Completion currently frees a context's physical
slots when the whole rendered Poly ends, rather than reproducing each
physical partial's independent ramp/end time. The older forced-recycle
acknowledgement remains to avoid circular waits during reuse. This is a
measured integration correction; exact LA32 slot, envelope, analogue-output
and voice-stealing equivalence remain open. Logic listening acceptance of
0.1.17 is pending.

## Previous allocation/release correction (0.1.16, historical measurements)

Listening to ROM Play exposed missing notes and short/cut-off tails. The
original CPU dispatch was reaching our bridge, but the renderer could return
from allocation without starting a voice. Our direct adapter treated that as
success and never retried it. The renderer also retained scaffold reserve/
assignment defaults and received releases by part/key instead of context.

## Measured result

Using the same cold boot, selection, settled Start and ten-second playback
window for each ROM demo (including the small Start-button settling interval):

| Demo | Firmware starts requested | Renderer starts before | Renderer starts after |
| --- | ---: | ---: | ---: |
| Macho Memory | 171 | 171 | 171 |
| Jah May Kah! | 194 | 169 | 194 |
| Sugar Plum | 142 | 128 | 142 |
| My Brother | 34 | 31 | 34 |
| Folk | 91 | 80 | 91 |
| Bumble Dee | 283 | 260 | 283 |
| Mergatroid | 208 | 208 | 208 |
| Dinner Set | 204 | 196 | 204 |
| **Total** | **1,327** | **1,243** | **1,327** |

The measured integration loss fell from 84 starts to zero in these excerpts,
with no pending, expired or cancelled requests at the measurement point.
The pool remains **32 partials**. Longest native allocation wait was 8.75 ms;
this is a measured preview result, not a physical-hardware timing guarantee.
The actual JUCE processor independently plays demos 2 and 3 at 48/96 kHz,
with every dispatched start accounted for, no expired requests, no underruns
and no audio-generation resets. Host-controlled Start timing gives slightly
different excerpt counts from the native harness; comparisons use each
harness's own firmware request count.

These are excerpt tests, not complete-song or physical audio comparisons.
Other waveform, envelope, voice-stealing and timing differences remain possible.

## Firmware settings and identity

- **C005 + 16p** is the effective Timbre assignment mode for melodic part p.
  A real panel edit to Assign Mode 4 produces raw 3 in the note snapshot.
  Raw values 0..3 map directly to single/last, single/first, multi/last and
  multi/first. Owner's Manual Vol.2 p.100 describes those four combinations.
- **C998..C9A0** are the nine effective partial reserves, with bookkeeping bit
  7 removed. Original cold-boot writes and the final RAM snapshot agree on
  `{4,6,4,4,4,4,0,0,6}` (sum 32). The observer forwards valid snapshots and
  filters transient over-budget copies; on-start snapshots and host stream
  initialization also apply the current settings.
- The existing bridge's **CB80/CBA0/CB20/CBE0** tables identify a firmware
  note context in 0..31. This is not claimed to be a direct Munt partial index.
  CBE0 release gates target that context's Poly. A valid-key CB80 replacement
  is marked as forced reuse; an invalid-key/sentinel clear remains a normal
  release and respects the pedal. Treating every clear as a forced steal was
  caught and corrected by the original sustain regression.

## Renderer changes

Munt's D-20-only adapter now consumes the original assignment/reserve settings.
A Poly carries its firmware context, so reverse-order releases of overlapping
same-key voices cannot accidentally release an earlier matching key. New
contexts detach older release tails even if the replacement is muted or must
wait. Forced reuse bypasses pedal hold for that context; normal note-off keeps
Munt's sustain/one-shot behavior.

A fixed array of at most 32 pending snapshots retains starts while abort ramps
free partials. Retries run around short render chunks, in timestamp order,
without advancing the firmware independently or allocating queue storage.
An already-arrived release is applied when the delayed voice starts; forced
reuse/reset cancels the pending request. A roughly 100 ms safety limit counts
an expired request rather than allowing an indefinite backlog. Diagnostic
failure counts are allocation-wait attempts, not lost-note counts; requested,
started, muted, deferred, cancelled, pending and expired counts distinguish
those outcomes. The worker publishes these counters for automated checks.

Retries preserve the original tone and note-start pitch/assignment while
keeping newer volume, bend, hold and modulation settings current. Stream
reset clears both active voices and pending starts. Normal core profiles
retain their existing allocation behavior; the new busy-ramp guard is active
only inside the explicit D-20 dispatch context.

The firmware and Munt still have separate allocators. Full physical LA32
partial-slot mapping and completion/IRQ timing remain future fidelity work;
the existing preview acknowledgement model is unchanged. This increment fixes
confirmed discarded dispatches and context identity, rather than claiming
bit-exact hardware allocation/envelopes. CPU ROMs/RAM are not patched.

## Validation and reproduction

- Fourteen CTest suites and the Make/device/Python suite.
- Original-ROM demo excerpts, exact dispatched/started accounting, <=32 peak
  partials, bounded delay, Stop/Exit and finite audio.
- Reverse-order same-key releases, Multi Assign overlap, pedal hold/up,
  32-partial pressure with an early-arriving note-off, intentionally muted
  tones and muted replacement of a held context.
- Original panel assignment mapping and original cold-boot reserve writes;
  synthetic reserve range/sum/deduplication/immutability checks.
- Original part/controller, master-tune/MIDI, sequencer and BOSS reverb tests.
- Actual editor/processor tests, including ROM demos at both 48 and 96 kHz.

```sh
python3 -m tools.transport_probe --firmware-dir "..." --wave-dir "..." \
  --runner build/juce/d20_voice_fidelity_rom_test
```

The test accepts the existing optional `--reverb-rom` argument too. Supplied
ROMs remain private and are not included in the repository or bundles.
Use ROM Play on 0.1.16 in Logic for the listening comparison. Enter it by
holding Enter, pressing Sequencer, then releasing Enter; Number 1..8 selects
an individual demo, A/B selects the chain, and Start/Stop/Exit operate normally.
