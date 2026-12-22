"""Road markings in the generator's local east/north/up frame."""

import unittest

import numpy as np
from shapely import LineString, MultiLineString
import trimesh

from src.roads import add_roads
from src.terrain import Terrain


def way(highway, coords, **tags):
    return {"geometry": LineString(coords), "tags": {"highway": highway, **tags}}


class CrosswalkTests(unittest.TestCase):
    street = way("residential", [(-20, 0), (20, 0)], width="6")
    walk = way("footway", [(0, -8), (0, 8)])

    def generate(self, *ways, elevation=lambda x, y: 0., **settings):
        scene = trimesh.Scene()
        stats = add_roads(scene, list(ways), elevation, settings)
        self.assertEqual(stats["road_meshes"], len(scene.geometry))
        self.assertEqual(stats["road_triangles"], sum(len(m.faces) for m in scene.geometry.values()))
        return stats["crosswalks"], scene.geometry.get("roads_crosswalk")

    def test_inferred_crossing_follows_terrain_even_between_vertices(self):
        terrain = Terrain(np.array([[0., 0., 0.], [0., 2., 0.], [0., 0., 0.]]), (-20, -8, 20, 8))
        count, paint = self.generate(self.street, self.walk, elevation=terrain, roads={"offset_m": .12})
        self.assertEqual(count, 1)
        self.assertTrue(paint.metadata["terrain_conforming"])
        self.assertTrue(np.all(paint.face_normals[:, 2] > 0))
        np.testing.assert_allclose(paint.bounds[:, :2], [[-1.5, -3], [1.5, 3]])
        probes = np.vstack([paint.vertices, paint.triangles_center])
        road_z = terrain(*probes[:, :2].T) + .12
        np.testing.assert_allclose(probes[:, 2] - road_z, .001, atol=1e-7)

    def test_oblique_walk_keeps_bars_parallel_to_traffic_and_inside_clip(self):
        walk = way("pedestrian", [(-8, -8), (8, 8)], width="4")
        count, paint = self.generate(self.street, walk, _clip_bounds=[-10, -2, 10, 10])
        self.assertEqual(count, 1)
        np.testing.assert_allclose(paint.bounds[:, :2], [[-4, -2], [5, 3]])
        self.assertAlmostEqual(paint.area, 20.)
        x, y = paint.vertices[:, :2].T
        self.assertTrue(np.all(abs(x - y) <= 2.00001))
        np.testing.assert_allclose(paint.visual.uv[:, 0], y + 3)

    def test_split_street_and_walk_make_one_complete_marking(self):
        street = {"geometry": MultiLineString([[(-10, 0), (0, 0)], [(10, 0), (0, 0)]]),
                  "tags": {"highway": "secondary", "lanes": "2"}}
        count, paint = self.generate(street, way("path", [(0, -5), (0, 0)]),
                                     way("path", [(0, 5), (0, 0)]))
        self.assertEqual(count, 1)
        self.assertAlmostEqual(paint.area, 18.)

    def test_hidden_walk_still_marks_pavement_but_never_the_railway(self):
        scene = trimesh.Scene()
        walk = way("footway", [(0, -3), (0, 3)], footway="crossing", surface="gravel")
        rail = {"tags": {"railway": "rail", "width": "2"}, "geometry": LineString([(-10, 0), (10, 0)])}
        stats = add_roads(scene, [walk, self.street], lambda x, y: 0., {}, railways=[rail])
        self.assertNotIn("roads_gravel", scene.geometry)
        self.assertEqual(stats["crosswalks"], 1)
        paint = scene.geometry["roads_crosswalk"]
        self.assertAlmostEqual(paint.area, 3 * (6 - 2))
        self.assertTrue(np.all(np.abs(paint.vertices[:, 1]) >= 1))

    def test_mapped_crossing_can_end_on_centerline_and_span_distinct_roads(self):
        second = way("service", [(-10, 9), (10, 9)], service="parking_aisle")
        walk = way("cycleway", [(0, 0), (0, 15)], footway="crossing")
        count, paint = self.generate(self.street, second, walk)
        self.assertEqual(count, 2)
        self.assertAlmostEqual(paint.area, 3 * (6 + 3.5))
        self.assertFalse(any(3 < y < 7 for y in paint.vertices[:, 1]))

    def test_rejects_touches_glancing_paths_and_unsuitable_ways(self):
        for walk in (way("footway", [(0, 0), (0, 5)]),
                     way("path", [(-5, 5), (0, 0), (5, 5)]),
                     way("footway", [(-16, -5), (16, 5)]),
                     way("footway", [(-5, 0), (5, 0)]),
                     way("cycleway", [(0, -5), (0, 5)])):
            with self.subTest(walk=walk):
                self.assertEqual(self.generate(self.street, walk), (0, None))
        for tags in ({"bridge": "yes"}, {"tunnel": "yes"}, {"layer": "-1"},
                     {"footway": "crossing", "crossing": "unmarked"}, {"crossing:markings": "no"}):
            with self.subTest(tags=tags):
                self.assertEqual(self.generate(self.street, way("footway", [(0, -8), (0, 8)], **tags)), (0, None))
        for street in (way("motorway", [(-10, 0), (10, 0)]),
                       way("service", [(-10, 0), (10, 0)], service="driveway"),
                       way("residential", [(-10, 0), (10, 0)], surface="gravel"),
                       way("residential", [(-10, 0), (10, 0)], bridge="yes"),
                       way("residential", [(-10, 0), (0, 0)])):
            with self.subTest(street=street):
                self.assertEqual(self.generate(street, self.walk), (0, None))
