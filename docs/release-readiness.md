# 0.1.61 preview checklist

- [x] Increment the application patch version, check all tags and align download links.
- [ ] Run the [test procedures](testing.md) and the [packaging audit](packaging.md).
- [ ] Reopen copies of actual Logic AU and VST3 projects. Verify temporary edits,
      saved patches, level, disk, MIDI, IAC transfers, suspend and restart.
- [ ] Test Windows and Mac in-place upgrades over 0.1.60, including the previous
      VST3 destination, preferences, ROMs, standalone resume and User Default.
- [ ] Repeat the [load matrix](instance-performance.md) on real devices and check
      high-load underruns before recommending instance counts.
- [ ] Compare release manifests and test anonymous downloads after publication.

## Historical review and 0.1.38 follow-up

Reviewed 2026-11-22, starting from clean commit `98e526e`. Review corrections
are described below; this document does not certify every code path, OS or DAW.
The follow-up implements and validates the native boundary correction in 0.1.38.

**Recommendation:** publish the source as an experimental preview with the
known limits visible. The confirmed JUCE input-assembly gap below is corrected
in 0.1.38 using the checked [native MIDI integration](native-sysex-boundary.md).
Do not describe Windows
binaries, older-OS support or hardware fidelity as verified before completing
the corresponding checks. Documentation and test/coverage tooling defects were
corrected. OS driver/physical-port acceptance remains distinct from parser tests.

## Current 0.1.38 validation

- Release CTest: **27 pass, one optional firmware-MIDI test explicitly skipped**.
- Python: **26 pass**, including preparation, cache/source integrity and package
  metadata guards. The full Python suite is registered in CTest.
- Dedicated prepared-JUCE boundary target passes under **ASan + UBSan** with
  LeakSanitizer explicitly disabled. This includes real parser templates, the
  MIDI device modules and synthetic-firmware worker idle timeout/reset tests.
