"""Hydrography coverage, graded banks and route crossing geometry."""

import unittest

import numpy as np
from shapely.geometry import LineString, Point, Polygon, box

from src.osm_water import parse_water
from src.terrain import Terrain
from src.water_crossings import crossing_decks, deck_meshes
from src.water_features import water_profiles


class LocalCoordinates:
    def transform(self, x, y):
        return x, y


class WaterTests(unittest.TestCase):
    def setUp(self):
        self.clip = box(-30, -30, 30, 30)
        self.frame = {"transformer": LocalCoordinates(), "origin": (0, 0), "clip": self.clip}
        self.terrain = Terrain(np.zeros((5, 5)), self.clip.bounds)

    @staticmethod
    def geometry(points):
        return [{"lon": x, "lat": y} for x, y in points]

    def test_island_and_unmapped_dry_basins(self):
        outer = self.geometry([(-20, -20), (20, -20), (20, 20), (-20, 20), (-20, -20)])
        island = self.geometry([(-5, -5), (-5, 5), (5, 5), (5, -5), (-5, -5)])
        wet = {"natural": "water"}
        data = {
            "elements": [
                {
                    "type": "relation",
                    "id": 9,
                    "tags": dict(wet, type="multipolygon"),
                    "members": [
                        {"type": "way", "ref": 1, "role": "outer", "geometry": outer},
                        {"type": "way", "ref": 2, "role": "inner", "geometry": island},
                    ],
                },
                {"type": "way", "id": 1, "tags": wet, "geometry": outer},
                {
                    "type": "way",
                    "id": 7,
                    "tags": {"landuse": "basin", "basin": "infiltration"},
                    "geometry": outer,
                },
            ]
        }
        waters = water_profiles(parse_water(data, self.frame), self.terrain, self.clip)
        self.assertEqual(len(waters), 1)
        self.assertAlmostEqual(waters[0].wet.area, 1500)
        self.assertFalse(waters[0].wet.covers(Point(0, 0)))
        self.assertLess(waters[0].level, 0)

    def test_culvert_crossing_boundary_uses_full_length(self):
        waterway = {"waterway": "stream", "tunnel": "culvert"}
        data = {
            "elements": [
                {"type": "way", "id": index, "tags": waterway, "geometry": self.geometry(points)}
                for index, points in enumerate([[(0, 28), (0, 90)], [(10, 0), (10, 12)]])
            ]
        }
        waters = water_profiles(parse_water(data, self.frame), self.terrain, self.clip)
        self.assertEqual([w.source for w in waters], ["way/1"])

    def test_skew_crossing_and_overlapping_walkway_make_one_solid(self):
        water = {
            "id": "way/3",
            "tags": {"waterway": "stream", "name": "Rákos-patak"},
            "geometry": LineString([(0, -30), (0, 30)]),
        }
        waters = water_profiles([water], self.terrain, self.clip)
        route = {
            "id": "way/1",
            "tags": {"highway": "residential", "width": "6"},
            "geometry": LineString([(-22, -9), (22, 9)]),
        }
        same = dict(route, id="way/2", tags={"highway": "footway", "width": "1.5"})
        filtered = [dict(route, tags={**route["tags"], tag: "yes"}) for tag in ("tunnel", "ford")]
        decks = crossing_decks([route, same, *filtered], waters, {}, self.clip)
        self.assertEqual(len(decks), 2)
        for rect, metadata in decks:
            vertices = np.asarray(rect.exterior.coords)[:4]
            sizes = np.linalg.norm(np.roll(vertices, 1, axis=0) - vertices, axis=1)
            width = 6.60 if metadata["route"] == "way/1" else 1.80
            self.assertAlmostEqual(sizes.min(), width, places=5)
            self.assertGreater(sizes.max(), 16)
        solids = list(deck_meshes(decks, self.terrain))
        self.assertEqual(len(solids), 1)
        self.assertTrue(solids[0].is_watertight)
        self.assertAlmostEqual(solids[0].extents[2], 0.60)

    def test_lake_crossing_needs_two_shores(self):
        pond = {
            "id": "way/8",
            "tags": {"natural": "water"},
            "geometry": Polygon([(-8, -8), (8, -8), (8, 8), (-8, 8)]),
        }
        waters = water_profiles([pond], self.terrain, self.clip)
        routes = [
            {"id": name, "tags": {"highway": "footway"}, "geometry": LineString(points)}
            for name, points in [("pier", [(-20, 0), (0, 0)]), ("bridge", [(-20, 3), (20, 3)])]
        ]
        self.assertEqual([d["route"] for _, d in crossing_decks(routes, waters, {}, self.clip)], ["bridge"])
