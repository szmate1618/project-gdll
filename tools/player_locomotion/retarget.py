#!/usr/bin/env python3
"""Combine retargeted CC0 motion and original animation keys on the player rig."""
from __future__ import annotations

import argparse
import hashlib
import io
import json
from pathlib import Path
import sys
from zipfile import ZipFile

import numpy as np
from scipy.ndimage import gaussian_filter1d
from scipy.spatial.transform import Rotation

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from src.glb import read_glb
from tools.player_locomotion.diagonals import diagonal_clips
from tools.player_locomotion.directions import directional_clips
from tools.player_locomotion.postures import posture_clips
from tools.player_locomotion.transitions import transition_clips
from tools.player_locomotion.turns import turn_clips

ARCHIVE_SHA256 = "64ca5ab4a92c9da079c5e88ca509391b0a58a24ccf2a1307b16e2f0fc6b23ffc"
CLIPS = {"idle": "Idle_relaxed", "walk": "Walk_forwards",
         "jog": "Run_jog_forwards", "run": "Run_sprint",
         "takeoff": "Jump_take_off", "air": "Jump_in_the_air", "landing": "Jump_landing"}


def source_motion(glb):
    """Evaluate the uniform, linear TRS tracks in the pinned KinemIQ release."""
    doc, buffer = read_glb(glb)
    animation, = doc["animations"]

    def values(index):
        accessor = doc["accessors"][index]
        view = doc["bufferViews"][accessor["bufferView"]]
        width = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[accessor["type"]]
        if accessor["componentType"] != 5126 or view.get("byteStride", width * 4) != width * 4:
            raise ValueError("Expected tightly packed floats")
        offset = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
        return np.frombuffer(buffer, "<f4", accessor["count"] * width, offset).reshape(-1, width)

    time = values(animation["samplers"][0]["input"])[:, 0]
    if not np.allclose(time, np.arange(len(time)) / 30):
        raise ValueError("Expected uniform 30 Hz source")
    tracks = {}
    for channel in animation["channels"]:
        sampler = animation["samplers"][channel["sampler"]]
        if sampler["interpolation"] != "LINEAR" or not np.array_equal(time, values(sampler["input"])[:, 0]):
            raise ValueError("Unexpected keyframe layout")
        target = channel["target"]
        tracks[target["node"], target["path"]] = values(sampler["output"])

    positions = {}

    def visit(index, parent):
        node = doc["nodes"][index]
        local = np.tile(np.eye(4), (len(time), 1, 1))
        rotation = tracks.get((index, "rotation"), node.get("rotation", [0, 0, 0, 1]))
        local[:, :3, :3] = Rotation.from_quat(rotation).as_matrix() * node.get("scale", [1, 1, 1])
        local[:, :3, 3] = tracks.get((index, "translation"), node.get("translation", [0, 0, 0]))
        world = parent @ local
        positions[node["name"]] = world[:, :3, 3]
        for child in node.get("children", []):
            visit(child, world)

    for root in doc["scenes"][doc.get("scene", 0)]["nodes"]:
        visit(root, np.eye(4))
    return positions, float(time[-1])


def basis(x, y):
    """Make a joint frame from the lateral axis and the direction toward its parent."""
    def normalized(vector):
        return vector / np.linalg.norm(vector, axis=1, keepdims=True)

    y = normalized(y)
    z = normalized(np.cross(x, y))
    return Rotation.from_matrix(np.stack((np.cross(y, z), y, z), axis=2))


def retarget(glb, gait, right_strike):
    """Keep local rotations, relative hip sway and swing-foot shape, all in metres/radians."""
    p, duration = source_motion(glb)
    pelvis = p["pelvis"]
    loop = gait not in ("takeoff", "landing")
    # Keep both ends of a one-shot, including the compression at impact.
    # Only loops have a repeated final key and need drift removed.
    keep = slice(None, -1 if loop else None)
    if loop:
        offset = pelvis - np.linspace(pelvis[0], pelvis[-1], len(pelvis))
        offset -= offset[keep].mean(axis=0)
    else:
        offset = pelvis - pelvis[-1]
    # The source has very sharp arm reversals. Filter in the moving pelvis
    # frame across both ends of the loop, without shifting contact times.
    for joint, positions in p.items():
        if joint.startswith(("upperarm_", "lowerarm_", "hand_")):
            relative = gaussian_filter1d((positions - pelvis)[keep], 2.0, axis=0,
                                         mode="wrap" if loop else "nearest")
            p[joint] = pelvis + (np.vstack((relative, relative[0])) if loop else relative)
    lateral = p["thigh_l"] - p["thigh_r"]
    hips = basis(lateral, np.cross([0, 0, 1], lateral))
    shoulders = p["upperarm_l"] - p["upperarm_r"]
    spine = basis(shoulders, p["neck_01"] - pelvis)
    # The preview rig has one rigid chest instead of three spine segments.
    chest = Rotation.from_rotvec((spine.as_rotvec() - [.12, 0, 0]) * [.58, .62, .55])
    head = basis(np.broadcast_to([1., 0, 0], pelvis.shape), p["head_leaf"] - p["Head"])
    head = head * Rotation.from_rotvec([-.25, 0, 0])
    rotations = [hips, hips.inv() * chest, chest.inv() * head]
    feet = []
    for side in ("l", "r"):
        shoulder, elbow, hand = (p[f"{name}_{side}"] for name in ("upperarm", "lowerarm", "hand"))
        arm = basis(shoulders, shoulder - elbow)
        forearm = basis(shoulders, elbow - hand)
        rotations += [chest.inv() * arm, arm.inv() * forearm]
        ankle = p[f"foot_{side}"]
        toe = p[f"ball_{side}"] - ankle
        # The toe joint sits 30 degrees below the ankle with the sole flat.
        pitch = np.arctan2(-toe[:, 1], toe[:, 2]) - np.pi / 6
        # A floating ankle never reaches the floor. Use the same 10 cm
        # standing height as the takeoff and landing keys for the whole jump.
        height = .10 if gait in ("takeoff", "air", "landing") else ankle[:, 1].min()
        feet += [np.maximum(0, ankle[:, 1] - height), pitch]

    # Preserve the source joint keys. Only the player's final pose is skinned.
    keys = np.column_stack([offset[:, :2], *(r.as_quat() for r in rotations), *feet])[keep]
    return {"duration": round(duration, 6), "rightStrike": right_strike,
            "keys": np.round(keys, 5).tolist()}


def prepare(archive: bytes) -> dict:
    if hashlib.sha256(archive).hexdigest() != ARCHIVE_SHA256:
        raise ValueError("Expected KinemIQ_Free_Animations_CC0_GLB.zip v1.0")
    # Reviewed touchdown keys at 30 Hz. Stride cycles all begin on the left foot.
    right_strikes = {"walk": 20, "jog": 13, "run": 10}
    with ZipFile(io.BytesIO(archive)) as source:
        return {"version": 6, **{
            gait: retarget(source.read(f"GLB/{name}.glb"), gait, right_strikes.get(gait))
            for gait, name in CLIPS.items()
        }, **directional_clips(), "transitions": {**transition_clips(), **diagonal_clips()},
            **turn_clips(), **posture_clips()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--output", type=Path, default=ROOT / "assets/player/locomotion.json")
    args = parser.parse_args()
    data = prepare(args.archive.read_bytes())
    args.output.parent.mkdir(exist_ok=True, parents=True)
    # One row per key keeps the generated file diffable.
    text = json.dumps(data, allow_nan=False, separators=(",", ":")).replace("],[", "],\n[")
    args.output.write_text(text + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
