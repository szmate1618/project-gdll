#!/usr/bin/env python3
"""Package prepared scene content to extract beside an Actions application build."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
from pathlib import Path, PureWindowsPath
import struct
import sys
import tempfile
import tomllib
import zipfile

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from src.asset_credits import ASSET_CREDIT_FILES, SOFTWARE_CREDIT_FILES, map_credits, vegetation_credits
from src.vegetation_selection import VEGETATION_PRESETS, vegetation_paths, crop_sources, forest_sources
from src.vegetation_preparation import prepared_directory
from src.zombie_animation_preparation import animation_path, verify_animation, zombie_sources
from src.map_compression import compressed_path, verify_map
from src.prepared_map import prepared_path, verify_prepared_map
from src.asset_pack_runtime import collect_navigation, pack_instructions
from src.asset_pack_dogs import collect_dogs
from src.asset_pack_vehicles import collect_vehicles
from tools.player_locomotion.prepare import HEADER as RIG_HEADER, PROTECTED_SIZE as RIG_SIZE


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
    return digest.hexdigest()


class RuntimeAssets:
    def __init__(self, root):
        self.root = root.resolve()
        self.files = {}
        self.names = {}
        self.generated = {}

    def add(self, path, expected=None):
        path = path.resolve()
        name = path.relative_to(self.root).as_posix()
        if not path.is_file():
            raise ValueError(f"Missing runtime asset: {path}")
        if self.names.get(name.casefold(), name) != name:
            raise ValueError(f"Asset names collide on Windows: {name}")
        self.names[name.casefold()] = name
        if path not in self.files:
            self.files[path] = sha256(path)
        if expected is not None and self.files[path] != expected:
            raise ValueError(f"Stale fingerprint for {name}; restore or prepare matching assets")
        return path

    def prepared_vegetation(self, source, kind):
        source = source.resolve()
        directory = prepared_directory(source, kind)
        manifest = directory / "manifest.json"
        if not manifest.is_file():
            return
        document = self.document(manifest)
        if (document.get("version") != 2 or document.get("kind") != kind
                or document.get("source") != self.files[source] or not document.get("images")):
            raise ValueError(f"Stale prepared vegetation for {source}; rerun tools/prepare_runtime_assets.py")
        for index, image in enumerate(document["images"]):
            self.add(directory / f"{index}.ktx2", image["sha256"])

    def reference(self, parent, value):
        if not isinstance(value, str) or not value or "\\" in value or PureWindowsPath(value).drive or value.startswith("/"):
            raise ValueError(f"Runtime references must be portable relative paths: {value!r}")
        path = parent / value
        # Resolving symlinks to a different archive name would break the reference.
        if Path(os.path.abspath(path)) != path.resolve():
            raise ValueError(f"Runtime asset reference uses a symlink: {value}")
        path.resolve().relative_to(self.root)
        return path

    def document(self, path):
        path = self.add(path)
        with path.open(encoding="utf-8") as stream:
            return json.load(stream)

    def model(self, path, expected=None):
        path = self.add(path, expected)
        if path.suffix != ".glb":
            raise ValueError(f"Expected a self-contained .glb asset: {path}")
        with path.open("rb") as stream:
            header = stream.read(20)
            if len(header) != 20:
                raise ValueError(f"Truncated GLB: {path}")
            magic, version, size, length, kind = struct.unpack("<4sIII4s", header)
            if magic != b"glTF" or version != 2 or size != path.stat().st_size or kind != b"JSON" or length > size - 20:
                raise ValueError(f"Expected GLB 2.0 with a JSON chunk: {path}")
            document = json.loads(stream.read(length))
        for key in ("buffers", "images"):
            for record in document.get(key, []):
                uri = record.get("uri", "")
                if uri and not uri.startswith("data:"):
                    raise ValueError(f"Packager requires self-contained GLBs; external {key} reference in {path}: {uri}")
        return document


def collect_plant_cover(assets, path, map_document, map_hash, water_hash):
    """Match loadCropLayer's field and cover formats and their texture dependencies."""
    layer = assets.document(path)
    sources = crop_sources(assets.root, path, layer)
    if layer.get("map_sha256") != map_hash:
        raise ValueError(f"Stale map fingerprint in {path}; rerun tools/prepare_crops.py")
    if layer["version"] == 2 and (("water_sha256" in layer) != (water_hash is not None)
                                  or layer.get("water_sha256") != water_hash):
        raise ValueError(f"Stale water fingerprint in {path}; rerun tools/prepare_crops.py")
    scenes = map_document.get("scenes", [])
    frame = scenes[map_document.get("scene", 0)].get("extras", {}) if scenes else {}
    origin, map_origin = layer.get("origin_projected_m"), frame.get("origin_projected_m")

    def valid_origin(point):
        return (isinstance(point, list) and len(point) == 2
                and all(type(n) in (int, float) and math.isfinite(n) for n in point))

    if (not isinstance(frame.get("crs"), str) or layer.get("crs") != frame["crs"] or frame.get("units") != "meters"
            or frame.get("gltf_axes") != {"X": "projected east", "Y": "up", "Z": "projected south"}
            or not valid_origin(origin) or not valid_origin(map_origin) or math.dist(origin, map_origin) > 1e-5):
        raise ValueError(f"Crop layer coordinate frame does not match map in {path}")
    for source, kind in sources:
        assets.add(source)
        assets.prepared_vegetation(source, kind)
    return layer


