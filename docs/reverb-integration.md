# D-20 reverb integration (0.1.13)

The firmware controls and optional BOSS program-ROM path are connected. The
R15179879 dump of the original Roland reverb program ROM matches the known
32 KB part and passes the original-program tests below. Eight distinct
program responses, time/level changes, post-impulse tails, send routing and
host restart clearing are verified. Physical D-20 sound/mix comparison and
Logic listening/project acceptance remain. Without the separate program ROM,
the original six-chip set continues to play dry; no MT-32 approximation is
substituted.

## Hardware and program identity

D-20 Service Notes pp.3, 8 and 19 show the separate IC32 reverb gate array
(HG61H20R36F) and IC33 program ROM HN623257PZ20, Roland part R15179879.
The tone/preset and PCM ROMs do not contain this seventh program image.
The D-10/D-110 MAME driver lists the same part as a 32,768-byte BOSS region:
SHA-1 `17bd2887711c5c5458aba6d3be5972b2096eb450`.
Di-111's pinned ROM manifest identifies its MD5 as
`253105885d590332a802157a0e609e59`. The verified local dump's SHA-256 is
`19bf91923bb3145839183fe84976032d336e85a1ee3fd693c1232904d9096099`;
the production loader checks that full digest.

References:

- Roland D-20 Service Notes, original June 1988 schematic and parts list.
- [MAME D-10/D-110 driver](https://github.com/mamedev/mame/blob/master/src/mame/roland/roland_d10.cpp).
- [Pinned Di-111 ROM manifest](https://github.com/luginf/Di-111-synth/blob/72cb03e29a58181327355dd5d50b40a0b67f0bc8/docs/roms.md).
- [Pinned BOSS interpreter](https://github.com/luginf/Di-111-synth/blob/72cb03e29a58181327355dd5d50b40a0b67f0bc8/munt/mt32emu/src/BossEmu.cpp).

## Firmware observations

Verified by executing the supplied A/B 1.12 and C 1.11 firmware, without ROM
patching or direct test writes into running firmware memory:

| Source | Meaning | Observation |
| --- | --- | --- |
| C995, low seven bits | Reverb Type | 0–7 are the eight programs; 8 is OFF. |
| C996, low seven bits | Reverb Time | 0–7; firmware displays 1–8. |
| C997, low seven bits | Reverb Level | 0–7. |
| C000 + part × 16 + 6 | Melodic part reverb switch | 0 = dry; 1 = send to reverb. |
| C090 + rhythm setup offset + 3 | Rhythm key reverb switch | Captured with each firmware-selected drum voice. |
| Panel row 0, column 2 | TUNE/FUNCTION | Opens Master Tune, then Memory Protect, Split Point, Reverb Type, Reverb Time, Reverb Level via Display Up. |

Bit 7 in the effective global bytes is firmware bookkeeping; it is removed
before range checking. Initial Multi settings are 3/4/4; the initial
Performance patch selects 2/5/3. Changing Multi settings to 4/5/5, leaving the
menu and warm restoring battery RAM preserves 4/5/5. Switching to Performance
and back restores the two modes' respective effective settings. Timbre Reverb
Switch OFF survives the original protected Write procedure and warm restore.

The observer emits immutable, deduplicated, timestamped settings. The worker
renders up to each change before applying it. Every new host stream also
applies the current firmware snapshot, covering edits made while playback
was stopped. Notes retain existing timing and tone/controller translation.

## Signal path and restart behavior

The renderer installs the BOSS ROM before opening its D-20 profile. With a
ROM it preallocates all eight program models on the worker. The dedicated
D-20 entry point accepts native mode/time/level values and uses only those
ROM models. OFF selects no wet processor and leaves dry sound available.
Melodic patch switches and per-key rhythm switches select dry versus reverb
send buffers; the existing BOSS wrapper processes the send and the existing
output stage mixes dry and wet before host-rate conversion.

Host stream reset immediately clears partials, controllers, every program's
reverb history and the sample-rate converter. The next stream reapplies
current global settings. No active voices or wet history are saved in host
state; existing ROM-folder and battery-RAM persistence is unchanged.

The inherited bank ordering, BOSS bus scaling and dry/wet gain are the
current implementation, **not a claim of a measured physical D-20 match**.
Per-timbre switch changes follow the renderer's note/cache behavior; hardware
behavior for switches changed during sustained notes still needs comparison.

## Optional ROM loading and activation

Place the privately supplied 32 KB dump in the selected **Preset folder**.
As of 0.1.27, only that folder is searched; the historical sibling `D10roms`
fallback has been removed. Firmware ROMs likewise use the selected firmware
folder.
Common dump filenames are:

- `r15179879.ic6.bin`
- `r15179879-hn623257pz20.ic33`
- `r15179879.bin`
- `r15179879-3.BIN`

The loader identifies the ROM by size and SHA-256, so any filename works.
With no matching dump, it runs dry. If a file uses one of the known names
and fails validation, the loader reports the size or checksum error.
No files are downloaded, written beside external ROMs, bundled or saved in
host state. Reload the ROM folders after adding the program; ordinary warm
boot retains the already loaded images. The editor reports whether the BOSS
ROM is loaded. At the original 0.1.13 checkpoint, TUNE/FUNCTION increased wired caps from
32 to 33. All 39 caps are now connected; see [master controls](master-controls-midi.md)
and [SysEx operation](sysex-midi.md).

## Validation and remaining work

`reverb_bridge` checks bookkeeping flags, OFF, endpoints, invalid values,
deduplication and immutable events. `boss_reverb` executes newly written test
microcode to check stereo bus conversion, eight mode banks, time/level address
banks, chunk equivalence and clearing delay memory. This test program is an
original simple delay, **not Roland data or a D-20 reverb approximation**. It
is never installed in the plugin or accepted by the production ROM loader.

The private-ROM regression exercises actual firmware menu edits, mode changes,
global restoration, protected timbre Write/restoration and rhythm snapshots.
It checks the inherited renderer's dry/send/wet separation and program
switching with both the synthetic test program and the verified original ROM,
including restart silence at 32/44.1/96 kHz. A tiny resampler numerical floor
(~1e-34 total energy) is allowed; direct 32 kHz and raw-stream resets are
exactly silent. Host-worker tests verify initial/restart configuration
synchronization. JUCE tests cover absent, wrong-size and wrong-checksum
optional ROMs; historical private processor runs also loaded the valid original ROM via
the former sibling fallback, exercised audio and captured the real editor.
The current public regression verifies that a candidate in a sibling `D10roms`
folder is ignored; ROM size/checksum checks in the selected folder remain.

The original reverb microcode produces a small deterministic idle output in
the five room/hall/plate programs after activation. Dry-send isolation compares
the complete wet waveform against an equally configured no-signal run, rather
than mistaking that baseline for leaked tone audio. Clearing a host stream
also deactivates the D-20 renderer, so neither old voices nor that idle output
runs before a new voice. Natural reverb tails continue after normal note-off.

The original-ROM impulse test renders four seconds per response, subtracting
the identical no-input baseline. All eight programs have distinct responses,
nonzero post-100 ms tail energy, zero signal at Level 0, increasing energy from
Level 3 to 7, and different waveforms at Time 1 versus 8. Delay-program energy
can stay constant as delay time changes; the test compares waveforms, not just
energy. This validates program execution and parameter selection, not measured
analogue gain, noise or hardware decay specifications.

Run with the six original ROMs:

```sh
python3 -m tools.reverb_probe --firmware-dir "..." --wave-dir "..."
```

Run the same regression plus the original-program impulse tests with R15179879
(the tool requires the known size/SHA-1):

```sh
python3 -m tools.reverb_probe --firmware-dir "..." --wave-dir "..." \
  --reverb-rom "/path/to/r15179879.ic6.bin"
```

Validation passed locally: all 12 CTest suites, the Make regression suite,
the private-ROM reverb regression with both original and synthetic programs,
the original-ROM impulse test, and actual JUCE processor/editor checks with
BOSS audio at 44.1/96 kHz, note release, repeated stop/restart and no underruns.

Remaining acceptance: Logic listening and project save/reopen, followed by a
physical D-20 comparison for exact program identity/decay timing, mix gain,
bus scaling, idle noise and program-change tails. Do not mark the reverb
milestone hardware-matched before those comparisons.
