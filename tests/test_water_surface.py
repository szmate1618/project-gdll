"""Sample the published water material across shores, map cuts and creek bends."""

import io
import unittest

import numpy as np
import trimesh
from shapely.geometry import LineString, box

from src.terrain import Terrain
from src.water_features import water_profiles
from src.water_scene import _batches
from src.water_surface import surface_meshes


def published_surfaces(features, clip):
    terrain = Terrain(np.zeros((9, 9)), clip.bounds)
    waters = water_profiles(features, terrain, clip)
    scene = trimesh.Scene()
    _batches(scene, surface_meshes(waters, terrain, clip), "water_surface", [20, 53, 46, 255])
    return trimesh.load_scene(io.BytesIO(scene.export(file_type="glb")), file_type="glb", process=False).geometry


def material_at(meshes, x, y):
    """Interpolate the station, shore tint and viewer X/Z current at a point."""
    for mesh in meshes.values():
        triangles = mesh.triangles[:, :, :2]
        points = np.broadcast_to([x, y], (len(triangles), 2))
        weights = trimesh.triangles.points_to_barycentric(triangles, points)
        hits = np.flatnonzero((weights >= -1e-7).all(axis=1))
        if len(hits):
            i = hits[0]
            along, v = weights[i] @ mesh.visual.uv[mesh.faces[i]]
            angles = mesh.visual.vertex_attributes["color"][mesh.faces[i], 3] * (2 * np.pi / 255)
            direction = weights[i] @ np.column_stack((np.cos(angles), np.sin(angles)))
            return np.r_[along, 1.0 - v, direction]  # Trimesh V back to glTF convention.
    return None


class WaterSurfaceTests(unittest.TestCase):
    def test_island_shallows_and_deep_water_at_map_cut(self):
        pond = box(-25, -20, 35, 20).difference(box(-4, -3, 4, 3))
        mesh = published_surfaces([{"id": "lake", "geometry": pond, "tags": {"natural": "water"}}],
                                  box(-18, -28, 25, 28))
        self.assertIsNone(material_at(mesh, 0, 0))
        self.assertGreater(material_at(mesh, 4.7, 0)[1], .60)
        self.assertGreater(material_at(mesh, 12, 19.5)[1], .60)
        for x in (-17.99, 12, 24.99):
            np.testing.assert_allclose(material_at(mesh, x, 0)[:2], (0, 0), atol=1e-5)

    def test_downstream_distance_turns_with_creek_and_crosses_batch_boundary(self):
        creek = {"id": "stream", "geometry": LineString([(497, -10), (525, -10), (525, 27)]),
                 "tags": {"waterway": "stream", "width": "4"}}
        mesh = published_surfaces([creek], box(490, -18, 535, 32))
        self.assertGreater(len(mesh), 1)
        upstream = material_at(mesh, 500, -10)[0]
        left, right = (material_at(mesh, x, -10)[0] for x in (511.9, 512.1))
        around_bend = material_at(mesh, 525, 5)[0]
        downstream = material_at(mesh, 525, 20)[0]
        self.assertGreater(upstream, 0)
        self.assertGreater(left, upstream)
        self.assertLess(left, right)
        self.assertAlmostEqual(right - left, .2, places=4)
        self.assertLess(right, around_bend)
        self.assertLess(around_bend, downstream)
        self.assertAlmostEqual(material_at(mesh, 525.8, 20)[0], downstream, places=4)
        self.assertLess(material_at(mesh, 525, 20)[1], .001)
        self.assertGreater(material_at(mesh, 526.95, 20)[1], .45)
        np.testing.assert_allclose(material_at(mesh, 500, -10)[2:], (1, 0), atol=.01)
        np.testing.assert_allclose(material_at(mesh, 525, 20)[2:], (0, -1), atol=.01)
        east, south = material_at(mesh, 525, -10)[2:]
        self.assertGreater(east, .2)
        self.assertLess(south, -.2)

    def test_joined_ways_have_continuous_flow_through_overlapping_caps(self):
        ways = [
            {"id": name, "geometry": LineString([(0, a), (0, b)]), "tags": {"waterway": "stream"}}
            for name, a, b in [("upstream", 0, 15), ("downstream", 15, 30)]
        ]
        mesh = published_surfaces(ways, box(-10, -5, 10, 35))
        samples = np.array([material_at(mesh, 0, y) for y in range(12, 19)])
        np.testing.assert_allclose(np.diff(samples[:, 0]), 1.0, atol=1e-4)
        np.testing.assert_allclose(samples[:, 1], 0.0, atol=1e-5)

    def test_lake_inlet_has_no_transverse_shore_band(self):
        lake = {"id": "lake", "geometry": box(-15, -15, 0, 15), "tags": {"natural": "water"}}
        creek = {"id": "creek", "geometry": LineString([(0, 0), (17, 0)]),
                 "tags": {"waterway": "stream", "width": "8"}}
        mesh = published_surfaces([lake, creek], box(-20, -20, 20, 20))
        self.assertLess(material_at(mesh, -.1, 0)[1], .1)
        self.assertGreater(material_at(mesh, -.1, 9)[1], .7)
