"""Verify the Ural fit in metres, including the two separate rear axles."""
from pathlib import Path
import tomllib
import unittest

import numpy as np
import trimesh

from src.glb import read_glb
from src.ural_fit import fit_ural
from src.vehicle_assets import components
from src.vehicle_lod import chassis_model
from src.zombie_lod import accessor_array

SOURCE = Path('assets/vehicles/models/ural-4320-optimized.glb')


def fixture():
    # A crossmember spans both tires. Its ends are in the wheel regions,
    # so checking individual vertices alone would attach it to one wheel.
    parts = [trimesh.creation.box([1.8, .5, 7.366]).apply_translation([0, .65, 0]),
             trimesh.creation.box([2.97132, 1.837695, 3.7]).apply_translation([0, 2.2640725, 1.75]),
             trimesh.creation.box([1.876, .09, .11]).apply_translation([0, .58, 2.558]),
             trimesh.creation.cylinder(.58043, .475, sections=20).apply_translation([.735, 1.77, -.415])]
    for sign in (-1, 1):
        parts.append(trimesh.creation.box([.17, .32, .07]).apply_translation([sign*1.17, 2.43, -1.7]))
        for z in (-2.23418, 1.20765, 2.5576):
            tire = trimesh.creation.cylinder(.58043, .476, sections=20)
            tire.apply_transform(trimesh.transformations.rotation_matrix(np.pi/2, [0, 1, 0]))
            parts.append(tire.apply_translation([sign*1.156, .58043, z]))
            parts.append(trimesh.creation.box([.06, .12, .12]).apply_translation([sign*1.394, .58043, z]))
    raw = trimesh.Scene(trimesh.util.concatenate(parts)).export(file_type='glb')
    return chassis_model(*read_glb(raw), 0, 7.366)


def arrays(doc, binary):
    p = doc['meshes'][0]['primitives'][0]
    attrs = {key: accessor_array(doc, binary, i) for key, i in p['attributes'].items()}
    return attrs, accessor_array(doc, binary, p['indices']).reshape(-1, 3)


class UralFitTests(unittest.TestCase):
    def setUp(self):
        self.config = tomllib.loads(Path('vehicles/ural_4320.toml').read_text())

    def check_fit(self, doc, binary):
        original, indices = arrays(doc, binary)
        fitted, data = fit_ural(doc, binary, self.config)
        attrs, faces = arrays(fitted, data)
        np.testing.assert_array_equal(faces[:len(indices)], indices)
        self.assertEqual(len(faces), len(indices) + 4)
        self.assertLessEqual(len(faces), 3000)
        for key in ('COLOR_0', 'TEXCOORD_0'):
            np.testing.assert_array_equal(attrs[key][:len(original[key])], original[key])
        np.testing.assert_allclose(np.linalg.norm(attrs['NORMAL'], axis=1), 1, atol=1e-6)
        points = attrs['POSITION'].astype(float)
        parts = [points[g] + [0, .68, 0] for g in components(points, faces)]
        np.testing.assert_allclose(np.ptp(points, axis=0), [2.820, 3.005, 7.366], atol=.0002)
        bed = np.vstack([p for p in parts if p[:, 2].min() > -.4 and p[:, 1].min() > 1.3])
        self.assertAlmostEqual(np.ptp(bed[:, 0]), 2.500, places=4)
        tires = [p for p in parts if p[:, 1].min() < .001]
        self.assertEqual(len(tires), 6)
        for side in (-1, 1):
            row = sorted([p for p in tires if p[:, 0].mean()*side > 0], key=lambda p: p[:, 2].min())
            self.assertEqual(len(row), 3)
            for p, z in zip(row, [-2.436, 1.089, 2.489]):
                np.testing.assert_allclose(np.ptp(p, axis=0), [.390, 1.213, 1.260], atol=.0002)
                np.testing.assert_allclose(p.min(0), [side-.195, 0, z-.630], atol=.0002)
                # The axle sits below the middle of the loaded tire's bounds.
                self.assertTrue(np.any(np.hypot(p[:, 1]-.583, p[:, 2]-z) < .001))
        spares = [p for p in parts if np.allclose(np.ptp(p, axis=0), [1.26, 1.26, .39], atol=.0002)]
        self.assertEqual(len(spares), 1)
        return parts

    def test_six_tires_spare_hubs_and_crossmember(self):
        parts = self.check_fit(*fixture())
        hubs = [p for p in parts if np.allclose(np.ptp(p, axis=0)[1:], [.12, .12])]
        self.assertEqual(len(hubs), 6)
        for p in hubs:
            self.assertAlmostEqual(abs(p[:, 0].mean()), 1.195, places=4)
        axle, = [p for p in parts if np.ptp(p[:, 0]) > 1.5 and p[:, 1].max() < .7]
        self.assertAlmostEqual(axle[:, 0].mean(), 0, places=5)

    def test_inconsistent_ground_contact_is_rejected(self):
        self.config['wheels']['front_left'][1] += .04
        with self.assertRaisesRegex(ValueError, 'axle height'):
            fit_ural(*fixture(), self.config)

    @unittest.skipUnless(SOURCE.is_file(), 'Requires the selected Ural mesh')
    def test_selected_model_cab_roof_and_cargo_floor(self):
        parts = self.check_fit(*chassis_model(*read_glb(SOURCE.read_bytes()), 180, 7.366))
        cab, = [p for p in parts if p[:, 2].min() < -2.5 and p[:, 1].max() > 2.5]
        self.assertAlmostEqual(cab[:, 2].max() - self.config['wheels']['front_left'][2], 1.625, places=4)
        roof, = [p for p in parts if p[:, 1].min() > 2.5 and p[:, 2].max() < -.8 and np.ptp(p[:, 0]) > 1]
        self.assertAlmostEqual(roof[:, 1].max(), 2.715, places=4)
        deck = np.vstack([p for p in parts if p[:, 1].min() > 1.3 and p[:, 2].min() > -.4])
        spare, = [p for p in parts if np.allclose(np.ptp(p, axis=0), [1.26, 1.26, .39], atol=.0002)]
        self.assertGreater(spare[:, 2].min(), cab[:, 2].max())
        self.assertLess(spare[:, 2].max(), deck[:, 2].min())
        between_wheels = np.vstack(parts)
        clearance = between_wheels[np.abs(between_wheels[:, 0]) < .8, 1].min()
        self.assertAlmostEqual(clearance, .400, places=3)
        floor = deck[np.isclose(deck[:, 1], 1.420, atol=.0001)]
        self.assertAlmostEqual(np.ptp(floor[:, 0]), 2.378, places=4)
        # The floor slab extends underneath the tailgate. Its central strip
        # ends at the gate's inside face, marking the usable cargo length.
        strip, = [p for p in parts if np.allclose(p[:, 1], 1.420, atol=.0001) and np.ptp(p[:, 2]) > 3]
        self.assertAlmostEqual(np.ptp(strip[:, 2]), 3.900, places=4)
