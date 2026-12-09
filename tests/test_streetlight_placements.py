"""Streetlights use the road surface in the published metre frame."""

import unittest

import numpy as np
from shapely import LineString, box

from src.streetlight_placements import bake_lamps, lamp_sites
from src.terrain import Terrain


def pole(number, x, z, kind="power_pole"):
    return {"id": str(number), "position": [x, 1, z], "kind": kind, "height_m": 7}


class StreetlightTests(unittest.TestCase):
    def test_distance_is_from_the_surface_with_flat_ends(self):
        road = {"tags": {"highway": "residential", "width": "8"},
                "geometry": LineString([(0, 20), (100, 20)])}
        columns = [pole(1, 25, -29), pole(2, 25, -29.01), pole(3, -5, -20, "utility_pole"),
                   pole(4, -5.01, -20), pole(5, 25, -20, "power_tower"),
                   pole(6, 25, -20, "hev_catenary"), pole(7, 0, 40, "street_lamp")]
        sites = list(lamp_sites(columns, [road], 3))
        self.assertEqual([c["id"] for c, _, _ in sites], ["1", "3", "7"])
        self.assertLess(sites[0][1].y, 29)
        self.assertEqual(sites[2][1].y, -40)

    def test_paths_do_not_qualify_and_mapped_lamps_are_unconditional(self):
        roads = [{"tags": {"highway": kind}, "geometry": LineString([(0, 0), (100, 0)])}
                 for kind in ["footway", "cycleway", "track", "steps"]]
        columns = [pole(1, 10, 0), pole(2, 20, 0, "street_lamp"),
                   dict(pole(3, 30, 0), tags={"highway": "street_lamp"})]
        for features in (roads, []):
            self.assertEqual([c["id"] for c, _, _ in lamp_sites(columns, features, 3)], ["2", "3"])

    def test_pools_fit_the_terrain_and_avoid_buildings(self):
        sites = list(lamp_sites([pole(i, 0, -2, "street_lamp") for i in range(20)], [], 3))
        terrain = Terrain(np.array([[0., 1.], [1., 3.]]), (-10, -10, 10, 10), 0)
        buildings = [{"geometry": box(1, -8, 8, 9)}]
        lamps = bake_lamps(sites, buildings, terrain, .001)
        self.assertEqual(lamps, bake_lamps(sites[::-1], buildings, terrain, .001))
        self.assertEqual(len(lamps), 8)
        self.assertEqual(sum(lamp["flicker"] for lamp in lamps), 1)
        for lamp in lamps:
            self.assertGreater(len(lamp["pool"]), 0)
            self.assertEqual(len(lamp["pool"]) % 3, 0)
            self.assertEqual(lamp["center"], [0, -2])
            for x, y, z in lamp["pool"]:
                self.assertLess(x, 1)
                self.assertAlmostEqual(y, terrain(x, -z) + .013, places=3)


if __name__ == "__main__":
    unittest.main()
