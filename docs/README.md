# D-20 documentation

The three emulators run original Roland firmware using ROMs supplied by the user. The firmware handles instrument operations such as panel edits and MIDI messages. Each project's host adapter connects its emulated instrument to the editor, audio outputs and host session. The sound hardware differs by model.

The D-20 couples firmware-controlled parts, rhythm and sequencer operations to LA synthesis. The optional BOSS program ROM supplies reverb. Use native floppy Save/Load to recover a sequence.

Start with [First sound in the project README](../README.md#first-sound).

## Using the instrument

- [Installing D-20 Emulator](installation.md)
- [Interface and ROM loading — current through 0.1.24](interface-and-rom-loading.md)
- [Schematic D-20 front panel (0.1.2)](front-panel-preview.md)
- [Master controls and MIDI menu (0.1.15)](master-controls-midi.md)
- [Session persistence — version 1, current through 0.1.24](session-persistence.md)
- [Saved-state audio and Core Audio investigation (0.1.37)](restore-audio.md)
- [Bidirectional SysEx and MIDI OUT (0.1.18)](sysex-midi.md)
- [Incoming SysEx playback — 0.1.36](sysex-input.md)
- [Sequencer, rhythm and transport (0.1.14)](sequencer-transport.md)
- [Virtual floppy operation and FluxEngine requirements](virtual-floppy-plan.md)
- [Tools exports (0.1.33)](tools.md)
- [D-110 export: hardware target and validation](d110-export.md)
- [D-20 Performance to D-110 Patch export (0.1.29)](performance-export.md)

## How the emulator works

- [Shared firmware machine API](machine-api.md)
- [JUCE integration shell](juce-shell.md)
- [Firmware part parameters (0.1.7)](part-parameter-bridge.md)
- [Dry LA32 audio integration (0.1.5 preview)](dry-audio-integration.md)
- [Firmware rhythm audio (0.1.8)](rhythm-audio.md)
- [D-20 reverb integration (0.1.13)](reverb-integration.md)
- [Voice allocation and release fidelity](voice-allocation-fidelity.md)
- [Host sample clock and MIDI input (0.1.2 historical checkpoint)](host-midi-transport.md)
- [Native MIDI SysEx assembly — 0.1.38](native-sysex-boundary.md)
- [Native Song/All layout and round-trip validation — 0.1.25](native-all-layout.md)
- [Optimization checkpoint — 0.1.35](optimization.md)
- [Upstream source and reuse](upstream.md)

## Validation and development

Public tests use synthetic inputs. ROM-backed checks exercise the firmware. Host and physical-hardware observations apply to the versions and setups recorded in each report.

- [Testing and evidence limits](testing.md)
- [C++ test coverage measurements](test-coverage.md)
- [Optimization and validation audit — 0.1.24](validation-audit.md)
- [Public-readiness review and 0.1.38 follow-up](release-readiness.md)
- [External MIDI OUT regression](external-midi-output-tests.md)
- [Building macOS and Windows packages](packaging.md)
- [Development plan](development-plan.md)

## Historical checkpoints and investigations

- [Development history through 0.1.37](history.md)
- [Boot display and CSI/O reverse mapping](boot-display-mapping.md)
- [C-board timer reverse mapping](boot-timer-mapping.md)
- [A/B Timer 1: from startup banner to Part1](boot-timer1-mapping.md)
- [Panel switch, warm boot and internal-battery input](panel-and-battery-mapping.md)
- [D20Tools integration proposal](d20-tools-integration-plan.md)
