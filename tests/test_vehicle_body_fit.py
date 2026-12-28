"""Body dimensions, independent wheel transforms and ground contact."""
import copy
from pathlib import Path
import tomllib
import unittest

import numpy as np
import trimesh

from src.glb import read_glb
from src.vehicle_asset_render import geometry
from src.vehicle_assets import validated_glb
from src.vehicle_body_fit import fit_passenger_car
from src.vehicle_lod import chassis_model


def fixture(mirrors=()):
    # A narrow, tall shell with oval tires, separate rims and a floating rear axle.
    body = trimesh.creation.box(extents=[1.5, 1.6, 4]).apply_translation([0, 1, 0])
    # Keep intermediate heights above and below the hubs in the test shell.
    body = body.subdivide().subdivide()
    if mirrors:
        heads = [trimesh.creation.box(extents=[.2, .12, .1]).apply_translation([side*.85, 1, -.5])
                 for side in mirrors]
        body = trimesh.util.concatenate([body, *heads])
    tires, rims = [], []
    wheels = {'radius_m': .3, 'width_m': .2}
    for axle, z in [('front', -1.13), ('rear', 1.23)]:
        for side, sign in [('left', -1), ('right', 1)]:
            wheels[axle + '_' + side] = [sign * .76, -.38, z]
            for parts, inner, outer, width in [(tires, .21, .3, .2), (rims, .05, .21, .22)]:
                ring = trimesh.creation.annulus(inner, outer, height=width, sections=12)
                ring.apply_transform(trimesh.transformations.rotation_matrix(np.pi/2, [0, 1, 0]))
                ring.apply_scale([1, 1, 1.06])
                parts.append(ring.apply_translation([sign * .62, .32 if axle == 'rear' else .30, z]))
    scene = trimesh.Scene()
    for name, mesh in [('Body', body), ('Ruber_Tires', trimesh.util.concatenate(tires)),
                       ('Chrome', trimesh.util.concatenate(rims))]:
        mesh.visual = trimesh.visual.TextureVisuals(uv=np.zeros((len(mesh.vertices), 2)),
            material=trimesh.visual.material.PBRMaterial(name=name))
        scene.add_geometry(mesh)
    config = {'dimensions': {'width_m': 1.8, 'height_m': 1.45, 'length_m': 4.}, 'wheels': wheels}
    return *chassis_model(*read_glb(scene.export(file_type='glb')), 0, 4.), config


class VehicleBodyFitTests(unittest.TestCase):
    def test_reference_dimensions_exclude_mirrors(self):
        # Overall length, body width and height in mm from DIMENSIONS.md.
        references = {
            'ford_focus_2005': (4454, 1699, 1447),
            'volkswagen_golf_v_2006': (4204, 1759, 1485),
            'lada_2107': (4145, 1620, 1446),
            'suzuki_grand_vitara_2000': (4180, 1778, 1740),
            'toyota_corolla_1999': (4100, 1690, 1385),
            'volvo_v70': (4729, 1761, 1428),
            'mercedes_benz_s_500_1995': (5113, 1886, 1486),
            'skoda_octavia_2001': (4507, 1731, 1431),
            'opel_astra_2008': (4249, 1753, 1467),
            'volkswagen_passat_b8': (4767, 1832, 1456),
            'volkswagen_golf_mk1_1983': (3815, 1610, 1410),
            'suzuki_swift_2024': (3860, 1735, 1495),
            'opel_corsa_b': (3729, 1608, 1420),
        }
        for variant in ('basic', 'flat', 'tuned'):
            references['fiat_126p_maluch_' + variant] = (3129, 1382, 1335)
        spans = {'volkswagen_golf_mk1_1983': 1760, 'opel_corsa_b': 1770, 'opel_astra_2008': 2033,
                 'volkswagen_passat_b8': 2083, 'skoda_octavia_2001': 1984, 'suzuki_swift_2024': 1875}
        for name, mm in references.items():
            with self.subTest(car=name):
                dims = tomllib.loads(Path(f'vehicles/{name}.toml').read_text())['dimensions']
                width = dims.get('body_width_m', dims['width_m'])
                span = 1450 if name.startswith('fiat_') else spans.get(name, mm[1])
                self.assertAlmostEqual(dims['width_m'] * 1000, span)
                np.testing.assert_allclose([dims['length_m'], width, dims['height_m']], np.array(mm)/1000)

    def test_detached_tires_and_rims_follow_hubs_independently_of_body(self):
        source, binary, config = fixture()
        original = copy.deepcopy(source)
        fitted, data = fit_passenger_car(source, binary, 'opel-corsa-b', config)
        self.assertEqual(source, original)
        meshes = geometry(validated_glb(fitted, data))
        body, tires, rims = [m['vertices'][m['faces']].reshape(-1, 3) for m in meshes]
        np.testing.assert_allclose(body.min(0), [-.9, -.68 + 1.45/9, -2], atol=1e-6)
        np.testing.assert_allclose(body.max(0), [.9, .77, 2], atol=1e-6)
        # A shell with uniformly spaced courses stays uniformly spaced from
        # sill to roof. Its lowest course is 1/9 of full height above the road.
        courses = np.unique((body[:, 1]+.68).round(6))
        np.testing.assert_allclose(courses, np.arange(1, 10, 2)*1.45/9, atol=1.e-6)
        for part, radii, width in [(tires, [.21, .30], .20), (rims, [.05, .21], .22)]:
            for side in (-1, 1):
                for z in (-1.13, 1.23):
                    corner = part[(part[:, 0]*side > 0) & (part[:, 2]*z > 0)]
                    self.assertAlmostEqual(np.ptp(corner[:, 0]), width, places=5)
                    x, y, depth = (corner - [side*.76, -.38, z]).T
                    self.assertAlmostEqual(x.min()+x.max(), 0, places=5)
                    np.testing.assert_allclose(np.unique(np.hypot(y, depth).round(5)), radii)
        self.assertAlmostEqual(tires[:, 1].min(), -.68, places=5)

    def test_existing_mirrors_are_independent_of_the_body_and_tires(self):
        for sides, span, center in [((-1, 1), 2., 0.), ((-1,), 1.9, .05)]:
            with self.subTest(sides=sides):
                source, binary, config = fixture(sides)
                config['dimensions'].update(width_m=span, body_width_m=1.8)
                fitted = fit_passenger_car(source, binary, 'skoda-octavia-2001', config)
                mesh = geometry(validated_glb(*fitted))[0]
                p = mesh['vertices'][mesh['faces']].reshape(-1, 3)
                ends = p[np.abs(p[:, 2]) > 1.9, 0]
                np.testing.assert_allclose([ends.min(), ends.max()], [center-.9, center+.9], atol=1e-6)
                np.testing.assert_allclose([p[:, 0].min(), p[:, 0].max()], [-span/2, span/2], atol=1e-6)

    def test_rejects_missing_or_floating_wheels(self):
        source, binary, config = fixture()
        with self.assertRaisesRegex(ValueError, 'Missing front_left tire'):
            fit_passenger_car(source, binary, 'unrecognized', config)
        config['wheels']['rear_right'][1] += .04
        with self.assertRaisesRegex(ValueError, 'rear_right wheel must rest on the ground'):
            fit_passenger_car(source, binary, 'opel-corsa-b', config)
        config['wheels']['rear_right'] = config['wheels']['rear_left']
        with self.assertRaisesRegex(ValueError, 'wrong side'):
            fit_passenger_car(source, binary, 'opel-corsa-b', config)
