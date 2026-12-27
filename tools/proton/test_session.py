"""Exercise the desktop helper with synthetic PCM. No sound server needed."""
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from cutscene_audio import Audio, BPM, sidecar


class Session(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.audio = Audio(self.folder)
        self.addCleanup(self.audio.finish)
        self.addCleanup(self.audio.stop)

    def saved(self, name="scene.rpclip"):
        return sidecar(self.folder, name).read_bytes()

    @unittest.skipUnless(os.getenv("RE_TEST_CLOCK"), "run the combined suite for the C++ clock")
    def test_real_cpp_clock_across_rollover(self):
        rows = Path(os.environ["RE_TEST_CLOCK"]).read_text().splitlines()
        self.assertEqual(rows, [
            "B 0 ", "C 100 ", "C 140 ", "I 160 ", "S 220 first part.rpclip",
            "B 0 ", "C 10 ", "S 30 second.rpclip",
        ])
        for row, duration, value in zip(rows, [0, 100, 40, 20, 60, 0, 10, 20], b"xxabxxxc"):
            self.audio.feed(bytes([value]) * (duration * BPM))
            self.audio.event(row, 0.01)
        self.assertEqual(self.saved("first part.rpclip"),
                         bytes(100 * BPM) + b"a" * (40 * BPM) + b"b" * (20 * BPM))
        self.assertEqual(self.saved("second.rpclip"), bytes(10 * BPM) + b"c" * (20 * BPM))

    def test_partial_stereo_frame_at_scene_start(self):
        a = self.audio
        a.event("B 0 ", 0)
        a.feed(b"xx")
        a.event("C 0 ", 0)
        a.feed(b"xx" + b"a" * BPM)
        a.event("S 1 scene.rpclip", 0.001)
        self.assertEqual(self.saved(), b"a" * BPM)

    def test_irregular_audio_packets(self):
        a = self.audio
        a.event("B 0 ", 0)
        a.event("C 0 ", 0)
        data = bytes(range(192)) * 100
        a.feed(data[:4103])
        a.event("C 40 ", 0.04)
        a.feed(data[4103:15002])
        a.event("C 80 ", 0.08)
        a.feed(data[15002:])
        a.event("S 100 scene.rpclip", 0.1)
        self.assertEqual(self.saved(), data)

    def test_stall_drops_queued_gameplay_and_preserves_position(self):
        a = self.audio
        a.event("B 0 ", 0)
        a.event("C 0 ", 0)
        a.feed(b"a" * BPM * 10)
        a.event("C 10 ", 0.01)
        a.feed(b"x" * BPM * 500)
        a.expire(0.51)
        a.event("C 510 ", 0.51)
        a.feed(b"b" * BPM * 10)
        a.event("S 520 scene.rpclip", 0.52)
        self.assertEqual(self.saved(), b"a" * BPM * 10 + bytes(BPM * 500) + b"b" * BPM * 10)

    def test_name_collision_preserves_both_takes(self):
        for value in (b"a", b"b"):
            self.audio.event("B 0 ", 0)
            self.audio.event("C 0 ", 0)
            self.audio.feed(value * BPM)
            self.audio.event("S 1 scene.rpclip", 0.001)
        self.assertEqual(self.saved(), b"a" * BPM)
        self.assertEqual([p.read_bytes() for p in self.folder.glob("*.part")], [b"b" * BPM])

    @patch("cutscene_audio.subprocess.Popen")
    def test_no_playback_for_missing_link_or_end(self, spawn):
        a = self.audio
        a.event("P 0 missing.rpclip", 0)
        file = sidecar(self.folder, "scene.rpclip")
        file.write_bytes(b"a" * BPM)
        sidecar(self.folder, "link.rpclip").symlink_to(file)
        a.event("P 0 link.rpclip", 0)
        a.event("P 1 scene.rpclip", 0)
        spawn.assert_not_called()

    def test_capture_queue_is_bounded_and_aligned(self):
        a = self.audio
        a.event("B 0 ", 0)
        a.event("C 0 ", 0)
        a.feed(b"x" * (3000 * BPM + 1))
        self.assertLessEqual(len(a.pending), 2000 * BPM)
        a.feed(b"xxx")
        self.assertEqual(len(a.pending), 2000 * BPM)

    def test_clock_bounds(self):
        for row in ("C -1 ", "C 4294967296 ", "C invalid ", "incomplete"):
            with self.subTest(row=row), self.assertRaises(ValueError):
                self.audio.event(row, 0)


if __name__ == "__main__":
    unittest.main()
