"""Offline exterior, campaign entrance and asset-pack checks for Máriabesnyő."""
from pathlib import Path
import tempfile
import unittest

import numpy as np
from PIL import Image
from shapely.geometry import Polygon
import trimesh

from src.basilica import basilica_exterior, definition
from src.buildings import add_buildings
from src.config import ROOT, coordinate_frame, load_config
from src.palace_roof import roof_details
from src.terrain import Terrain
from src.verify import inspect_glb
from tools.package_multiplayer_assets import RuntimeAssets, collect_level_assets


NAME = "building_relation_4124682_0_"


class BasilicaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.directory.cleanup)
        cls.root = Path(cls.directory.name)
        cls.path = cls.root / "output/mariabesnyo/mariabesnyo.glb"
        cls.path.parent.mkdir(parents=True)
        cls.config = load_config(ROOT / "maps/mariabesnyo/config.json")
        frame = coordinate_frame(cls.config)

        def project(ring):
            return np.array([frame["transformer"].transform(*p) for p in ring]) - frame["origin"]

        outer = project(definition()["outline_lonlat"])
        cls.court = Polygon(project(definition()["courtyard_lonlat"]))
        cls.polygon = Polygon(outer[::-1], [cls.court.exterior])
        cls.feature = {"id": "relation/4124682", "geometry": cls.polygon,
                       "tags": {"building": "basilica", "amenity": "place_of_worship"}}
        cls.front = outer[[12, 13]].mean(axis=0)
        cls.rear = outer[[20, 21]].mean(axis=0)
        # Hill rising toward the north side. Both entrances are below the
        # main floor, as on the campaign map. No map/cache or GPU is needed.
        x0, y0, x1, y1 = cls.polygon.buffer(15).bounds
        x, y = np.meshgrid(np.linspace(x0, x1, 21), np.linspace(y1, y0, 21))
        cls.ground = Terrain(.05*(x-x0) + .12*(y-y0), (x0, y0, x1, y1), datum=165)
        scene = trimesh.Scene()
        scene.add_geometry(cls.ground.mesh(Image.new("RGB", (4, 4))), node_name="terrain", geom_name="terrain")
        cls.stats = add_buildings(scene, [cls.feature], cls.ground, cls.config)
        scene.apply_transform(np.array([[1., 0., 0., 0.], [0., 0., 1., 0.],
                                        [0., -1., 0., 0.], [0., 0., 0., 1.]]))
        scene.export(str(cls.path))
        cls.scene = trimesh.load_scene(cls.path, process=False)
        cls.meshes = cls.scene.geometry

    def test_only_the_complete_recorded_relation_matches(self):
        other = dict(self.feature, id="way/4124682")
        self.assertIsNone(basilica_exterior(other, self.polygon, {}))
        clipped = load_config(ROOT / "maps/mariabesnyo/config.json")
        bounds = clipped["projected_bounds_m"]
        bounds[1] = (bounds[1] + bounds[3]) / 2
        self.assertIsNone(basilica_exterior(self.feature, self.polygon, clipped))
        with self.assertRaisesRegex(ValueError, "courtyard"):
            basilica_exterior(self.feature, Polygon(self.polygon.exterior), self.config)

    def test_courtyard_and_float32_solids(self):
        report = inspect_glb(self.path)
        self.assertEqual(report["building_solids_checked"], 1)
        self.assertEqual(report["detailed_building_solids_checked"], 1)
        roof = self.meshes[NAME+"roof"]
        self.assertAlmostEqual(roof.area, self.polygon.area, delta=.01)
        for ring in [self.polygon.exterior, *self.polygon.interiors]:
            for point in ring.coords:
                self.assertLess(np.linalg.norm(roof.vertices[:, :2]-point, axis=1).min(), .0001)
        # Small eaves may project over the rim. Keep the sky above the cloister.
        clear = self.court.buffer(-.5)
        for triangle in self.meshes[NAME+"basilica_tiles"].triangles:
            self.assertFalse(clear.intersects(Polygon(triangle[:, :2])))
        for name, mesh in self.meshes.items():
            if name.startswith(NAME+"basilica_"):
                solid = mesh.copy()
                solid.merge_vertices(merge_tex=True, merge_norm=True)
                self.assertTrue(solid.is_volume, name)

    def test_tower_stands_above_the_street_portal_in_runtime_coordinates(self):
        draw = NAME+"basilica_metal"
        transform, mesh = self.scene.graph[draw]
        points = trimesh.transform_points(self.meshes[mesh].vertices, transform)
        summit = points[points[:, 1].argmax()]
        self.assertGreater(summit[1] - self.ground(*self.front), 38.)
        self.assertLess(summit[1] - self.ground(*self.front), 46.)
        self.assertLess(np.linalg.norm(summit[[0, 2]] - self.front*[1., -1.]), 4.)
        # The terracotta nave cap rises above the surrounding tiled hips.
        tiles = self.meshes[NAME+"basilica_tiles"].vertices
        nave = np.linalg.norm(tiles[:, :2]-self.front, axis=1) < 24.
        self.assertGreater(tiles[nave, 2].max(), tiles[~nave, 2].max()+1.)

    def test_exterior_matches_the_palace_finishes_and_detail_level(self):
        frame = (np.zeros(2), np.array([1., 0.]), np.array([0., 1.]), None)
        palace = roof_details(0, frame)
        prefix = NAME+"basilica_"
        details = {n[len(prefix):]: m for n, m in self.meshes.items() if n.startswith(prefix)}
        self.assertEqual(set(details), set(palace))
        self.assertLessEqual(sum(len(m.faces) for m in details.values()),
                             sum(len(m.faces) for m in palace.values()))
        for name, mesh in details.items():
            np.testing.assert_array_equal(mesh.visual.material.baseColorFactor,
                                          palace[name].visual.material.baseColorFactor)

    def test_two_stacked_hinged_pairs_and_no_authored_interior(self):
        wall = self.meshes[NAME+"walls"].metadata
        self.assertEqual(wall["osm_building"]["type"], "basilica")
        self.assertNotIn("authored_floorplan", wall)
        self.assertEqual(self.stats["doors"], 4)
        doors = self.meshes[NAME+"doors"].split(only_watertight=False, repair=False)
        self.assertEqual(len(doors), 4)
        for entrance in (self.front, self.rear):
            pair = [p for p in doors if np.linalg.norm(p.bounds.mean(axis=0)[:2]-entrance) < .01]
            self.assertEqual(len(pair), 2)
            low, high = sorted(p.bounds[0, 2] for p in pair)
            self.assertAlmostEqual(low, self.ground(*entrance), delta=.15)
            self.assertAlmostEqual(high, wall["building_floor"][2], delta=.001)
        windows = self.meshes[NAME+"windows"]
        self.assertEqual(len(windows.faces), 2*self.stats["windows"])
        self.assertGreater(np.linalg.norm(windows.vertices[:, :2]-self.front, axis=1).min(), 30.)

    def test_campaign_pack_collects_self_contained_model(self):
        assets = RuntimeAssets(self.root)
        collect_level_assets(assets, self.path, trees=False, forests=False, vegetation="none")
        self.assertEqual(set(assets.files), {self.path})
        document = assets.model(self.path)
        materials = document["materials"]
        names = {m["name"] for m in materials}
        self.assertTrue({"basilica_roof_plaster", "basilica_terracotta_roof",
                         "building_door_brown", "building_window_blue"} <= names)
        # Only the standard balcony guard needs an alpha mask.
        used = {p["material"] for m in document["meshes"] if m["name"].startswith(NAME)
                for p in m["primitives"]}
        textured = {materials[i]["name"] for i in used
                    if "baseColorTexture" in materials[i]["pbrMetallicRoughness"]}
        self.assertEqual(textured, {"building_balcony_railing"})
        self.assertTrue(all("bufferView" in image for image in document["images"]))


if __name__ == "__main__":
    unittest.main()
