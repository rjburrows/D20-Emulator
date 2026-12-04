# Saved-state audio and Core Audio investigation (0.1.37)

## Silent warm/project restore with System Reverb OFF

Reproduced using the owner's LUG Logic state and independently using the original
firmware's panel controls to set OFF, save battery RAM and boot from that memory.
The firmware writes P1=e0 at bank 3:8162. Enabled reverb later applies settings
through 3af9 and releases P1.2; an OFF restore need not take that path. Our
provisional 32 kHz P1.2 input was ANDed with the low output latch. The first note
reached the bridge, but the CPU then polled 671e indefinitely, blocking later
parts without a Machine fault. A cold factory boot or editing reverb OFF/ON/OFF
released the latch, explaining the reported recovery behavior.

The adapter now opts only P1.2 into a board-level pin-read override. This keeps
its existing abstracted synchronization clock running independently of reverb
initialization. The firmware still writes its own latch, and all other pins
retain their old read semantics. The optional mask defaults to zero for other
CPU users. ROM bytes, opcode implementations, battery RAM, patches, effective
reverb settings and renderer sound parameters are not patched or replaced.
This corrects the adapter abstraction; it is not a claim of an exact electrical
model of the Roland reverb gate array, nor an original-hardware firmware bug.

Regression coverage:

- Public synthetic CPU test: both clock edges with P1=e0; unrelated pins and
  output latch unchanged; generic default, reset and instance isolation.
- Original-ROM regression failed before the fix on the second MIDI part; it
  now passes OFF retained restore, all eight melodic parts, another warm boot
  and unchanged stored tone/timbre/patch records.
- Real JUCE processor restores OFF through the state codec and plays all nine
  parts at 44.1/48/96 kHz with maximum block sizes 512/1024/4096. A subsequent
  warm reset also plays. Audio is finite/nonzero, no audio/MIDI drops or
  underruns occur, stored sound records remain intact, and the same editor
  object survives releaseResources/prepareToPlay throughout.
- The extracted LUG ACID BASS2 state now produces audio after every tested
  stream/rate change and warm boot, without the reverb editing workaround.

Run the focused processor regression with owner-supplied ROM folders:

```sh
D20_TEST_OFF_RESTORE_ONLY=1 build/audit-035/plugin/D20ShellTest \
  /path/to/firmware /path/to/presets
```

## Window closure when Logic applies a Core Audio input change

Tested live in Logic with the existing installed 0.1.35 AU. The user's open
unsaved project was preserved; opening the LUG test copy was cancelled when
Logic offered to close that project. No original project was changed or saved.

Changing Input Device from System Setting to None and applying it closed the
D20 editor. The instrument remained in its slot and reopened with its settings.
Repeating that same input change with Apple's Limiter editor open also closed
that editor. As a control, opening/closing Audio Settings without applying a
change left the D20 editor open. Input was restored to System Setting and the
D20 editor was reopened. Output stayed MacBook Air Speakers throughout.

This reproduces editor closure on this Logic restart path but does not establish
a D20-specific lifecycle defect. Other device-change paths or third-party
plug-ins may behave differently. Source review found no editor deletion in the
processor prepare/release callbacks, and the new real-processor test keeps its
editor alive across those callbacks. No recent Logic/AU crash report was found.
No speculative UI reopening or JUCE/Logic workaround is applied.

Live Logic acceptance of the new 0.1.37 AU still requires reloading the updated
binary. Existing instances can keep the old code mapped until Logic restarts.
