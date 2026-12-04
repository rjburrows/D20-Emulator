# D20Tools integration proposal

Review date: 2026-11-14. Initial review followed by the 0.1.22 implementation
of items 1-4. See [Tools operation and validation](tools.md) for shipped behavior
and remaining evidence limits. In-DAW acceptance is deferred by user request.

## Agreed scope

Add a top-level **Tools** drop-down beside Config, SysEx and Floppy. First focus:
inspection, reports and DAW-ready MIDI export. Sources include external files,
mounted floppy files and the current emulator instance. Initial operations are
read-only inspection/export; loading selected records into the emulator is later.
Existing persistence acceptance and physical floppy work remain on the roadmap.

## Repository reviewed

[rjburrows/roland-d20-tools](https://github.com/rjburrows/roland-d20-tools), main
observed at `6407d918cac3b883acca0d6f6e707d6d7a810407`. A separate local checkout
was older (`af4478f`, Nov 6);
its Song/All placeholders do not describe current GitHub functionality.

Reviewed current README, architecture, CLI dispatch, packaging, Song/controller
evidence, and core/song/pattern/preservation source. Sources:

- [Architecture](https://github.com/rjburrows/roland-d20-tools/blob/6407d918cac3b883acca0d6f6e707d6d7a810407/docs/architecture.md)
- [CLI](https://github.com/rjburrows/roland-d20-tools/blob/6407d918cac3b883acca0d6f6e707d6d7a810407/src/roland_d20_tools/cli.py)
- [Song evidence and limits](https://github.com/rjburrows/roland-d20-tools/blob/6407d918cac3b883acca0d6f6e707d6d7a810407/docs/song-wip.md)
- [Controller/bend evidence](https://github.com/rjburrows/roland-d20-tools/blob/6407d918cac3b883acca0d6f6e707d6d7a810407/docs/song-controller-pitch.md)

These are a source review, not a new execution of the remote test suite or a
claim of hardware validation.

## Operations and proposed menu

| Tools action | Existing command/modules | Priority and scope |
| --- | --- | --- |
| Inspect / Report… | `inspect`, `report`; core/inspect/reports | First: identify .111/.222/.333/.444, .syx and SysEx-in-.mid; inventory and System/Patch/Timbre/Tone/Rhythm reports, referenced user tones and PCM names. |
| Export Song MIDI… | `song`, `all`; song/pattern | First: native .222/.111 to one Type-1 MIDI with melodic lanes, conductor and expanded rhythm track; retain BETA qualification. |
| Export Rhythm MIDI… | `pattern`, `rhythm --notes pattern/all/track` | First: one/all stored patterns or saved chain, explicit tempo/gate controls and optional verified factory ROM. |
| Search Sound Library… | `find`; finder | Later: recursive named patch/timbre/tone search, cancellable, with source and memory location. |
| Convert Backup… | `sound`, `rhythm`; core/preservation | Later: .333/.444 ↔ SysEx dump .mid/.syx; preserve opaque bytes through existing sidecar semantics. |
| Export D-110… | `d110` | Later, experimental: common tone/timbre/rhythm data plus omissions/defaults report; no promise of full patch/song translation or hardware parity. |
| Tool Diagnostics… | `doctor` concept | Native build/version, supported formats and evidence limits; no Python-install requirement in the plug-in. |

Use the drop-down to open editor-owned asynchronous dialogs. Reuse the existing
modal lifetime and multi-instance isolation pattern, but do not squeeze another
fixed tab into the three-page layout. Let each dialog choose its source and show
preview, options, output path, progress and result. Disable unsupported source/
operation combinations with an explanation. File inspection must distinguish a
SysEx dump in a Standard MIDI file from a musical note sequence.

## How the existing tools execute

Python >=3.10, installed via pip/venv, exposes `d20-tools` through
`roland_d20_tools.cli:main`; argparse dispatches synchronous module functions.
The runtime MIDI dependency is mido >=1.3,<2. Modules read files, validate,
build memory/event representations, render reports and write outputs.
`core.py` handles DT1 checksums, device IDs, address coverage/conflicts, framing,
output alias protection and atomic individual-file replacement. Reports decode
complete records rather than substituting missing bytes. `song.py` and
`pattern.py` own native event grammar and MIDI writing; Ghidra scripts are
research tools, not runtime dependencies.

The methods are no longer merely brute-force guesses. Song parsing has C 1.11
reader/writer evidence: 192-position storage intervals, 96 PPQ, running-status
reset boundaries, stored note-off normalization, and recorded Bx/Cx/Ex families.
However, original runtime channel remapping, Patch/Timbre mode, unrecorded
initial programs and exact rhythm note gates remain unresolved. Exported lane
channels are provisional; rhythm uses channel 10 by default. Unsupported Ax/Dx/
Fx records are rejected. Saved setup values stay native text metadata rather
than invented GM controllers. Factory patterns require the supported owned ROM
and hash check. Generated fixture coverage does not replace native recordings
containing sustain, modulation and wheel motion.

Sound/Rhythm conversion also uses `.native.json` preservation sidecars containing
original native bytes and an export hash. Unchanged exports can restore exact
native bytes; edited exports must not silently reuse stale preservation data.
Individual atomic writes do not make the output/sidecar pair transactional.

## Recommended implementation

Port validated codecs and models incrementally into a portable C++17 library
linked into AU/VST3/Standalone, with JUCE adapters for MIDI files, file dialogs
and presentation. Keep the core independent of the editor/audio processor and
give it byte spans/value objects and explicit results. This avoids packaging a
Python interpreter/mido into each host, subprocess installation differences,
and an additional executable dependency for basic reports/export. Python remains
the reference implementation and research CLI during parity work. Do not embed
Ghidra or [FluxEngine](https://github.com/davidgiven/fluxengine) code into these codecs.

Avoid maintaining two drifting specifications: record source commit, field
definitions, ROM hashes/addresses and confidence alongside shared generated
fixtures; compare semantic output with the Python reference. A later standalone
native CLI can share this library if useful. Do not replace the Python project
until native parity and its public workflows have been demonstrated.

All parsing, reports, search and output writes run as bounded, cancellable jobs
off the audio callback. Apply file size/event-count limits and validate before
creating output. Never call firmware, inspect mutable RAM or run CLI commands
from a Tools background job directly. Obtain immutable snapshots through the
machine owner thread; include generation/provenance and isolate every instance.
Playback should continue during analysis, with short bounded capture work only.

Source adapters:

- External files: parse copied/read-only bytes with format/content validation.
- Mounted floppy: extract native files from an immutable image snapshot using
  the existing FluxEngine management path. Do not duplicate the Brother variant
  filesystem or change native firmware Save/Load/Delete/Format behavior.
- Current instance: add a documented owner-thread snapshot API for sound memory
  and sequencer regions, with explicit retained/temporary-state coverage. Current
  project state contains battery RAM and mounted floppy, not a full volatile
  sequencer restore snapshot. Tools now captures volatile data separately for
  read-only inspection/export; it does not change project persistence. A previous saved .111 is not the current live song. Until
  validated capture exists, live song export is unavailable with a clear reason;
  external/mounted-file operations can ship earlier. Do not trigger an implicit
  floppy save or change the running firmware state to manufacture a snapshot.

Reuse or reconcile existing MIDI framing and firmware transport checks, but keep
offline DT1 memory coverage validation distinct from live wire framing. Offline
MIDI export does not depend on MIDI OUT routing or synth voice allocation.
SysEx All contains no eight-track melodic Song; never offer song export from a
sound-only dump. Never infer missing source data from defaults.

## Delivery sequence and acceptance

1. Inventory/schema checkpoint: pin reference version; document format limits,
   provenance and confidence. Generate redistributable synthetic fixtures and
   optional private native-file cases. Confirm existing persistence round trips.
2. Read-only native core and Tools → Inspect / Report. Compare decoded records,
   missing coverage, diagnostics and export values to Python. Verify malformed
   framing, checksums, overlaps, conflicting device IDs and source preservation.
3. Song/All and pattern MIDI export from files/mounted floppy. Compare event
   values, ordering, 96-PPQ timing, tempo, conductor/meter, programs, full bends,
   repeated sustain, silent pattern duration and track endings. Verify rejection
   of unsupported records, factory-ROM mismatch and stale output preservation.
   Compare imported MIDI against firmware playback with independent recordings;
   expose unresolved routing/gate assumptions as BETA options and report metadata.
4. Current-instance snapshots: validate reads against original firmware-created
   native files and dumps, including unsaved edits, sequencer state and patterns.
   Check consistent capture during playback and isolation on duplicate tracks,
   reset, project restore, cancellation and editor close. No synchronous UI wait.
5. Library search, then backup conversion with sidecar/output failure recovery.
   D-110 conversion follows with explicit compatibility/INIT-default reports.

For each shipped slice: native unit/differential checks plus AU/Logic and VST3
host acceptance; verify responsive UI/audio and multi-instance isolation.
Windows-friendly paths and core builds are required; actual Windows host testing
is a separate acceptance gate, not inferred from JUCE portability.

Previously parked general .mid → .syx conversion remains parked. Reading
SysEx-in-MIDI for inspection is in scope; exposing conversion/replay is a later
explicit decision. Selected-record loading/audition, MIDI send and destructive
library editing are not part of the initial Tools release.

## Parallel finding: external MIDI send

Current firmware UART output reaches the host MIDI buffer, including short
messages, and complete SysEx also reaches the selected direct SysEx MIDI Out
port. `HostSession::attachRenderer` filters the direct sink to F0 messages;
`D20Processor::processBlock` drains general messages into the host buffer.
Consequently the direct selector is not a general sequencer hardware output.
Sound dumps include patches/timbres/user tones; All/Rhythm and handshake paths
have existing tests, and the user has validated Logic dump exchange. New
firmware/processor tests cover automatic Patch/Timbre Dump and sequencer
mute-to-MIDI routing, note gates and Stop at 48/96 kHz; see
[external MIDI output tests](external-midi-output-tests.md). Physical device and
host-wrapper routing, and broader sequencer program/controller output, retain
separate acceptance requirements. Do not describe external MIDI send as fully
hardware-validated or ordinary input as MIDI Thru.
