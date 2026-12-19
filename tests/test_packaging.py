"""Release-safety checks using synthetic data; never require Roland ROMs."""
import hashlib
import json
from pathlib import Path
import plistlib
import stat
import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import xml.etree.ElementTree as ET
import zipfile

from tools import package_release as pkg


class PackagingTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def test_windows_installer_metadata(self):
        script = Path(__file__).resolve().parents[1] / "packaging/windows/D20Emulator.iss"
        lines = script.read_text(encoding="utf-8").splitlines()
        self.assertIn("AppPublisher=MIDI Vintage", lines)
        self.assertIn("AppVersion={#ReleaseVersion}", lines)

    def test_rejects_data_and_extensionless_rom_hash(self):
        for name in ("ROM.BIN", "song.mid", "backup.333", "patch.syx", "r15179879.ic33",
                     "rom-locations.xml", "personal.defaultstate", "start-with-default", ".writer.lock", "other.zip", "media/data.txt"):
            with self.subTest(name=name):
                path = self.root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"synthetic")
                with self.assertRaises(ValueError):
                    pkg.check_file(path, name, set())
        renamed = self.root / "harmless-looking-data"
        renamed.write_bytes(b"synthetic ROM content")
        with self.assertRaises(ValueError):
            pkg.check_file(renamed, renamed.name, {hashlib.sha256(renamed.read_bytes()).hexdigest()})

    def test_rejects_symlink_and_directory_escape(self):
        data = self.root / "data.txt"
        data.write_text("safe")
        link = self.root / "link"
        try:
            link.symlink_to(data)
        except OSError:
            self.skipTest("Symlinks need developer mode/privilege on Windows")
        with self.assertRaises(ValueError):
            pkg.audit_tree(self.root, set())

    def test_source_snapshot_uses_git_allowlist_and_rejects_added_rom(self):
        repo = self.root / "repo"
        repo.mkdir()
        (repo / "source.cpp").write_text("// source")
        (repo / "private.rom").write_bytes(b"private")
        with patch.object(pkg, "REPO", repo), patch.object(pkg.subprocess, "check_output", return_value=b"source.cpp\0"):
            pkg.copy_sources(self.root / "out", set())
        self.assertTrue((self.root / "out/source.cpp").exists())
        self.assertFalse((self.root / "out/private.rom").exists())
        with patch.object(pkg, "REPO", repo), patch.object(pkg.subprocess, "check_output", return_value=b"private.rom\0"):
            with self.assertRaises(ValueError):
                pkg.copy_sources(self.root / "bad", set())

    def test_zip_preserves_executable_and_hashes(self):
        stage = self.root / "release"
        stage.mkdir()
        exe = stage / "app"
        exe.write_bytes(b"synthetic executable")
        exe.chmod(0o755)
        hashes = pkg.audit_tree(stage, set())
        self.assertEqual(hashes["app"], hashlib.sha256(exe.read_bytes()).hexdigest())
        archive = self.root / "output.zip"
        pkg.make_zip(stage, archive)
        with zipfile.ZipFile(archive) as z:
            self.assertEqual(z.read("release/app"), exe.read_bytes())
            if pkg.sys.platform != "win32":
                self.assertTrue((z.getinfo("release/app").external_attr >> 16) & stat.S_IXUSR)

    def test_windows_pe_architecture_is_read_not_guessed(self):
        path = self.root / "test.exe"
        data = bytearray(128)
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 0x3c, 80)
        data[80:84] = b"PE\0\0"
        struct.pack_into("<H", data, 84, 0x8664)
        path.write_bytes(data)
        self.assertEqual(pkg.pe_arch(path), "x64")
        struct.pack_into("<H", data, 84, 0xaa64)
        path.write_bytes(data)
        with self.assertRaises(ValueError):
            pkg.pe_arch(path)

    def test_windows_version_uses_stdout_and_preserves_nonzero_revision(self):
        for raw, expected in (("0.1.52.0", "0.1.52"), ("0.1.52.7", "0.1.52.7")):
            with self.subTest(raw=raw):
                result = subprocess.CompletedProcess([], 0, raw, "#< CLIXML")
                with patch.object(pkg.subprocess, "run", return_value=result) as powershell:
                    self.assertEqual(pkg.windows_version(self.root / "D-20 Emulator.exe"), expected)
                    self.assertTrue(powershell.call_args.kwargs["capture_output"])
                    self.assertTrue(powershell.call_args.kwargs["check"])

    def test_windows_stale_version_stops_packaging(self):
        with patch.object(pkg, "pe_arch", return_value="x64"), patch.object(pkg, "windows_version", return_value="0.0.1"):
            with self.assertRaisesRegex(ValueError, "Stale product version"):
                pkg.stage_binaries(self.root, self.root / "out", "Windows", "1.2.3")

    def test_release_rejects_missing_or_invalid_native_boundary_metadata(self):
        metadata = self.root / 'd20-release-Release.json'
        for fields in ({}, {'juce_sysex_policy': 'D20-4096-v1', 'juce_patch_fingerprint': 'invalid'}):
            with self.subTest(fields=fields):
                metadata.write_text(json.dumps(dict(version='1.2.3', system='Darwin', config='Release', **fields)), encoding='utf-8')
                with self.assertRaisesRegex(ValueError, 'Missing bounded JUCE'):
                    pkg.main(['--build-dir', str(self.root), '--juce-source', str(self.root)])

    def test_mac_stale_version_stops_packaging(self):
        info = self.root / "Standalone/D-20 Emulator.app/Contents/Info.plist"
        info.parent.mkdir(parents=True)
        info.write_bytes(plistlib.dumps({"CFBundleShortVersionString": "0.0.1"}))
        with self.assertRaisesRegex(ValueError, "Stale version"):
            pkg.stage_binaries(self.root, self.root / "out", "Darwin", "1.2.3")

    def test_universal_macos_headers_are_not_dependencies(self):
        output = ("/build/app (architecture x86_64):\n"
                  "\t/usr/lib/libSystem.B.dylib (compatibility version 1.0.0, current version 1.0.0)\n"
                  "/build/app (architecture arm64):\n"
                  "\t/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa (compatibility version 1.0.0)\n")
        with patch.object(pkg, "run", return_value=output):
            pkg.check_macos_dependencies(self.root / "app")
        with patch.object(pkg, "run", return_value=output + "\t/opt/local/unbundled.dylib (compatibility version 1.0.0)\n"):
            with self.assertRaisesRegex(ValueError, "Unbundled/non-system"):
                pkg.check_macos_dependencies(self.root / "app")

    def test_mac_distribution_has_components_and_disables_relocation(self):
        stage = self.root / "payload"
        work = self.root / "work"
        work.mkdir()
        for component in ("Standalone", "AU", "VST3", "Documentation"):
            (stage / component).mkdir(parents=True)
            (stage / component / "data.txt").write_text("synthetic")

        def fake_run(*args):
            if args[0:2] == ("pkgbuild", "--analyze"):
                Path(args[-1]).write_bytes(plistlib.dumps([{"BundleIsRelocatable": True}]))
            return ""

        with patch.object(pkg, "run", side_effect=fake_run):
            pkg.mac_installer(stage, self.root / "out.pkg", "1.2.3", "universal", "11.0", work, None)
        xml = ET.parse(work / "Distribution.xml").getroot()
        self.assertEqual(xml.find("volume-check/allowed-os-versions/os-version").get("min"), "11.0")
        self.assertEqual(len(xml.findall("choice")), 4)
        self.assertEqual(xml.find("options").get("hostArchitectures"), "arm64,x86_64")
        for file in work.glob("*.plist"):
            self.assertFalse(plistlib.loads(file.read_bytes())[0]["BundleIsRelocatable"])


if __name__ == "__main__":
    unittest.main()
