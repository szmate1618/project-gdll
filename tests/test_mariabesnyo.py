"""Regressions for the projected campaign level and its prepared layers."""

import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import numpy as np
from scipy.spatial.transform import Rotation
from shapely import LineString, Point, Polygon, box, union_all

from src.config import ROOT, coordinate_frame, load_config
from src.crop_fields import fields
from src.osm_vegetation_placements import forest_patches
from src.parked_cars import parked_cars, parking_pose
from src.tree_clearance import tree_clearance
from tools.prepare_mariabesnyo import CONFIG, LEVEL, publish_level


class MariabesnyoTests(unittest.TestCase):
    def test_level_plant_sources_include_northern_reeds_and_southern_field(self):
        frame = coordinate_frame(load_config(CONFIG))
        farmland = json.loads((LEVEL / "farmland.geojson").read_bytes())
        cover = json.loads((ROOT / "assets/crops/cover.geojson").read_bytes())
        plants = {p["id"]: p for p in fields(farmland, frame, Polygon(), cover)}
        reeds, field = plants["relation/6674304"], plants["relation/11000944"]
        self.assertEqual((reeds["crop"], field["crop"]), ("reedbed", "wheat"))
        self.assertTrue(field["estimated"])
        self.assertTrue(reeds["cells"] and all(n > 0 for _, n, *_ in reeds["cells"]))
        self.assertTrue(field["cells"] and all(n < 0 for _, n, *_ in field["cells"]))

    def test_woodland_clears_bridge_water_and_plants_but_retains_holes(self):
        with tempfile.TemporaryDirectory() as directory:
            level = Path(directory) / "map.glb"
            level.with_name("water.glb").write_bytes(b"water")
            config = load_config(CONFIG)
            road = {"tags": {"highway": "path", "bridge": "yes"},
                    "geometry": LineString([(-30, -10), (30, -10)])}
            plants = [{"cells": [[1, 1], [0, 0, [list(box(0, 0, 8, 8).exterior.coords),
                                                  list(box(2, 2, 6, 6).exterior.coords)]]]}]
            with patch("src.tree_clearance.load_map_osm", return_value=({"elements": []}, {})), \
                 patch("src.tree_clearance.parse_osm", return_value=([], [road])), \
                 patch("src.tree_clearance.water_footprint", return_value=box(-20, -30, -15, 30)):
                clearance = tree_clearance(level, config, coordinate_frame(config), "digest", plants, level.parent)
            bounds = (-30, -30, 30, 30)
            patches = forest_patches([{"geometry": box(*bounds)}], bounds, clearance=clearance)
            wood = union_all([Polygon(p["polygon"], p["holes"]) for p in patches])
            for point in (Point(0, -7.5), Point(-17, 15), Point(12, 12), Point(1, 1)):
                self.assertFalse(wood.covers(point))
            self.assertTrue(wood.covers(Point(4, 4)))
            self.assertTrue(wood.covers(Point(0, -20)))

    def test_parking_tilt_and_heading_match_east_north_slopes(self):
        def ground(east, north):
            return 5 + .1 * east + .03 * north

        spot = {"id": "test", "xz": [4, -10], "yaw_degrees": 90}
        clip = box(-25, -25, 25, 25)
        pose = parking_pose(spot, ground, clip, .001)
        np.testing.assert_allclose(pose["position"], [4, 5.701, -10])
        rotation = Rotation.from_quat(pose["rotation_xyzw"])
        front, up = rotation.apply([[0, 0, 1], [0, 1, 0]])
        np.testing.assert_allclose(front / front[0], [1, .1, 0], atol=1e-10)
        np.testing.assert_allclose(up / up[1], [-.1, 1, .03])
        with self.assertRaisesRegex(ValueError, "outside"):
            parking_pose({**spot, "xz": [24, 0]}, ground, clip, 0)
        with self.assertRaisesRegex(ValueError, "unique"):
            parked_cars([spot, spot], ground, {"clip": clip}, {}, 0)

    def test_concurrent_edit_keeps_entire_previous_level(self):
        with tempfile.TemporaryDirectory() as directory:
            old, new = (Path(directory) / d / "map.glb" for d in ("old", "new"))
            for path in (old, new):
                path.parent.mkdir()
                path.write_bytes(path.parent.name.encode())
                path.with_name("water.glb").write_bytes(b"water")
            with patch("tools.prepare_mariabesnyo.validate_level"), self.assertRaisesRegex(ValueError, "changed"):
                publish_level(new, old, {})
            self.assertEqual(old.read_bytes(), b"old")
            self.assertEqual(old.with_name("water.glb").read_bytes(), b"water")
