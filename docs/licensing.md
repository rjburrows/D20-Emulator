# Copyright and licenses

MIDI Vintage develops D-20 Emulator as an independent open-source project for
personal exploration and demonstration. That purpose does not restrict the
permissions granted by the applicable software licenses.

Roland Corporation and the respective rights holders retain their rights in
the original Roland D-20 instrument, firmware, factory sound data, branding
and documentation. Roland, D-20 and BOSS are used to identify the original
equipment and technology. Roland Corporation has no affiliation with this
project and has not endorsed or sponsored it.

The repository and installers do not contain or download Roland ROM images,
factory sound dumps or original Roland manuals. Supply compatible dumps you
are authorized to use. ROM filenames and hashes are published so the emulator
can identify supported images. Do not submit ROMs, factory dumps or personal
DAW files with issue reports.

## Software and credits

| Component | License and attribution |
| --- | --- |
| D-20 Emulator project code | [GNU AGPLv3](../LICENSE). Project contributors retain credit for their contributions. |
| JUCE 8.0.15 and local JUCE integration | JUCE modules use the AGPLv3 option from the [pinned upstream license](https://github.com/juce-framework/JUCE/blob/91ad83ae34a81e0833b1a2b0866f54846370ae53/LICENSE.md). Bundled dependency terms are listed in that license. See the [local patch notice](../patches/juce-8.0.15/NOTICE.md). |
| Di-111 and MAME MCS-96 code | Di-111 is AGPLv3. The inherited MAME CPU files carry BSD-3-Clause terms. See the [MCS-96 import notice](../third_party/di111/NOTICE.md) and [original BSD terms](../third_party/di111/MAME-BSD-3-Clause.txt). |
| Munt renderer from Di-111 | LGPL-2.1-or-later for the imported Munt files, with original credits and modification details in the [renderer notice](../third_party/di111-munt/NOTICE.md). |
| EmulatorKit Z180 core | GPL-2.0-or-later, used under GPLv3 in this project. See the [Z180 import notice](../third_party/libz180/NOTICE.md). |
| D-20 Tools report names | MIT, with source attribution and the license text in the [D-20 Tools notice](../third_party/d20-tools-NOTICE.md). |
| FluxEngine | Separate optional executable, obtained and licensed [from its own project](https://github.com/davidgiven/fluxengine). |

GitHub receives the source for this project, including the local JUCE patch
recipe. Release packages identify the source commit in Build-info.json and
include the matching project source and notices. Use the
[exact JUCE revision](https://github.com/juce-framework/JUCE/tree/91ad83ae34a81e0833b1a2b0866f54846370ae53)
and the [build instructions](packaging.md) to reproduce the prepared JUCE tree
and build the emulator. Keep corresponding source available alongside any
public binary release.
