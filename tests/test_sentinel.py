"""Offline Sentinel catalog selection and publication using tiny local RGB crops."""
from pathlib import Path
import json
import tempfile
import unittest
from unittest.mock import Mock, patch

import numpy as np
import rasterio
from rasterio.transform import from_bounds
from shapely.geometry import box, mapping

from src.data import SourceError, _download_sentinel


class SentinelTests(unittest.TestCase):
    bounds = [19.3, 47.5, 19.4, 47.6]

    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.session = Mock()
        self.urls = []
        crop = patch("src.data._crop_cog", side_effect=self.crop)
        crop.start()
        self.addCleanup(crop.stop)

    @staticmethod
    def scene(name, cloud, footprint=None):
        return {"id": name, "assets": {"visual": {"href": f"https://example.org/{name}.tif"}},
                "properties": {"datetime": "2025-08-03T00:00:00Z", "eo:cloud_cover": cloud},
                "geometry": mapping(box(19, 47, 20, 48) if footprint is None else footprint)}

    def crop(self, url, path, bounds, network, *, rgb):
        self.assertTrue(rgb)
        self.urls.append(url)
        if url.endswith("/unusable.tif"):
            raise SourceError("missing RGB pixels")
        with rasterio.open(path, "w", driver="GTiff", width=3, height=3, count=3, dtype="uint8",
                           crs="EPSG:4326", transform=from_bounds(*bounds, 3, 3)) as output:
            output.write(np.full((3, 3, 3), len(self.urls), dtype=np.uint8))
        return {"url": url, "path": str(path)}

    def download(self, scenes, **options):
        self.session.request.return_value.json.return_value = {"features": scenes}
        return _download_sentinel({"network": {"retries": 0}, **options}, self.root, self.bounds, self.session)

    def test_partial_tiles_do_not_exhaust_the_candidate_budget(self):
        partial = [self.scene(str(i), 0, box(19, 47, 19.35, 48)) for i in range(20)]
        path, meta = self.download([self.scene("cloudy", 21), self.scene("chosen", 20),
                                    *partial, self.scene("unusable", 1)])
        self.assertEqual(self.urls, ["https://example.org/unusable.tif", "https://example.org/chosen.tif"])
        self.assertEqual(meta["item_id"], "chosen")
        self.assertEqual(meta["path"], str(path))
        self.assertEqual(meta["tile_cloud_cover_percent"], 20)
        self.assertIn("2025", meta["attribution"])
        self.session.reset_mock()
        self.assertEqual(self.download([], offline=True), (path, meta))
        self.session.request.assert_not_called()
        self.assertEqual(len(self.urls), 2)

    def test_bad_catalog_entries_do_not_hide_a_usable_scene(self):
        _, meta = self.download([None, {}, self.scene("no-cloud-value", None), self.scene("unknown", "NaN"),
                                 self.scene("negative", -1), self.scene("clear", 5)])
        self.assertEqual(meta["item_id"], "clear")
        self.assertEqual(self.urls, ["https://example.org/clear.tif"])

    def test_failed_refresh_keeps_the_selected_scene_and_crop_together(self):
        path, meta = self.download([self.scene("original", 10)])
        selected = next(self.root.glob("selected_item_*.json"))
        sidecar = path.with_suffix(".meta.json")
        previous = {p: p.read_bytes() for p in (path, selected, sidecar)}
        with self.assertRaisesRegex(SourceError, "missing RGB pixels"):
            self.download([self.scene("unusable", 3), self.scene("cloudy", 21)], refresh=True)
        self.assertEqual(json.loads(selected.read_bytes())["id"], meta["item_id"])
        replace = Path.replace

        def fail_metadata(source, destination):
            if destination == sidecar:
                raise OSError("metadata write failed")
            return replace(source, destination)

        with patch.object(Path, "replace", fail_metadata), self.assertRaisesRegex(OSError, "metadata write failed"):
            self.download([self.scene("replacement", 5)], refresh=True)
        for p, original in previous.items():
            self.assertEqual(p.read_bytes(), original, p.name)
        self.assertEqual(self.download([], offline=True), (path, meta))
