import tempfile
import unittest
from pathlib import Path

import numpy as np
from PIL import Image
import rasterio
from rasterio.transform import from_origin
import trimesh

from src.terrain import Terrain, build_terrain, build_texture, fill_missing
from src.config import coordinate_frame, ROOT
from src.verify import inspect_glb


class TerrainRasterTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.frame = {"bounds": (-20, -20, 20, 20), "origin": (400000, 5200000), "crs": "EPSG:32634"}
        self.config = {"terrain": {"spacing_m": 10, "smoothing_sigma": 0, "texture_size": 4}}
        # Distinct gradients in all three channels reveal flips and channel swaps.
        self.rgb = np.arange(48, dtype=np.uint8).reshape((3, 4, 4)) + 15
        self.texture = self.raster("rgb", self.rgb, 399980, 5200020)

    def raster(self, name, values, west, north, nodata=None):
        path = self.root / (name + ".tif")
        bands = values[np.newaxis] if values.ndim == 2 else values
        count, height, width = bands.shape
        with rasterio.open(path, "w", driver="GTiff", width=width, height=height, count=count,
                           dtype=values.dtype, crs=self.frame["crs"], nodata=nodata,
                           transform=from_origin(west, north, 10, 10)) as dst:
            dst.write(bands)
        return path

    def test_overlapping_dem_tiles_preserve_node_centers_and_absolute_datum(self):
        # Pixel centers coincide with the five mesh nodes on each axis. The
        # second tile has a valid replacement and a hole on the shared column.
        expected = np.arange(25, dtype=np.float32).reshape(5, 5) + 100
        west, east = expected[:, :3].copy(), expected[:, 2:].copy()
        west[1, 2] = 90
        east[2, 0] = -9999
        sources = {"dem": [self.raster("west", west, 399975, 5200025, -9999),
                           self.raster("east", east, 399995, 5200025, -9999)], "sentinel": self.texture}
        terrain, mesh, stats = build_terrain(self.config, self.frame, sources, self.root)
        self.assertEqual(terrain.datum, 112)
        self.assertEqual(terrain(0, 0), 0)
        self.assertEqual(stats["missing_pixels_filled"], 0)
        np.testing.assert_array_equal(terrain.heights, expected - 112)
        np.testing.assert_array_equal(mesh.vertices[[0, -1]], [[-20, 20, -12], [20, -20, 12]])
        processed = self.root / "data/processed"
        with rasterio.open(processed / "terrain_elevation.tif") as saved:
            self.assertEqual(saved.xy(0, 0), (399980, 5200020))
            self.assertEqual(saved.xy(4, 4), (400020, 5199980))
            np.testing.assert_array_equal(saved.read(1), expected)
        with np.load(processed / "terrain.npz") as saved:
            np.testing.assert_array_equal(saved["heights"] + saved["datum"], expected)
        np.testing.assert_array_equal(np.asarray(mesh.visual.material.baseColorTexture), self.rgb.transpose(1, 2, 0))

    def test_fill_holes_and_remove_isolated_spikes_before_normalizing(self):
        data = np.full((5, 5), 185, dtype=np.float32)
        data[0, 0], data[2, 2], data[4, 4] = -9999, 900, 10000
        sources = {"dem": [self.raster("dem", data, 399975, 5200025, -9999)], "sentinel": self.texture}
        terrain, _, stats = build_terrain(self.config, self.frame, sources, self.root)
        self.assertEqual(stats["missing_pixels_filled"], 2)
        self.assertEqual(stats["spikes_replaced"], 1)
        self.assertEqual(terrain.datum, 185)
        np.testing.assert_array_equal(terrain.heights, 0)
        data[:2] = -9999
        sources["dem"] = [self.raster("sparse", data, 399975, 5200025, -9999)]
        with self.assertRaisesRegex(ValueError, "Copernicus DEM.*missing pixels"):
            build_terrain(self.config, self.frame, sources, self.root)

    def test_texture_mask_threshold_and_georeferencing(self):
        mask = np.full((4, 4), 255, dtype=np.uint8)
        mask[0] = 0  # Exactly one quarter missing is recoverable.
        with rasterio.open(self.texture, "r+") as dataset:
            dataset.write_mask(mask)
        image = build_texture(self.config, self.frame, self.texture, self.root)
        expected = self.rgb.copy()
        expected[:, 0] = expected[:, 1]
        np.testing.assert_array_equal(np.asarray(image), expected.transpose(1, 2, 0))
        with rasterio.open(self.root / "sentinel_rgb.tif") as saved:
            self.assertEqual(tuple(saved.bounds), (399980, 5199980, 400020, 5200020))
            np.testing.assert_array_equal(saved.read(), expected)
        mask[1, 0] = 0
        with rasterio.open(self.texture, "r+") as dataset:
            dataset.write_mask(mask)
        with self.assertRaisesRegex(ValueError, "Sentinel RGB.*missing pixels"):
            build_texture(self.config, self.frame, self.texture, self.root)


