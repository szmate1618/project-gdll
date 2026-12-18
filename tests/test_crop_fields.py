"""OSM field selection, metric clipping and crop layer publication."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from pyproj import Transformer
from shapely import box, union_all
from shapely.geometry import Polygon, mapping

from src.crop_fields import fields, prepare_crops, render_cells


def feature(identifier, polygon, **tags):
    return {"id": identifier, "properties": {"landuse": "farmland", **tags}, "geometry": mapping(polygon)}


def frame():
    return {"transformer": Transformer.from_crs(3857, 3857), "origin": (100, 200),
            "crs": "EPSG:3857", "clip": box(-8, -8, 24, 16)}


def rebuild(cells):
    return union_all([Polygon(rings[0][0], rings[0][1:]) if rings else box(8*x, 8*y, 8*x+8, 8*y+8)
                      for x, y, *rings in cells])


class CropFieldsTest(unittest.TestCase):
    def test_explicit_tag_reserves_land_before_estimates(self):
        plot = box(90, 190, 132, 216)
        source = {"features": [
            feature("a", plot, estimated_crop="sunflower"),
            feature("b", plot, estimated_crop="wheat"),
            feature("c", box(100, 192, 108, 216), crop="corn", estimated_crop="wheat"),
            feature("d", box(116, 192, 124, 216), crop="potato", estimated_crop="wheat"),
            feature("e", plot, landuse="meadow", crop="wheat")]}
        road = box(-8, 0, 24, 2)
        maize, sunflower = fields(source, frame(), road)
        self.assertEqual((maize["crop"], maize["estimated"]), ("maize", False))
        self.assertEqual((sunflower["crop"], sunflower["estimated"]), ("sunflower", True))
        self.assertTrue(rebuild(maize["cells"]).equals(box(0, -8, 8, 16).difference(road)))
        self.assertTrue(rebuild(sunflower["cells"]).equals(
            box(-8, -8, 16, 16).difference(box(0, -8, 8, 16)).difference(road)))

    def test_tiles_keep_holes_and_disconnected_fragments(self):
        land = box(-8, -8, 16, 8).difference(box(2, 2, 6, 6)).difference(box(13, -8, 14, 8))
        cells = list(render_cells(land))
        self.assertIn([-1, -1], cells)
        self.assertTrue(rebuild(cells).equals(land))
        self.assertEqual(len([c for c in cells if c[:2] == [1, 0]]), 2)

    def test_map_change_does_not_replace_published_layer(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp)
            source, town, output = path/"fields.geojson", path/"town.glb", path/"crops.json"
            source.write_text(json.dumps({"attribution": "test", "features": [
                feature("a", box(100, 200, 108, 208), estimated_crop="wheat")]}))
            town.write_bytes(b"first published map")
            digest = hashlib.sha256(town.read_bytes()).hexdigest()
            with (patch("src.crop_fields.load_config", return_value={"roads": {"lane_width_m": 3}}),
                  patch("src.crop_fields.load_tree_map", return_value=(None, frame(), {"map_sha256": digest})),
                  patch("src.crop_fields.load_map_osm", return_value=({"elements": []}, None))):
                prepare_crops(path/"config", town, source, output)
                before = output.read_bytes()
                self.assertEqual(json.loads(before)["map_sha256"], digest)
                town.write_bytes(b"another generation")
                with self.assertRaisesRegex(ValueError, "changed"):
                    prepare_crops(path/"config", town, source, output)
                self.assertEqual(output.read_bytes(), before)
