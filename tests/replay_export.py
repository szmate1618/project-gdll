"""Decode actual hotkey exports and check the visible timeline, including MP4 edit lists."""
import csv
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


def clip(root, name, files, count):
    directory, = (root / name).iterdir()
    assert directory.name.startswith("Replay-") and not directory.name.endswith(".partial")
    assert {p.name for p in directory.iterdir()} == {*files, "performance.csv"}
    with (directory / "performance.csv").open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    video = 0
    for row in rows:
        tick = int(row["video_frame"])
        assert 0 <= tick < count and abs(float(row["video_ms"]) - tick * 1000 / 30) < .001
        assert float(row["frame_ms"]) == 20 and float(row["fps"]) == 50
        assert float(row["cpu_simulation_ms"]) == 2 and float(row["cpu_render_ms"]) == 6
        assert float(row["cpu_replay_ms"]) >= 0
        if int(row["video_frames"]):
            assert tick == video
            video += int(row["video_frames"])
    assert video == count
    if name == "combined":
        assert [int(r["video_frames"]) for r in rows] == [3, 1]
        assert float(rows[0]["gpu_ms"]) == 4.5
    if name == "clean":
        assert [int(r["video_frame"]) for r in rows] == [0, 30, 33, 33, 34, 35]
        assert int(rows[3]["video_frames"]) == 0
    if name == "layers":
        assert int(rows[0]["frame"]) == 3  # Tick 17 is the first visible frame.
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
        clean = clip(root, "clean", ["gameplay.mp4"], 36)
        combined = clip(root, "combined", ["replay.mp4"], 4)
        layers = clip(root, "layers", ["gameplay.mp4", "hud.mov"], 1800)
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
