"""Wheel finishes must preserve artwork, body colors and coarse topology."""
from collections import Counter
import os
from pathlib import Path
import unittest

import numpy as np
from PIL import Image
import trimesh

from src.glb import read_glb
from src.vehicle_lod import chassis_model, generate_levels
from src.vehicle_texture import filter_photo_texture
from src.vehicle_wheels import grade_wheel_atlas, wheel_finish
from src.zombie_lod import accessor_array

HELPER = Path(os.environ.get('VEHICLE_SIMPLIFIER', 'build/vehicle_mesh_simplify')).resolve()


class VehicleWheelTests(unittest.TestCase):
    def test_only_the_wheel_patch_changes_and_spokes_stay_in_place(self):
        image = np.full((512, 512, 3), [117, 153, 183], dtype=np.float32)
        image[350:423, 88:164] = 87
        image[368:401, 111:142] = 218
        image[371:397, 122:125] = 15
        original = image.copy()
        grade_wheel_atlas('mercedes-benz-s-500-1995', image)
        self.assertTrue(np.all(image[384, 156] < 70))
        self.assertTrue(np.all((image[384, 120] > 115) & (image[384, 120] < 175)))
        np.testing.assert_array_equal(image[384, 113:141, 0] < 50, original[384, 113:141, 0] < 50)
        v, u = np.ogrid[:512, :512]
        outside = np.hypot(u-126, v-384) > 40
        np.testing.assert_array_equal(image[outside], original[outside])

    def test_photo_preview_blends_wheels_with_the_rest_of_the_grade(self):
        rng = np.random.default_rng(42)
        image = Image.fromarray(rng.integers(10, 160, (128, 128, 3), dtype=np.uint8))
        slug = 'toyota-corolla-1999'
        raw = image.resize((512, 512), Image.Resampling.BICUBIC)
        self.assertEqual(filter_photo_texture(image, 0, slug=slug), raw)
        half = np.asarray(filter_photo_texture(image, .5, slug=slug))
        full = np.asarray(filter_photo_texture(image, 1, slug=slug))
        np.testing.assert_allclose(half, (np.asarray(raw).astype(float)+full)/2, atol=1)

    def test_chrome_exhaust_crossing_the_hub_region_keeps_its_color(self):
        positions = np.array([[.75, -.36, 1.24], [.71, -.40, 1.28], [.70, -.45, 1.2],
                              [.41, -.46, 1.36], [.18, -.4, 1.8], [.21, -.42, .2]])
        faces = np.arange(6).reshape(2, 3)
        tint, tires = wheel_finish('opel-corsa-b', 'Chrome', positions, faces)
        self.assertFalse(tires.any())
        self.assertTrue(np.all(tint[0] > tint[2]))
        np.testing.assert_array_equal(tint[3:], np.ones((3, 3)))

    @unittest.skipUnless(HELPER.is_file(), 'Build vehicle_mesh_simplify first')
    def test_only_lod_zero_separates_tires_and_keeps_all_original_triangles(self):
        body = trimesh.creation.box(extents=[1.55, 1.2, 4.1]).apply_translation([0, .18, 0])
        parts = [body]
        for x in (-.62, .62):
            for z in (-1.2, 1.2):
                tire = trimesh.creation.cylinder(radius=.30, height=.2, sections=8)
                tire.apply_transform(trimesh.transformations.rotation_matrix(np.pi/2, [0, 1, 0]))
                parts.append(tire.apply_translation([x, -.38, z]))
        car = trimesh.util.concatenate(parts)
        car.visual = trimesh.visual.TextureVisuals(uv=np.zeros((len(car.vertices), 2)),
            material=trimesh.visual.material.PBRMaterial(baseColorTexture=Image.new('RGB', (128, 128), '#798b8c')))
        doc, binary = chassis_model(*read_glb(trimesh.Scene(car).export(file_type='glb')), 0, 4.1)
        original = doc['meshes'][0]['primitives'][0]
        faces = accessor_array(doc, binary, original['indices']).reshape(-1, 3)
        levels = generate_levels(doc, binary, HELPER, slug='toyota-corolla-1999')
        for level, (packed, _) in enumerate(levels):
            result, data = read_glb(packed)
            self.assertEqual(len(result['meshes']), 2 if level == 0 else 1)
            if level == 0:
                self.assertEqual(result['nodes'][1]['name'], 'vehicle-wheel-photo')
                groups = [mesh['primitives'][0] for mesh in result['meshes']]
                indices = [accessor_array(result, data, p['indices']).reshape(-1, 3) for p in groups]
                self.assertEqual(len(indices[0]), len(body.faces))
                self.assertEqual(Counter(map(tuple, np.concatenate(indices))), Counter(map(tuple, faces)))
                for name in ('POSITION', 'NORMAL', 'TEXCOORD_0'):
                    expected = accessor_array(doc, binary, original['attributes'][name])
                    for p in groups:
                        np.testing.assert_array_equal(accessor_array(result, data, p['attributes'][name]), expected)
