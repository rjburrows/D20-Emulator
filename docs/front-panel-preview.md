# Schematic D-20 front panel (0.1.2)

**Historical checkpoint:** version-specific observations and measurements below
are retained as history. Current implementation/contracts and corrections are
summarized in [the validation audit](validation-audit.md).

The JUCE editor now includes a schematic representation of the D-20 control
surface. It shows transport, value/cursor/display pairs, mode/section buttons,
Internal/Card and A/B, eight Part/Bank and eight Number/Track buttons, and the
eight editing/data function buttons. Decorative volume/value knobs, disk
drive, bender and a 61-key keyboard complete the view. The controls are grouped
in the hardware's general arrangement, with spacing adapted for readable
software controls; this is not a photographic or dimensionally exact replica.

References: Roland D-20 Owner's Manual, Panel Description and Specifications
([official PDF](https://cdn.roland.com/assets/media/pdf/D-20_OM.pdf)), and the
user's Service Notes cover/control illustration. No reference photographs or
manual scan bytes are bundled in the plugin.

All 39 represented physical buttons are real UI components. Only Multi/Perf
is connected to firmware SW13 (row 3, column 5). It uses the existing worker
press/release command and switches both ways. It is green/enabled when the
machine is ready, and disabled during boot/control work. The other 38 buttons
are grey/disabled, have no click handlers and are not sent to the matrix.
Knobs, drive, bender and keyboard are noninteractive drawings. The LCD always
uses the machine snapshot. Custom uploaded LCD glyph rendering remains to
integrate. No selection LEDs or disabled controls simulate successful actions.

ROM-folder, cold-boot and warm-boot controls stay outside the depicted hardware
as diagnostic utilities. The footer exposes host MIDI receive/drop counters
and makes the pending sound renderer visible. The window is 1280 × 620.

JUCE tests assert the full component inventory, verify that no unwired button
is enabled or has a handler, and invoke the actual Mode click handler twice
on a real-ROM processor to check Multi → Perf → Multi without rebooting.
Offscreen screenshots render the actual editor. Host GUI scaling and input
remain subject to in-host checks after installing the updated bundle.

As more panel functions are mapped and verified, enable them individually
with firmware-handled tests. Their visibility is not a claim of implementation.


## Hardware finish (0.1.3)

The user confirmed the 0.1.2 update works and requested a more realistic
console. The native renderer now adds a fixed fine-grain matte surface,
chassis edge lighting/screw heads, molded button wells and beveled caps,
ribbed rotary knobs, a recessed floppy drive, layered LCD bezel/backlight/
glass, a modeled bender, and ivory/black key gradients with contact shadows.
Grain is cached once per editor to avoid repaint shimmer. Artwork is drawn
in JUCE and remains crisp under host scaling; no generated/reference photo
is embedded. The layout remains schematic.

The green lens marks a connected control, rather than simulating a hardware
mode LED. All 39 button identities, hit areas and enable/click wiring are
unchanged. Real LCD contents, state restoration and MIDI transport continue
through the same machine. Only Multi/Perf remains active. Existing editor,
real-ROM click, MIDI timing and state tests pass; an offscreen render of the
actual editor was visually reviewed for contrast and layout.


## Photo-based layout (0.1.4)

The panel now follows the user's D-20 reference photo more closely. Volume
and Value use vertical slider drawings; the raised, ribbed disk-drive housing
and bender occupy the left side. Transport sits below the sliders, with the
LCD and navigation group beside them. The mode/section column precedes the
function row, Bank row and Number row. The LCD remains deliberately larger
than the hardware for readability, and the keyboard is taller.

At the user's request, the printed partial-structure/reverb/envelope diagram
is omitted. Its space goes to wider function and bank/number buttons. No
photo, scan or generated artwork is bundled; the interface is drawn natively
with JUCE. Bank/number identities remain available through component names,
with numbers printed above their caps as on the reference.

This is a visual update only: all 39 physical buttons remain represented,
only Multi/Perf is connected, and the sliders and keyboard are decorative.
The audio renderer remains pending. Existing state and transport behavior
is unchanged.

Validation: all four CTest suites passed; the real-ROM JUCE shell test
confirmed 39 buttons with only Multi/Perf enabled, both toggle directions,
state restoration, MIDI transport and an actual editor render. AU, VST3 and
Standalone 0.1.4 bundles built and passed strict signature verification.
Logic appearance/input still needs the user's in-host check after copying
the new AU.

## Firmware controls and service-note LEDs (0.1.6)

This supersedes the earlier green "connected" marker. A lamp now represents
only the original firmware's multiplexed LED output. All inactive indicators
are dark. Control availability is expressed by click enablement and tooltips,
not an always-lit green lamp. Only the 31 mapped buttons and Value slider
accept input. Volume, keyboard, disk, transport, Tune/Function, MIDI,
Data Transfer, Rhythm and Sequencer switches remain unavailable.

The reference is the original **D-20 Service Notes, PDF page 20, Panel Board
76197090 00**, not inferred LED colors from the photograph. The blue
**Sequencer button cap** follows the user's photograph; its LED is red.

| Indicator | Schematic reference | Specified color | LED select / data |
| --- | --- | --- | --- |
| Key Transpose | D41, SLR55VC3F | Red | S3 / D4 |
| Synth | D42, SLR55VC3F | Red | S4 / D4 |
| Rhythm | D43, SLR55VC3F | Red | S4 / D5 |
| Sequencer | D44, SLR55VC3F | Red | S4 / D6 |
| Multi | D45, SLR55VC3F | Red | S3 / D5 |
| Performance | D46, SLR55VC3F | Red | S3 / D6 |
| Shared Start/Stop | D40, TLGS126 | Red / green | S3 / D1 red, D2 green |
| A/B | D47, TLGS126 | Red / green | S2 / D5 red, D2 green |
| Number 1–3 | D48–D50, TLGS126 | Red / green | S0 / D3–5 red, D0–2 green |
| Number 4–6 | D51–D53, TLGS126 | Red / green | S1 / D3–5 red, D0–2 green |
| Number 7–8 | D54–D55, TLGS126 | Red / green | S2 / D3–4 red, D0–1 green |

There is no LED on every physical button. Bank and function-row switches,
for example, have no corresponding indicator in this circuit. The UI omits
invented lenses there. Multi/Performance, Key Transpose and shared Start/Stop
use their separate indicator positions. A/B, Number and section-button lamps
sit at the top center of their caps. The scan captures all six common-select
lines and seven data lines at the C-board A0/C0 latch interface, retaining
row data across transient multiplex blanking. No activity is guessed from
host MIDI or button enablement. A disabled switch may still have a lamp if
firmware drives its hardware indicator.

Bank/Number, A/B, Internal/Card, Edit, Compare, Write, Enter, Exit and
Value/Cursor/Display buttons now use the original switch matrix. Input pulses
are serialized and released; newly wired live input runs on the existing
host clock and does not reset the audio stream. Multi/Perf retains its earlier
briefly paused mode-change action. When the host stops calling audio, panel
input starts a bounded wall-paced firmware clock so editing and LCD flashing
continue. It clears stale rendered voices when entering that idle clock.
The Value slider feeds the main CPU's ACH3 ADC input; continuous slewing
(about one second for full travel) avoids unrealistic instantaneous analog
steps. This slew and the idle clock are software interaction models, not
claims of measured hardware timing. Custom LCD glyphs and flashing NUL cells
are now drawn without truncating the rest of a line.

The original Tone Write protection workflow is retained. Tone edits are
volatile until written: Write, Internal/Card if a preset source has no
internal destination yet, select the internal destination with Value, Enter,
Write to lift protection once, then Enter to complete. Writing a new Tone
slot does not automatically reassign the Timbre's Tone reference. Project
state stores battery RAM; it does not snapshot volatile edit buffers.
Empty card banks read as an unpopulated socket and ignore writes; card media
is not implemented.

Validation is recorded in the development plan. No ROMs, service-note scan
bytes or photograph assets are included in the build.

## Uniform physical buttons (0.1.8)

At the user's request, all 39 physical button components now measure exactly
50 x 24, matching the existing Bank/Number caps. Upper/Lower are centered
between the Value and Display columns, at the same vertical center. Function,
Bank and Number rows align on a shared column spacing; Internal/Card and A/B
have full-width caps. Transport moves left beneath the logo/sliders to fit
without collisions. Labels use fitted type sizes for the common cap size.
The large LCD and service-note LED colors/blue Sequencer cap are retained.
Diagnostic ROM/boot utilities outside the hardware depiction keep their
separate utility layout.

Rhythm is now enabled, making 32 wired physical switches plus Value. Its
indicator still follows the original C-board output. Other unavailable
switches stay disabled. See [rhythm behavior and limits](rhythm-audio.md).
The actual editor render was reviewed for centering, text and spacing; the
JUCE integration checks every physical button's common dimensions.

## Centered silkscreen and transport combinations (0.1.9)

The user confirmed 0.1.8 rhythm playback on channel 10. Button names now use
centered silkscreen legends above blank caps, including function names,
Internal/Card, A/B, Bank/Number digits and navigation. Upper/Lower share the
upper Value/Display row. The lower navigation row has extra vertical spacing
for its above-cap arrows; the decorative key bed is slightly shorter so the
large LCD and window dimensions remain unchanged. Physical caps remain
50 x 24, and wiring/LED colors are unchanged. Multi/Performance's two red
status lamps sit beside the corresponding two-line legend above the cap.

The original photo and Owner's Manual Volume 1, printed p.23 (PDF p.25) and
p.28 (PDF p.30), establish two combination legends below transport:

| Combination | Printed legend / operation |
| --- | --- |
| Hold Stop, press Start | RESET START; play from the first bar |
| Hold Tempo, press Start | METRONOME; start the metronome alone |

Two brackets connect the respective button centers, replacing the misleading
three separate Reset/Start/Metronome labels. Start alone resumes playback;
it is not a separate printed Reset Start control. Transport tooltips explain
both combinations, but the unwired transport buttons remain disabled.
Partial Select/Mute group legends remain below Number buttons as on the
hardware. Diagnostic utilities outside the physical panel keep their own
layout. This release changes presentation only.

## Close-up reference correction (0.1.10)

The user's newer close-up is authoritative for the pictured legends. The
function row reads EXIT, EDIT, TUNE/FUNCTION, MIDI, COMPARE, WRITE, DATA
TRANSFER, ENTER. Removed the earlier Floppy/Tone/Card prefixes. WRITE and
DATA TRANSFER use muted red printed ink; SEQUENCER uses blue ink and retains
its blue cap. These ink colors are not simulated LED activity.

Rhythm, Internal/Card and Bank now share a horizontal row. Synth, A/B and
Number share the next row. Added the outlined secondary 1–8 row, P1–P4
markers, partial-select/mute rules, the blue TRACK arrow beneath Synth,
boxed RHYTHM beneath A/B, and the left section bracket. BANK and NUMBER sit
in gaps in their respective rules. A/B now matches the photo's compact label;
the mode legend includes the missing TIMBRAL word.

Retained the user's explicit software adaptations: uniform 50 x 24 caps,
centered legends above them, upper-row alignment of Lower/Upper/Value/Display,
and the enlarged LCD. Multi Timbral and Performance remain together above
the mode cap with their separate red indicators; this intentionally differs
from the photograph's above/below placement to retain the requested
above-cap legends. The decorative key bed is shortened slightly to fit the
restored lower markings. No input, audio, LED circuit mapping or persistence
behavior changes.

## Left-side reference alignment (0.1.11)

Moved transport beneath the Volume/Value sliders, with Reset Start and
Metronome combination brackets immediately below. The upper Value, Lower,
Upper and upper Display caps share a row beneath the enlarged LCD. Lower
and Upper now have cursor arrows above and their names below; Value and
Display have their names between their paired caps with up/down arrows.
This follows the latest close-up and supersedes the earlier above-cap legend
convention for these six navigation controls. Added the Key Transpose corner
bracket and tightened slider/logo spacing. The decorative keyboard is slightly
shorter to leave room beneath the transport. Uniform 50 x 24 caps, the enlarged
LCD and the right-side layout are retained. Control wiring, LEDs, audio and
persistence are unchanged.

## LCD clearance and consistent arrows (0.1.12)

Reduced the Lower/Upper triangles to the same 10 x 7 silhouette as the
Value/Display arrows, rotated sideways. Replaced the wide LCD surround with
a thin rim without changing the LCD face, text size or content. Shifted the
entire right-hand control group 12 pixels right, including its physical caps,
legends, mode lamps, section bracket and partial markings. The blue bracket
now clears the LCD rim by 10 pixels; the rightmost cap still fits the panel.
Aligned the Key Transpose lamp vertically with its label and bracket top,
with a small horizontal gap before the bracket.
No control wiring, audio or state behavior changes.

## Reverb controls (0.1.13)

TUNE/FUNCTION is now wired at row 0, column 2, opening the original Master
Tune/Function pages. Display Up reaches Reverb Type, Time and Level after
Memory Protect and Split Point. There are now 33 wired caps. The layout is
unchanged from 0.1.12. The footer distinguishes dry playback without the
optional program ROM from a loaded BOSS reverb path; see reverb-integration.md
for optional-ROM discovery and the remaining physical sound comparisons.

## Live transport and key holds (0.1.14)

Sequencer/Stop/Start/Tempo are wired, for 37 active caps. Ctrl/Cmd-click holds
a cap; its face stays depressed until clicked again. Held caps release on
editor close, reload and boot/reset. The original matrix receives these holds,
including Reset Start, Metronome and Tempo+Value/Lower/Upper combinations.
Mode clicks now use the live panel queue instead of resetting host generation.
The footer explains key holds and temporary sequencer recordings. Physical
layout and firmware LED color/drive mapping are unchanged.

## Master controls and MIDI (0.1.15)

Master Tune now reaches the sound renderer; Volume is a second interactive
slider controlling the whole mix. MIDI is connected at row 0, column 3. There
are 38 active caps and two sliders (41 child controls); DATA TRANSFER is the
only disabled cap. Existing physical layout, lamp drives and latch gestures
are unchanged. MIDI transmit/dump pages still require later external output
and SysEx support. See master-controls-midi.md for operation and evidence.