def collect_level_assets(assets, map_path, *, trees, forests, vegetation, write_credits=False):
    """Collect one level's fingerprinted companions into the shared runtime set."""
    root = assets.root
    map_document = assets.model(map_path)
    for mesh in map_document.get("meshes", []):
        extras = mesh.get("extras")
        if not isinstance(extras, dict):
            continue
        for key in ("osm_building", "building_detail"):
            if key in extras and (not isinstance(extras[key], dict) or extras[key].get("version") != 2):
                raise ValueError(f"Expected {key} version 2 in {map_path}")
    map_hash = assets.files[map_path.resolve()]
    credit_base = "credits/assets/levels/" + map_path.relative_to(root).as_posix()
    map_notice = "credits/assets/MAP.txt" if write_credits else credit_base + ".map.txt"
    assets.generated[map_notice] = map_credits(map_document, map_path.relative_to(root).as_posix(), map_hash)
    adjacent = map_path.parent
    tree_path, forest_path = vegetation_paths(root, map_path, vegetation)
    vegetation_layers = []
    placements = [adjacent / "poles.instances.json"]
    if trees and tree_path is not None:
        placements.append(tree_path)
    for path in placements:
        if path != tree_path and not path.exists():
            continue
        document = assets.document(path)
        if path == tree_path:
            vegetation_layers.append((path.relative_to(root).as_posix(), document, assets.files[path.resolve()]))
        if (path == tree_path and vegetation == "osm-tuned2"
                and document.get("source", {}).get("default_preparation") != "osm-tuned2"):
            raise ValueError("Default trees are not the combined OSM+tuned2 layer; run tools/prepare_trees.py")
        if document["map"]["map_sha256"] != map_hash:
            raise ValueError(f"Stale map fingerprint in {path}")
        if path != tree_path and (document.get("schema") != "godollo.pole-instances"
                                  or type(document.get("version")) is not int or document["version"] != 2):
            raise ValueError(f"Expected pole manifest version 2 in {path}")
        for key, record in document.get("assets", {}).items():
            source = assets.reference(path.parent, record["path"])
            assets.model(source, record["sha256"])
            if path == tree_path:
                assets.prepared_vegetation(source, "pine" if key == "pine" else "tree")
    lights = adjacent / "streetlights.instances.json"
    if lights.exists():
        poles_hash = assets.files.get((adjacent / "poles.instances.json").resolve())
        if not poles_hash or assets.document(lights)["poles_sha256"] != poles_hash:
            raise ValueError(f"Stale pole fingerprint in {lights}")
    for name in ("guardrails.glb", "water.glb"):
        path = adjacent / name
        if path.exists():
            document = assets.model(path)
            if document["scenes"][document.get("scene", 0)]["extras"]["map_sha256"] != map_hash:
                raise ValueError(f"Stale map fingerprint in {path}")
    path = adjacent / "osm/crops.json"
    if trees and vegetation != "none" and path.exists():
        water_hash = assets.files.get((adjacent / "water.glb").resolve())
        document = collect_plant_cover(assets, path, map_document, map_hash, water_hash)
        vegetation_layers.append((path.relative_to(root).as_posix(), document, assets.files[path.resolve()]))
    path = forest_path
    if trees and forests and path is not None:
        document = assets.document(path)
        vegetation_layers.append((path.relative_to(root).as_posix(), document, assets.files[path.resolve()]))
        if document["source"]["map_sha256"] != map_hash:
            raise ValueError(f"Stale map fingerprint in {path}")
        settings = document.get("runtime", {})
        for source, kind in forest_sources(path, settings, assets.reference):
            if kind in ("tree", "dry"):
                assets.model(source)
            else:
                assets.add(source)
            assets.prepared_vegetation(source, kind)
    vegetation_notice = "credits/assets/VEGETATION.txt" if write_credits else credit_base + ".vegetation.txt"
    assets.generated[vegetation_notice] = vegetation_credits(
        vegetation if trees else "none", vegetation_layers, data_root=root / "data")
    car_placements = adjacent / "abandoned_cars.instances.json"
    if car_placements.exists():
        document = assets.document(car_placements)
        if document.get("schema") != "godollo.abandoned-car-placements" or document.get("version") != 1:
            raise ValueError("Unsupported vehicle placement schema/version")
        if document["map"]["map_sha256"] != map_hash:
            raise ValueError("Vehicle placement map fingerprint mismatch")
    # Preserve supplied notices for custom maps as well as the authoritative
    # metadata-derived MAP.txt. The sidecar never supplies its acquisition year.
    if (adjacent / "ATTRIBUTION.md").exists():
        assets.add(adjacent / "ATTRIBUTION.md")


