"""The Swift's materials must reuse the triangles from each single-material level."""
from collections import Counter
import os
from pathlib import Path
import unittest

import numpy as np

from src.glb import read_glb
from src.swift_lamps import bake_lamp_layer, swift_body_texture, swift_body_uv
from src.swift_materials import swift_material_groups
from src.vehicle_asset_render import geometry
from src.vehicle_lod import chassis_model, generate_levels
from src.zombie_lod import accessor_array

HELPER = Path(os.environ.get('VEHICLE_SIMPLIFIER', 'build/vehicle_mesh_simplify')).resolve()
SWIFT = Path('assets/vehicles/models/suzuki-swift-2024-optimized.glb')
ORIGINAL = SWIFT.with_name('suzuki-swift-2024-original.glb')


def panels():
    # One half of the car, then mirrored. The two tire halves meet at a
    # position seam. Neither half alone spans the full height of the tire.
    body = [
        [[.73, .37, .34], [.73, .38, .43], [.59, .72, .40]],  # B pillar
        [[.72, .35, -.53], [.90, .36, -.55], [.86, .46, -.48]],  # mirror
        [[.10, .29, -1.09], [.19, .33, -1.14], [.30, .29, -1.06]],  # cowl
        [[.87, -.58, -1.16], [.87, -.35, -1.39], [.87, -.12, -1.16]],  # rim
    ]
    glass = [
        [[0, .35, -1.02], [.54, .72, -.34], [.42, .30, -1.02]],
        [[.32, .41, 1.71], [0, .70, 1.46], [.35, .70, 1.43]],
        [[.73, .34, -.35], [.60, .72, -.25], [.73, .37, .24]],
        [[.71, .40, .85], [.58, .72, .73], [.71, .39, .69]],
    ]
    tires = []
    for z in (-1.16, 1.30):
        for y in (-.68, -.02):
            tires.append([[.85, y, z], [.85, -.35, z - .32], [.85, -.35, z + .32]])
    half = np.array(body + glass + tires)
    points = np.concatenate((half, half * [-1, 1, 1])).reshape(-1, 3)
    return points, np.arange(len(points)).reshape(-1, 3)


