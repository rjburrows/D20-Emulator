import hashlib
from pathlib import Path
import tempfile
import unittest

from tools.probe import find_chips, interleave_program, read_chip


class RomTests(unittest.TestCase):
    def test_interleave_places_b_on_even_lane(self):
        self.assertEqual(interleave_program(b"ABC", b"xyz"), b"xAyBzC")

    def test_interleave_rejects_invalid_lanes(self):
        for lanes in ((b"a", b"bb"), (b"", b"")):
            with self.subTest(lanes=lanes), self.assertRaises(ValueError):
                interleave_program(*lanes)

    def test_chip_validation(self):
        expected = b"good"
        digest = hashlib.sha256(expected).hexdigest()
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "test.bin"
            with self.assertRaises(FileNotFoundError):
                read_chip(path, len(expected), digest)
            path.write_bytes(expected)
            self.assertEqual(read_chip(path, len(expected), digest), expected)
            for wrong_size in (b"too", b"longer"):
                with self.subTest(data=wrong_size), self.assertRaisesRegex(ValueError, "bytes"):
                    path.write_bytes(wrong_size)
                    read_chip(path, len(expected), digest)
            path.write_bytes(b"bad!")
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                read_chip(path, len(expected), digest)


    def test_folder_resolution_uses_content_and_catalog_order(self):
        images = (b"chip A", b"chip B")
        specs = tuple((name, len(data), hashlib.sha256(data).hexdigest())
                      for name, data in zip(("A.bin", "B.bin"), images))
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / "B.bin").write_bytes(images[0])
            (folder / "renamed").write_bytes(images[1])
            (folder / "A.bin").write_bytes(b"wrong!")
            self.assertEqual(find_chips(folder, specs), list(images))
            subfolder = folder / "nested"
            subfolder.mkdir()
            (folder / "renamed").rename(subfolder / "renamed")
            with self.assertRaisesRegex(ValueError, "B.bin: SHA-256 mismatch"):
                find_chips(folder, specs)
