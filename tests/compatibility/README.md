# D-20 historical state inputs

These files are immutable synthetic data. The outer Base64 is only for
source control. Tests decode it and never regenerate a fixture.

The three public tags and six additional source revisions identified in local
build archives were checked. The older archives establish writer behaviour,
not the publication status of each build. Available Mac and Windows bundle
metadata agreed on the VST3 class IDs. The Mac bundles also agreed on AU
codes and bundle identifiers. Routing and the empty custom parameter list
were checked against the processor source. No earlier public tag was found.

| Build | Source revision | Fixture directory |
| --- | --- | --- |
| 0.1.52 | f062f0c | battery |
| 0.1.53 | fb4db51 | battery |
| 0.1.54 | 82d0638 | battery |
| 0.1.55 | 30ef231 | battery |
| 0.1.56 | fb18d63 | battery |
| 0.1.57 | a4a6e66 | edits |
| v0.1.58 | db69dea | edits |
| v0.1.59 | 147c1ce | edits |
| v0.1.60 | 591b9be | edits |

Each revision's StateCodec and session declaration were compiled with JUCE
8.0.15 on macOS. For the later group the UserDefault read/write functions
were also compiled. The harness supplied the historical fields directly.
Separate runs produced identical bytes within each group. The initial XML
was identical across both groups. Standalone settings use JUCE's own
MemoryBlock encoding of the dated payload. The tests use synthetic writer
outputs, not real projects or recordings of a host session.

- **initial.xml** is the empty session at volume 1023.
- **bank.xml** uses volume 371, firmware and preset paths under /D20-Missing,
  battery byte i equal to the low byte of 7i + 3 and, in edits, temporary
  byte i equal to the low byte of 11i + 5.
- **file.xml** adds a fixed timestamp of 1700000000123 milliseconds.
- **resume.txt** contains the corresponding filterState string.
- **disk.xml** adds a protected disk with byte i equal to the low byte of
  13i + 9 and a deliberately absent /D20-Missing/test.img path.
- **user.bin** contains an enabled dated User Default with the same sound,
  empty paths and no disk.

Use the [release checklist](../../docs/state-compatibility.md) for additions.
