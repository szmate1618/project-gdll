"""Small rigid hats built from stacked, sixteen-sided ovals on the player head."""
from __future__ import annotations

from dataclasses import dataclass

import numpy as np


SIDES = 16


@dataclass(frozen=True)
class Hat:
    # Bind positions in whole millimetres. Each triangle has one flat material.
    points: np.ndarray
    faces: np.ndarray
    accent: np.ndarray


def hats(skin):
    # The upper skull is rigid. Centre the ovals on the scalp rather than
    # the neck pivot, which is well behind the middle of the head.
    skull = skin.points[skin.influence(3) == 100] * 1000
    top = skull[:, 1].max()
    scalp = skull[skull[:, 1] > top - 160]
    centre = np.array([0, top, .5 * (scalp[:, 2].min() + scalp[:, 2].max())])
    angle = np.arange(SIDES) * (2 * np.pi / SIDES)
    # Slightly squared sides clear the low-poly temples and the balaclava.
    x, z = [np.sign(v) * np.abs(v) ** .74 for v in (np.sin(angle), np.cos(angle))]

    def oval(y, width, depth, *, right=0, forward=0, tilt=0):
        """Height from the crown, radii, centre offsets and sideways tilt in mm."""
        return np.column_stack((right + width * x, y + tilt * x, forward + depth * z))

    def solid(rings, accent=()):
        # Close each end with a triangle fan. Rings can also step inwards to
        # form a brim, a cuff or the crease on top of the fedora.
        points = np.vstack([*rings, rings[0].mean(axis=0), rings[-1].mean(axis=0)])
        faces, colors = [], []
        last = (len(rings) - 1) * SIDES
        for i in range(SIDES):
            j = (i + 1) % SIDES
            faces.extend(((len(points) - 2, j, i), (len(points) - 1, last + i, last + j)))
            colors.extend((0 in accent, False))
            for k in range(1, len(rings)):
                a, b = (k - 1) * SIDES + i, (k - 1) * SIDES + j
                faces.extend(((a, b, b + SIDES), (a, b + SIDES, a + SIDES)))
                colors.extend((k in accent, k in accent))
        return Hat(np.rint(points + centre).astype(int), np.array(faces), np.array(colors))

    # Extend only the front of the bottom two rings into a short, sloping bill.
    bill = 78 * np.clip(3 * np.cos(angle) - 1.2, 0, 1)
    peak = np.column_stack((np.zeros(SIDES), -.18 * bill, bill))
    cap = [oval(-85, 97, 124) + peak, oval(-77, 97, 124) + peak,
           oval(-76, 96, 123), oval(-35, 91, 115), oval(-4, 76, 90), oval(19, 40, 54)]
    # A half turn around +Y puts the identical bill at the back.
    reverse = [ring * [-1, 1, -1] for ring in cap]
    # The fedora's brim turns up on the sides and dips in front.
    sweep = 12 * x ** 2 - 9 * z
    return {
        "baseballcap": solid(cap, (0, 1, 2)),
        "reversedcap": solid(reverse, (0, 1, 2)),
        "watchcap": solid([
            oval(-111 + 20*z, 105, 132), oval(-68 + 15*z, 105, 132),
            oval(-67 + 15*z, 97, 122), oval(-25, 94, 109), oval(5, 65, 81), oval(19, 33, 40),
        ], (0, 1, 2)),
        "tophat": solid([
            oval(-82, 155, 175), oval(-73, 155, 175), oval(-72, 100, 126),
            oval(-42, 99, 125), oval(116, 113, 137), oval(122, 109, 133),
        ], (3,)),
        "beanie": solid([
            oval(-106 + 16*z, 97, 126), oval(-45, 99, 122), oval(5, 84, 101, forward=-8),
            oval(40, 61, 70, forward=-20), oval(61, 26, 34, forward=-32),
        ]),
        "beret": solid([
            oval(-84, 96, 124), oval(-68, 96, 124), oval(-51, 135, 140, right=23, tilt=-34),
            oval(-19, 129, 133, right=24, tilt=-33), oval(13, 87, 100, right=14, tilt=-17),
        ], (0, 1)),
        "fedora": solid([
            oval(-83 + sweep, 151, 177), oval(-76 + sweep, 151, 177), oval(-70, 101, 126),
            oval(-40, 99, 123), oval(39 - 6*z, 82 - 13*z, 107), oval(49 - 6*z, 67 - 11*z, 98),
            oval(26, 33, 73),
        ], (3,)),
    }
