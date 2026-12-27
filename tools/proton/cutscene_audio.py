#!/usr/bin/env python3
"""Pair the editor clock with one explicitly selected PulseAudio sink input."""
import argparse
import os
from pathlib import Path
import selectors
import subprocess
import tempfile
import time

BPM = 48 * 2 * 2  # bytes/ms, 48 kHz stereo signed 16-bit little-endian
FORMAT = ["--raw", "--format=s16le", "--channels=2", "--rate=48000", "--latency-msec=40"]


def sidecar(folder, name):
    if Path(name).name != name or not name.endswith(".rpclip") or "\\" in name:
        raise ValueError("invalid clip basename")
    return folder / (name + ".cutscene.s16le")


class Audio:
    def __init__(self, folder):
        self.folder = folder
        self.pending = bytearray()
        # A pipe read may split a four-byte stereo frame, even while idle.
        self.phase = 0
        self.tmp = self.pos = self.player = self.playing = None
        self.last = 0.0
        self.recording = False
        self.peak = False

    def feed(self, chunk):
        old_phase = self.phase
        self.phase = (self.phase + len(chunk)) % 4
        if self.pos is None:
            return
        if not self.pending and old_phase:
            # The frame began before the cutscene. Skip its remaining bytes.
            chunk = chunk[4 - old_phase:]
        self.pending.extend(chunk)
        if len(self.pending) > 2000 * BPM:
            del self.pending[:(len(self.pending) - 2000 * BPM + 3) // 4 * 4]

    def stop(self):
        if self.player:
            self.player.terminate()
            self.player.wait()
        self.playing = self.player = None

    def finish(self, name=None):
        self.recording = False
        self.pending.clear()
        self.pos = None
        if self.tmp:
            self.tmp.close()
            path = Path(self.tmp.name)
            if name and self.peak:
                target = sidecar(self.folder, name)
                if target.exists() or target.is_symlink():
                    print("Existing audio kept. New take left at", path, flush=True)
                else:
                    os.link(path, target)
                    path.unlink()
                    print("Saved", target, flush=True)
            else:
                if name:
                    print("No non-silent cutscene samples received", flush=True)
                path.unlink()
            self.tmp = None
        self.peak = False

    def capture(self, ms):
        if self.pos is not None and ms > self.pos:
            if not self.tmp:
                self.tmp = tempfile.NamedTemporaryFile(dir=self.folder, delete=False, suffix=".pcm.part")
                self.tmp.seek(self.pos * BPM)
            # Preserve consecutive sample blocks across jittery game ticks.
            # Re-anchor only after an actual gap (pause or a stalled stream).
            end = len(self.pending) // 4 * 4
            if abs(self.tmp.tell() + end - ms * BPM) > 150 * BPM:
                self.tmp.seek(max(self.pos * BPM, ms * BPM - end))
                end = min(end, (ms - self.pos) * BPM)
            data = self.pending[:end]
            self.peak = self.peak or any(data)
            self.tmp.write(data)
            del self.pending[:len(self.pending) // 4 * 4]
        else:
            self.pending.clear()
            if self.tmp:
                self.tmp.seek(ms * BPM)
        self.pos = ms

    def play(self, name, ms, now):
        target = sidecar(self.folder, name)
        if self.playing == target:
            drift = ms - self.start_ms - (now - self.start_time) * 1000
            if abs(drift) < 125:
                return
        self.stop()
        self.playing, self.start_ms, self.start_time = target, ms, now
        if target.is_symlink() or not target.is_file() or target.stat().st_size <= ms * BPM:
            return
        with target.open("rb") as f:
            f.seek(ms * BPM)
            self.player = subprocess.Popen(["pacat", "--playback", *FORMAT], stdin=f)

    def event(self, line, now):
        op, stamp, name = line.rstrip("\n").split(" ", 2)
        ms = int(stamp)
        if not 0 <= ms <= 0xffffffff:
            raise ValueError("invalid clock")
        self.last = now
        if op == "P":
            self.play(name, ms, now)
            return
        self.stop()
        if op == "B":
            self.finish()
            self.recording = True
        elif self.recording:
            if op == "C":
                self.capture(ms)
            else:
                if self.pos is not None and op in ("S", "I"):
                    self.capture(ms)
                self.pos = None
                if op in ("S", "D"):
                    self.finish(name if op == "S" else None)

    def expire(self, now):
        if now - self.last > 0.4:
            self.stop()
            self.pos = None


def run(folder, stream, monitor):
    clock = folder / "cutscene.clock"
    if not folder.is_dir():
        raise SystemExit("Provide the existing ReplayClips directory")
    audio = Audio(folder)
    cmd = ["parec", *FORMAT, "--device=" + monitor, "--monitor-stream=" + str(stream)]
    # Ignore old commands, including a previous run's playback requests.
    previous = clock.stat() if clock.exists() else None
    offset = previous.st_size if previous else 0
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc, selectors.DefaultSelector() as poll:
        poll.register(proc.stdout, selectors.EVENT_READ)
        try:
            print("Waiting for new manual takes in", folder, flush=True)
            while True:
                if poll.select(0.01):
                    data = os.read(proc.stdout.fileno(), 65536)
                    if not data:
                        raise SystemExit("Game monitor closed. Check the sink input ID and monitor.")
                    audio.feed(data)
                now = time.monotonic()
                audio.expire(now)
                if not clock.exists():
                    continue
                stat = clock.stat()
                if previous and (stat.st_ino != previous.st_ino or stat.st_size < offset):
                    audio.stop()
                    audio.finish()
                    offset = 0
                previous = stat
                if stat.st_size == offset:
                    continue
                with clock.open("rb") as f:
                    f.seek(offset)
                    for row in f:
                        if not row.endswith(b"\n"):
                            break
                        offset += len(row)
                        audio.event(row.decode("utf-8"), now)
        finally:
            proc.terminate()
            audio.stop()
            audio.finish()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("stream", type=int, help="RDR2 sink input index from pactl")
    parser.add_argument("monitor", help="matching sink monitor name (ends in .monitor)")
    args = parser.parse_args()
    if not args.monitor.endswith(".monitor") or args.stream < 0:
        parser.error("choose an output monitor and a non-negative sink input ID")
    try:
        run(args.folder, args.stream, args.monitor)
    except KeyboardInterrupt:
        pass
