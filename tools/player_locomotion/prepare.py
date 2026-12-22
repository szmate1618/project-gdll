#!/usr/bin/env python3
"""Bind Human+LowPoly1 for the game or prepare an encrypted local override."""
from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import struct
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
HEADER = b"GDRIG001"
VERTICES, INDICES = 650, 3888
VERTEX = struct.Struct("<3f4B4B")
PROTECTED_SIZE = len(HEADER) + 12 + VERTEX.size * VERTICES + 2 * INDICES + 16

# The rig's joint centers and weights are fitted to this specific mesh.
# Only decode the two known FBX 7400 arrays after checking the entire file.
SOURCE_SHA256 = "180df3d5bd59f338c611599dab43c93f66790b8b33c8d039f1185018b4138108"


def read_mannequin(source: bytes):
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

    return points, indices


def skin_weights(points):
    """Paint the source mesh's left and midline edge loops, then reflect across X."""
    # Palette layout is part of GDRIG001. See player_rig.hpp.
    pelvis, chest, head, spine, neck = 1, 2, 3, 14, 15
    left = {point: i for i, point in enumerate(points) if point[0] >= 0}

    def influences(index, right):
        thigh, shin, foot, arm, forearm = range(9, 14) if right else range(4, 9)
        collar, hand = (17, 19) if right else (16, 18)
        if index in (3, 6, 13):
            return {head: 81, neck: 19}
        if index <= 20:
            return {head: 100}
        if index in (22, 23, 25):
            return {head: 34, neck: 66}
        if index in (21, 24, 27, 187):
            return {neck: 55, chest: 45}

        # Index ranges follow the FBX control points. Isolate the fingers
        # and inner elbow even where the hand and thigh nearly touch.
        if 95 <= index <= 154:
            return {hand: 100}
        if 79 <= index <= 86 or 89 <= index <= 94:
            return {hand: 55, forearm: 45}
        if 155 <= index <= 170:
            return {forearm: 100}
        if index in (87, 88, 70):
            return {forearm: 75, arm: 25}
        if 71 <= index <= 78:
            return {forearm: 34, arm: 66}
        if 171 <= index <= 178:
            return {arm: 100}
        if index in (46, 49, 51, 68, 69):
            return {arm: 94, collar: 6}
        if index in (53, 56, 57, 63, 67, 320, 321, 322):
            return {arm: 68, collar: 27, chest: 5}
        if index in (47, 48, 50, 64, 66, 323, 324):
            return {arm: 33, collar: 57, chest: 10}
        if index in (33, 34, 35, 52, 54, 55):
            return {arm: 26, collar: 18, chest: 56}
        if index in (28, 29, 30, 65, 316, 319):
            return {collar: 66, chest: 34}
        if index in (189, 190, 191):
            return {collar: 32, neck: 17, chest: 51}

        # Keep the inseam centered, with a longer transition over the glutes.
        if index in (192, 200, 211, 219, 235):
            return {pelvis: 60, 4: 20, 9: 20}
        if index in (201, 202, 212, 237):
            return {pelvis: 50, thigh: 50}
        if index in (213, 215, 216, 238, 239):
            return {pelvis: 25, thigh: 75}
        if index in (203, 204, 231, 234):
            return {pelvis: 64, thigh: 36}
        if index in (195, 196, 197, 205, 214, 218):
            return {pelvis: 90, thigh: 10}
        if index == 225 or 251 <= index <= 257 or 266 <= index <= 273:
            return {shin: 100}
        if 222 <= index <= 230 or 248 <= index <= 250:
            return {thigh: 100}
        if index in (242, 243, 244, 246, 247, 334, 335, 336):
            return {thigh: 52, shin: 48}
        if index in (258, 259, 261, 262, 263, 264, 265, 245):
            return {shin: 50, foot: 50}
        if index == 260 or 274 <= index <= 315:
            return {foot: 100}

        if index in (36, 37, 38, 39, 40, 179, 186):
            return {spine: 80, chest: 20}
        if index in (41, 42, 43, 44, 45, 181, 188, 198, 199, 217, 221, 232, 233, 236, 240, 241):
            return {pelvis: 60, spine: 40}
        if 192 <= index <= 241:
            return {pelvis: 100}
        if 337 <= index <= 343:
            return {spine: 35, chest: 65}
        return {chest: 100}

    for x, y, z in points:
        blend = influences(left[abs(x), y, z], x < 0)
        if len(blend) > 4 or sum(blend.values()) != 100:
            raise ValueError("Invalid skin weights")
        yield tuple(blend) + (0,) * (4 - len(blend)), tuple(blend.values()) + (0,) * (4 - len(blend))


def bind(source: bytes) -> bytes:
    points, indices = read_mannequin(source)
    if len(points) != VERTICES or len(indices) != INDICES or min(indices) < 0 or max(indices) >= len(points):
        raise ValueError("Unexpected player topology")
    vertices = b"".join(VERTEX.pack(*point, *joints, *weights)
                        for point, (joints, weights) in zip(points, skin_weights(points)))
    return vertices + struct.pack(f"<{INDICES}H", *indices)


def pack(fbx: Path, destination: Path):
    """Transpose the bind records into byte planes for compression and embedding."""
    import zstandard
    data = bind(fbx.read_bytes())
    split = VERTICES * VERTEX.size
    vertices, indices = data[:split], data[split:]
    planes = b"".join(vertices[i::VERTEX.size] for i in range(VERTEX.size))
    planes += indices[::2] + indices[1::2]
    packed = zstandard.ZstdCompressor(level=19, write_checksum=True).compress(planes)
    destination.write_bytes(packed)


def prepare(fbx: Path, model: Path, key: Path):
    try:
        from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    except ImportError as error:
        raise ValueError("Use python3 with the cryptography package installed") from error
    payload = bind(fbx.read_bytes())
    key.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    if not key.exists():
        with os.fdopen(os.open(key, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600), "wb") as stream:
            stream.write(AESGCM.generate_key(bit_length=256))
    secret = key.read_bytes()
    if len(secret) != 32:
        raise ValueError("Expected a 32-byte key")
    nonce = os.urandom(12)
    protected = HEADER + nonce + AESGCM(secret).encrypt(nonce, payload, HEADER)
    model.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=model.parent, delete=False) as out:
        out.write(protected)
    os.replace(out.name, model)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fbx", type=Path)
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--pack", type=Path, help="Write the encoded game mesh for embedding instead of a local override")
    args = parser.parse_args()
    output = args.build / "multiplayer/assets/player/human.gdr"
    try:
        if args.pack:
            pack(args.fbx, args.pack)
            output = args.pack
        else:
            prepare(args.fbx, output, args.build / "private-player/human.key")
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"Prepared the player rig at {output}")
