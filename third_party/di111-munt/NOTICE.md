# Di-111 Munt renderer import

Renderer sources imported from `munt/mt32emu` in luginf/Di-111-synth, pinned at
`72cb03e29a58181327355dd5d50b40a0b67f0bc8`.

Source: https://github.com/luginf/Di-111-synth/tree/72cb03e29a58181327355dd5d50b40a0b67f0bc8

The imported Munt library retains its original author notices and LGPL-2.1-or-later
license; see AUTHORS.txt, COPYING.LESSER.txt and COPYING.txt. Di-111 modifications
are retained, including its D-110 LA32/BOSS extensions. The enclosing D-20 project
retains its existing license. No Roland ROM images are included.

Local changes in Synth.h/Synth.cpp, Part.h/Part.cpp, Partial.h/Partial.cpp, Structures.h, TVA.cpp and Poly.h/Poly.cpp:

- Add an explicit experimental D-20 profile, taking the caller's 1024-byte
  PCM wave map and recognised PCM image. It does not impersonate a D-110 control
  ROM and does not load MT-32/D-110 factory timbres. The adapter uploads actual
  D-20 firmware tone-temp snapshots before note-on.
- Add a D-20-profile-only voice clear for host stop/reset. It deactivates
  partials immediately; Munt's ordinary All Sound Off starts a decay and is
  insufficient for isolation across streams.
- Add a D-20-profile-only effective part-parameter entry point: key shift,
  fine tune, patch level, MIDI level, pan, expression, modulation, hold pedal
  and signed LA bend.
  Part controller assignment consumes values already processed by original
  firmware, without applying MIDI scaling or bend range a second time.
- Apply D-20 patch/MIDI/expression gain as logarithmic attenuation at the
  partial amplitude input, using Munt's level table and short smoothing.
  Neutralise those gain stages inside D-20 TVA envelopes so controller changes
  work during attack/decay as well as sustain, without restarting envelopes.
  Other profiles retain the original TVA path. This is a preview gain/timing
  model pending physical D-20 comparison.
- Add a D-20-only rhythm snapshot entry point and per-key persistent tone
  storage. It preserves firmware-selected keys and releases instead of
  applying the MT-32-specific rhythm remapping. Include the ninth part in
  D-20 parameter application and host voice/controller clearing.
- Factor common initialisation into openInternal. Initialise empty tone banks
  deterministically for the explicit profile. Defaults for internal master level,
  allocation, analogue filtering and quirks are preview scaffolding,
  pending hardware comparisons. BOSS reverb stays disabled without a separately
  verified program ROM. The D-20-only reverb entry point applies firmware
  mode/time/level (including OFF) exclusively to the installed ROM models;
  it never enables a four-mode MT-32 fallback. Preallocate all eight programs
  on the owner thread and clear every program's history on host stream reset.
  Melodic patch snapshots now carry the D-20 reverb switch, alongside the
  existing per-key rhythm switches. Original-program impulse and routing tests now pass alongside the separate
  synthetic microcode tests. Physical-hardware gain/tail comparison remains.
  Host clearing also deactivates rendering until the next voice, isolating
  the original microcode's idle floor from a freshly reset host stream.
- Connect original D-20 assignment modes and partial reserves through explicit
  APIs, with a firmware context tag per Poly and context-specific gate/reuse
  releases. D-20 dispatch reports whether a start allocated, was muted or must
  retry; the external adapter retains busy starts instead of discarding them.
  A D-20-only guard prevents repeated victim selection during an outstanding
  abort ramp. The pool remains 32 partials. Other profiles' allocation behavior
  is unchanged. Diagnostic counters distinguish waits from missing starts;
  physical LA32 slot/completion timing remains a preview limitation.
- Add a D-20-only master tuning entry point consuming the original firmware's
  signed LA pitch offset. The existing pitch-update path applies it to live
  voices and retains the PCM master-tune flag behavior. Other profiles are
  unchanged. Output-pot smoothing/taper is implemented outside Munt.
- Report the end of a D-20 Poly's last active partial with its firmware context
  and dispatch generation. Expose a fixed completion array for owner-thread
  polling, including intentional muted starts. Context detachment clears the
  generation so old release tails cannot complete replacements. The external
  adapter returns these notifications through the original status/interrupt
  handler. This is context-level completion, not physical partial/ramp timing;
  the legacy forced-recycle acknowledgement remains provisional.
- Add a D-20-only metronome entry point for the firmware's internal keys 22/23.
  Use two independent tone/cache/temp records so clicks do not overwrite user
  rhythm keys. Click output uses firmware metronome level, dry routing, and a
  cache flag to bypass rhythm-part gain; level zero suppresses click starts.
  This connects original firmware click tones, not generated replacement pulses.
- Make the control-data length per instance instead of a mutable file global.
- Return success from initPCMList for valid maps and reject invalid wave ranges
  at initialisation.

- Initialize shared ROM discovery tables with std::call_once. The prior pointer
  sentinel could expose partially initialized tables to simultaneous plug-ins.
- Zero-initialize the rhythm tone/cache storage, and explicitly clear the
  metronome-only flag when caching a normal D-20 drum. This removes undefined
  per-instance cache flags without changing firmware-selected controllers.

Other imported source files are unmodified apart from line-ending normalisation.
The D-20 CPU execution, parameter validation, firmware voice observer and host
queues are implemented separately under src/ and plugin/.
