import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from cutscene_audio import Audio, BPM, sidecar


class TestCinema(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.folder = Path(d.name)
        self.audio = Audio(self.folder)
        self.addCleanup(self.audio.finish)

    def test_scene_pause_resume_and_filename(self):
        a = self.audio
        a.event("B 0 ", 0)
        a.feed(b"x" * BPM * 3000)
        self.assertEqual(len(a.pending), 2000 * BPM)
        a.event("C 3000 ", 3)
        a.feed(b"a" * BPM * 50)
        a.event("C 3050 ", 3.05)
        a.event("I 3050 ", 3.06)
        a.feed(b"x" * BPM * 40)
        a.event("C 3100 ", 3.1)
        a.feed(b"b" * BPM * 20)
        a.event("S 3120 A B.rpclip", 3.12)
        raw = sidecar(self.folder, "A B.rpclip").read_bytes()
        self.assertEqual(raw, bytes(3000*BPM) + b"a"*50*BPM + bytes(50*BPM) + b"b"*20*BPM)

    @patch("cutscene_audio.subprocess.Popen")
    def test_seek_pause_and_timeout(self, spawn):
        a = self.audio
        sidecar(self.folder, "x.rpclip").write_bytes(b"x"*BPM*1000)
        offsets = []
        spawn.side_effect = lambda cmd, stdin: offsets.append(stdin.tell()) or spawn.return_value
        a.event("P 20 x.rpclip", 0)
        a.event("P 60 x.rpclip", 0.04)
        a.event("P 800 x.rpclip", 0.08)
        self.assertEqual(offsets, [20*BPM, 800*BPM])
        a.event("I 830 ", 0.11)
        self.assertIsNone(a.player)
        a.event("P 830 x.rpclip", 0.2)
        a.expire(1)
        self.assertIsNone(a.player)

    def test_discard_silence_and_name_validation(self):
        for op, value in [("D", b"x"), ("S", bytes(1))]:
            self.audio.event("B 0 ", 0)
            self.audio.event("C 0 ", 0)
            self.audio.feed(value * 10 * BPM)
            self.audio.event(op+" 10 x.rpclip", 0.01)
        self.assertFalse(list(self.folder.iterdir()))
        with self.assertRaises(ValueError):
            sidecar(self.folder, "../other.rpclip")


if __name__ == "__main__":
    unittest.main()
