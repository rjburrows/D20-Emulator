# Upstream source and reuse

Version 0.1.38 also applies a checked, private JUCE 8.0.15 MIDI boundary
integration without editing the supplied checkout. See [native MIDI boundary](native-sysex-boundary.md)
and [the JUCE integration notice](../patches/juce-8.0.15/NOTICE.md) for modified
files, exact scope, licensing and reproduction. It does not change firmware.

Di-111 is the reference for splitting firmware execution from LA synthesis.
The initial repository imports its 8097BH interpreter and generated opcode
tables verbatim. A documented local peripheral patch now adds Timer 1 overflow
interrupts and reset-relative timing; the instruction decoder and generated
opcode bodies remain unchanged. The ADC now also restores an optional input
callback from the MAME source, with the unbound-zero default retained.
A default-zero board pin-read override mask now lets the D-20 adapter supply
its abstracted P1.2 synchronization clock independently of the output latch.
Other pins and unconfigured CPU users retain the imported latch behavior. The D-20 bus and ROM checks are local to this project.

| Component | Decision |
| --- | --- |
| Di-111 native MCS-96 CPU | Imported from `plugin/Source/native`. The D-20 probe wires its own bus to the existing CPU callbacks. |
| Di-111 D-110 bus, RAM mirror, and note watcher | Use as implementation references. D-20 addresses and voice events require their own firmware traces. |
| Di-111 munt and BOSS renderer | Reuse the vendored engine at M2. Start with the verified shared PCM image. Validate the D-20 preset and wave metadata and reverb program before enabling hardware-matching modes. |
| Di-111 JUCE shell, LCD, and MIDI | Use its CMake target and processor/editor lifecycle for VST3 and Standalone. Port reusable block processing and state/MIDI plumbing behind a shared D-20 machine interface. Verify the LCD controller before reusing its device model. |
| EmulatorKit libz180 | Imported its CPU and opcode generator for the C-board reset probe. The callback user data uses per-instance pointers. The opcode implementations are unchanged. See [the import notice](../third_party/libz180/NOTICE.md). |
| MAME D-10 and Z180 implementations | Use the D-10 board map as a comparison for the D-20 main board. Use MAME as a second reference for Z180 instruction behavior, peripheral timing, and interrupt handling. |
| Project firmware research and FluxEngine | Use the firmware map and disk captures as evidence and test fixtures. Consult FluxEngine's D-20 disk support for the image conversion path. |

- [Pinned Di-111 source](https://github.com/luginf/Di-111-synth/tree/72cb03e29a58181327355dd5d50b40a0b67f0bc8)
- [MAME D-10 driver](https://github.com/mamedev/mame/blob/master/src/mame/roland/roland_d10.cpp)
- [MAME Z180 implementation](https://github.com/mamedev/mame/tree/master/src/devices/cpu/z180)
- [Pinned EmulatorKit Z180 source](https://github.com/EtchedPixels/EmulatorKit/tree/b145b9003d94af73f92cca7f73c0ab1c6be6951d/libz180)
- [FluxEngine](https://github.com/davidgiven/fluxengine)
