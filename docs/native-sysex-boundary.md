# Native MIDI SysEx assembly — 0.1.38

The 0.1.37 review found that stock JUCE 8.0.15 assembles SysEx before the D-20
adapter can enforce its packet limit. Its initial 4096-byte reserve was not a
maximum, and the native path did not forward ongoing partial progress. An
8193-byte synthetic message reached the complete callback without a partial
callback. The adapter rejected it afterward, but upstream assembly was unbounded.

## Correction and scope

The project now builds a private JUCE source copy with a checked, D-20-specific
MIDI integration. It does not edit the supplied checkout or Roland firmware.
Core-only builds need no JUCE; app/plug-in builds require stock JUCE 8.0.15 source
so callers and modules are compiled consistently. Prebuilt JUCE packages cannot
provide this guarantee and are rejected by this build configuration.

- Legacy OS byte streams are translated incrementally to UMP. That stage holds
  at most six data bytes rather than an entire message. F0 is forwarded
  immediately, including when it is the only received byte.
- Byte concatenation and UMP assembly use fixed 4096-byte arrays. Bounds are
  checked before copying; unfinished frames must leave room for F7. Completed
  frames of exactly 4096 bytes are accepted.
- Real-time bytes, including MIDI Clock and System Reset, remain separate events
  and do not extend the idle deadline. Empty fragments do not count as progress.
- Malformed SysEx7 counts, status kinds and high-bit data are rejected before
  extraction. Oversize, orphaned and interrupted assembly is discarded and
  reported. No truncated packet is completed by inventing F7.
- Native input forwards progress/errors into the adapter's persistent diagnostics.
  The worker diagnoses five seconds of idle partial input without another MIDI
  callback or open editor. Assembly also checks monotonic receive time before
  accepting a continuation; sender timestamps cannot bypass the deadline.
- **Reset input** clears the active input client's JUCE assembly under its input
  lock, then clears the adapter queue/error. Stop the sender first and replay
  the whole transfer. Shared legacy state has constant storage and resynchronizes
  at the next F0; dropped prefixes cannot reappear in the reset client.

Assembly errors stop the adapter until explicit reset. Firmware RAM, audio
generation, valid packet bytes, pacing and handshake rules are unchanged. These
limits concern application assembly, not undocumented OS driver buffers or
unrestricted event rates. Hardware/DAW routing still needs platform acceptance.
Incomplete native input counts as an active transfer, so firmware restarts are
diagnosed and competing file imports are refused before the partial can become
a complete packet.

## Reproducible dependency build

`tools/prepare_juce.py` checks normalized SHA-256 values for five upstream files.
It applies the replacements in `patches/juce-8.0.15/` to
`BUILD/d20-juce-source`. Preparation is transactional: mismatched upstream content
fails closed and preserves an existing prepared copy. Only recognized generated
copies are rebuilt; unmarked destination directories are not deleted. Tests
cover cache integrity, line-ending portability, source preservation and failure.

The recipe is the same on macOS and Windows. Release metadata records policy
`D20-4096-v1` and the patch fingerprint; packaging rejects missing policy metadata.
Packages include matching project source, the preparation recipe/replacements
and notices. Stock JUCE 8.0.15 is obtained separately for rebuilding. End users
need no JUCE SDK or new runtime prerequisites.

## Regression tests

`D20MidiBoundaryTest` exercises the actual prepared JUCE classes with synthetic
input: exact/excessive limits, a 262144-byte flood, fragment sizes from one byte
to large OS chunks, real-time interleave, malformed/orphan UMP, monotonic
deadlines and reset/replay while the legacy source retains a partial prefix.
A synthetic-firmware worker checks idle missing-F7 diagnosis and unchanged
audio generation after reset. No ROMs or MIDI server/device are needed.

```sh
cmake --build build/juce --config Release --target D20MidiBoundaryTest
ctest --test-dir build/juce -C Release -R native_sysex_boundary --output-on-failure
```

This target is in CTest and the shared installer workflow. It can be built under
ASan/UBSan independently of the GUI processor. See [testing](testing.md) and the
validation record in [release readiness](release-readiness.md). Native OS-driver
delivery, Logic virtual-port tempo playback and Windows installation remain
separate acceptance checks.
