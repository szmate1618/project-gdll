"""Portable asset exports preserve fingerprints and exclude preparation inputs."""
import hashlib
import contextlib
import io
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import tomllib
import unittest
from unittest.mock import patch
import zipfile

from tools.package_multiplayer_assets import package_assets, main
from src.asset_credits import ASSET_CREDIT_FILES, SOFTWARE_CREDIT_FILES
from src.asset_pack_runtime import pack_instructions
from src.map_compression import prepare_map
from src.prepared_map import prepared_path
from src.zombie_animation_preparation import animation_path


def glb(document):
    text = json.dumps({"asset": {"version": "2.0"}, **document}).encode()
    text += b" " * (-len(text) % 4)
    return struct.pack("<4sIII4s", b"glTF", 2, 20 + len(text), len(text), b"JSON") + text


class MultiplayerAssetPackTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.map = self.write("output/town.glb", glb({"scenes": [{"extras": {
            "crs": "EPSG:32634", "origin_projected_m": [123, 456], "units": "meters",
            "gltf_axes": {"X": "projected east", "Y": "up", "Z": "projected south"},
            "sources": {"osm": {}, "copernicus_dem": {}, "sentinel": {
                "datetime": "2021-08-13T09:47:43Z", "item_id": "selected-sentinel-item"}},
            "attribution": "Additional notice from the map's author."}}]}))
        shutil.copytree(Path(__file__).resolve().parents[1] / "credits", self.root / "credits")
        self.write("output/ATTRIBUTION.md", b"STALE adjacent notice for 1999")
        self.output = self.root / "build/assets.zip"
        self.zombies = self.root / "assets/zombies/models"
        self.tree = self.write("assets/tree.glb", glb({"extras": {"tree": True}}))
        self.write("assets/dry_tree_impostor.glb", glb({"extras": {"dry_tree": True}}))
        self.zombie = self.write("assets/zombies/models/Zombie.glb", glb({}))
        self.write("assets/pigeon/flock.json", b'{"schema":"godollo.pigeon-flock","version":1}\n')
        self.write("assets/player/locomotion.json", b'{"version":6}\n')
        self.write("assets/player/seats.json", b'{}\n')
        repository = Path(__file__).resolve().parents[1]
        for name in ("README.md", "sources.json"):
            self.write(f"assets/pigeon/{name}", (repository / "assets/pigeon" / name).read_bytes())
        self.write("assets/pigeon/source/original.zip", b"excluded source archive")
        self.write("assets/pigeon/models/edit.blend", b"excluded editing scene")
        self.write("assets/zombies/models/unused-old-lod.glb.bak", b"not runtime")
        levels = []
        for level in range(1, 4):
            p = self.write(f"assets/zombies/models/lod{level}/Zombie.glb", glb({"extras": {"level": level}}))
            levels.append({"path": f"lod{level}/Zombie.glb", "sha256": self.digest(p)})
        self.json("assets/zombies/models/lods.json", {"version": 1, "models": {
            "Zombie.glb": {"source_sha256": self.digest(self.zombie), "levels": levels}}})
        self.json("output/trees.instances.json", {"map": {"map_sha256": self.digest(self.map)}, "assets": {
            "tree": {"path": "../assets/tree.glb", "sha256": self.digest(self.tree)}}, "instances": [], "source": {"default_preparation": "osm-tuned2"}})
        self.json("output/poles.instances.json", {"schema": "godollo.pole-instances", "version": 2,
                                                  "map": {"map_sha256": self.digest(self.map)}})
        self.write("output/guardrails.glb", glb({"scenes": [{"extras": {"map_sha256": self.digest(self.map)}}]}))
        self.write("output/water.glb", glb({"scenes": [{"extras": {"map_sha256": self.digest(self.map)}}]}))
        self.json("forest_patches.json", {"source": {"map_sha256": self.digest(self.map)}, "runtime": {
            "tree_asset": "assets/tree.glb", "side_texture": "assets/side.png", "top_texture": "assets/top.png"}})
        self.json("output/osm/forest_patches.json", {"source": {"map_sha256": self.digest(self.map)}, "runtime": {
            "tree_asset": "../../assets/tree.glb", "side_texture": "../../assets/side.png", "top_texture": "../../assets/top.png"}})
        self.write("assets/side.png", b"side texture")
        self.write("assets/top.png", b"top texture")
        self.write("assets/shrub.png", b"shrub atlas")
        self.write("inventory.toml", b"inventory\n")
        self.write("doors.toml", b"max_closed_flex_m = 0.10\n")
        self.write("skills.toml", b"[melee]\npunch='Punch'\nkick='Kick'\n")
        self.write("skills/melee/punch.skill.toml", b"")
        self.write("skills/melee/kick.skill.toml", b"")
        for name in ("equipment.toml", "backpacks.toml", "loadout.toml"):
            self.write(f"storage/{name}", b"storage config\n")
        self.write("vehicles/car.toml", b"vehicle config\n")
        for name in ("pistol", "submachine_gun", "sniper", "shotgun", "he_grenade", "molotov", "stake"):
            self.write(f"storage/weapons/{name}.inventory.toml", b"schema_version = 3\ntags = ['ranged']\n")
            self.write(f"storage/weapons/{name}.gameplay.toml", b"weapon gameplay\n")
            self.write(f"storage/weapons/{name}.acoustics.toml", b"weapon acoustics\n")
        for name in ("pistol_rounds", "smg_rounds", "sniper_rounds", "shotgun_shells"):
            self.write(f"storage/ammo/{name}.inventory.toml", b"schema_version = 3\ntags = ['ammo']\n")
            self.write(f"storage/ammo/{name}.acoustics.toml", b"ammo acoustics\n")
        self.write("storage/medical/bandage.acoustics.toml", b"medical impact acoustics\n")
        self.write("storage/medical/bandage.inventory.toml", b"schema_version = 3\ntags = ['medical']\n")
        self.write("storage/doodads/branch.acoustics.toml", b"branch acoustics\n")
        self.write("storage/furniture/furniture_pillow.acoustics.toml", b"pillow acoustics\n")
        self.write("storage/props/crate.acoustics.toml", b"crate acoustics\n")
        self.write("data/raw/input.bin", b"private preparation input")
        self.write("output/backups/town.glb", b"old town")
        self.write("assets/zombies/source/original.bin", b"source asset")

    def write(self, name, data):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def json(self, name, data):
        return self.write(name, json.dumps(data).encode())

    @staticmethod
    def digest(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    def package(self, **kwargs):
        return package_assets(self.root, self.map, self.output, self.zombies, **kwargs)

    def test_only_one_binary_per_prepared_level_and_reject_bad_scenes_before_publication(self):
        import zstandard as zstd

        campaign = self.write("output/mariabesnyo/mariabesnyo.glb", self.map.read_bytes())
        race = self.write("levels/race/course.glb", self.map.read_bytes())
        self.racing_scenario("levels/race/course.glb")
        prepare_map(self.map)
        prepare_map(campaign)
        frame = zstd.ZstdCompressor().compress(b"test scene")
        header = b"GDMAP002" + self.digest(self.map).encode()

        def checked(data):
            return data + hashlib.sha256(data).hexdigest().encode()

        scene = checked(header + frame)
        for level in (self.map, campaign, race):
            prepared_path(level).write_bytes(scene)
        self.package(trees=False, forests=False)
        with zipfile.ZipFile(self.output) as archive:
            manifest = json.loads(archive.read("asset-pack.json"))
            self.assertEqual(manifest["map"], "output/town.glb.gdmap")
            self.assertEqual(manifest["launch"]["arguments"][0], manifest["map"])
            for name in ("play-town.cmd", "play-town.sh"):
                self.assertIn(b"output/town.glb.gdmap", archive.read(name))
            for level in (self.map, campaign, race):
                binary = prepared_path(level)
                name = binary.relative_to(self.root).as_posix()
                self.assertEqual(archive.read(name), scene)
                self.assertEqual(manifest["files"][name], self.digest(binary))
                plain = level.relative_to(self.root).as_posix()
                for other in (plain, plain + ".zst"):
                    self.assertNotIn(other, archive.namelist())
                    self.assertNotIn(other, manifest["files"])
        previous = self.digest(self.output)
        for invalid in (checked(b"GDMAP001" + header[8:] + frame), checked(header[:8] + b"0"*64 + frame),
                        scene[:-1], scene[:-1] + b"!", checked(header + frame*2)):
            prepared_path(campaign).write_bytes(invalid)
            with self.assertRaisesRegex(ValueError, "prepared map"):
                self.package(trees=False, forests=False)
            self.assertEqual(self.digest(self.output), previous)

    def test_prepared_map_and_vegetation_are_verified_before_packaging(self):
        packed = prepare_map(self.map)
        texture = self.write("assets/tree.glb.vegetation/0.ktx2", b"prepared")
        metadata = self.json("assets/tree.glb.vegetation/manifest.json", {
            "version": 2, "kind": "tree", "source": self.digest(self.tree),
            "images": [{"sha256": self.digest(texture)}]})
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            manifest = json.loads(archive.read("asset-pack.json"))
            self.assertEqual(manifest["map"], "output/town.glb.zst")
            self.assertNotIn("output/town.glb", archive.namelist())
            for file in (self.tree, packed, texture, metadata):
                name = file.relative_to(self.root).as_posix()
                self.assertEqual(manifest["files"][name], self.digest(file))
            for name in ("play-town.cmd", "play-town.sh"):
                self.assertIn(b"output/town.glb.zst", archive.read(name))
            self.assertIn(self.digest(self.map).encode(), archive.read("credits/assets/MAP.txt"))
        # A photograph-era cache has valid file digests but different RGB.
        painted = metadata.read_bytes()
        metadata.write_text(json.dumps({**json.loads(painted), "version": 1}))
        with self.assertRaisesRegex(ValueError, "Stale prepared vegetation"):
            self.package()
        metadata.write_bytes(painted)
        packed.write_bytes(packed.read_bytes()[:-1])
        with self.assertRaisesRegex(ValueError, "compressed map|Compressed map"):
            self.package()
        prepare_map(self.map)
        texture.write_bytes(b"damaged")
        with self.assertRaisesRegex(ValueError, "Stale fingerprint"):
            self.package()

    def plant_cover(self, *kinds, version=2):
        layer = {"schema": "godollo.crop-fields", "version": version, "cell_m": 8,
                 "map_sha256": self.digest(self.map), "crs": "EPSG:32634", "origin_projected_m": [123, 456],
                 "attribution": "Field boundary notice", "fields": [{"crop": kind} for kind in kinds]}
        if version == 2:
            layer.update(water_sha256=self.digest(self.root / "output/water.glb"),
                         cover_attribution="Plant cover notice")
        return self.json("output/osm/crops.json", layer)

    def test_plant_cover_includes_all_used_textures_and_notices_without_forests(self):
        crops = ("maize", "sunflower", "wheat", "hedge", "reedbed")
        layer = self.plant_cover(*crops, "scrub", "wheat")
        textures = [f"assets/crops/{kind}{suffix}.png" for kind in crops for suffix in ("", "_top")]
        textures.extend(("assets/forests/shrub.png", "assets/forests/top.png"))
        for name in textures:
            self.write(name, name.encode())
        self.write("assets/crops/farmland.geojson", b"preparation input")
        prepare_map(self.map)
        self.package(forests=False)
        with zipfile.ZipFile(self.output) as archive:
            files = json.loads(archive.read("asset-pack.json"))["files"]
            for name in ["output/osm/crops.json", *textures]:
                self.assertEqual(files[name], self.digest(self.root / name))
                self.assertEqual(archive.read(name), (self.root / name).read_bytes())
            self.assertNotIn("assets/crops/farmland.geojson", files)
            self.assertNotIn("output/osm/forest_patches.json", files)
            credits = archive.read("credits/assets/VEGETATION.txt").decode()
            for notice in (self.digest(layer), "Field boundary notice", "Plant cover notice"):
                self.assertIn(notice, credits)

    def test_field_only_layer_and_disabled_vegetation(self):
        self.plant_cover("wheat", version=1)
        for name in ("wheat.png", "wheat_top.png", "hedge.png"):
            self.write(f"assets/crops/{name}", b"texture")
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual({name for name in archive.namelist() if name.startswith("assets/crops/")},
                             {"assets/crops/wheat.png", "assets/crops/wheat_top.png"})
        for options in ({"trees": False}, {"vegetation": "none"}):
            self.package(**options)
            with zipfile.ZipFile(self.output) as archive:
                self.assertNotIn("output/osm/crops.json", archive.namelist())
                self.assertFalse(any(name.startswith("assets/crops/") for name in archive.namelist()))

    def test_prepared_cover_verifies_each_used_texture_without_forests(self):
        self.plant_cover("hedge", "scrub", "wheat")
        # A partial bake is valid. The forest canopy and the scrub variant
        # share a source file but only the latter is needed without forests.
        self.write("assets/crops/hedge_top.png", b"unprepared roof")
        expected = set()
        for source, kind, suffix in (("crops/hedge.png", "crop_side", ".vegetation"),
                                     ("crops/wheat.png", "crop_side", ".vegetation"),
                                     ("crops/wheat_top.png", "crop_top", ".vegetation"),
                                     ("forests/shrub.png", "forest_shrub", ".vegetation"),
                                     ("forests/top.png", "scrub_top", ".scrub.vegetation")):
            png = self.write(f"assets/{source}", source.encode())
            directory = f"assets/{source}{suffix}"
            texture = self.write(f"{directory}/0.ktx2", kind.encode())
            manifest = self.json(f"{directory}/manifest.json", {
                "version": 2, "kind": kind, "source": self.digest(png),
                "images": [{"sha256": self.digest(texture)}]})
            expected.update((png, manifest, texture))
        self.write("assets/forests/top.png.vegetation/manifest.json", b"unused")
        self.package(forests=False)
        with zipfile.ZipFile(self.output) as archive:
            files = json.loads(archive.read("asset-pack.json"))["files"]
            for path in expected:
                name = path.relative_to(self.root).as_posix()
                self.assertEqual(files[name], self.digest(path))
                self.assertEqual(archive.read(name), path.read_bytes())
            self.assertIn("assets/crops/hedge_top.png", files)
            self.assertNotIn("assets/forests/top.png.vegetation/manifest.json", files)
        # GPU uploads cannot substitute for the authority's original sight masks.
        for source in ("crops/hedge.png", "forests/shrub.png"):
            with self.subTest(source=source):
                (self.root / "assets" / source).unlink()
                with self.assertRaisesRegex(ValueError, "Missing runtime asset"):
                    self.package(forests=False)
                self.write(f"assets/{source}", source.encode())
        self.write("assets/crops/hedge.png.vegetation/0.ktx2", b"damaged")
        with self.assertRaisesRegex(ValueError, "Stale fingerprint"):
            self.package(forests=False)
        self.write("assets/crops/hedge.png", b"edited source")
        with self.assertRaisesRegex(ValueError, "Stale prepared vegetation"):
            self.package(forests=False)

    def test_campaign_layers_use_their_own_map_water_poles_and_credits(self):
        campaign = "output/mariabesnyo"
        level = self.write(f"{campaign}/mariabesnyo.glb", glb({"scenes": [{"extras": {
            "crs": "EPSG:32634", "origin_projected_m": [789, 456], "units": "meters",
            "gltf_axes": {"X": "projected east", "Y": "up", "Z": "projected south"}}}]}))
        fingerprint = {"map_sha256": self.digest(level)}
        self.json(f"{campaign}/trees.instances.json", {
            "map": fingerprint, "source": {"default_preparation": "osm-tuned2"}})
        poles = self.json(f"{campaign}/poles.instances.json", {"schema": "godollo.pole-instances", "version": 2,
                                                            "map": fingerprint})
        lights = self.json(f"{campaign}/streetlights.instances.json", {"poles_sha256": self.digest(poles)})
        name = f"{campaign}/osm/crops.json"
        layer = {"schema": "godollo.crop-fields", "version": 2, "cell_m": 8, **fingerprint,
                 "crs": "EPSG:32634", "origin_projected_m": [789, 456],
                 "fields": [{"crop": "reedbed"}, {"crop": "wheat"}]}
        self.json(name, layer)
        textures = [self.write(f"assets/crops/{kind}{suffix}.png", b"texture")
                    for kind in ("reedbed", "wheat") for suffix in ("", "_top")]
        self.package(forests=False)  # Only the main level has water so far.
        water = self.write(f"{campaign}/water.glb", glb({"scenes": [{"extras": fingerprint}]}))
        with self.assertRaisesRegex(ValueError, "water fingerprint"):
            self.package(forests=False)
        self.json(name, {**layer, "water_sha256": self.digest(water)})
        self.package(forests=False)
        with zipfile.ZipFile(self.output) as archive:
            self.assertIn(name, archive.namelist())
            for path in (poles, lights, water, *textures):
                self.assertEqual(archive.read(path.relative_to(self.root).as_posix()), path.read_bytes())
            self.assertNotIn(b"crops.json", archive.read("credits/assets/VEGETATION.txt"))
            notice = f"credits/assets/levels/{campaign}/mariabesnyo.glb.vegetation.txt"
            self.assertIn(name.encode(), archive.read(notice))
        self.json(f"{campaign}/streetlights.instances.json",
                  {"poles_sha256": self.digest(self.root / "output/poles.instances.json")})
        with self.assertRaisesRegex(ValueError, "pole fingerprint"):
            self.package(forests=False)

    def test_bad_plant_cover_preserves_previous_pack(self):
        self.package()
        previous = self.output.read_bytes()
        layer = self.plant_cover("hedge")
        document = json.loads(layer.read_bytes())
        for changed, error in (({"map_sha256": "stale"}, "map fingerprint"),
                               ({"water_sha256": "stale"}, "water fingerprint"),
                               ({"origin_projected_m": [123, 457]}, "coordinate frame"),
                               ({"version": 1}, "Unknown crop"),
                               ({"fields": [{"crop": "../private"}]}, "Unknown crop"),
                               ({"fields": []}, "Unsupported crop"),
                               ({}, "hedge.png")):
            with self.subTest(changed=changed):
                layer.write_text(json.dumps(document | changed))
                with self.assertRaisesRegex(ValueError, error):
                    self.package()
                self.assertEqual(self.output.read_bytes(), previous)

    def test_legacy_vegetation_date_requires_the_fingerprinted_raster(self):
        raster = self.write("data/reference.tif", b"original raster")
        self.json("data/reference.meta.json", {"path": str(raster), "datetime": "2025-08-13T09:47:43Z",
                                              "crs": "EPSG:32634", "width": 10, "height": 20})
        layer = self.root / "output/trees.instances.json"
        doc = json.loads(layer.read_bytes())
        doc["source"].update(method="astra_recall_with_negative_colour_context_filter",
                             satellite={"path": str(raster), "sha256": self.digest(raster),
                                        "crs": "EPSG:32634", "dimensions_pixels": [10, 20]})
        layer.write_text(json.dumps(doc))
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertIn(b"2025-08-13T09:47:43Z", archive.read("credits/assets/VEGETATION.txt"))
            self.assertNotIn("data/reference.tif", archive.namelist())
            self.assertNotIn("data/reference.meta.json", archive.namelist())
            self.assertEqual(archive.read("output/trees.instances.json"), layer.read_bytes())
        raster.write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "Vegetation Sentinel acquisition date is missing"):
            self.package()

    def test_private_player_is_explicit_and_never_includes_source_or_key(self):
        protected = self.write("build/multiplayer/assets/player/human.gdr", b"GDRIG001" + bytes(20804))
        source = self.write("assets/player/human.fbx", b"private FBX")
        key = self.write("build/private-player/human.key", bytes(32))
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertNotIn("assets/player/human.gdr", archive.namelist())
        self.package(player_rig=protected)
        with zipfile.ZipFile(self.output) as archive:
            path = "assets/player/human.gdr"
            self.assertEqual(archive.read(path), protected.read_bytes())
            self.assertEqual(json.loads(archive.read("asset-pack.json"))["files"][path], self.digest(protected))
            self.assertFalse(any(name.endswith((".fbx", ".key")) for name in archive.namelist()))
        for invalid in (source, key, self.write("invalid.gdr", bytes(20812))):
            with self.assertRaisesRegex(ValueError, "protected player rig"):
                self.package(player_rig=invalid)

    def test_firearm_accuracy_profiles_keep_their_handshake_bytes(self):
        source = Path(__file__).resolve().parents[1]
        paths = [f"storage/weapons/{name}.gameplay.toml"
                 for name in ("pistol", "submachine_gun", "shotgun", "sniper")]
        for path in paths:
            self.write(path, (source / path).read_bytes())
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            for path in paths:
                self.assertEqual(archive.read(path), (source / path).read_bytes())

    def test_spray_paint_definitions_are_packaged(self):
        items = [f"storage/items/spray_{color}.{kind}.toml"
                 for color in ("red", "yellow", "blue", "white", "black", "beige")
                 for kind in ("inventory", "acoustics")]
        for item in items:
            self.write(item, (Path(__file__).resolve().parents[1] / item).read_bytes())
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            for item in items:
                self.assertEqual(archive.read(item), (self.root / item).read_bytes())

    def test_melee_tags_and_cutting_parts_are_packaged(self):
        source = Path(__file__).resolve().parents[1]
        resources = ("storage/weapons/axe.inventory.toml", "storage/weapons/axe.gameplay.toml",
                     "storage/weapons/axe.acoustics.toml", "skills/melee/axe.skill.toml",
                     "storage/weapons/sword.inventory.toml", "storage/weapons/sword.gameplay.toml",
                     "skills.toml", "skills/melee/sword.skill.toml",
                     "storage/items/arming_sword.inventory.toml", "storage/items/arming_sword.acoustics.toml",
                     "storage/equipment.toml", "storage/backpacks.toml", "inventory.toml")
        resources += tuple(f"storage/items/{name}.inventory.toml" for name in
                           ("knife", "paring_knife", "utility_knife", "hunting_knife", "machete", "cleaver", "reference_axe"))
        for path in resources:
            self.write(path, (source / path).read_bytes())
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            for path in resources:
                self.assertEqual(archive.read(path), (source / path).read_bytes())

    def test_shelter_equipment_definitions_are_packaged(self):
        source = Path(__file__).resolve().parents[1]
        paths = [f"storage/items/{item}.{suffix}.toml" for item in ("canopy", "support_stake")
                 for suffix in ("inventory", "acoustics")]
        for path in paths:
            self.write(path, (source / path).read_bytes())
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            for path in paths:
                self.assertEqual(archive.read(path), (source / path).read_bytes())

    def test_tags_are_required_in_the_descriptor(self):
        path = self.root / "storage/weapons/pistol.inventory.toml"
        self.write("storage/weapons/pistol.tags.txt", b"obsolete")
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertNotIn("storage/weapons/pistol.tags.txt", archive.namelist())
            self.assertEqual(archive.read("storage/weapons/pistol.inventory.toml"), path.read_bytes())
        for data in ("schema_version = 3", "schema_version = 2\ntags = ['ranged']"):
            path.write_text(data)
            with self.subTest(data=data), self.assertRaisesRegex(ValueError, "schema 3 with inline tags"):
                self.package()

    def test_inventory_previews_are_packaged(self):
        preview = self.write("storage/previews/appearance.png", b"prepared item image")
        self.write("storage/previews/README.md", b"authoring instructions")
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(archive.read("storage/previews/appearance.png"), preview.read_bytes())
            manifest = json.loads(archive.read("asset-pack.json"))
            self.assertEqual(manifest["files"]["storage/previews/appearance.png"], self.digest(preview))

    def prepare_dogs(self, directory="assets/undead_dog/models"):
        models = {}
        for variant in range(1, 4):
            name = f"undead_dog_variant_{variant}.glb"
            model = self.write(f"{directory}/{name}", glb({"extras": {"variant": variant}}))
            levels = []
            for level in range(1, 4):
                path = f"lod{level}/{variant}-current.glb"
                lod = self.write(f"{directory}/{path}", glb({"extras": {"level": level}}))
                levels.append({"path": path, "sha256": self.digest(lod)})
            models[name] = {"source_sha256": self.digest(model), "levels": levels}
        self.json(f"{directory}/lods.json", {"version": 1, "models": models})
        repository = Path(__file__).resolve().parents[1]
        for name in ("README.md", "sources.json", "animations/run-source.json"):
            self.write(f"assets/undead_dog/{name}", (repository / "assets/undead_dog" / name).read_bytes())
        for name in ("undead_dog.glb", "undead_dog_run_edit.blend", "dog_atlas.png", "lod1/old.glb"):
            self.write(f"{directory}/{name}", b"excluded preparation asset")
        self.write("assets/undead_dog/source/original.zip", b"excluded source archive")
        return self.root / directory

    def test_dogs_include_only_three_variants_current_lods_and_provenance(self):
        dogs = self.prepare_dogs("assets/custom dogs/models")
        self.package(dogs=dogs)
        with zipfile.ZipFile(self.output) as archive:
            manifest = json.loads(archive.read("asset-pack.json"))
            directory = dogs.relative_to(self.root).as_posix()
            self.assertEqual(manifest["dogs"], directory)
            arguments = manifest["launch"]["arguments"]
            self.assertEqual(arguments[arguments.index("--dogs") + 1], directory)
            self.assertNotIn("--no-dogs", arguments)
            self.assertIn(b'"assets/custom dogs/models"', archive.read("play-town.cmd"))
            self.assertIn(b"'assets/custom dogs/models'", archive.read("play-town.sh"))
            included = {name for name in archive.namelist() if name.startswith(directory + "/")}
            self.assertEqual(included, {f"{directory}/lods.json"} |
                             {f"{directory}/undead_dog_variant_{v}.glb" for v in range(1, 4)} |
                             {f"{directory}/lod{l}/{v}-current.glb" for v in range(1, 4) for l in range(1, 4)})
            self.assertFalse(any("/source/" in name for name in archive.namelist()))
            for name in included:
                self.assertEqual(archive.read(name), (self.root / name).read_bytes())
                self.assertEqual(manifest["files"][name], self.digest(self.root / name))
            notice = archive.read("credits/assets/UNDEAD_DOGS.txt").decode()
            self.assertIn("Lowbit Lab", notice)
            self.assertIn("Petrov_the_blind", notice)
            self.assertIn("No reselling or redistribution of the raw assets.", notice)
            for name in ("README.md", "sources.json", "animations/run-source.json"):
                self.assertIn(f"assets/undead_dog/{name}", archive.namelist())
            self.assertEqual(archive.read("assets/pigeon/flock.json"),
                             (self.root / "assets/pigeon/flock.json").read_bytes())
            self.assertIn("Paul Spooner", archive.read("credits/assets/PIGEONS.txt").decode())
            readme = archive.read("ASSET-PACK-README.txt").decode()
            self.assertIn("credits/assets/PIGEONS.txt", readme)
            self.assertIn("credits/assets/UNDEAD_DOGS.txt", readme)

    def test_missing_or_stale_dog_publication_preserves_previous_pack(self):
        dogs = self.prepare_dogs()
        self.package(dogs=dogs)
        previous = self.output.read_bytes()
        for path in (dogs / "undead_dog_variant_2.glb", dogs / "lod1/2-current.glb",
                     dogs / "lods.json", self.root / "credits/assets/UNDEAD_DOGS.txt"):
            original = path.read_bytes()
            path.unlink()
            with self.subTest(missing=path), self.assertRaises(ValueError):
                self.package(dogs=dogs)
            path.write_bytes(original)
            self.assertEqual(self.output.read_bytes(), previous)
            if path.suffix == ".glb":
                path.write_bytes(glb({"extras": {"stale": True}}))
                with self.subTest(stale=path), self.assertRaisesRegex(ValueError, "Stale fingerprint"):
                    self.package(dogs=dogs)
                path.write_bytes(original)
                self.assertEqual(self.output.read_bytes(), previous)

    def test_dog_manifest_rejects_wrong_variants_counts_and_unsafe_lods(self):
        dogs = self.prepare_dogs()
        path = dogs / "lods.json"
        original = path.read_text()
        for change in ("version", "variant", "count", "escape", "absolute", "external"):
            document = json.loads(original)
            entry = document["models"]["undead_dog_variant_1.glb"]
            if change == "version":
                document["version"] = 2
            elif change == "variant":
                del document["models"]["undead_dog_variant_3.glb"]
            elif change == "count":
                entry["levels"].pop()
            elif change == "external":
                lod = self.write("assets/undead_dog/models/lod1/external.glb", glb({"images": [{"uri": "atlas.png"}]}))
                entry["levels"][0] = {"path": "lod1/external.glb", "sha256": self.digest(lod)}
            else:
                entry["levels"][0]["path"] = "../outside.glb" if change == "escape" else "C:/dog.glb"
            path.write_text(json.dumps(document))
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.package(dogs=dogs)

    def test_omitted_dogs_need_no_models_and_are_disabled_in_launchers(self):
        self.package(dogs=None)
        with zipfile.ZipFile(self.output) as archive:
            manifest = json.loads(archive.read("asset-pack.json"))
            self.assertIsNone(manifest["dogs"])
            self.assertIn("--no-dogs", manifest["launch"]["arguments"])
            self.assertFalse(any(name.startswith("assets/undead_dog/") for name in archive.namelist()))

    def test_cli_defaults_custom_directory_and_no_dogs(self):
        self.prepare_dogs()
        custom = self.prepare_dogs("assets/custom dogs/models")
        for options, expected in (([], "assets/undead_dog/models"),
                                  (["--dogs", str(custom)], "assets/custom dogs/models"),
                                  (["--no-dogs"], None)):
            with self.subTest(options=options), patch("tools.package_multiplayer_assets.ROOT", self.root), \
                 contextlib.redirect_stdout(io.StringIO()):
                result = main(["--map", str(self.map), "--output", str(self.output), *options])
                self.assertEqual(result, 0)
                with zipfile.ZipFile(self.output) as archive:
                    self.assertEqual(json.loads(archive.read("asset-pack.json"))["dogs"], expected)

    def test_stock_zombie_paint_is_required_and_only_ships_matching_textures(self):
        digest = self.digest(self.zombie)
        self.json("assets/zombies/sources.json", {"outputs": {"models/Zombie.glb": {"sha256": digest}}})
        palette = self.write("assets/zombies/paint/Zombie.png", b"character palette")
        wear = self.write("assets/zombies/paint/wear.png", b"shared wear")
        self.write("assets/zombies/paint/Unused.png", b"unused")
        manifest = {"version": 1, "wear_sha256": self.digest(wear), "models": {
            "Zombie.glb": {"source_sha256": digest, "palette_sha256": self.digest(palette)}}}
        self.json("assets/zombies/paint/manifest.json", manifest)
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(archive.read("assets/zombies/paint/Zombie.png"), palette.read_bytes())
            self.assertEqual(archive.read("assets/zombies/paint/wear.png"), wear.read_bytes())
            self.assertEqual(json.loads(archive.read("assets/zombies/paint/manifest.json")), manifest)
            self.assertNotIn("assets/zombies/paint/Unused.png", archive.namelist())
        original = self.digest(self.output)
        palette.write_bytes(b"stale")
        with self.assertRaisesRegex(ValueError, "Stale fingerprint"):
            self.package()
        wear.unlink()
        with self.assertRaisesRegex(ValueError, "Missing runtime asset"):
            self.package()
        self.assertEqual(self.digest(self.output), original)
        package_assets(self.root, self.map, self.output, None)
        with zipfile.ZipFile(self.output) as archive:
            self.assertFalse(any(name.startswith("assets/zombies/paint/") for name in archive.namelist()))

    def test_joint_hit_resources_and_fingerprints(self):
        mesh = self.write("assets/zombies/models/severed/elbow.glb", glb({"extras": {"severed": True}}))
        hits = {"schema": "godollo.zombie_joint_hits", "version": 1,
                "source_sha256": self.digest(self.zombie), "joints": [
                    {"mesh": "severed/elbow.glb", "mesh_sha256": self.digest(mesh)}]}
        self.json("assets/zombies/models/Zombie.hitboxes.json", hits)
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertIn("assets/zombies/models/Zombie.hitboxes.json", archive.namelist())
            self.assertEqual(archive.read("assets/zombies/models/severed/elbow.glb"), mesh.read_bytes())
        mesh.write_bytes(glb({"extras": {"changed": True}}))
        with self.assertRaisesRegex(ValueError, "Stale fingerprint"):
            self.package()

    def test_prepared_zombie_animations_match_source_and_mesh_role(self):
        severed = self.write("assets/zombies/models/severed/leg.glb", glb({}))
        self.json("assets/zombies/models/Zombie.hitboxes.json", {
            "schema": "godollo.zombie_joint_hits", "version": 1, "source_sha256": self.digest(self.zombie),
            "joints": [{"mesh": "severed/leg.glb", "mesh_sha256": self.digest(severed)}]})
        lod = self.zombies / "lod1/Zombie.glb"
        for model, role in [(self.zombie, b"B"), (lod, b"L"), (severed, b"S")]:
            body = b"prepared" + role
            animation_path(model).write_bytes(b"GDZA001" + role + self.digest(model).encode() +
                                             hashlib.sha256(body).hexdigest().encode() + body)
        self.write("assets/zombies/models/unused.glb.zanim", b"unreferenced")
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual({name for name in archive.namelist() if name.endswith(".zanim")},
                             {animation_path(p).relative_to(self.root).as_posix() for p in (self.zombie, lod, severed)})
        good = animation_path(self.zombie).read_bytes()
        for invalid in [animation_path(severed).read_bytes(), good[:8] + b"0"*64 + good[72:], good[:-1]]:
            animation_path(self.zombie).write_bytes(invalid)
            with self.assertRaisesRegex(ValueError, "Stale or corrupt zombie animation"):
                self.package()

    def test_bone_capsule_resources_and_fingerprints(self):
        path = self.json("assets/zombies/models/Zombie.capsules.json", {
            "schema": "godollo.zombie_bone_capsules", "version": 1,
            "source_sha256": self.digest(self.zombie), "bones": []})
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(archive.read("assets/zombies/models/Zombie.capsules.json"), path.read_bytes())
        self.zombie.write_bytes(glb({"extras": {"changed": True}}))
        with self.assertRaisesRegex(ValueError, "Stale fingerprint"):
            self.package()

    def test_car_positions_are_packaged_with_the_matching_map(self):
        path = self.root/'output/abandoned_cars.instances.json'
        self.json('output/abandoned_cars.instances.json',{'schema':'godollo.abandoned-car-placements',
            'version':1,'map':{'map_sha256':self.digest(self.map)},'instances':[]})
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(archive.read('output/abandoned_cars.instances.json'),path.read_bytes())
        previous = self.output.read_bytes()
        data = json.loads(path.read_text());data['map']['map_sha256']='stale'
        path.write_text(json.dumps(data))
        with self.assertRaisesRegex(ValueError,'fingerprint'):
            self.package()
        self.assertEqual(self.output.read_bytes(),previous)

    def vehicle_publication(self):
        self.write("vehicles/car.toml", b"[dimensions]\nwidth_m = 1.7\nheight_m = 1.4\nlength_m = 4.5\n")
        self.json("assets/vehicles/preparation.json", {"variants": [{"slug": "car"}]})
        source = self.write('assets/vehicles/models/car.glb',glb({}))
        levels = []
        for level in range(4):
            p = self.write(f'assets/vehicles/models/lod{level}/car.glb',glb({}))
            levels.append({'path':f'lod{level}/car.glb','sha256':self.digest(p)})
        self.write('assets/vehicles/CREDITS.md',b'CC BY attribution')
        self.json('assets/vehicles/sources.json',{'license':'CC BY 4.0'})
        self.json('assets/vehicles/models/lods.json',{'version':2,'models':{'car':{
            'frame':{'bottom_m':-0.68,'dimensions':[1.7,1.4,4.5]},
            'source':'car.glb','source_sha256':self.digest(source),'levels':levels}}})
        return source

    def test_vehicle_pack_includes_current_lods_and_credits(self):
        self.vehicle_publication()
        # The client fits the cabin to the published wheel and seating coordinates.
        repo = Path(__file__).resolve().parents[1]
        files = list((repo / "vehicles").glob("*.toml"))
        self.assertTrue(files)
        files.append(repo / "assets/vehicles/CREDITS.md")
        expected = {p.relative_to(repo).as_posix(): p.read_bytes() for p in files}
        for name, data in expected.items():
            self.write(name, data)
        self.write('assets/vehicles/models/lod0/old.glb',b'unused stale cache')
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            for name, data in expected.items():
                self.assertEqual(archive.read(name), data)
            self.assertIn('assets/vehicles/models/lods.json',archive.namelist())
            self.assertIn('assets/vehicles/sources.json',archive.namelist())
            self.assertNotIn('assets/vehicles/preparation.json',archive.namelist())
            self.assertIn('assets/vehicles/models/car.glb',archive.namelist())
            for level in range(4):
                self.assertIn(f'assets/vehicles/models/lod{level}/car.glb',archive.namelist())
            self.assertNotIn('assets/vehicles/models/lod0/old.glb',archive.namelist())

    def test_stale_vehicle_cache_keeps_previous_package(self):
        source = self.vehicle_publication()
        self.package()
        previous = self.output.read_bytes()
        source.write_bytes(glb({'extras':{'changed':True}}))
        with self.assertRaisesRegex(ValueError,'fingerprint'):
            self.package()
        self.assertEqual(self.output.read_bytes(),previous)

    def test_vehicle_pack_rejects_old_dimensions_even_with_matching_model_hashes(self):
        self.vehicle_publication()
        self.package()
        previous = self.output.read_bytes()
        path = self.root / "assets/vehicles/models/lods.json"
        original = path.read_bytes()
        for axis in range(3):
            manifest = json.loads(original)
            manifest["models"]["car"]["frame"]["dimensions"][axis] += 0.01
            path.write_text(json.dumps(manifest))
            with self.subTest(axis=axis), self.assertRaisesRegex(ValueError, "Stale vehicle LoD dimensions for car"):
                self.package()
            self.assertEqual(self.output.read_bytes(), previous)

    def test_vehicle_pack_rejects_split_height_even_if_bounds_match(self):
        self.vehicle_publication()
        path = self.root / "assets/vehicles/models/lods.json"
        manifest = json.loads(path.read_bytes())
        manifest["models"]["car"]["frame"]["body_fit"] = {"upper_scale": .91, "split_y": -.08}
        path.write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, "Stale vehicle body proportions"):
            self.package()

    def test_incomplete_vehicle_publication_keeps_previous_package(self):
        self.vehicle_publication()
        self.package()
        previous = self.output.read_bytes()
        self.json("assets/vehicles/preparation.json", {"variants": [{"slug": "car"}, {"slug": "other-car"}]})
        with self.assertRaisesRegex(ValueError, "Missing vehicle models.*other_car"):
            self.package()
        (self.root / "assets/vehicles/models/lods.json").unlink()
        with self.assertRaisesRegex(ValueError, "Missing vehicle LoD manifest"):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)

    def test_retired_wall_metadata_is_not_packaged(self):
        for key in ("building_detail", "osm_building"):
            self.map.write_bytes(glb({"meshes": [{"extras": {key: {"version": 1}}}]}))
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, f"{key} version 2"):
                self.package()

    def test_retired_pole_manifest_is_not_packaged(self):
        self.json("output/poles.instances.json", {"schema": "godollo.pole-instances", "version": 1,
                                                  "map": {"map_sha256": self.digest(self.map)}})
        with self.assertRaisesRegex(ValueError, "pole manifest version 2"):
            self.package()

    def test_optional_streetlights_match_the_packaged_poles(self):
        poles = self.root / "output/poles.instances.json"
        lights = self.json("output/streetlights.instances.json", {"poles_sha256": self.digest(poles)})
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(archive.read("output/streetlights.instances.json"), lights.read_bytes())
        poles.write_bytes(poles.read_bytes() + b"\n")
        with self.assertRaisesRegex(ValueError, "pole fingerprint"):
            self.package()

    def test_relocated_pack_keeps_referenced_bytes_and_only_runtime_files(self):
        count, size = self.package()
        destination = self.root / "extracted"
        with zipfile.ZipFile(self.output) as archive:
            archive.extractall(destination)
            manifest = json.loads(archive.read("asset-pack.json"))
            self.assertEqual(count, len(manifest["files"]))
            self.assertEqual(size, sum(archive.getinfo(name).file_size for name in manifest["files"]))
        self.assertEqual(manifest["map"], "output/town.glb")
        self.assertEqual(manifest["vegetation"], "osm-tuned2")
        expected = {"output/town.glb", "output/ATTRIBUTION.md", "output/trees.instances.json", "output/poles.instances.json", "output/guardrails.glb",
                    "output/water.glb", "assets/tree.glb", "assets/dry_tree_impostor.glb", "output/osm/forest_patches.json", "assets/side.png", "assets/top.png", "assets/shrub.png", "inventory.toml",
                    "assets/zombies/models/Zombie.glb", "assets/zombies/models/lods.json"}
        expected.update({"vehicles/car.toml", "assets/player/locomotion.json", "assets/player/seats.json", "assets/pigeon/flock.json",
                         "assets/pigeon/README.md", "assets/pigeon/sources.json"})
        expected.update({"doors.toml", "skills.toml", "skills/melee/punch.skill.toml", "skills/melee/kick.skill.toml",
                         "storage/equipment.toml", "storage/backpacks.toml", "storage/loadout.toml"})
        for suffix in ("inventory.toml", "gameplay.toml", "acoustics.toml"):
            expected.update(f"storage/weapons/{name}.{suffix}" for name in ("pistol", "submachine_gun", "sniper", "shotgun", "he_grenade", "molotov", "stake"))
        for suffix in ("inventory.toml", "acoustics.toml"):
            expected.update(f"storage/ammo/{name}.{suffix}" for name in ("pistol_rounds", "smg_rounds", "sniper_rounds", "shotgun_shells"))
        expected.update(f"assets/zombies/models/lod{level}/Zombie.glb" for level in range(1, 4))
        expected.update({"storage/medical/bandage.inventory.toml", "storage/medical/bandage.acoustics.toml"})
        expected.update({"storage/doodads/branch.acoustics.toml", "storage/props/crate.acoustics.toml"})
        expected.add("storage/furniture/furniture_pillow.acoustics.toml")
        expected.update(f"credits/assets/{name}" for name in (*ASSET_CREDIT_FILES, "MAP.txt", "VEGETATION.txt"))
        expected.update(f"credits/software/{name}" for name in SOFTWARE_CREDIT_FILES)
        expected.update({"play-town.cmd", "play-town.sh", "ASSET-PACK-README.txt"})
        self.assertEqual(set(manifest["files"]), expected)
        for name, digest in manifest["files"].items():
            self.assertNotIn("\\", name)
            self.assertFalse(Path(name).is_absolute())
            if name not in ("credits/assets/MAP.txt", "credits/assets/VEGETATION.txt",
                            "play-town.cmd", "play-town.sh", "ASSET-PACK-README.txt"):
                self.assertEqual((destination / name).read_bytes(), (self.root / name).read_bytes())
            self.assertEqual(self.digest(destination / name), digest)
        credit = (destination / "credits/assets/MAP.txt").read_text(encoding="utf-8")
        self.assertIn("Contains modified Copernicus Sentinel data 2021", credit)
        self.assertIn("Additional notice from the map's author.", credit)
        self.assertIn("© OpenStreetMap contributors", credit)
        self.assertIn("Copernicus DEM GLO-30", credit)
        self.assertIn(self.digest(self.map), credit)
        self.assertNotIn("1999", credit)
        tree = json.loads((destination / "output/trees.instances.json").read_text())
        tree_path = destination / "output" / tree["assets"]["tree"]["path"]
        self.assertEqual(self.digest(tree_path), tree["assets"]["tree"]["sha256"])

    def navigation_publication(self, map_path=None):
        map_path = map_path or self.map
        replay = self.json(map_path.with_suffix(".navigation.json").relative_to(self.root),
                           {"map_sha256": self.digest(map_path)})
        header = bytearray(128)
        struct.pack_into("<8sII8dQQ", header, 0, b"GDNAV02\0", 4, 1,
                         -200, -200, 200, 200, .3, .002, .05, .005, 64, 36)
        header[96:] = bytes.fromhex(self.digest(replay))
        mesh = self.write(map_path.with_suffix(".navmesh").relative_to(self.root),
                          header + struct.pack("<8d", -200, -200, 200, -200, 200, 200, -200, 200)
                          + struct.pack("<9I", 4, 0, 1, 2, 3, *([0xffffffff] * 4)))
        metadata = self.json(mesh.with_name(mesh.name + ".json").relative_to(self.root), {
            "format": "GDNAV02", "map_sha256": self.digest(map_path), "output_sha256": self.digest(mesh),
            "source": replay.name, "source_sha256": self.digest(replay)})
        return mesh, replay, metadata

    def test_obsolete_scenario_is_not_packaged(self):
        self.write("scenarios/example/scenario.toml", b"version = 8\n[zombies.horde]\ncount = 1\n")
        with self.assertRaisesRegex(ValueError, "requires scenario version 9"):
            self.package()

    def test_navigation_metadata_and_scenarios_are_included(self):
        paths = self.navigation_publication()
        scenario = self.write("scenarios/example/scenario.toml", b"version = 9\n")
        scaled = self.write("scenarios/training-missions/team.toml",
                            (Path(__file__).resolve().parents[1] / "multiplayer/tests/scaled_scenario.toml").read_bytes())
        patrol_name = "scenarios/walker-patrol/scenario.toml"
        patrol = self.write(patrol_name, (Path(__file__).resolve().parents[1] / patrol_name).read_bytes())
        self.write("scenarios/example/preview.png", b"not needed at runtime")
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            manifest = json.loads(archive.read("asset-pack.json"))
            self.assertEqual(manifest["navigation"], "output/town.navmesh")
            self.assertEqual(manifest["scenarios"], ["scenarios/example/scenario.toml",
                                                     "scenarios/training-missions/team.toml", patrol_name])
            for path in [*paths, scenario, scaled, patrol]:
                name = path.relative_to(self.root).as_posix()
                self.assertEqual(archive.read(name), path.read_bytes())
            self.assertNotIn("scenarios/example/preview.png", archive.namelist())

    def racing_scenario(self, level, name="scenarios/racing/circuit.toml"):
        return self.write(name, (f'version = 9\nlevel = {json.dumps(level)}\n'
            '[race]\nvehicle = "car"\nlaps = 3\nstart_finish = [[0,0],[8,0]]\n'
            'checkpoints = [[[12,0],[12,8]]]\n[[race.starts]]\nposition = [2,-5]\nyaw = 0\n').encode())

    def test_campaign_definition_and_navigation_ship_together(self):
        level = self.write("output/mariabesnyo/mariabesnyo.glb", self.map.read_bytes())
        name = "scenarios/campaign/mariabesnyo/scenario.toml"
        source = Path(__file__).resolve().parents[1] / name
        scenario = self.write(name, source.read_bytes())
        items = ["furniture_shipping_crate", "furniture_wooden_pallet"]
        for kind in ("firearms", "ammo", "gear"):
            items.extend((f"supply_{kind}_crate", f"supply_{kind}_crate_lid"))
        furniture = []
        for item in items:
            for suffix in ("inventory", "acoustics"):
                path = f"storage/items/{item}.{suffix}.toml"
                furniture.append(self.write(path, (Path(__file__).resolve().parents[1] / path).read_bytes()))
        supplies = []
        for folder, names in (("weapons", ("shotgun", "pistol")), ("ammo", ("shotgun_shells",)),
                              ("medical", ("bandage", "advanced_bandage", "painkiller", "splint"))):
            for item in names:
                for suffix in ("inventory.toml", "acoustics.toml"):
                    path = f"storage/{folder}/{item}.{suffix}"
                    supplies.append(self.write(path, (Path(__file__).resolve().parents[1] / path).read_bytes()))
        images = [self.write(Path(name).parent / "density" / path.name, path.read_bytes())
                  for path in (source.parent / "density").glob("*.png")]
        self.assertTrue(images)
        with self.assertRaisesRegex(ValueError, "requires prepared navigation"):
            package_assets(self.root, self.map, self.output, self.zombies, trees=False, forests=False)
        navigation = self.navigation_publication(level)
        package_assets(self.root, self.map, self.output, self.zombies, trees=False, forests=False)
        with zipfile.ZipFile(self.output) as archive:
            manifest = json.loads(archive.read("asset-pack.json"))
            self.assertIn(name, manifest["scenarios"])
            installed = tomllib.loads(archive.read(name).decode())
            escape, supply, basilica = installed["mission"]
            self.assertEqual(installed["version"], 9)
            self.assertTrue(escape["houses"]["neighbor_weapons"])
            self.assertEqual(escape["houses"]["equipped_item"], "hunting_knife")
            self.assertEqual(escape["houses"]["house_item"], "reference_axe")
            self.assertEqual(escape["houses"]["spray_cans"], ["spray_white", "spray_beige", "spray_red"])
            for field in ("briefing", "debriefing", "failure_debriefing"):
                passages = [mission[field].strip() for mission in installed["mission"]]
                self.assertTrue(all(passages))
                self.assertEqual(len(set(passages)), 3, f"Each mission needs its own {field}")
            self.assertEqual(escape["houses"]["pool_size"], 50)
            self.assertEqual(escape["finish"], "extraction")
            track = escape["zombies"]["yard_track"]
            patrol = escape["zombies"]["yard_track_patrol"]
            self.assertEqual((track["count"], track["movement"]), (5, "idle"))
            self.assertEqual((patrol["count"], patrol["movement"], patrol["route_mode"]), (7, "travel", "patrol"))
            self.assertEqual(supply["start"], "ridge")
            self.assertEqual(supply["truck"]["cargo_layout"], "nine_crates")
            self.assertNotIn("supplies_optional", supply["truck"])
            self.assertEqual([len(stop["crates"]) for stop in supply["truck"]["stops"]], [2, 2, 2])
            self.assertEqual(basilica["start"], supply["finish"])
            self.assertEqual(basilica["finish"], supply["finish"])
            route = installed["route"][supply["truck"]["route"]]
            self.assertEqual((route["from"], route["to"]), (supply["target"], supply["finish"]))
            self.assertIn(basilica["sanctuary"]["reverse_until"], route["via"])
            for item in items:
                if not item.startswith("supply_"):
                    continue
                path = f"storage/items/{item}.inventory.toml"
                model = tomllib.loads(archive.read(path).decode())["model"]
                self.assertAlmostEqual(model["mass_kg"], sum(p["mass_kg"] for p in model["parts"]), msg=path)
                for part in model["parts"]:
                    width, height, depth = part["size"]
                    thickness = {"bottom": .020, "lid": .012}.get(part["name"], .015)
                    self.assertEqual(min(part["size"]), thickness, msg=path)
                    self.assertAlmostEqual(part["mass_kg"], width * height * depth * 480, msg=path)
            for path in (scenario, level, *furniture, *supplies, *navigation, *images):
                entry = path.relative_to(self.root).as_posix()
                self.assertEqual(archive.read(entry), path.read_bytes())
                self.assertEqual(manifest["files"][entry], self.digest(path))

    def test_campaign_collects_images_across_missions_and_requires_destination(self):
        self.write("scenarios/campaign/example/scenario.toml",
                   b"version = 9\n[[mission]]\n[mission.zombies.homes]\nspawn_density='yards.png'\n"
                   b"[[mission]]\n[mission.zombies.walkers]\nspawn_density='yards.png'\n"
                   b"destination_density='../../density/tracks.png'\n")
        yards = self.write("scenarios/campaign/example/yards.png", b"yards")
        tracks = self.write("scenarios/density/tracks.png", b"tracks")
        self.write("scenarios/campaign/example/unused.png", b"draft")
        self.package()
        previous = self.output.read_bytes()
        with zipfile.ZipFile(self.output) as archive:
            for image in (yards, tracks):
                self.assertEqual(archive.read(image.relative_to(self.root).as_posix()), image.read_bytes())
            self.assertNotIn("scenarios/campaign/example/unused.png", archive.namelist())
        tracks.unlink()
        with self.assertRaisesRegex(ValueError, "tracks.png"):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)

    def test_installed_campaign_map_is_included_without_scenario_toml(self):
        campaign = self.write("output/mariabesnyo/mariabesnyo.glb", self.map.read_bytes())
        # This fixture has no tree layers; the campaign collection follows the
        # same selected vegetation settings as the primary level.
        package_assets(self.root, self.map, self.output, self.zombies, trees=False, forests=False)
        with zipfile.ZipFile(self.output) as archive:
            name = campaign.relative_to(self.root).as_posix()
            manifest = json.loads(archive.read("asset-pack.json"))
            self.assertEqual(archive.read(name), campaign.read_bytes())
            self.assertEqual(manifest["files"][name], self.digest(campaign))

    def test_flat_races_include_distinct_levels_and_fingerprinted_companions(self):
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            main_credits = {name: archive.read(name) for name in
                            ("credits/assets/MAP.txt", "credits/assets/VEGETATION.txt")}
        level = self.write("levels/race/course.glb", glb({"scenes": [{"extras": {
            "attribution": "Race level embedded notice", "sources": {"osm": {},
            "sentinel": {"datetime": "2022-08-13T09:47:43Z"}}}}]}))
        map_hash = self.digest(level)
        tree = self.json("levels/race/trees.instances.json", {
            "map": {"map_sha256": map_hash}, "source": {"default_preparation": "osm-tuned2"},
            "assets": {"tree": {"path": "../../assets/tree.glb", "sha256": self.digest(self.tree)}}})
        poles = self.json("levels/race/poles.instances.json", {"schema": "godollo.pole-instances", "version": 2,
                                                               "map": {"map_sha256": map_hash}})
        guardrails = self.write("levels/race/guardrails.glb", glb({"scenes": [{"extras": {"map_sha256": map_hash}}]}))
        forest = self.json("levels/race/osm/forest_patches.json", {
            "source": {"map_sha256": map_hash}, "runtime": {"tree_asset": "../../../assets/tree.glb",
            "side_texture": "../../../assets/side.png", "top_texture": "../../../assets/top.png"}})
        cars = self.json("levels/race/abandoned_cars.instances.json", {
            "schema": "godollo.abandoned-car-placements", "version": 1, "map": {"map_sha256": map_hash}, "instances": []})
        notice = self.write("levels/race/ATTRIBUTION.md", b"Race level author notice")
        navigation = self.navigation_publication(level)
        flat = self.racing_scenario("levels/race/course.glb")
        nested = self.racing_scenario("levels/race/course.glb", "scenarios/racing/second/scenario.toml")
        main_race = self.racing_scenario("output/town.glb", "scenarios/racing/town.toml")
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            manifest = json.loads(archive.read("asset-pack.json"))
            for path in (flat, nested, main_race):
                self.assertIn(path.relative_to(self.root).as_posix(), manifest["scenarios"])
            for path in (level, tree, poles, guardrails, forest, cars, notice, *navigation):
                name = path.relative_to(self.root).as_posix()
                self.assertEqual(archive.read(name), path.read_bytes())
                self.assertEqual(manifest["files"][name], self.digest(path))
            self.assertEqual(len(archive.namelist()), len(set(archive.namelist())))
            self.assertEqual(manifest["map"], "output/town.glb")
            self.assertIsNone(manifest["navigation"])
            for name, data in main_credits.items():
                self.assertEqual(archive.read(name), data)
            race_notice = "credits/assets/levels/levels/race/course.glb.map.txt"
            vegetation_notice = "credits/assets/levels/levels/race/course.glb.vegetation.txt"
            self.assertIn(b"Race level embedded notice", archive.read(race_notice))
            self.assertIn(b"Sentinel data 2022", archive.read(race_notice))
            for name in (race_notice, vegetation_notice):
                self.assertEqual(manifest["files"][name], hashlib.sha256(archive.read(name)).hexdigest())
        previous = self.output.read_bytes()
        poles.write_text(json.dumps({"map": {"map_sha256": "stale"}}))
        with self.assertRaisesRegex(ValueError, "Stale map fingerprint"):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)

    def test_missing_race_level_preserves_previous_archive(self):
        self.package()
        previous = self.output.read_bytes()
        self.racing_scenario("levels/missing.glb")
        with self.assertRaisesRegex(ValueError, "Missing runtime asset"):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)

    def test_race_levels_require_portable_paths_without_parent_segments_or_symlinks(self):
        self.package()
        previous = self.output.read_bytes()
        invalid = ("", "../outside.glb", "output/../output/town.glb", "output/./town.glb", "output//town.glb",
                   "/output/town.glb", "C:/output/town.glb", "output\\town.glb", "output/town.gltf", "bad\0.glb")
        for value in invalid:
            with self.subTest(level=value):
                self.racing_scenario(value)
                with self.assertRaises(ValueError):
                    self.package()
                self.assertEqual(self.output.read_bytes(), previous)
        for value in ("output/" + "a" * 230 + ".glb", "output/" + "é" * 115 + ".glb"):
            self.racing_scenario(value)
            with self.assertRaisesRegex(ValueError, "portable root-relative"):
                self.package()
            self.assertEqual(self.output.read_bytes(), previous)
        alias = self.root / "output/alias.glb"
        alias.symlink_to(self.map)
        self.racing_scenario("output/alias.glb")
        with self.assertRaisesRegex(ValueError, "symlink"):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)

    def test_scenario_density_references_are_included_and_missing_image_preserves_archive(self):
        self.write("scenarios/example/scenario.toml", b"version = 9\n[zombies.horde]\ncount = 1\n"
                   b"movement = 'travel'\nspawn_density = '../density/gray_scott_corridors.png'\n"
                   b"destination_density = 'destination.png'\n[dogs.yards]\ncount=10\nspawn_density='../density/houses.png'\n")
        spawn = self.write("scenarios/density/gray_scott_corridors.png", b"spawn density bytes")
        destination = self.write("scenarios/example/destination.png", b"destination density bytes")
        dogs = self.write("scenarios/density/houses.png", b"dog density bytes")
        self.package()
        previous = self.output.read_bytes()
        with zipfile.ZipFile(self.output) as archive:
            manifest = json.loads(archive.read("asset-pack.json"))
            for path in (spawn, destination, dogs):
                name = path.relative_to(self.root).as_posix()
                self.assertEqual(archive.read(name), path.read_bytes())
                self.assertEqual(manifest["files"][name], self.digest(path))
        dogs.unlink()
        with self.assertRaises(ValueError):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)

    def test_scenario_density_references_cannot_escape_package_root(self):
        self.write("scenarios/example/scenario.toml", b"version = 9\n[zombies.horde]\ncount = 1\n"
                   b"spawn_density = '../../../outside.png'\n")
        with self.assertRaises(ValueError):
            self.package()

    def test_navigation_requires_current_binary_and_both_provenance_files(self):
        mesh, replay, metadata = self.navigation_publication()
        current = mesh.read_bytes()
        mesh.write_bytes(b"GDNAV01\0" + current[8:])
        with self.assertRaisesRegex(ValueError, "GDNAV02"):
            self.package()
        mesh.write_bytes(current)
        replay.unlink()
        metadata.unlink()
        with self.assertRaisesRegex(ValueError, "Missing runtime asset.*navmesh.json"):
            self.package()

    def test_stale_or_incomplete_navigation_preserves_previous_archive(self):
        mesh, replay, metadata = self.navigation_publication()
        self.package()
        previous = self.output.read_bytes()
        for path in (mesh, replay, metadata):
            original = path.read_bytes()
            path.unlink()
            with self.subTest(missing=path), self.assertRaises(ValueError):
                self.package()
            path.write_bytes(original)
            self.assertEqual(self.output.read_bytes(), previous)
        for field in ("map_sha256", "output_sha256", "source_sha256"):
            original = metadata.read_bytes()
            document = json.loads(original)
            document[field] = "0" * 64
            metadata.write_text(json.dumps(document))
            with self.subTest(stale=field), self.assertRaisesRegex(ValueError, "fingerprint|provenance"):
                self.package()
            metadata.write_bytes(original)
            self.assertEqual(self.output.read_bytes(), previous)

    def test_launchers_apply_the_pack_options_and_windows_line_endings(self):
        self.package(trees=False, forests=False, vegetation="none")
        with zipfile.ZipFile(self.output) as archive:
            manifest = json.loads(archive.read("asset-pack.json"))
            self.assertIn("--no-trees", manifest["launch"]["arguments"])
            self.assertIn("--zombies", manifest["launch"]["arguments"])
            script = archive.read("play-town.cmd")
            self.assertIn(b"town.glb", script)
            self.assertIn(b"%*", script)
            self.assertNotIn(b"\n", script.replace(b"\r\n", b""))
            self.assertTrue((archive.getinfo("play-town.sh").external_attr >> 16) & 0o111)
            self.assertIn(b'"$@"', archive.read("play-town.sh"))
        launch, files = pack_instructions("output/town space%name&more.glb", None, "osm", True, False)
        self.assertIn("--no-forests", launch["arguments"])
        self.assertEqual(launch["arguments"][-2:], ["--zombie-count", "0"])
        self.assertIn(b'"output/town space%%name&more.glb"', files["play-town.cmd"])
        self.assertIn(b"'output/town space%name&more.glb'", files["play-town.sh"])

    @unittest.skipUnless(os.name == "posix", "Exercises the Linux launcher")
    def test_linux_launcher_preserves_paths_and_extra_arguments(self):
        launch, generated = pack_instructions("output/a folder/town.glb", None, "osm", True, False)
        folder = self.root / "game with spaces"
        folder.mkdir()
        script = folder / "play-town.sh"
        script.write_bytes(generated["play-town.sh"])
        client = folder / "run-client.sh"
        client.write_text('#!/bin/sh\nprintf "%s\\n" "$@"\n')
        client.chmod(0o755)
        result = subprocess.run(["sh", str(script), "--host", "--port", "27022"], cwd=self.root,
                                check=True, capture_output=True, text=True)
        self.assertEqual(result.stdout.splitlines(), launch["arguments"] + ["--host", "--port", "27022"])

    def test_missing_or_stale_dependency_preserves_previous_archive(self):
        self.package()
        previous = self.output.read_bytes()
        for path in (self.map, self.tree, self.zombie, self.zombies / "lod1/Zombie.glb"):
            with self.subTest(path=path):
                data = path.read_bytes()
                path.write_bytes(glb({"extras": {"changed": True}}))
                with self.assertRaisesRegex(ValueError, "fingerprint"):
                    self.package()
                path.write_bytes(data)
                self.assertEqual(self.output.read_bytes(), previous)
        (self.root / "assets/side.png").unlink()
        with self.assertRaisesRegex(ValueError, "Missing runtime asset"):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)

    def test_failed_zip_verification_preserves_previous_archive(self):
        self.package()
        previous = self.output.read_bytes()
        with patch("tools.package_multiplayer_assets.zipfile.ZipFile.testzip", return_value="output/town.glb"):
            with self.assertRaisesRegex(ValueError, "Archive verification failed"):
                self.package()
        self.assertEqual(self.output.read_bytes(), previous)
        self.assertEqual(list(self.output.parent.iterdir()), [self.output])

    def test_missing_shrub_preserves_archive_and_explicit_override_is_packaged(self):
        self.package()
        previous = self.output.read_bytes()
        (self.root / "assets/shrub.png").rename(self.root / "assets/bush.png")
        with self.assertRaisesRegex(ValueError, "Missing runtime asset.*shrub.png"):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)
        path = self.root / "output/osm/forest_patches.json"
        document = json.loads(path.read_text())
        document["runtime"]["shrub_texture"] = "../../assets/understory.png"
        self.json("output/osm/forest_patches.json", document)
        self.write("assets/understory.png", b"custom shrub atlas")
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(archive.read("assets/understory.png"), b"custom shrub atlas")
            self.assertNotIn("assets/shrub.png", archive.namelist())

    def test_retired_shrub_key_is_rejected(self):
        path = self.root / "output/osm/forest_patches.json"
        document = json.loads(path.read_text())
        document["runtime"]["bush_texture"] = "../../assets/shrub.png"
        path.write_text(json.dumps(document))
        with self.assertRaisesRegex(ValueError, "bush_texture"):
            self.package()

    def test_missing_dry_tree_preserves_archive_and_override_is_packaged(self):
        self.package()
        previous = self.output.read_bytes()
        (self.root / "assets/dry_tree_impostor.glb").unlink()
        with self.assertRaisesRegex(ValueError, "Missing runtime asset"):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)
        path = self.root / "output/osm/forest_patches.json"
        document = json.loads(path.read_text())
        document["runtime"]["dry_tree_asset"] = "../../assets/custom_dry.glb"
        self.json("output/osm/forest_patches.json", document)
        self.write("assets/custom_dry.glb", glb({"extras": {"custom_dry_tree": True}}))
        self.package()
        with zipfile.ZipFile(self.output) as archive:
            self.assertIn("assets/custom_dry.glb", archive.namelist())
            self.assertNotIn("assets/dry_tree_impostor.glb", archive.namelist())

    def test_missing_credit_preserves_previous_archive(self):
        self.package()
        previous = self.output.read_bytes()
        (self.root / "credits/assets/SENTINEL.txt").unlink()
        with self.assertRaisesRegex(ValueError, "Missing runtime asset"):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)

    def test_missing_bundled_component_notice_preserves_previous_pack(self):
        self.package()
        previous = self.output.read_bytes()
        (self.root/'credits/software/stb.txt').unlink()
        with self.assertRaisesRegex(ValueError, 'Missing runtime asset'):
            self.package()
        self.assertEqual(self.output.read_bytes(), previous)

    def test_input_changed_during_zip_write_is_not_published(self):
        self.package()
        previous = self.output.read_bytes()
        original_open = zipfile.ZipFile.open

        def change_map(archive, name, mode="r", **kwargs):
            if name == "output/town.glb" and mode == "w":
                self.map.write_bytes(glb({"extras": {"changed_during_export": True}}))
            return original_open(archive, name, mode, **kwargs)

        with patch("tools.package_multiplayer_assets.zipfile.ZipFile.open", new=change_map):
            with self.assertRaisesRegex(ValueError, "changed during packaging"):
                self.package()
        self.assertEqual(self.output.read_bytes(), previous)
        self.assertEqual(list(self.output.parent.iterdir()), [self.output])

    def test_reject_nonportable_or_external_references(self):
        path = self.root / "output/trees.instances.json"
        document = json.loads(path.read_text())
        for value in (str(self.tree), "C:/assets/tree.glb", "..\\assets\\tree.glb", "../../outside.glb"):
            with self.subTest(value=value):
                document["assets"]["tree"]["path"] = value
                self.json("output/trees.instances.json", document)
                with self.assertRaises(ValueError):
                    self.package()
        self.write("output/town.glb", glb({"buffers": [{"uri": "external.bin"}]}))
        with self.assertRaisesRegex(ValueError, "self-contained"):
            self.package()


    def test_default_rejects_standalone_tuned2_and_missing_osm_forests(self):
        self.package()
        previous = self.output.read_bytes()
        path = self.root / "output/trees.instances.json"
        document = json.loads(path.read_text())
        document['source']['default_preparation'] = 'tuned2'
        path.write_text(json.dumps(document))
        with self.assertRaisesRegex(ValueError, 'combined OSM'):
            self.package()
        document['source']['default_preparation'] = 'osm-tuned2'
        path.write_text(json.dumps(document))
        (self.root/'output/osm/forest_patches.json').unlink()
        with self.assertRaisesRegex(ValueError, 'Missing runtime asset'):
            self.package()
        self.assertEqual(previous, self.output.read_bytes())

    def test_each_preset_packages_only_its_selected_layers(self):
        import shutil
        shutil.copy2(self.root/'output/trees.instances.json', self.root/'output/trees.original.instances.json')
        osm = json.loads((self.root/'output/trees.instances.json').read_text())
        osm['assets']['tree']['path'] = '../../assets/tree.glb'
        self.json('output/osm/trees.instances.json', osm)
        shutil.copy2(self.root/'forest_patches.json', self.root/'forest_patches_astra.json')
        expectations = {
            'orthophoto': ('output/trees.original.instances.json', 'forest_patches.json'),
            'osm': ('output/osm/trees.instances.json', 'output/osm/forest_patches.json'),
            'sentinel-astra': (None, 'forest_patches_astra.json'),
            'none': (None, None)}
        all_layers = {'output/trees.instances.json', 'output/trees.original.instances.json',
                      'output/osm/trees.instances.json', 'forest_patches.json',
                      'output/osm/forest_patches.json', 'forest_patches_astra.json'}
        for preset, expected in expectations.items():
            with self.subTest(preset=preset):
                self.package(vegetation=preset)
                with zipfile.ZipFile(self.output) as archive:
                    self.assertEqual(set(archive.namelist()) & all_layers, {p for p in expected if p})
                    self.assertEqual(json.loads(archive.read('asset-pack.json'))['vegetation'], preset)

    def test_disabled_layers_do_not_require_their_assets(self):
        (self.root / "assets/side.png").unlink()
        self.tree.unlink()
        package_assets(self.root, self.map, self.output, None, trees=False)
        with zipfile.ZipFile(self.output) as archive:
            names = archive.namelist()
            self.assertNotIn("output/trees.instances.json", names)
            self.assertNotIn("forest_patches.json", names)
            self.assertFalse(any(name.startswith("assets/zombies/") for name in names))


if __name__ == "__main__":
    unittest.main()
