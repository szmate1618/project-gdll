"""Decode hotkey and exit exports and check the visible timeline, including MP4 edit lists."""
import csv
import json
import os
from pathlib import Path
import shutil
import struct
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


def check_hud(path):
    """Parse the archive without a GL context, game assets or C++ layouts."""
    data = path.read_bytes()
    offset = 0

    def read(fmt):
        nonlocal offset
        fields = struct.unpack_from("<" + fmt, data, offset)
        offset += struct.calcsize("<" + fmt)
        return fields

    def count():
        return read("I")[0]

    images, meshes, views, groups = [], [], [], []
    clips = textures = maps = 0

    def image():
        index = count()
        if index == len(images) + 1:
            w, h = read("II")
            assert w and h
            images.append(read(f"{w * h * 4}s")[0])
        assert index <= len(images)
        return images[index - 1] if index else None

    assert read("8s4I") == (b"GDHUD001", 320, 180, 30, 6)
    for ticks, sight in [(3, 0), (1, 0), (1, 2), (1, 2)]:
        assert read("8I") == (ticks, 0, 0, 320, 180, 320, 180, sight)
        if sight:
            assert read("3f") == (0, 0, 0)
        assert read("II") == (320, 180)
        panels = count()
        if panels:
            assert panels == 25
            read("3f")
            for _ in range(panels):
                _, _, w, h, opacity = read("4fI")
                if w > 0 and h > 0:
                    groups.append(struct.unpack("<e", struct.pack("<H", opacity))[0])
        transforms = count()
        read(f"{16 * transforms}f")
        for _ in range(count()):
            _, _, _, _, width, _, transform, mesh = read("2f4i2I")
            assert transform < transforms
            clips += width > 0
            if mesh:
                if mesh == len(meshes) + 1:
                    vertices = count()
                    read(f"{vertices * 20}s")
                    indices = count()
                    assert indices % 3 == 0 and max(read(f"{indices}I")) < vertices
                    meshes.append(vertices)
                assert mesh <= len(meshes)
                textures += image() is not None
                continue
            assert count() == 1
            if not maps:
                satellite = image()
                assert len(satellite) == 64 and satellite[:4] == bytes([220, 30, 20, 255])
                uv = read("9d")
                assert abs(uv[0] - 1/400) < 1e-8 and abs(uv[4] - 1/300) < 1e-8
                assert uv[6:] == (.5, .5, 1)
                assert read("fI") == (300, 6)
                roads = read("12f")
                assert set(roads[::2]) == {80, 100} and set(roads[1::2]) == {-350, 350}
                maps += 1
            mini, w, h, x, z, du, dv, cached, cx, cz = read("I6fI2f")
            assert w > 0 and h > 0
            if mini:
                assert cached and (cx, cz) == (0, 0)
                views.append((x, z))
            else:
                assert du > 0 and dv > 0
                views.append("full")
    assert views == [(0, 0), (24, 0), (24, 0), "full"], views
    assert groups and 0 < max(groups) <= 1
    assert meshes and clips and textures > len(images) > 1
    assert offset == len(data), "Unexpected trailing frames or repeated map data"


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
        portable = clip(root, "portable", ["gameplay.mp4", "hud.zst"], 6)
        # Holding Ctrl must leave both F11 formats unchanged.
        clip(root, "portable-ctrl", ["gameplay.mp4", "hud.zst"], 6)
        clip(root, "combined-ctrl", ["replay.mp4"], 4)
        check_hud(root / "portable.raw")
        opening, closing = endpoints(portable / "gameplay.mp4", 6, "h264")
        assert opening[1] > 220 and closing[2] > 220, "HUD baked into portable gameplay"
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
