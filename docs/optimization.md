# Optimization checkpoint — 0.1.35

This pass removes repeated work without changing firmware execution, audio
processing, MIDI events or the saved Rhythm Setup / per-key Write workflow.

## MIDI batch export

The immutable preset ROM is validated once within each export operation rather
than once for every pattern. Each separate operation still validates its input;
there is no global cache or validation bypass. Cancellation remains per file.

On this Mac, Release builds, 25 measured runs after one warm-up:

| 64-pattern conversion and SMF encoding | Before | After |
| --- | ---: | ---: |
| Median, excluding disk I/O | 43.3957 ms | 2.45487 ms |
| Total output bytes | 247345 | 247345 |

This is approximately 17.7 times faster for the measured conversion workload.
The concatenated 64 MIDI files have the same SHA-256 before and after:
`3c8f822149b7ceb3df9dac7d9868b4eec72cb04cb43cd0730d885a51eb92b2f6`.
Both captures reach tick 72000003 with 3444929 main and 3486029 sequencer
instructions. This is an export measurement, not an audio CPU measurement.

Reproduce from the repository root using your owned, verified ROM directories:

```sh
c++ -O3 -std=c++17 -Isrc tools/export_benchmark.cpp build/juce/libd20_tools.a build/juce/libd20_machine.a -o build/export-benchmark
python3 -m tools.panel_controls_probe --firmware-dir FIRMWARE_DIR --wave-dir PRESET_DIR --runner build/export-benchmark
```

## Front panel

The refresh timer still collects current state. The panel now repaints only
changed LCD contents/custom glyphs, firmware lamps, activity lamps, floppy
activity and keyboard feedback. Readiness transitions repaint panel labels.
Activity lamps still expire after 180 ms; the floppy lamp retains its 250 ms
hold. Hiding/showing the keyboard retains its full layout repaint.

LCD-only damage no longer traverses the keybed's gradients and key shadows.
The editor timer also stops invalidating the entire window; child controls
continue to repaint their own changes. Layout changes explicitly repaint.

| Offscreen panel paint median, 40 samples | Before | After |
| --- | ---: | ---: |
| Full frame | 10.442 ms | 10.1435 ms |
| LCD rectangle only | 1.32596 ms | 0.883291 ms |

These are individual paint costs, not a prediction of overall CPU use. Stable
panel state no longer requests periodic panel/full-window repainting.

Full-frame rendering remains available for initial display, window exposure
and layout changes. The optional offscreen benchmark exercises both paths:

```sh
D20_TEST_PAINT_BENCH=1 build/juce/plugin/D20ShellTest
```

The test compares a damaged-region render against a fresh full render and
allows at most one RGB quantization level inside the LCD rectangle (also
present in the baseline JUCE clipped-gradient renderer), with no differences
outside it. It also checks LCD text, custom glyph and enable changes, while
ignoring address-only writes. Timings exclude OS composition and Logic Pro;
no DAW CPU reduction is inferred from them.
