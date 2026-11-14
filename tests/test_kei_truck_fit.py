"""Refitting the body must preserve tire shape and align its physical anchors."""
import copy
from pathlib import Path
import tomllib
import unittest

import numpy as np
import trimesh

from src.glb import read_glb
from src.kei_truck_fit import components, fit_kei_truck
from src.vehicle_assets import triangle_count
from src.vehicle_lod import chassis_model
from src.zombie_lod import accessor_array, numeric_attribute


def fixture():
    body = trimesh.creation.box(extents=[1.2, 1.2, 3.2])
    body.apply_translation([0, .1, 0])
    parts = [body]
    for x in [-.72, .72]:
        mirror = trimesh.creation.box(extents=[.12, .15, .1])
        mirror.apply_translation([x, .4, -1.3])
        parts.append(mirror)
    for x in [-.5, .5]:
        for z in [-1.05, 1.05]:
            tire = trimesh.creation.cylinder(radius=.25, height=.15, sections=8)
            tire.apply_transform(trimesh.transformations.rotation_matrix(np.pi / 2, [0, 1, 0]))
            tire.apply_translation([x, -.43, z])
            parts.append(tire)
    doc, binary = read_glb(trimesh.Scene(trimesh.util.concatenate(parts)).export(file_type='glb'))
    return chassis_model(doc, binary, 0, 3.255)


class KeiTruckFitTests(unittest.TestCase):
    def setUp(self):
        with Path('vehicles/japanese_kei_truck_1990s.toml').open('rb') as stream:
            self.config = tomllib.load(stream)

    def test_dimensions_ground_plane_and_separate_tire_scaling(self):
        doc, binary = fixture()
        original = copy.deepcopy(doc)
        fitted, data = fit_kei_truck(doc, binary, self.config)
        self.assertEqual(doc, original)
        self.assertEqual(triangle_count(fitted), triangle_count(doc))
        primitive = fitted['meshes'][0]['primitives'][0]
        points = numeric_attribute(fitted, data, primitive['attributes']['POSITION'])
        normals = numeric_attribute(fitted, data, primitive['attributes']['NORMAL'])
        faces = accessor_array(fitted, data, primitive['indices']).reshape((-1, 3))
        np.testing.assert_allclose(np.linalg.norm(normals, axis=1), 1, atol=1e-6)
        np.testing.assert_allclose([points[:, 1].min(), points[:, 1].max()], [-.68, 1.715-.68], atol=1e-6)
        self.assertAlmostEqual(np.ptp(points[:, 2]), 3.255, places=5)
        wheel_count = 0
        for indices in components(points, faces):
            p = points[indices]
            lo, hi = p.min(0), p.max(0)
            if hi[1] < -.08:
                wheel_count += 1
                center = (lo+hi)/2
                index = (0 if center[2] < 0 else 2)+(0 if center[0] < 0 else 1)
                key = ('front_left', 'front_right', 'rear_left', 'rear_right')[index]
                np.testing.assert_allclose(center, self.config['wheels'][key], atol=1e-6)
                np.testing.assert_allclose(hi-lo, [.145, .5368, .5368], atol=1e-6)
            elif hi[2]-lo[2] > 3:
                self.assertAlmostEqual(hi[0]-lo[0], 1.395, places=5)
        self.assertEqual(wheel_count, 4)

    def test_invalid_dimensions_and_layout_are_rejected(self):
        doc, binary = fixture()
        for value in [-1, 0, float('nan'), float('inf')]:
            config = copy.deepcopy(self.config)
            config['dimensions']['body_width_m'] = value
            with self.assertRaises(ValueError):
                fit_kei_truck(doc, binary, config)
        broken = copy.deepcopy(doc)
        broken['meshes'][0]['primitives'].append(copy.deepcopy(broken['meshes'][0]['primitives'][0]))
        with self.assertRaises(ValueError):
            fit_kei_truck(broken, binary, self.config)


if __name__ == '__main__':
    unittest.main()
