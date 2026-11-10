"""Offline round-trip checks for original use tags and metadata-only updates."""
import copy
import json
from pathlib import Path
import tempfile
import unittest

import numpy as np
from shapely.geometry import box
import trimesh

from src.buildings import add_buildings
from src.building_use import building_use_metadata, prepare_building_use_patch
from src.building_use_update import update_building_use
from src.glb import read_glb


class BuildingUseTests(unittest.TestCase):
    def fixture(self):
        scene = trimesh.Scene()
        feature = {"id": "way/1", "geometry": box(0, 0, 8, 12),
                   "tags": {"building": "industrial", "height": "12", "building:levels": "2",
                            "shop": "car_repair", "service": "inspection;repair", "name": "Workshop"}}
        add_buildings(scene, [feature], lambda x, y: np.zeros_like(x), {})
        return scene.export(file_type="glb"), feature

    def test_generation_keeps_original_tags(self):
        data, feature = self.fixture()
        document, _ = read_glb(data)
        walls = next(m for m in document["meshes"] if m.get("name") == "building_way_1_0_walls")
        self.assertEqual(walls["extras"]["osm_building"], building_use_metadata(feature["tags"]))

    def test_patch_preserves_geometry_binary_and_unrelated_metadata(self):
        original, _ = self.fixture()
        before, binary = read_glb(original)
        payload = {"elements": [{"type": "way", "id": 1, "tags": {"building": "garage"}}]}
        patched, stats = prepare_building_use_patch(original, payload)
        after, updated_binary = read_glb(patched)
        expected = copy.deepcopy(before)
        walls = next(m for m in expected["meshes"] if m.get("name") == "building_way_1_0_walls")
        walls["extras"]["osm_building"] = building_use_metadata({"building": "garage"})
        self.assertEqual(after, expected)
        self.assertEqual(updated_binary, binary)
        self.assertEqual(stats["buildings"], 1)
        self.assertEqual(prepare_building_use_patch(patched, payload)[0], patched)

    def test_missing_source_refuses_partial_update(self):
        data, _ = self.fixture()
        with self.assertRaisesRegex(ValueError, "missing"):
            prepare_building_use_patch(data, {"elements": []})

    def test_repeating_update_preserves_published_files(self):
        original, feature = self.fixture()
        payload = {"elements": [{"type": "way", "id": 1, "tags": feature["tags"]}]}
        prepared, _ = prepare_building_use_patch(original, payload)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            map_path, osm = root / 'map.glb', root / 'osm.json'
            map_path.write_bytes(prepared)
            osm.write_text(json.dumps(payload))
            result = update_building_use(map_path, {}, osm)
            self.assertFalse(result['changed'])
            self.assertEqual(map_path.read_bytes(), prepared)
            self.assertEqual({p.name for p in root.iterdir()}, {'map.glb', 'osm.json'})
            forest = root / 'forest.json'
            forest.write_text(json.dumps({'source': {'map_sha256': 'stale'}}))
            with self.assertRaisesRegex(ValueError, 'stale'):
                update_building_use(map_path, {}, osm, [forest])
            self.assertEqual(map_path.read_bytes(), prepared)
            self.assertEqual(json.loads(forest.read_text())['source']['map_sha256'], 'stale')
