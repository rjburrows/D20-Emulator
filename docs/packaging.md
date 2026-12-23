# Building macOS and Windows packages

`tools/package_release.py` creates a native installer and a ZIP from an explicit
Release build. It copies only Standalone/VST3/AU outputs, selected notices,
instructions and project source. It does not copy ROM directories, preferences,
floppies, DAW projects or the whole build tree. A clean temporary staging folder
is audited before packaging: forbidden data extensions, symlinks and the seven
known ROM hashes are rejected, including known ROMs renamed without extensions.
This guards the release process; it is not a general detector for every possible
unknown or transformed ROM. Never embed ROM bytes into source or executables.

The installer contains matching project source under Documentation/Source,
including the modified Munt renderer and build/install scripts. JUCE is an
external build dependency; obtain the pinned [JUCE 8.0.15 source](https://github.com/juce-framework/JUCE/tree/91ad83ae34a81e0833b1a2b0866f54846370ae53).
Its top-level and dependency notices are copied from the supplied checkout.
Do not silently substitute a different JUCE version. Source snapshots describe
the working tree used for packaging; `Build-info.json` records HEAD and whether
it was dirty. Commit before making the final public release.

From 0.1.38, CMake prepares a private `BUILD/d20-juce-source` tree using the
checked recipe in `patches/juce-8.0.15/`. The supplied checkout is never edited.
This enforces the native SysEx assembly boundary and forwards its diagnostics;
prebuilt JUCE packages are not supported for app builds. Do not point
`D20_JUCE_SOURCE_DIR` at the generated copy. Packaging requires the policy and
patch fingerprint in build metadata. See [native MIDI boundary](native-sysex-boundary.md).

## One workflow for both platforms

The normal release-build process is **Actions → Build installers → Run workflow**
in the public GitHub repository. No Windows machine or local build tools are
needed. Push the desired commit first, select its branch, and run the workflow
once. Both platforms build from that same commit with the same `d20_package`
CMake target, using the appropriate native compiler and installer tools.
Pushes to `main` and pull requests also run this same validation/build workflow.

After both builds and their tests succeed, the workflow verifies the package
checksums and provides one **D20Emulator-installers** download containing:

- macOS universal `.pkg` (Intel and Apple Silicon), with Standalone/AU/VST3;
- Windows x64 `Setup.exe`, with Standalone/VST3;
- a manual-install ZIP for each platform and SHA-256 checksums for both.

The combined artifact is retained for 14 days; per-platform artifacts are kept
for 7 days. Download and retain the files you want to distribute. The workflow
does not publish a GitHub Release, sign installers or notarize packages. It uses
standard GitHub-hosted runners, whose compute is [free for public repositories](https://docs.github.com/en/actions/concepts/billing-and-usage).
Artifact storage still follows the account's allowances. No ROMs or signing
secrets are needed for this build.

The local build instructions below are optional alternatives for custom OS
targets, offline builds and troubleshooting; they use the same packaging code.

## Local macOS build

Install Xcode Command Line Tools, CMake 3.22+, Python 3.10+, and obtain JUCE
8.0.15. Build on macOS. For example, from the project root:

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release \
  -DD20_JUCE_SOURCE_DIR="/absolute/path/to/JUCE" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64'
cmake --build build/release --config Release --target d20_package --parallel 4
```

This produces a universal app/AU/VST3, `.pkg`, ZIP and SHA-256 checksums in
`build/release/packages/`. For a single architecture set `arm64` or `x86_64`.
The packager inspects actual Mach-O architecture and deployment targets and
checks bundle versions, signatures and library dependencies. The installer
enforces the highest minimum OS across the payload, preserves bundle structure,
offers component selection, and installs to fixed shared locations without
relocating to an old copy. There are no privileged post-install scripts.

Use an SDK/compiler capable of your chosen deployment target. Source changes
or an older toolchain may be needed for older systems; lowering a number alone
does not establish compatibility. Test on the oldest target OS and both CPU
architectures before claiming support. A universal build does not mean both
architectures were executed on the build host.

For configurable output or ZIP only, build the three plug-in targets, then:

```sh
python3 tools/package_release.py --build-dir build/release \
  --juce-source "/absolute/path/to/JUCE" --output build/my-packages --format zip
```

The default package is for local/development use: bundle signing is ad hoc and
the `.pkg` is unsigned. For public distribution, sign all three completed
bundles with your **Developer ID Application** identity using hardened runtime
and timestamp, then invoke the Python command with
`--installer-identity "Developer ID Installer: …"` and a fresh output folder.
Do this after the final build, since the build's post-processing ad hoc signs
the bundles. Submit the `.pkg` using `xcrun notarytool submit … --wait` with your
own keychain profile, then staple and validate using `xcrun stapler`. For the
ZIP, notarize/staple the app and plug-in bundles before producing the final ZIP.
Check signatures and Gatekeeper on a clean machine. Recalculate published
SHA-256 checksums after stapling changes a package. No signing keys are stored
in the repository, and packaging does not upload or notarize automatically.

## Local Windows build

Install Visual Studio 2022 with Desktop development with C++, a Windows SDK,
CMake 3.22+, Python 3.10+, JUCE 8.0.15 and [Inno Setup 6.3+](https://jrsoftware.org/isinfo.php).
From PowerShell in the project root:

```powershell
cmake -S . -B build/release -G "Visual Studio 17 2022" -A x64 `
  -DD20_JUCE_SOURCE_DIR="C:/path/to/JUCE" -DD20_STATIC_MSVC_RUNTIME=ON
cmake --build build/release --config Release `
  --target D20Emulator_Standalone D20Emulator_VST3 --parallel 4
py -3 tools/package_release.py --build-dir build/release `
  --juce-source "C:/path/to/JUCE" `
  --iscc "C:/Program Files (x86)/Inno Setup 6/ISCC.exe"
```

With `ISCC` on PATH, `--target d20_package` is also available. `--format zip`
needs no Inno compiler. The script checks both PE machine types and rejects
non-x64 builds. Inno's stable AppId supports upgrades and removal. Standalone
and VST3 are selectable; documentation/source are always installed. The VST3
destination is configurable and remembered across upgrades. Keep it stable:
moving it can leave an old copy in a host's scan path. Uninstallation removes
installed program files, not external ROMs, projects or profile preferences.

The project-wide `D20_STATIC_MSVC_RUNTIME=ON` applies before adding JUCE and
Munt, using the CMake MSVC runtime property consistently. The packager rejects
dynamic-runtime configurations. This avoids online prerequisites/redistributable
installers; it does not bundle Windows system DLLs or third-party drivers.
MSVC/x64 is the packaged configuration; MinGW, 32-bit and native ARM64 require
explicit adaptation and testing. JUCE's documented Windows baseline is 10
1607; older Windows needs a separate compatibility effort. The optional ASIO SDK
is not enabled in this recipe.

`packaging/windows/D20Emulator.iss` is intentionally editable. If changing the
OS baseline, validate the binaries first, then adjust `WindowsMinVersion` as
well as the build/report settings. For public releases, Authenticode sign the
app and VST3 binary before packaging, then sign the final Setup.exe and replace
its published checksum. Verify with Windows signing tools. The recipe neither
downloads prerequisites on an end-user's machine nor bypasses OS security.

## Verification and release automation

Run `python3 -m unittest discover -s tests -p 'test_*.py'` for all Python tests
(including packaging guards). CTest also includes this suite in core and plugin
builds. Build and run the public CTest suite separately. The manually
dispatched `.github/workflows/package.yml` builds on macOS and Windows, runs
the public tests and packaging guards, and collects unsigned packages into one
verified download. It does not publish a release, include ROMs or use signing credentials.

Before publishing, inspect the payload and checksums; install, launch, scan and
uninstall on clean target systems with your own external ROMs. Test both a fresh
profile and upgrade with existing settings. Installer construction alone cannot
prove audio/MIDI, driver behavior or DAW compatibility. Keep the ZIP fallback
and source with each release so users can adapt paths or rebuild for their own
environment.

Implementation references: [Inno architecture rules](https://jrsoftware.org/ishelp/topic_setup_architecturesinstallin64bitmode.htm),
[CMake MSVC runtime property](https://cmake.org/cmake/help/latest/prop_tgt/MSVC_RUNTIME_LIBRARY.html),
and the pinned JUCE checkout's README and license notices.

## Version policy

Ordinary local builds retain the current application version. Diagnostics
includes the short Git revision, with a modified marker for tracked edits.
The D-20, U-110 and U-220 number releases independently. For changed binaries,
increment the CMake patch version before distribution. Align the app, plug-ins,
installer, documentation, GitHub tag and release. Never replace, delete or move
a published tag. Reserve revision suffixes such as `-r2` for exceptional
packaging-only corrections using identical, previously verified binaries.

Fetch tags before distribution with `git fetch --tags`. Actions checks out full
history. The package command rejects previously tagged versions, including
revision-only tags, for both ZIP and installer output. A source-only development
build does not require an increment. For historical validation run
`python3 tools/package_release.py --build-dir build/release --juce-source "$JUCE" --dry-run`.
This audits a temporary payload without producing downloads. Build from a
clean checkout outside synced folders when possible. On macOS staging removes
Finder metadata, verifies signatures, and checks expanded package receipts,
upgrade flags, destination files and hashes against the manual payload.
Windows retains its AppId, publisher, application folder and previous VST3 path.
Never ship local preferences, default states or ROMs.
