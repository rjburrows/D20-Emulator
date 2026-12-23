D-20 Emulator
=============
Close the standalone app and all DAWs before installing or updating.
No Roland ROM images, user patches, floppy images or saved sessions are included.
You must supply compatible ROM dumps and select their folders in Config.

macOS: run the .pkg and use Customize to select Standalone, AU and/or VST3.
Logic Pro uses the Audio Unit. A ZIP is available for manual installation.
Windows: run the Setup.exe and select Standalone and/or VST3; the VST3 folder
can be changed. The ZIP supports manual installation and portable standalone use.

Start with Documentation/Installation.md for ROM names, setup, manual paths,
updates, removal and troubleshooting. Documentation/Build-info.json records
the actual release architecture and minimum OS. Read Documentation/packaging.md
for rebuilding on other systems, signing and adapting the installation process.
Matching project source and license notices are in Documentation/Source and
Documentation/Licenses. JUCE 8.0.15 is a separately obtainable build dependency.

The core app and plug-ins need no Python, JUCE SDK or developer tools installed.
FluxEngine is optional and separate. See Installation.md for features that need
it. The upstream repository is https://github.com/davidgiven/fluxengine. ROMs and user files stay outside the application/install folders.

This independent preview is intended for personal exploration and demonstration. Roland Corporation and the respective rights holders retain
their rights in the original instrument, firmware, sounds and documentation.
This project has no affiliation with or endorsement from Roland Corporation.
The included software licenses govern use and redistribution of the emulator.
See Documentation/Source/docs/licensing.md for credits and source details.

Use Tools > Diagnostics or Config > Copy diagnostics when reporting problems.
Include the build revision and audio settings. Finish SysEx before closing.
If a session cannot load, relink both ROM folders in Config and retry before
discarding it. Keep a separate backup of projects and floppy images.
