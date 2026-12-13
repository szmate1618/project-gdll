#!/usr/bin/env python3
"""Run the development demo with a local copy of Human+LowPoly1.fbx."""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from src.glb import pack_glb

# The demo's joint centers and weights are fitted to this specific mesh.
# Only decode the two known FBX 7400 arrays after checking the entire file.
SOURCE_SHA256 = "180df3d5bd59f338c611599dab43c93f66790b8b33c8d039f1185018b4138108"


def mannequin_glb(source: bytes) -> bytes:
    if hashlib.sha256(source).hexdigest() != SOURCE_SHA256:
        raise ValueError("Expected the original 650-vertex Human+LowPoly1.fbx download")

    def array(name: bytes, kind: str):
        cursor = source.index(name + kind.encode()) + len(name) + 1
        count, encoding, size = struct.unpack_from("<III", source, cursor)
        if encoding != 1:
            raise ValueError("Expected compressed FBX data")
        raw = zlib.decompress(source[cursor + 12:cursor + 12 + size])
        return struct.unpack(f"<{count}{kind}", raw)

    xyz = array(b"Vertices", "d")
    height = xyz[1::3]
    floor = min(height)
    scale = 1.8 / (max(height) - floor)
    points = [(x * scale, (y - floor) * scale, z * scale)
              for x, y, z in zip(xyz[::3], height, xyz[2::3])]
    indices = []
    face = []
    for index in array(b"PolygonVertexIndex", "i"):
        face.append(index if index >= 0 else ~index)
        if index < 0:
            for i in range(2, len(face)):
                indices.extend((face[0], face[i - 1], face[i]))
            face.clear()

    vertices = b"".join(struct.pack("<3f", *p) for p in points)
    triangles = struct.pack(f"<{len(indices)}H", *indices)
    document = {
        "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}],
        "buffers": [{"byteLength": len(vertices) + len(triangles)}],
        "bufferViews": [
            {"buffer": 0, "byteLength": len(vertices)},
            {"buffer": 0, "byteOffset": len(vertices), "byteLength": len(triangles)},
        ],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": len(points), "type": "VEC3",
             "min": list(map(min, zip(*points))), "max": list(map(max, zip(*points)))},
            {"bufferView": 1, "componentType": 5123, "count": len(indices), "type": "SCALAR"},
        ],
    }
    return pack_glb(document, vertices + triangles)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fbx", type=Path)
    parser.add_argument("options", nargs=argparse.REMAINDER, help="Options passed to player_locomotion_demo")
    args = parser.parse_args()
    try:
        data = mannequin_glb(args.fbx.read_bytes())
        with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="private-player-") as work:
            path = Path(work) / "player.glb"
            path.write_bytes(data)
            return subprocess.run([ROOT / "build/player_locomotion_demo", "--mannequin", path,
                                   *args.options], check=False).returncode
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    sys.exit(main())