class SwiftMaterialTests(unittest.TestCase):
    def test_panes_and_tire_shells_leave_pillars_mirrors_cowl_and_rims_alone(self):
        positions, faces = panels()
        groups = swift_material_groups(positions, faces[::-1])
        for i, group in enumerate(groups):
            expected = faces.reshape(2, 3, 4, 3)[:, i].reshape(-1, 3)
            np.testing.assert_array_equal(group, expected[::-1])

    def test_missing_window_or_wheel_rejects_an_unrecognized_layout(self):
        positions, faces = panels()
        for missing in (6, 8):
            with self.assertRaises(ValueError):
                swift_material_groups(positions, np.delete(faces, missing, axis=0))

    def test_mirrored_lenses_and_clear_band_leave_inner_panels_unpainted(self):
        # Sample the headlight, fog lens and hood, then the rear red sections
        # above and below the clear strip. The inner shell crosses the same
        # projection as the rear lens but stops short of the exterior.
        right = np.array([[.592, .04, -1.767], [.69, -.26, -1.712], [.2, .15, -1.8],
                          [.67, .294, 1.759], [.65, .215, 1.78], [.70, .151, 1.78],
                          [.763, .325, 1.488], [.763, .065, 1.679], [.763, .25, 1.60]])
        points = np.concatenate((right, right * [-1, 1, 1]))
        uv = swift_body_uv(points, np.arange(len(points)).reshape(-1, 3))
        np.testing.assert_array_equal(uv[:9], uv[9:])
        body = swift_body_texture()
        pixels = [body.getpixel(tuple(xy)) for xy in (uv[:9] * body.size).astype(int)]
        for i in (0, 1, 4):
            self.assertGreater(min(pixels[i]), 165)
        for i in (3, 5):
            red, green, blue = pixels[i]
            self.assertGreater(red, 2 * max(green, blue))
        self.assertEqual(pixels[2], (154, 164, 173))
        self.assertEqual(pixels[6:], [pixels[2]] * 3)

    @unittest.skipUnless(ORIGINAL.is_file(), 'Requires the original Swift')
    def test_original_lamp_stencils_leave_the_body_transparent(self):
        doc, binary = chassis_model(*read_glb(ORIGINAL.read_bytes()), 180, 3.86)
        layer = bake_lamp_layer(doc, binary)
        self.assertEqual(layer.mode, 'RGBA')
        self.assertEqual(layer.size, (512, 256))
        alpha = layer.getchannel('A')
        # Interior texels of the headlamp, fog light, tail and two center lamps.
        for point in [(100, 134), (120, 183), (400, 92), (445, 21), (501, 198)]:
            self.assertEqual(alpha.getpixel(point), 255)
        for point in [(43, 116), (256, 128), (472, 111)]:
            self.assertEqual(alpha.getpixel(point), 0)

    @unittest.skipUnless(SWIFT.is_file() and HELPER.is_file(), 'Requires the selected Swift and simplifier')
    def test_only_body_uvs_and_wheel_colors_change_and_all_oriented_triangles_survive(self):
        doc, binary = chassis_model(*read_glb(SWIFT.read_bytes()), 180, 3.86)
        original = generate_levels(doc, binary, HELPER)
        muted = generate_levels(doc, binary, HELPER, slug='suzuki-swift-2024')
        self.assertEqual(len(muted), 4)
        for level, ((before, stats), (after, new_stats)) in enumerate(zip(original, muted, strict=True)):
            self.assertEqual(new_stats['triangles'], stats['triangles'])
            self.assertEqual(new_stats['texture_limit'], stats['texture_limit'])
            self.assertEqual(new_stats['textures']['texture_objects'], 1)
            body, windows, tires, *rims = geometry(after)
            self.assertEqual(len(rims), int(level == 0))
            width = (512, 512, 256, 128)[level]
            self.assertEqual(body['texture'].shape, (width // 2, width, 4))
            self.assertIsNone(windows['texture'])
            self.assertIsNone(tires['texture'])
            np.testing.assert_array_equal(body['factor'], [1, 1, 1, 1])
            self.assertTrue(np.all((body['uv'] >= 0) & (body['uv'] <= 1)))
            self.assertGreater(np.ptp(body['uv'][:, 0]), .9)
            source, src = read_glb(before)
            result, data = read_glb(after)
            self.assertEqual(result['extras'], source['extras'])
            old = source['meshes'][0]['primitives'][0]
            groups = [p for mesh in result['meshes'] for p in mesh['primitives']]
            self.assertEqual(len(result['meshes']), 3 if level == 0 else 1)
            if level == 0:
                self.assertEqual(result['nodes'][1]['name'], 'vehicle-wheel-rubber')
                self.assertEqual(result['meshes'][1]['primitives'], [groups[2]])
                self.assertEqual(result['nodes'][2]['name'], 'vehicle-wheel-rim')
                self.assertEqual(result['meshes'][2]['primitives'], [groups[3]])
                self.assertEqual(groups[3]['attributes'], groups[0]['attributes'])
                rim_indices = accessor_array(result, data, groups[3]['indices']).ravel()
                self.assertEqual(len(rim_indices), 370 * 3)
                uv = accessor_array(result, data, groups[3]['attributes']['TEXCOORD_0'])
                self.assertFalse(uv[rim_indices].any())
            names = [result['materials'][p['material']]['name'] for p in groups]
            self.assertEqual(names, ['Color_A05', 'Window glass', 'Tire rubber'] + ['Color_A05'] * (level == 0))
            colors = [m['pbrMetallicRoughness']['baseColorFactor'] for m in result['materials']]
            self.assertGreater(colors[1][2], colors[1][0])
            self.assertLess(max(colors[2][:3]), min(colors[1][:3]))
            indices = []
            for i, group in enumerate(groups):
                self.assertEqual(group['attributes'].keys(), old['attributes'].keys())
                for name, index in old['attributes'].items():
                    actual = group['attributes'][name]
                    expected = accessor_array(source, src, index)
                    if i in (0, 3) and name == 'TEXCOORD_0':
                        self.assertFalse(expected.any())
                        self.assertNotEqual(actual, index)
                    elif name == 'COLOR_0':
                        self.assertEqual(actual, groups[0]['attributes'][name])
                        colored = accessor_array(result, data, actual)
                        np.testing.assert_array_equal(colored[:, 3], expected[:, 3])
                        changed = np.any(colored != expected, axis=1)
                        used = accessor_array(result, data, group['indices']).ravel()
                        self.assertEqual(changed[used].any(), i in (2, 3) or (level != 0 and i == 0))
                        points = accessor_array(source, src, old['attributes']['POSITION'])
                        x, y, z = points[changed].T
                        self.assertTrue(np.all((np.abs(x) > .55) & (y < .05)))
                        self.assertTrue(np.all(np.hypot(y+.35, z-np.where(z<0, -1.16, 1.30)) < .4))
                    else:
                        self.assertEqual(actual, index)
                        self.assertEqual(accessor_array(result, data, actual).tobytes(), expected.tobytes())
                indices.extend(map(tuple, accessor_array(result, data, group['indices']).reshape(-1, 3)))
            faces = accessor_array(source, src, old['indices']).reshape(-1, 3)
            self.assertEqual(Counter(indices), Counter(map(tuple, faces)))