def collect_zombie_paint(assets, models):
    """Only stock GLBs use the hand-tuned palette layout."""
    root = assets.root / "assets/zombies"
    if not (root / "sources.json").is_file():
        return
    outputs = assets.document(root / "sources.json")["outputs"]
    directory = root / "paint"
    paint = None
    for model, kind in models.items():
        if kind != "base" or model.parent.resolve() != root / "models":
            continue
        stock = outputs.get(f"models/{model.name}")
        if stock is None or stock["sha256"] != assets.files[model.resolve()]:
            continue
        if paint is None:
            paint = assets.document(directory / "manifest.json")
            if paint.get("version") != 1:
                raise ValueError("Unsupported zombie paint version")
            assets.add(directory / "wear.png", paint["wear_sha256"])
        entry = paint["models"].get(model.name)
        if not entry or entry["source_sha256"] != stock["sha256"]:
            raise ValueError(f"Stale zombie paint for {model.name}")
        assets.add(directory / model.with_suffix(".png").name, entry["palette_sha256"])


def collect_assets(root, map_path, zombies, *, dogs=None, trees=True, forests=True, vegetation="osm-tuned2"):
    assets = RuntimeAssets(root)
    # The baked descriptor embeds every mesh, animation frame and atlas texel.
    # Preserve its provenance without shipping source archives or editing models.
    for name in ("flock.json", "README.md", "sources.json"):
        assets.add(root / "assets/pigeon" / name)
    assets.add(root / "assets/player/locomotion.json")
    assets.add(root / "assets/player/seats.json")
    collect_level_assets(assets, map_path, trees=trees, forests=forests, vegetation=vegetation, write_credits=True)
    if zombies is not None:
        models = zombie_sources(assets, zombies)
        collect_zombie_paint(assets, models)
        for model, kind in models.items():
            cache = animation_path(model)
            if cache.is_file():
                verify_animation(cache, kind, assets.files[model.resolve()])
                assets.add(cache)
    if dogs is not None:
        collect_dogs(assets, dogs)
    collect_vehicles(assets)
    storage_root = root / "storage"
    for name in ("pistol", "submachine_gun", "sniper", "shotgun", "he_grenade", "molotov", "stake"):
        for suffix in ("gameplay.toml", "inventory.toml"):
            assets.add(storage_root / "weapons" / f"{name}.{suffix}")
    for name in ("pistol_rounds", "smg_rounds", "sniper_rounds", "shotgun_shells", "he_grenades", "molotovs"):
        assets.add(storage_root / "ammo" / f"{name}.inventory.toml")
    definitions = set(storage_root.rglob("*.acoustics.toml"))
    for directory in ("weapons", "ammo", "medical", "items"):
        definitions.update((storage_root / directory).glob("*.toml"))
    for path in sorted(definitions):
        assets.add(path)
        if path.name.endswith(".inventory.toml"):
            with path.open("rb") as stream:
                item = tomllib.load(stream)
            tags = item.get("tags")
            if (type(item.get("schema_version")) is not int or item["schema_version"] != 3
                    or not isinstance(tags, list) or not tags or not all(isinstance(tag, str) and tag for tag in tags)):
                raise ValueError(f"Expected item schema 3 with inline tags in {path}")
    for preview in sorted((root / "storage/previews").glob("*.png")):
        assets.add(preview)
    storage = [root / "storage" / name for name in ("equipment.toml", "backpacks.toml", "loadout.toml")]
    skills = [root / "skills.toml", *sorted((root / "skills/melee").glob("*.skill.toml"))]
    for path in [*storage, *skills, root / "inventory.toml", root / "doors.toml"]:
        assets.add(path)
    for name in ("assets/README.md", "assets/zombies/README.md", "assets/zombies/sources.json", "assets/forests/README.md"):
        if (root / name).exists():
            assets.add(root / name)
    for name in ASSET_CREDIT_FILES:
        assets.add(root / "credits/assets" / name)
    for name in SOFTWARE_CREDIT_FILES:
        assets.add(root / "credits/software" / name)
    return assets


