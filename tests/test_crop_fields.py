"""OSM field selection, metric clipping and crop layer publication."""
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import trimesh
from PIL import Image
from pyproj import Transformer
from shapely import box, union_all
from shapely.geometry import LineString, Point, Polygon, mapping

from src.crop_fields import fields, prepare_crops, render_cells, scrub_clusters, water_footprint
from src.vegetation_preparation import BAKER, prepare_vegetation


def feature(identifier, polygon, **tags):
    return {"id": identifier, "properties": {"landuse": "farmland", **tags}, "geometry": mapping(polygon)}


def frame():
    return {"transformer": Transformer.from_crs(3857, 3857), "origin": (100, 200),
            "crs": "EPSG:3857", "clip": box(-8, -8, 24, 16)}


def rebuild(cells):
    return union_all([Polygon(rings[0][0], rings[0][1:]) if rings else box(8*x, 8*y, 8*x+8, 8*y+8)
                      for x, y, *rings in cells])


class CropFieldsTest(unittest.TestCase):
    @unittest.skipUnless(BAKER.is_file(), "Build prepare_vegetation for CPU texture baking")
    def test_bake_used_cover_with_bc1_tops_bc3_cutouts_and_zstd(self):
        import zstandard
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            layer = root / "crops.json"
            layer.write_text(json.dumps({"schema": "godollo.crop-fields", "version": 2, "cell_m": 8,
                                         "fields": [{"crop": name} for name in ("reedbed", "scrub", "reedbed")]}))
            cases = [("crops/reedbed.png", "crop_side", 138, 9, 5, [96, 16, 16, 16]),
                     ("crops/reedbed_top.png", "crop_top", 132, 8, 4, [16, 8, 8, 8]),
                     ("forests/top.png", "scrub_top", 132, 9, 5, [48, 8, 8, 8]),
                     ("forests/shrub.png", "forest_shrub", 138, 18, 10, [240, 96, 16, 16, 16])]
            for name, *_ in cases:
                path = root / "assets" / name
                path.parent.mkdir(exist_ok=True, parents=True)
                Image.new("RGBA", (18, 10), (40, 80, 20, 255)).save(path)
            report = prepare_vegetation(None, None, crop_layer=layer, root=root)
            self.assertEqual(report["sources"], 4)
            self.assertFalse((root / "assets/forests/top.png.vegetation").exists())
            for name, kind, fmt, width, height, sizes in cases:
                suffix = ".scrub.vegetation" if kind == "scrub_top" else ".vegetation"
                directory = root / "assets" / (name + suffix)
                self.assertEqual(json.loads((directory / "manifest.json").read_bytes())["kind"], kind)
                payload = (directory / "0.ktx2").read_bytes()
                self.assertEqual(struct.unpack_from("<9I", payload, 12),
                                 (fmt, 1, width, height, 0, 0, 1, len(sizes), 2))
                for level, size in enumerate(sizes):
                    offset, stored, original = struct.unpack_from("<3Q", payload, 80 + level * 24)
                    self.assertEqual(original, size)
                    blocks = zstandard.ZstdDecompressor().decompress(payload[offset:offset+stored])
                    self.assertEqual(len(blocks), size)

    @unittest.skipUnless(BAKER.is_file(), "Build prepare_vegetation for CPU texture baking")
    def test_repeating_field_mips_keep_complete_bc1_blocks(self):
        # The previous 627px canopy had a 9x9 mip with a black border on
        # some S3TC devices. Exercise the shipping artwork dimensions.
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            crops = root / "assets/crops"
            crops.mkdir(parents=True)
            layer = root / "crops.json"
            layer.write_text(json.dumps({"schema": "godollo.crop-fields", "version": 2, "cell_m": 8,
                                         "fields": [{"crop": "wheat"}]}))
            Image.new("RGBA", (18, 10), (200, 145, 60, 255)).save(crops / "wheat.png")
            Image.new("RGB", (1254, 1254), (200, 145, 60)).save(crops / "wheat_top.png")
            prepare_vegetation(None, None, crop_layer=layer, root=root)
            directory = crops / "wheat_top.png.vegetation"
            image = json.loads((directory / "manifest.json").read_bytes())["images"][0]
            self.assertEqual((image["width"], image["height"]), (512, 512))
            header = (directory / "0.ktx2").read_bytes()[:48]
            self.assertEqual(struct.unpack_from("<9I", header, 12), (132, 1, 512, 512, 0, 0, 1, 10, 2))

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

    def test_closed_hedge_keeps_courtyard_and_crossing_clear(self):
        line = LineString([(100, 200), (116, 200), (116, 212), (100, 212), (100, 200)])
        cover = {"features": [feature("way/9", line, barrier="hedge")]}
        road = box(6, -8, 8, 16)
        hedge, = fields({"features": []}, frame(), road, cover)
        self.assertEqual(hedge["crop"], "hedge")
        shape = rebuild(hedge["cells"])
        self.assertFalse(shape.covers(Point(10, 4)))
        self.assertTrue(shape.covers(Point(16, 8)))
        self.assertTrue(shape.covers(Point(-.5, 0)))
        self.assertAlmostEqual(shape.intersection(road).area, 0)
        self.assertAlmostEqual(shape.area, (2*(16+12)-4)*1.1)

    def test_reedbed_excludes_pond_and_reserves_ground_before_farming(self):
        pond = box(102, 202, 106, 206)
        reeds = box(100, 200, 116, 216).difference(pond)
        cover = {"features": [feature("relation/3", reeds, natural="wetland", wetland="reedbed"),
                              feature("way/4", pond, natural="wetland", wetland="marsh")]}
        farmland = {"features": [feature("way/5", box(112, 200, 124, 216), estimated_crop="maize")]}
        bed, maize = fields(farmland, frame(), box(-8, -8, -4, -4), cover)
        self.assertEqual(bed["crop"], "reedbed")
        self.assertTrue(rebuild(bed["cells"]).equals(box(0, 0, 16, 16).difference(box(2, 2, 6, 6))))
        self.assertTrue(rebuild(maize["cells"]).equals(box(16, 0, 24, 16)))

    def test_scrub_clumps_are_stable_and_clear_exclusions(self):
        area = box(-25, -25, 25, 25).difference(box(-8, -8, 8, 8))
        bushes = list(scrub_clusters(area, "way/2"))
        self.assertGreater(len(bushes), 20)
        self.assertEqual(bushes, list(scrub_clusters(area, "way/2")))
        self.assertNotEqual(bushes, list(scrub_clusters(area, "way/1")))
        for x, y, scale, height, angle in bushes:
            self.assertTrue(area.covers(Point(x, y).buffer(2.83*scale)))
            self.assertTrue(0 < scale <= 1 and scale < height < 2)

    def test_published_stream_width_excluded_in_east_north_metres(self):
        scene = trimesh.Scene()
        scene.metadata.update(schema="godollo.water", map_sha256="map")
        # Local sheet in the viewer's X/Z plane, shifted by its scene node.
        mesh = trimesh.Trimesh([[0, 0, 0], [4, 0, 0], [4, 0, -16], [0, 0, -16]],
                               [[0, 1, 2], [0, 2, 3]], process=False)
        scene.add_geometry(mesh, node_name="water_surface_1_0",
                           transform=trimesh.transformations.translation_matrix([6, 12, 0]))
        scene.add_geometry(mesh.copy(), node_name="bridge_slab_1_0")
        data = scene.export(file_type="glb")
        with self.assertRaisesRegex(ValueError, "match"):
            water_footprint(data, "other")
        water = water_footprint(data, "map")
        self.assertTrue(water.equals(box(6, 0, 10, 16)))
        cover = {"features": [feature("way/9", box(100, 200, 116, 216), wetland="reedbed")]}
        bed, = fields({"features": []}, frame(), box(-8, -8, -4, -4), cover, water)
        self.assertTrue(rebuild(bed["cells"]).equals(box(0, 0, 16, 16).difference(water)))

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
