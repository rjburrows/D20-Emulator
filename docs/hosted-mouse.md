# D-20 hosted mouse input on macOS

Logic may attach the AU editor before the New Track sheet finishes closing.
The D-20 requests no keyboard focus. Its AU wrapper leaves the first responder
with the host during attachment and still registers for mouse movement.
A later user action can change focus normally.

The macOS build applies three Clang file overlays in
[HostedMouse.cmake](../plugin/HostedMouse.cmake) against JUCE 8.0.15.

- During synchronous left-button down and up dispatch to the matching embedded
  peer, the view uses local hit testing even when the host owns the globally
  visible window. Bounds, enabled state and foreign-window checks still apply.
- The AU attachment code requests first responder only when the plug-in
  explicitly requests keyboard focus.
- A left press in the hosted build cancels a pending synthetic pointer refresh.
  Otherwise reattaching the editor at unchanged coordinates can turn that
  refresh into a drag and cancel the click. Real motion, drag and release
  events continue through JUCE. Standalone keeps its original refresh handling.

These changes use no global hooks, focus forcing, polling or input delays.
The build generates private copies and checks the replacement text. Review
all three overlays when updating JUCE.

## Regression checks

From a configured macOS build directory run

```sh
ctest -R '^hosted_click$' --repeat until-fail:10 --output-on-failure
```

The simulated AppKit host checks its responder on attachment and immediate
reattachment. It sends a second click at the same coordinates before running
the event loop again. It exercises a Config test button and the D-20 TEMPO
switch, disabled controls, clicks outside the button and foreign events.
The same test checks interrupted gestures, Command-click combinations including
Enter + Sequencer, and editor teardown while processing is suspended.

For live acceptance, start an empty Logic project and select the D-20 from the
New Track dialog. When the editor opens automatically, click Config with a
physical mouse before touching another window. Repeat in another new project
with a panel button first. Check the LCD response, reopen the editor and retry
with playback stopped. Accessibility activation and simulated NSView events
cannot confirm physical delivery through Logic's remote AU host.
