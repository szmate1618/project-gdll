import unittest

import numpy as np
from shapely.geometry import Point

from tools.bake_visibility_trial import opaque_area, street_set


def rectangle(a, b, c, d):
    return [[a, b, c], [a, c, d]]


class VisibilityGraphBakeTests(unittest.TestCase):
    def test_whole_eye_cell_and_target_must_share_a_blocker(self):
        wall = rectangle([-1, -1, -3], [1, -1, -3], [1, 1, -3], [-1, 1, -3])
        bounds = np.array([
            [[-.1, -.1, -6.1], [.1, .1, -6]],        # Every segment hits the wall.
            [[1.55, -.1, -6.1], [1.65, .1, -6]],     # An eye at the cell corner sees it.
            [[-.1, -.1, -3.2], [.1, .1, -2.8]],      # Crosses the occluding plane.
            [[-2, -.2, -6], [2, .2, -5.9]],          # Only part of this draw is hidden.
        ])
        entry = dict(triangles=wall, region=[[-.5, -.1, -.02], [.5, .1, .02]])
        result = street_set(entry, bounds, 3)
        self.assertEqual(result["hidden"], [0])
        self.assertEqual(result["sources"], [])

    def test_masonry_keeps_holes_and_shared_triangle_diagonals(self):
        def strip(x0, x1, y0, y1):
            return rectangle([x0, y0, 0], [x1, y0, 0], [x1, y1, 0], [x0, y1, 0])

        triangles = strip(-2, -.25, -2, 2) + strip(.25, 2, -2, 2) + strip(-.25, .25, .75, 2)
        solid = opaque_area(np.asarray(triangles), [0, 1], 2, 0)
        self.assertTrue(solid.contains(Point(-1.125, 0)))
        self.assertTrue(solid.contains(Point(0, 1)))
        self.assertFalse(solid.contains(Point(0, 0)))
        self.assertFalse(solid.contains(Point(0, -1.9)))