def race_level_path(assets, value):
    if (not isinstance(value, str) or not value or len(value.encode("utf-8")) > 240
            or "\\" in value or ":" in value or "\0" in value
            or Path(value).is_absolute() or Path(value).suffix != ".glb"
            or any(part in ("", ".", "..") for part in value.split("/"))):
        raise ValueError(f"Race level must be a portable root-relative .glb path: {value!r}")
    return assets.reference(assets.root, value)


def collect_density_images(assets, directory, section):
    for population in ("zombies", "dogs"):
        for group in section.get(population, {}).values():
            for key in ("spawn_density", "destination_density"):
                if key in group:
                    assets.add(assets.reference(directory, group[key]))


def package_assets(root, map_path, output, zombies, *, dogs=None, trees=True, forests=True, vegetation="osm-tuned2",
                   player_rig=None):
    root, map_path, output = root.resolve(), map_path.resolve(), output.resolve()
    zombies = zombies.resolve() if zombies is not None else None
    dogs = dogs.resolve() if dogs is not None else None
    if output.suffix.lower() != ".zip":
        raise ValueError("Output must be a .zip file")
    assets = collect_assets(root, map_path, zombies, dogs=dogs, trees=trees, forests=forests, vegetation=vegetation)
    if player_rig is not None:
        # Only the explicitly selected encrypted model, never its source or key.
        with player_rig.open("rb") as stream:
            protected = stream.read(RIG_SIZE + 1)
        if len(protected) != RIG_SIZE or not protected.startswith(RIG_HEADER):
            raise ValueError("Expected a protected player rig from tools/player_locomotion/prepare.py")
        assets.generated["assets/player/human.gdr"] = protected
    navigation = collect_navigation(assets, map_path)
    scenarios = []
    scenario_root = root / "scenarios"
    scenario_files = set(scenario_root.rglob("scenario.toml"))
    for directory in (scenario_root, *(scenario_root / category for category in
                                      ("test-scenarios", "racing", "training-missions"))):
        scenario_files.update(directory.glob("*.toml"))
    levels = {map_path}
    # The campaign has its own schema, level and required outdoor navigation.
    # Include installed campaign content; packs without it retain the menu's
    # explicit unavailable state and never download or generate a level here.
    campaign_level = root / "output/mariabesnyo/mariabesnyo.glb"
    if campaign_level.is_file() and campaign_level not in levels:
        collect_level_assets(assets, campaign_level, trees=trees, forests=forests, vegetation=vegetation)
        collect_navigation(assets, campaign_level)
        levels.add(campaign_level)
    campaign = scenario_root / "campaign/mariabesnyo/scenario.toml"
    if campaign in scenario_files and campaign_level in levels and not campaign_level.with_suffix(".navmesh").is_file():
        raise ValueError("The installed Máriabesnyő campaign requires prepared navigation")
    for path in sorted(scenario_files):
        scenarios.append(assets.add(path).relative_to(root).as_posix())
        with path.open("rb") as stream:
            scenario = tomllib.load(stream)
        expected_version = 8 if path.relative_to(scenario_root).parts[0] == "campaign" else 9
        if type(scenario.get("version")) is not int or scenario["version"] != expected_version:
            raise ValueError(f"{path} requires scenario version {expected_version}")
        if "race" in scenario:
            level = race_level_path(assets, scenario.get("level"))
            if level not in levels:
                collect_level_assets(assets, level, trees=trees, forests=forests, vegetation=vegetation)
                collect_navigation(assets, level)
                levels.add(level)
        collect_density_images(assets, path.parent, scenario)
        for mission in scenario.get("mission", []):
            collect_density_images(assets, path.parent, mission)
    # Verify placements, navigation and credits against the original GLB first.
    # Resolve each logical .glb to exactly one physical file. A standalone
    # scene needs neither the source GLB nor the older compressed copy.
    installed = {}
    for source in levels:
        prepared = prepared_path(source)
        packed = compressed_path(source)
        if prepared.is_file():
            installed[source] = assets.add(assets.reference(source.parent, prepared.name))
            verify_prepared_map(prepared, assets.files[source])
        elif packed.is_file():
            installed[source] = assets.add(assets.reference(source.parent, packed.name))
            verify_map(packed, source.stat().st_size, assets.files[source])
        else:
            installed[source] = source
            continue
        del assets.files[source]
    map_name = installed[map_path].relative_to(root).as_posix()
    launch, generated = pack_instructions(map_name,
                                        zombies.relative_to(root).as_posix() if zombies else None,
                                        vegetation, trees, forests,
                                        dogs=dogs.relative_to(root).as_posix() if dogs else None)
    assets.generated.update(generated)
    manifest = {"version": 1, "map": map_name,
                "vegetation": vegetation if trees else "none",
                "trees": trees and vegetation not in ("none", "sentinel-astra"),
                "forests": trees and forests and vegetation != "none", "zombies": zombies.relative_to(root).as_posix() if zombies else None,
                "dogs": dogs.relative_to(root).as_posix() if dogs else None,
                "navigation": navigation, "scenarios": scenarios, "launch": launch,
                "files": {p.relative_to(root).as_posix(): digest for p, digest in sorted(assets.files.items())}}
    manifest["files"].update({name: hashlib.sha256(data).hexdigest() for name, data in assets.generated.items()})
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(prefix=output.stem + "-", suffix=".zip", dir=output.parent, delete=False) as stream:
        temporary = Path(stream.name)
    try:
        total_size = 0
        with zipfile.ZipFile(temporary, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            for path, expected in sorted(assets.files.items()):
                digest = hashlib.sha256()
                with path.open("rb") as source, archive.open(path.relative_to(root).as_posix(), "w", force_zip64=True) as target:
                    while chunk := source.read(1024 * 1024):
                        target.write(chunk)
                        digest.update(chunk)
                        total_size += len(chunk)
                if digest.hexdigest() != expected:
                    raise ValueError(f"Asset changed during packaging: {path}")
            for name, data in assets.generated.items():
                info = zipfile.ZipInfo(name)
                info.create_system = 3
                info.external_attr = (0o100755 if name.endswith(".sh") else 0o100644) << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                archive.writestr(info, data)
                total_size += len(data)
            archive.writestr("asset-pack.json", json.dumps(manifest, indent=2) + "\n")
        with zipfile.ZipFile(temporary) as archive:
            corrupt = archive.testzip()
            if corrupt:
                raise ValueError(f"Archive verification failed: {corrupt}")
        os.replace(temporary, output)
    finally:
        temporary.unlink(missing_ok=True)
    return len(manifest["files"]), total_size


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--map", type=Path, default=ROOT / "output/godollo.glb")
    parser.add_argument("-o", "--output", type=Path, default=ROOT / "build/godollo-assets.zip")
    parser.add_argument("--zombies", type=Path, default=ROOT / "assets/zombies/models")
    parser.add_argument("--no-zombies", action="store_true", help="For sessions using --zombie-count 0")
    parser.add_argument("--dogs", type=Path, default=ROOT / "assets/undead_dog/models",
                        help="Directory with the three prepared dog variants and lods.json")
    parser.add_argument("--no-dogs", action="store_true", help="Omit licensed dog models and disable dogs in the launchers")
    parser.add_argument("--vegetation", choices=VEGETATION_PRESETS, default="osm-tuned2",
                        help="Preset to package; default: OSM forests, trees/rows and tuned2")
    parser.add_argument("--no-trees", action="store_true", help="Omit detected trees and runtime forests")
    parser.add_argument("--no-forests", action="store_true")
    parser.add_argument("--player-rig", type=Path, help="Add an optional encrypted human.gdr override without its key. The client already includes the full model.")
    args = parser.parse_args(argv)
    try:
        count, size = package_assets(ROOT, args.map, args.output, None if args.no_zombies else args.zombies.resolve(),
                                    dogs=None if args.no_dogs else args.dogs, player_rig=args.player_rig,
                                    trees=not args.no_trees, forests=not args.no_forests, vegetation=args.vegetation)
    except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile) as error:
        print(f"Asset packaging failed: {error}", file=sys.stderr)
        return 1
    print(f"Saved {count} runtime files: {size / 1e6:.1f} MB unpacked, {args.output.stat().st_size / 1e6:.1f} MB ZIP")
    print(args.output.resolve())
    print("Extract the Actions game package, then this ZIP into the same game folder.\n"
          "Start play-town.cmd on Windows or ./play-town.sh on Linux.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
