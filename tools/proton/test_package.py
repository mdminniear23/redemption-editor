from pathlib import Path
import struct
import tempfile
import unittest
import zipfile

from build_amethyst import PLUGIN, package


class TestPackage(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.binary = root / PLUGIN
        self.archive = root / "override.zip"
        # Synthetic header for layout checks only. Never installed or executed.
        self.data = bytearray(256)
        self.data[:2] = b"MZ"
        struct.pack_into("<I", self.data, 60, 128)
        struct.pack_into("<4sH16xHH", self.data, 128, b"PE\0\0", 0x8664, 0x2000, 0x20b)

    def test_root_plugin_only(self):
        self.binary.write_bytes(self.data)
        self.binary.with_suffix(".ini").write_text("user settings")
        package(self.binary, self.archive)
        with zipfile.ZipFile(self.archive) as z:
            self.assertEqual(z.namelist(), [PLUGIN])
            self.assertEqual(z.read(PLUGIN), self.data)

    def test_reject_bad_input_and_preserve_previous_zip(self):
        self.archive.write_bytes(b"previous")
        bad = self.data.copy()
        bad[132:134] = b"\x4c\x01"
        for invalid in (b"", self.data[:100], bad):
            self.binary.write_bytes(invalid)
            with self.assertRaises(ValueError):
                package(self.binary, self.archive)
            self.assertEqual(self.archive.read_bytes(), b"previous")
