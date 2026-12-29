"""Decode actual hotkey exports and check the visible timeline, including MP4 edit lists."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def endpoints(path, frames, codec):
    stream, = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-count_frames", "-show_streams", "-of", "json", path,
    ]))["streams"]
    assert stream["codec_name"] == codec and stream["avg_frame_rate"] == "30/1", stream
    assert (stream["width"], stream["height"]) == (320, 180), stream
    assert int(stream["nb_read_frames"]) == frames, stream
    assert abs(float(stream["duration"]) - frames / 30) < .001, stream
    output = subprocess.check_output([
        "ffmpeg", "-v", "error", "-i", path, "-vf", f"select='eq(n,0)+eq(n,{frames-1})'",
        "-vsync", "0", "-pix_fmt", "rgba", "-f", "rawvideo", "-",
    ])
    size = 320 * 180 * 4
    assert len(output) == 2 * size
    return output[:size], output[size:]


def clip(root, name, files):
    directory, = (root / name).iterdir()
    assert directory.name.startswith("Replay-") and not directory.name.endswith(".partial")
    assert {p.name for p in directory.iterdir()} == set(files)
    return directory


def main():
    if not shutil.which("ffmpeg") or not shutil.which("ffprobe"):
        return 77
    with tempfile.TemporaryDirectory(prefix="replay test ") as directory:
        root = Path(directory)
        # Only the independent verifier gets command-line FFmpeg tools.
        status = subprocess.run([str(Path(sys.argv[1]).resolve()), root],
                                env=dict(os.environ, PATH=directory)).returncode
        if status:
            return status
        clean = clip(root, "clean", ["gameplay.mp4"])
        combined = clip(root, "combined", ["replay.mp4"])
        layers = clip(root, "layers", ["gameplay.mp4", "hud.mov"])
        # Initial frame, 1.1 seconds at 30 fps and one new frame per cut.
        opening, plain = endpoints(clean / "gameplay.mp4", 36, "h264")
        assert opening[1] > 220, "Interruption discarded the pre-freeze scene"
        baked, _ = endpoints(combined / "replay.mp4", 4, "h264")
        assert plain[2] > 220 and baked[2] < 40, "Scope missing from HUD export or baked into clean video"
        first, last = endpoints(layers / "gameplay.mp4", 1800, "h264")
        assert first[1] > 220 and last[2] > 220, "Lead-in frame visible or end of clip missing"
        start, end = endpoints(layers / "hud.mov", 1800, "qtrle")
        assert start[3] == 0 and max(start[3::4]) > 220, "Expected transparent background and visible HUD"
        assert 230 < end[3] < 250, "Missing final translucent scope"
    return 0


if __name__ == "__main__":
    sys.exit(main())