class TerrainTests(unittest.TestCase):
    def test_sampler_matches_triangle_plane_not_bilinear_saddle(self):
        terrain = Terrain(np.array([[0., 0.], [0., 10.]]), (0, 0, 1, 1))
        self.assertAlmostEqual(terrain(.5, .5), 5)
        self.assertAlmostEqual(terrain(.75, .75), 2.5)
        self.assertAlmostEqual(terrain(.25, .25), 2.5)
        self.assertAlmostEqual(terrain(1, 0), 10)

    def test_normals_uv_and_embedded_texture_roundtrip(self):
        terrain = Terrain(np.zeros((3, 4)), (-3, -2, 3, 2))
        image = Image.new("RGB", (4, 4), (40, 120, 60))
        mesh = terrain.mesh(image)
        self.assertTrue((mesh.face_normals[:, 2] > .99).all())
        np.testing.assert_allclose(mesh.visual.uv[0], [0, 1])  # NW corner
        np.testing.assert_allclose(mesh.visual.uv[-1], [1, 0])  # SE corner
        (ROOT / "data/tmp").mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT / "data/tmp") as directory:
            path = Path(directory) / "scene.glb"
            trimesh.Scene(mesh).export(path)
            report = inspect_glb(path)
            self.assertEqual(report["embedded_images"], 1)
            restored = next(iter(trimesh.load_scene(path, process=False).geometry.values()))
            np.testing.assert_allclose(restored.visual.uv, mesh.visual.uv, atol=1e-6)

    def test_missing_data_fills_only_when_most_data_exists(self):
        array = np.arange(16, dtype=float).reshape(4, 4)
        array[1, 1] = np.nan
        self.assertTrue(np.isfinite(fill_missing(array, np.isfinite(array), "test")).all())
        with self.assertRaises(ValueError):
            fill_missing(np.zeros((4, 4)), np.zeros((4, 4), dtype=bool), "test")

    def test_origin_and_metric_dimensions(self):
        # Geometry checks must not depend on the user's editable map bounds.
        for bbox, expected in [
            ([19.342, 47.588, 19.369, 47.606], [2072.048, 2043.439]),
            ([19.31642, 47.570566, 19.39458, 47.623434], [5999.989, 5999.986]),
        ]:
            with self.subTest(bbox=bbox):
                config = {"bbox": bbox, "crs": "EPSG:32634", "terrain": {"spacing_m": 15}}
                frame = coordinate_frame(config)
                np.testing.assert_allclose(frame["center"], [19.3555, 47.597])
                np.testing.assert_allclose(frame["transformer"].transform(*frame["center"]), frame["origin"])
                xmin, ymin, xmax, ymax = frame["bounds"]
                np.testing.assert_allclose([xmax - xmin, ymax - ymin], expected, atol=0.001, rtol=0)

    def test_projected_rectangle_retains_exact_grid_alignment(self):
        config = {"bbox": [19.394, 47.579, 19.410, 47.617], "crs": "EPSG:32634",
                  "terrain": {"spacing_m": 15},
                  "projected_bounds_m": [379375.4, 5270821., 380375.4, 5274821.]}
        frame = coordinate_frame(config)
        bounds = np.array(frame['bounds']) + np.tile(frame['origin'], 2)
        np.testing.assert_allclose(bounds, config['projected_bounds_m'], atol=1e-8, rtol=0)
        self.assertAlmostEqual(frame['clip'].area, 4_000_000)
        config['projected_bounds_m'][2] += 1000
        with self.assertRaisesRegex(ValueError, 'bbox must contain'):
            coordinate_frame(config)


if __name__ == "__main__":
    unittest.main()
