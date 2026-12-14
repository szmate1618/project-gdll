"""Original directional keys for the player rig. No character data is required."""
import numpy as np
from scipy.spatial.transform import Rotation


def pose(sway, hips, chest, left, right, feet=(0, 0, 0, 0), *, look=None):
    """Author in centimetres and degrees, then store the same local joints as retarget.py.

    Sway is (left, up). Hip and chest angles are absolute XYZ in rig space.
    Each arm gives backswing, spread and elbow flexion. Feet alternate lift
    and toe-down angle, left first. The foot solver owns horizontal travel.
    """
    def angles(xyz):
        return Rotation.from_euler("xyz", xyz, degrees=True)

    pelvis, torso = angles(hips), angles(chest)
    head = angles(look if look is not None else (chest[0] * .25, 0, chest[2] * .15))
    rotations = [pelvis, pelvis.inv() * torso, torso.inv() * head]
    for sign, (back, spread, flex) in ((1, left), (-1, right)):
        # Fold the forearm slightly inward as the elbow opens away from the ribs.
        rotations += [angles((back, -.5 * sign * spread, sign * spread)),
                      angles((-flex, 0, -.55 * sign * spread))]
    return np.concatenate([np.array(sway) * .01, *(r.as_quat() for r in rotations),
                           np.array(feet) * [.01, np.pi / 180, .01, np.pi / 180]])


def opposite(key):
    """The second half of a symmetric backpedal exchanges left and right."""
    reflected = key.copy()
    reflected[0] *= -1
    joints = key[2:30].reshape(-1, 4)
    reflected[2:30] = (joints[[0, 1, 2, 5, 6, 3, 4]] * [1, -1, -1, 1]).ravel()
    reflected[30:] = key[[32, 33, 30, 31]]
    return reflected


def clip(duration, keys, *, loop=True):
    return {"duration": duration, "rightStrike": len(keys) // 2 if loop else None,
            "keys": np.round(keys, 5).tolist()}


def directional_clips():
    # Left foot out, weight onto the left, right foot in, then push off
    # again. The rightward cycles are mirrored at runtime with a phase shift.
    step = [
        pose((1, -4), (0, 3, -3), (4, -6, -4), (23, 24, 35), (-4, 17, 44), (0, 0, 2, 8)),
        pose((4, -6), (0, 2, -4), (5, -4, -5), (21, 22, 38), (0, 16, 44), (0, 0, 5, 14)),
        pose((5, -3), (0, 0, -2), (4, 0, -3), (12, 19, 40), (9, 17, 41), (0, 0, 8, 8)),
        pose((3, -1), (0, -2, 1), (3, 4, -2), (2, 16, 43), (18, 19, 36), (0, 0, 4, 2)),
        pose((0, -3), (0, -3, 3), (4, 6, -2), (-4, 15, 44), (23, 22, 34)),
        pose((-3, -5), (0, -2, 4), (5, 4, -3), (0, 17, 44), (21, 23, 36), (3, 8, 0, 0)),
        pose((-4, -2), (0, 0, 2), (4, 0, -4), (10, 22, 41), (12, 21, 39), (9, 12, 0, 0)),
        pose((-2, -1), (0, 2, -1), (3, -4, -4), (20, 25, 37), (1, 19, 42), (5, 3, 0, 0)),
    ]
    shuffle = [
        pose((1, -11), (0, 6, -4), (12, -12, -6), (39, 31, 68), (-5, 22, 84), (0, 0, 8, 17)),
        pose((5, -16), (0, 4, -6), (14, -8, -8), (34, 29, 73), (1, 20, 84), (0, 0, 15, 29)),
        pose((6, -9), (0, 0, -3), (11, 0, -7), (19, 24, 78), (17, 23, 78), (0, 0, 18, 24)),
        pose((3, -6), (0, -4, 1), (9, 9, -5), (4, 20, 82), (33, 27, 70), (4, 10, 9, 7)),
        pose((0, -10), (0, -6, 4), (10, 13, -4), (-4, 19, 84), (40, 30, 66), (8, 19, 0, 0)),
        pose((-4, -14), (0, -4, 6), (13, 9, -6), (0, 22, 82), (36, 31, 71), (14, 28, 0, 0)),
        pose((-5, -8), (0, 0, 3), (11, 0, -8), (17, 26, 78), (20, 28, 76), (19, 21, 0, 0)),
        pose((-3, -5), (0, 4, -2), (10, -9, -7), (33, 30, 72), (3, 24, 82), (9, 5, 4, 10)),
    ]
    # Left foot steps back as the left arm swings forward. Roll onto the
    # forefoot, let the hips pass over it, then lift the other heel.
    back = [
        pose((0, -3), (0, 5, -2), (-3, -6, 0), (-9, 16, 34), (22, 14, 32), (0, 10, 1, -9)),
        pose((3, -4), (0, 4, -3), (-2, -4, -2), (-5, 16, 38), (19, 14, 34), (0, 0, 6, -5)),
        pose((4, 1), (0, 0, -1), (-2, 0, -1), (6, 15, 39), (6, 15, 39), (0, 0, 12, 7)),
        pose((2, 0), (0, -4, 1), (-3, 4, 1), (18, 14, 34), (-5, 16, 37), (0, -4, 6, 19)),
    ]
    retreat = [
        pose((0, -7), (0, 8, -4), (-5, -13, -2), (-15, 22, 78), (36, 24, 62), (0, 15, 8, -15)),
        pose((3, -11), (0, 5, -6), (-3, -9, -4), (-9, 21, 81), (32, 25, 67), (0, 1, 14, -4)),
        pose((5, 3), (0, 0, -1), (-4, 0, -2), (10, 22, 76), (10, 22, 76), (2, -5, 21, 13)),
        pose((3, 1), (0, -5, 3), (-6, 9, 1), (29, 24, 67), (-10, 21, 80), (5, -13, 11, 24)),
    ]
    # Load the left leg, counter-rotate the shoulders, then drive off it.
    # The runtime fades this one-shot over the gait and retains both foot tracks.
    pivot = [
        pose((0, -2), (0, 0, 0), (7, 0, 0), (16, 20, 62), (8, 19, 67)),
        pose((4, -11), (0, 7, -4), (13, -10, -3), (32, 31, 65), (-3, 23, 82)),
        pose((8, -24), (0, 12, -7), (18, -19, 3), (43, 37, 61), (-7, 21, 88)),
        pose((6, -21), (0, 6, -3), (16, -14, 10), (33, 32, 69), (1, 23, 86)),
        pose((1, -11), (0, -3, 3), (12, 3, 8), (11, 24, 78), (22, 28, 74)),
        pose((-2, -3), (0, -5, 3), (8, 8, 4), (0, 20, 71), (31, 25, 64)),
    ]
    return {"sideStep": clip(.84, step), "shuffle": clip(.42, shuffle),
            "backStep": clip(.84, back + list(map(opposite, back))),
            "backRun": clip(.50, retreat + list(map(opposite, retreat))),
            "pivot": clip(.4, pivot, loop=False)}
