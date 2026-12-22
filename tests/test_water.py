"""Hydrography coverage, graded banks and route crossing geometry."""

import unittest

import numpy as np
import shapely
import trimesh
from PIL import Image
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import unary_union

from src.bridge_handrails import handrail_lines
from src.osm_water import parse_water
from src.terrain import Terrain
from src.water_banks import fit_banks
from src.water_crossings import crossing_decks, crossing_footprints, deck_meshes
from src.water_features import water_profiles
from src.water_terrain import carve_terrain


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

    def test_sloping_path_retains_ground_to_its_edge_on_a_diagonal_bank(self):
        x, y = np.meshgrid(np.linspace(-30, 30, 5), np.linspace(30, -30, 5))
        terrain = Terrain(.08 * x + .01 * y, self.clip.bounds)
        mesh = terrain.mesh(Image.new("RGB", (2, 2)))
        line = LineString([(-7, -25), (7, 25)])
        creek = {"id": "creek", "geometry": line, "tags": {"waterway": "river"}}
        waters = water_profiles([creek], terrain, self.clip)
        _, cut = carve_terrain(terrain, mesh.vertices, mesh.faces, waters)
        for side in (-1, 1):
            with self.subTest(side=side):
                trail = line.offset_curve(2.5 * side)
                path = {"id": "trail", "geometry": trail, "tags": {"highway": "footway", "width": "1.5"}}
                bank = fit_banks(cut, terrain, waters, [path], {}, {}, [])
                # Check the whole pavement, including triangle interiors between samples.
                lowered = terrain(*bank.vertices[:, :2].T) - bank.vertices[:, 2] > .001
                faces = bank.triangles[lowered[bank.faces].any(axis=1)]
                # Leave 1 mm for float32 rounding on the sides and both flat ends.
                pavement = trail.buffer(.75, cap_style="flat").buffer(-.001)
                self.assertFalse(shapely.intersects(shapely.polygons(faces[:, :, :2]), pavement).any())
                self.assertAlmostEqual(bank.triangles_cross[:, 2].sum(), cut.triangles_cross[:, 2].sum(), places=3)
                self.assertTrue((bank.triangles_cross[:, 2] > 0).all())
                far = shapely.dwithin(shapely.points(bank.vertices[:, :2]), line.offset_curve(-2.5 * side), .6)
                self.assertTrue(lowered[far].any())

    def test_split_bridge_fits_wider_approach_without_following_side_road(self):
        creek = {"id": "creek", "tags": {"waterway": "stream"}, "geometry": LineString([(0, -30), (0, 30)])}
        waters = water_profiles([creek], self.terrain, self.clip)
        for left, right in [(4, 7), (7, 4)]:
            with self.subTest(left=left):
                routes = [
                    {"id": name, "geometry": LineString([(a, 0), (b, 0)]),
                     "tags": {"highway": "residential", "width": str(width), "bridge": bridge}}
                    for name, a, b, width, bridge in [
                        ("west", -4, -26, left, "no"), ("span", -4, 1, 3, "yes"),
                        ("split", 4, 1, 3, "yes"), ("east", 4, 26, right, "no"),
                    ]
                ]
                routes.append({"id": "side", "tags": {"highway": "primary", "width": "10"},
                               "geometry": LineString([(4, 0), (4, 24)])})
                decks = crossing_decks(routes, waters, {}, self.clip)
                self.assertEqual([info["road_width_m"] for _, info in decks], [7])
                areas, patches = crossing_footprints(decks, routes, self.terrain, None, {}, self.clip)
                concrete = unary_union(list(areas.values()))
                added = unary_union([part for part, _, _ in patches])
                self.assertAlmostEqual(concrete.intersection(LineString([(0, -15), (0, 15)])).length, 7.6)
                self.assertFalse(concrete.covers(Point(4, 9)))
                self.assertTrue(added.covers(Point(-2, -3.49)))
                self.assertFalse(added.covers(Point(-2, 0)))
                self.assertFalse(added.covers(Point(-20, -3.49)))

    def test_turn_onto_bank_path_sets_width_without_extending_slab_upstream(self):
        creek = {"id": "creek", "tags": {"waterway": "river"}, "geometry": LineString([(0, -30), (0, 30)])}
        waters = water_profiles([creek], self.terrain, self.clip)
        routes = [
            {"id": "crossing", "geometry": LineString([(-12, 0), (3, 0)]),
             "tags": {"highway": "footway", "width": "1.5", "bridge": "yes"}},
            {"id": "trail", "geometry": LineString([(3, 0), (3, 25)]),
             "tags": {"highway": "cycleway", "width": "2.5"}},
        ]
        mesh = self.terrain.mesh(Image.new("RGB", (2, 2)))
        _, cut = carve_terrain(self.terrain, mesh.vertices, mesh.faces, waters)
        decks = crossing_decks(routes, waters, {}, self.clip)
        areas, patches = crossing_footprints(decks, routes, self.terrain, cut, {}, self.clip)
        slab = unary_union(list(areas.values()))
        self.assertAlmostEqual(slab.intersection(LineString([(0, -10), (0, 10)])).length, 2.8)
        self.assertTrue(unary_union([part for part, _, _ in patches]).covers(Point(0, 1.24)))
        self.assertFalse(slab.covers(Point(3, 5)))

    def test_handrails_follow_shared_edges_and_leave_side_path_open(self):
        creek = {"id": "creek", "tags": {"waterway": "river"}, "geometry": LineString([(0, -30), (0, 30)])}
        waters = water_profiles([creek], self.terrain, self.clip)
        routes = [
            {"id": "road", "tags": {"highway": "residential", "width": "6"},
             "geometry": LineString([(-25, 0), (25, 0)])},
            {"id": "walk", "tags": {"highway": "footway", "width": "2"},
             "geometry": LineString([(-25, -4), (25, -4)])},
            {"id": "trail", "tags": {"highway": "footway", "width": "1.5"},
             "geometry": LineString([(2.6, 0), (2.6, 25)])},
        ]
        mesh = self.terrain.mesh(Image.new("RGB", (2, 2)))
        _, cut = carve_terrain(self.terrain, mesh.vertices, mesh.faces, waters)
        decks = crossing_decks(routes, waters, {}, self.clip)
        self.assertEqual(len(decks), 2)
        areas, paving = crossing_footprints(decks, routes, self.terrain, cut, {}, self.clip)
        bank = fit_banks(cut, self.terrain, waters, routes, {}, areas, paving)
        rails = unary_union([line for line, _ in handrail_lines(areas, bank, self.terrain, routes, {}, paving)])
        hits = shapely.get_coordinates(rails.intersection(LineString([(0, -10), (0, 10)])))
        self.assertEqual(len(hits), 2)
        self.assertTrue(-5.15 < hits[:, 1].min() < -5)
        self.assertTrue(3 < hits[:, 1].max() < 3.30)
        self.assertGreater(rails.distance(routes[2]["geometry"]), .75)
        self.assertTrue(rails.intersects(LineString([(2.6, -4), (2.6, -6)])))
        for route in routes:
            self.assertTrue(rails.disjoint(route["geometry"]))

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
        supports, _ = crossing_footprints(decks, [route, same, *filtered], self.terrain, None, {}, self.clip)
        solids = list(deck_meshes(supports, self.terrain))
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

    def test_only_connected_approaches_receive_backing(self):
        stream = {"id": "water", "tags": {"waterway": "stream"}, "geometry": LineString([(0, -30), (0, 30)])}
        waters = water_profiles([stream], self.terrain, self.clip)
        routes = [
            {"id": "bridge", "tags": {"highway": "cycleway", "width": "2"},
             "geometry": LineString([(-20, 0), (1, 0)])},
            {"id": "bend", "tags": {"highway": "service", "motor_vehicle": "no", "width": "3"},
             "geometry": LineString([(1, 0), (4, 6), (20, 6)])},
            {"id": "separate", "tags": {"highway": "footway"}, "geometry": LineString([(3, 10), (3, 19)])},
            {"id": "ford", "tags": {"highway": "track", "ford": "yes"}, "geometry": LineString([(4, 6), (4, 20)])},
        ]
        cut = trimesh.Trimesh(vertices=[[-3, -20, -1], [6, -20, -1], [6, 20, -1], [-3, 20, -1]],
                              faces=[[0, 1, 2], [0, 2, 3]], process=False)
        decks = crossing_decks(routes, waters, {}, self.clip)
        self.assertEqual([d["route"] for _, d in decks], ["bridge"])
        areas, joints = crossing_footprints(decks, routes, self.terrain, cut, {}, self.clip)
        self.assertEqual(len(areas), 1)
        (thickness, _), footprint = next(iter(areas.items()))
        self.assertEqual(thickness, .30)
        self.assertTrue(footprint.covers(Point(5.5, 7.64)))
        self.assertFalse(footprint.covers(Point(5.5, 7.66)))
        self.assertFalse(footprint.covers(Point(3, 14)))
        self.assertFalse(footprint.covers(Point(4, 14)))
        self.assertTrue(joints)

    def test_wide_path_bridge_on_new_and_older_towns(self):
        stream = {"id": "water", "tags": {"waterway": "stream"}, "geometry": LineString([(0, -20), (0, 20)])}
        waters = water_profiles([stream], self.terrain, self.clip)
        bridge = {"id": "bridge", "tags": {"highway": "path", "bridge": "yes"},
                  "geometry": LineString([(-8, 0), (8, 0)])}
        crossing_path = {"id": "walk", "tags": {"highway": "footway", "width": "2", "surface": "gravel"},
                         "geometry": LineString([(5, -12), (5, 12)])}
        routes = [bridge, crossing_path]
        decks = crossing_decks(routes, waters, {}, self.clip)
        self.assertEqual(len(decks), 1)
        self.assertEqual(decks[0][1]["road_width_m"], 5.5)
        areas, patches = crossing_footprints(decks, routes, self.terrain, None, {}, self.clip)
        self.assertFalse(patches)
        section = LineString([(0, -8), (0, 8)])
        self.assertAlmostEqual(unary_union(list(areas.values())).intersection(section).length, 5.8)
        self.assertTrue(all(thickness == .30 for thickness, _ in areas))
        _, patches = crossing_footprints(decks, routes, self.terrain, None, {}, self.clip,
                                         published_path_bridge_width=None)
        added = unary_union([part for part, _, _ in patches])
        original = box(-8, -.75, 8, .75).union(box(4, -12, 6, 12))
        self.assertTrue(added.equals(box(-8, -2.75, 8, 2.75).difference(original)))
        self.assertTrue(all(material == "dirt" for _, material, _ in patches))

    def test_existing_bridge_pavement_meeting_a_railway(self):
        routes = [
            {"id": "bridge", "tags": {"highway": "footway", "bridge": "yes"},
             "geometry": LineString([(-7, 0), (7, 0)])},
            {"id": "track", "tags": {"railway": "rail"}, "geometry": LineString([(0, -6), (0, 6)])},
        ]
        for track_offset, filled in [(.001, False), (.25, True)]:
            with self.subTest(track_offset=track_offset):
                _, patches = crossing_footprints([], routes, self.terrain, None,
                                                 {"railways": {"offset_m": track_offset}}, self.clip,
                                                 published_path_bridge_width=None)
                added = unary_union([part for part, _, _ in patches])
                self.assertEqual(added.covers(Point(0, 2)), filled)
                self.assertTrue(added.covers(Point(5, 2)))
