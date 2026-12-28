"""Offline exterior, interior, campaign entrance and asset-pack checks for Máriabesnyő."""
from pathlib import Path
import tempfile
import unittest

import numpy as np
from shapely.geometry import LineString, MultiPoint, Point, Polygon, box
from shapely.ops import unary_union
import trimesh

from basilica_fixture import BasilicaFixture
from src.basilica import basilica_exterior
from src.config import ROOT, load_config
from src.palace_roof import roof_details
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
        fixture = BasilicaFixture()
        cls.feature, cls.config, cls.ground = fixture.feature, fixture.config, fixture.ground
        cls.front, cls.rear = fixture.front, fixture.rear
        cls.court, cls.polygon = fixture.court, fixture.polygon
        cls.stats = fixture.write(cls.path)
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
            if name.startswith((NAME+"basilica_", NAME+"inside_")):
                solid = mesh.copy()
                solid.merge_vertices(merge_tex=True, merge_norm=True)
                self.assertTrue(solid.is_volume, name)
            if name.startswith(NAME+"inside_"):
                self.assertTrue(self.polygon.buffer(.001).covers(MultiPoint(mesh.vertices[:, :2])), name)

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

    def test_two_stacked_hinged_pairs(self):
        wall = self.meshes[NAME+"walls"].metadata
        self.assertEqual(wall["osm_building"]["type"], "basilica")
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

    def test_split_levels_courtyard_gallery_and_church_furnishings(self):
        plan = self.meshes[NAME+"walls"].metadata["authored_floorplan"]
        self.assertEqual(plan["version"], 3)
        self.assertEqual(len(plan["stairs"]), 8)
        levels = [unary_union([Polygon(r["polygon"]) for r in plan["rooms"] if r["storey"] == i])
                  for i in range(4)]
        self.assertTrue(levels[0].contains(Point(0, .75)))
        self.assertTrue(levels[1].contains(Point(0, 33)))
        self.assertFalse(levels[1].contains(Point(-19, 52)))
        self.assertAlmostEqual(levels[2].area, self.polygon.area, delta=.01)
        self.assertTrue(levels[3].contains(Point(0, 5)))
        self.assertFalse(levels[3].contains(Point(0, 17)))
        self.assertTrue(all(not region.covers(Point(-12, 52)) for region in levels))
        rooms = {r["label"]: r for r in plan["rooms"]}
        self.assertTrue({"Lower church", "Grassalkovich crypt", "Sanctuary", "Loreto chapel",
                         "Nave", "Organ loft", "Sacristy", "Refectory"} <= rooms.keys())
        for label in ("Nave", "Lower church"):
            blocked = [box(*bounds) for bounds in rooms[label]["fixtures"]]
            self.assertTrue(any(shape.contains(Point(1.7, 18)) for shape in blocked))
            self.assertFalse(any(shape.contains(Point(0, 18)) for shape in blocked))

    def test_interior_door_clearance(self):
        plan = self.meshes[NAME+"walls"].metadata["authored_floorplan"]
        for wall in plan["partitions"]:
            for opening in wall["openings"]:
                segment = LineString([(along, wall["position"]) if wall["axis"] == 1
                                      else (wall["position"], along) for along in opening])
                for room in plan["rooms"]:
                    if room["storey"] == wall["storey"]:
                        for bounds in room.get("fixtures", []):
                            self.assertGreater(segment.distance(box(*bounds)), .35, room["label"])

    def test_campaign_pack_collects_self_contained_model(self):
        assets = RuntimeAssets(self.root)
        collect_level_assets(assets, self.path, trees=False, forests=False, vegetation="none")
        self.assertEqual(set(assets.files), {self.path})
        document = assets.model(self.path)
        materials = document["materials"]
        names = {m["name"] for m in materials}
        self.assertTrue({"basilica_roof_plaster", "basilica_terracotta_roof",
                         "building_door_brown", "building_window_blue"} <= names)
        wall = next(m for m in document["meshes"] if m["name"] == NAME+"walls")
        self.assertEqual(wall["extras"]["authored_floorplan"]["version"], 3)
        self.assertTrue({"basilica_interior_oak", "basilica_interior_brass", "basilica_interior_wine"} <= names)
        # Only the standard balcony guard needs an alpha mask.
        used = {p["material"] for m in document["meshes"] if m["name"].startswith(NAME)
                for p in m["primitives"]}
        textured = {materials[i]["name"] for i in used
                    if "baseColorTexture" in materials[i]["pbrMetallicRoughness"]}
        self.assertEqual(textured, {"building_balcony_railing"})
        self.assertTrue(all("bufferView" in image for image in document["images"]))


if __name__ == "__main__":
    unittest.main()
