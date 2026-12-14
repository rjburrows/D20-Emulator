# Interface and ROM loading — current through 0.1.24

The main editor has four controls above the unchanged front panel and oversized
LCD. Floppy status remains visible; detailed controls live in modal pages:

| Menu | Contents |
| --- | --- |
| Config | [Startup default and standalone launch preference](startup-defaults.md), display and zoom, firmware/preset folders and selected paths; cold/warm boot; Cancel ROM load; diagnostics and Copy diagnostics |
| SysEx | Direct input/output ports; SysEx load from .syx, .mid or .midi and save to .syx; capture clearing and byte/import counts; original firmware receive guidance |
| Tools | Inspect/report and BETA Song/pattern MIDI export from files, mounted floppy or current instance; see [Tools](tools.md) |
| Floppy | Mounted image/path/protection/snapshot status; Create/Insert/Eject/Refresh/Save As; native-file export/import and folder access; [FluxEngine](https://github.com/davidgiven/fluxengine) CLI location/status |

Pages can be switched inside the dialog. Close or Escape dismisses it without
resetting the machine. They use editor-owned JUCE components and asynchronous
modal state, without native OS sheets or a nested blocking message loop. The
front panel is blocked while a settings page is open; MIDI/audio processing
continues. ROM loading itself pauses this instance's transport while validating.

This is shared UI for macOS AU/VST3/Standalone. Windows VST3 uses the same
component code; the existing CMake target enables AU only on Apple platforms.
Windows CLI discovery accounts for fluxengine.exe, PATH and Program Files.
Windows compilation, host/DPI behavior and file-picker acceptance remain
unverified on a real Windows machine. No Windows AU support is implied.

## Intermittent Logic hang — cause unresolved

The user reports an intermittent hang around selecting firmware/preset locations
in Logic. It has **not been reproduced or attributed** to Logic, the plug-in,
macOS dialogs, file providers, or their interaction. These changes address
identified weaknesses, and must not be described as a confirmed root-cause fix.

- ROM selection uses JUCE's asynchronous non-native folder browser, starting
  in the home folder rather than a potentially stale remembered mount.
- Selected folders are passed to the worker without isDirectory/exists or ROM
  reads in the selection callback on Logic's UI thread.
- One picker may be active per loaded plug-in module, including across instances.
  Completion defers chooser destruction until its callback has returned.
  Closing an editor cancels its chooser and clears ownership safely.
- A folder change validates hashes, constructs the replacement renderer/machine,
  and boots it before replacing the current instance. Failure retains existing
  machine state, sound RAM, mounted floppy and saved working paths. A selected
  candidate path remains available in the editor for correction/retry.
- Filesystem work uses at most four independent readers per module. Other
  instances wait for a slot. A ten-second wait bound, Cancel and shutdown stop
  waiting for a reader; late results cannot replace newer selections. Actual OS
  reads are not forcibly killed: abandoned readers own their data and remain
  bounded. Reader module code stays mapped for process lifetime on macOS/Windows
  to prevent an instance unload invalidating a still-running read.
- ROM reads allocate only expected chip size plus one byte and reject incomplete,
  oversized, unreadable or checksum-mismatched files. Errors name the file/path.
  Unexpected loader exceptions are reported rather than escaping the worker.
- Errors remain visible in Config and the main status. Copy diagnostics includes
  build/OS, counters, latest message and selected paths; no ROM bytes or sound
  dumps are copied.

Host project Restore keeps its original semantics: it preserves the requested
saved state even if its ROMs are missing. Transactional folder changes are a
separate action; cancelling project Restore does not reinstate a previous
running project. ROM paths are still validated against the supported profile.

## Verification

ROM-free tests cover checksum/exception failures, blocked readers, timeout,
cancellation, prompt worker destruction, retries and ignored late results.
UI tests open each modal page, verify only three toolbar buttons and page bounds,
and exercise Escape/cleanup without changing firmware state. Actual processor
checks reject a bad ROM folder while retaining working RAM/paths, then retry.
Existing eight-instance startup/duplication and SysEx/audio/floppy checks are
retained. These checks do not reproduce the reported native Logic hang.

Local acceptance still needed: repeated folder selection/cancellation, editor
close/reopen during a picker or ROM read, multiple Logic instances, and normal
save/reopen. If Logic hangs again, take process samples of Logic and its AU
hosting process before forcing quit, and record whether it froze before the
browser appeared, during navigation, or after confirming a folder.

## Shared ROM locations — 0.1.21

Config remembers validated firmware/preset locations for future instances.
The per-user file is `~/Library/Application Support/RolandMIDI/D-20 Emulator/rom-locations.xml`
on macOS. Windows uses its native per-user application-data directory followed
by `RolandMIDI/D-20 Emulator/rom-locations.xml`. It contains paths only, not ROM content
or musical data, and atomic replacement keeps the pair together.

Fresh instances automatically load from those defaults off the UI/audio threads.
Existing instances keep their current configuration. Explicit project settings
always override default startup; project Restore does not replace an existing
shared choice. The first successfully validated project can initialize missing
defaults, so existing projects can seed configuration after upgrading. Selecting
valid folders in Config updates defaults for later instances. Bad locations,
corrupt settings and write failures are reported without discarding working RAM.
A write failure does not stop an otherwise valid ROM load.