- Original-ROM processor and MIDI-output/Tools integrations pass. These include
  saved Reverb OFF recovery, multiple instances, MIDI/demo playback and output
  parity. Physical CoreMIDI server and optional [FluxEngine](https://github.com/davidgiven/fluxengine) checks explicitly skip
  when unavailable; they are not reported as passes.
- Universal arm64/x86_64 macOS Standalone/AU/VST3 build succeeds with minimum
  macOS 11.0. Intel execution and older-OS acceptance remain open.
- The native boundary diagnoses interrupted partials during a firmware restart
  and prevents file imports overlapping an unfinished native frame.
- Package policy/fingerprint checks, source inclusion and ROM/user-data exclusion
  remain mandatory. Final distribution files are regenerated from the final commit.

The correction uses a private JUCE source tree, not a firmware patch or a change
to the supplied JUCE checkout. Windows uses the identical preparation recipe;
there is no hosted Windows run yet because the repository has no remote. The
owner requested local completion first. Public signing/notarization also remains
outside these local development artifacts.

## Original high-priority finding — resolved in 0.1.38

`D20Processor::handlePartialSysexMessage` reports partial size to the adapter,
but the pinned JUCE 8.0.15 native `MidiInput::Impl::consume` path converts UMP
packets and calls only `handleIncomingMidiMessage`. Its partial progress is not
forwarded through that callback. JUCE's bytestream dispatcher also uses an
internal no-op partial callback. The adapter's five-second partial timeout
therefore cannot be assumed to diagnose an unfinished real-port stream.

The pinned JUCE `MidiDataConcatenator` and UMP-to-bytestream translator append
to internal vectors. Their `4096` constructor arguments reserve initial
capacity; they do not enforce a maximum packet size. A synthetic probe compiled
against the actual JUCE objects produced:

```text
Before F7: complete=0 partial=0
After F7: complete=1 partial=0 bytes=8193
```

The probe sent F0 plus data totalling 8,192 bytes, then F7. This demonstrates
growth beyond the reserve and no ongoing partial callback in that component.
The native path finding is from code inspection, not a physical-port capture.
An unfinished or very large stream can accumulate in the dependency before
the D-20 FIFO sees it. Completed oversized packets are rejected by the adapter,
but that does not cap upstream assembly. Current synthetic partial-timeout
tests exercise the adapter entry point, not this complete backend path.

Implemented follow-up: fixed-capacity assembly, streaming byte-to-UMP conversion,
native progress/error callbacks, monotonic deadlines and synchronized client
reset, with a pinned/reproducible source recipe and regression tests. Real
selected-port acceptance on both platforms remains open. The input is never
stopped/destroyed from its own callback. Firmware is unchanged.

## Documentation: is it complete?

**No, not an exhaustive product/hardware manual.** Installation, ROM setup,
dependencies, build/package commands, state recovery, SysEx, Tools and important
limitations are documented. The review establishes a current entry point and
separates it from development history. Detailed host recipes, screenshots and
fully verified platform support remain work in progress. Native panel operation
still benefits from the original D-20 manual, which is not bundled here.

Corrected in this review:

- README mixed current features with earlier “audio is silent” bring-up text.
  Current overview now links feature docs; old text is preserved in history.
- Development plan incorrectly called 0.1.26 current. It now identifies 0.1.37
  and explicitly separates implemented milestones from acceptance goals.
- Historical 0.1.25 coverage percentages could be mistaken for current numbers.
  They are clearly labeled historical; a new public-only measurement is recorded
  separately, without presenting ROM integration as unit-only coverage.
- Installation named Floppy as the FluxEngine executable-location control;
  the implemented location is **Config → FluxEngine CLI**.
- Added a test guide, contribution instructions and an actionable security
  reporting policy. The owner still needs to enable private reporting on GitHub.

## Unit tests: are they complete?

**No.** Public tests cover many functional and failure paths, but are not an
exhaustive CPU/device implementation or whole-product acceptance suite. Tests
that depend on real firmware are explicitly separated from synthetic tests.
Public CI has no proprietary ROMs and cannot prove firmware sound fidelity.

Corrected in this review:

- CTest previously ran only packaging Python tests in JUCE builds and no Python
  suite in core-only builds. It now runs all Python tests in both configurations.
  Python 3.10 is enforced by CMake, matching the documented requirement.
- LLVM coverage previously took every CTest command as a binary input. Adding
  Python caused the interpreter to be treated as an instrumented C++ object.
  It now selects project test binaries explicitly, with regression tests for
  external tools, duplicates, Windows executable names and no-native-test errors.
- The shared build workflow now validates pushes to main and pull requests,
  as well as manual runs. It runs all registered C++/Python tests through CTest.

See [testing](testing.md) for scope and reproduction. Remaining gaps include
GUI file-picker callbacks, additional OS read/process/thread/allocation failures,
timing/concurrency combinations, Windows-specific branches and physical devices.
Upstream CPU instruction implementations are not exhaustively tested locally.

## Source/history and packaging checks

- Reviewed all 295 tracked paths at baseline: no ROM, MIDI/SysEx backup,
  installer/executable or user-disk image was tracked.
- Scanned 956 reachable historical blobs (12,102,357 bytes) for the seven known
  ROM hashes and common private-key/GitHub/AWS/API-key patterns: no matches.
  This is a bounded pattern/hash check, not proof that no possible secret or
  transformed/unknown ROM exists. Commit author names remain ordinary Git metadata.
- Project and dependency notices are present; binary packaging includes source
  and notices, and excludes ROM/user data. Imported code retains its licenses.
- Existing universal PKG/ZIP payloads, checksums, bundle signatures and source
  revision were validated during installer implementation. The present review's
  source/doc changes require regenerating final packages from their final commit.
- No GitHub remote or hosted workflow run exists yet. Local YAML validation does
  not establish that the Windows compiler and Inno installer have passed.

## Original 0.1.37 review validation

| Check | Result |
| --- | --- |
| Public Release CTest on Apple Silicon | 26 pass; one optional firmware-MIDI entry explicitly skipped |
| Python unit tests | 20 pass, including the two new coverage-input regressions |
| Debug ASan + UBSan, core-only | 25 CTest entries pass; LeakSanitizer explicitly disabled |
| Actual processor with owned external ROMs | Pass: boot, multiple instances, state/audio, native MIDI/demo playback and Reverb OFF restore |
| Pinned JUCE SysEx assembly probe | Confirmed pre-adapter assembly/partial-progress gap described above |
| Fresh public-only LLVM C++ coverage | 74.66% lines, 62.91% branches over 47 measured runtime files |
| Local Markdown file links | Checked for missing local targets; no broken targets |
| Shared workflow YAML | Local syntax validation passes; hosted execution pending |

The sanitizer run covers core C++ and Python tests, not a new sanitized JUCE
host/GUI run. The owned-ROM processor run is headless, not a Logic/Bitwig
installation test. The fresh coverage run measures project-owned runtime code
only: 3,020/4,045 lines and 3,284/5,220 branches. It excludes JUCE/upstream cores,
Python, command-line utilities and ROM instruction coverage. No fresh combined-ROM percentage is
claimed. The completed run also validates the corrected LLVM object selection.

## Remaining acceptance before supported binary releases

| Priority | Check | Why it remains open |
| --- | --- | --- |
| High | Measure Windows key-to-audio latency on a physical machine | Hosted Windows x64 builds and standalone smoke tests passed. The VM reported underruns. |
| High | Clean install/update/uninstall on Windows and macOS | Payload construction does not test a fresh user's environment |
| High | Target DAW scan and project restore; AU/VST3 validation | Processor tests cannot substitute for host lifecycle/routing |
| Medium | Intel execution and oldest macOS target | Universal slices and deployment metadata are build evidence only |
| Medium | Direct MIDI-port tempo/burst/handshake tests | Synthetic/firmware FIFO tests do not establish OS-driver delivery |
| Medium | Physical D-20 audio, timing, SysEx and disk exchange | Current hardware models still have documented approximations |
| Medium | Public signing/notarization | Development artifacts are ad hoc/unsigned; owner credentials required |

Before public collaboration, enable Actions and private vulnerability reporting,
and require the build checks for changes to main if using branch protection.
These are repository settings, not changes that can be completed in local files.
None of these steps requires publishing or uploading ROMs.
