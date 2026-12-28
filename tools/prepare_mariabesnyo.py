#!/usr/bin/env python3
"""Build and validate Máriabesnyő and its runtime layers before publishing them together."""

import argparse
import json
import logging
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from src.config import load_config
from src.crop_fields import prepare_crops
from src.forest_comparison import file_sha256
from src.generate import run
from src.guardrail_scene import prepare_guardrails
from src.map_publication import publish_files
from src.osm_vegetation_placements import prepare_osm_vegetation
from src.parked_cars import parked_cars
from src.pole_placements import prepare_poles
from src.prepared_map import prepared_path, verify_prepared_map
from src.satellite_tree_calibration import CalibrationReference
from src.satellite_tree_data import default_satellite_image
from src.streetlight_placements import prepare_streetlights
from src.tree_clearance import tree_clearance
from src.tree_map import load_tree_map
from src.tree_preparation import prepare_trees
from src.vegetation_preparation import BAKER, prepare_vegetation
from tools.package_multiplayer_assets import RuntimeAssets, collect_level_assets, collect_navigation

LEVEL = ROOT / "maps/mariabesnyo"
CONFIG = LEVEL / "config.json"
WORKSPACE = ROOT / "data/maps/mariabesnyo"
OUTPUT = ROOT / "output/mariabesnyo/mariabesnyo.glb"


def prepare_vegetation_layers(map_path, report, options, clearance):
    """Use Máriabesnyő terrain and pixels with the verified Gödöllő colour model."""
    forests = prepare_osm_vegetation(**options, clearance=clearance)
    exclusions = map_path.parent / "osm/forest_patches.json"
    forest = ROOT / "forest_patches_astra.json"
    reference = CalibrationReference(ROOT / "config.json", ROOT / "output/godollo.glb",
                                     default_satellite_image(ROOT, forest, json.loads(forest.read_bytes())))
    image = WORKSPACE / "data/raw/sentinel" / Path(report["sources"]["sentinel"]["path"]).name
    trees = prepare_trees(**options, image_path=image, reference=reference, forest_exclusions=exclusions,
                          clearance=clearance)
    for key in ("output", "forest_exclusions", "preparation_output"):
        trees[key] = str(OUTPUT.parent / Path(trees[key]).relative_to(map_path.parent))
    report["trees"] = trees
    report["forests"] = {key: forests[key] for key in ("source_areas", "patches", "total_area_m2")}


def build_level(map_path, *, offline):
    """Prepare a fresh level in a private sibling of the final directory."""
    config = load_config(CONFIG)
    config.update(no_tree_preparation=True, offline=offline)
    report = run(config, root=WORKSPACE, output_path=map_path)
    options = dict(config_path=CONFIG, map_path=map_path, offline=offline)
    poles = prepare_poles(**options, root=WORKSPACE)
    _, lights = prepare_streetlights(map_path, Path(poles["output"]), CONFIG, root=WORKSPACE)
    rails = prepare_guardrails(**options, root=WORKSPACE)

    # Water determines plant boundaries. Those and transport corridors in turn
    # determine where inferred trees and procedural forest can grow.
    crops = map_path.parent / "osm/crops.json"
    plants = prepare_crops(CONFIG, map_path, LEVEL / "farmland.geojson", crops,
                           ROOT / "assets/crops/cover.geojson", root=WORKSPACE)
    terrain, frame, info = load_tree_map(map_path, config)
    clearance = tree_clearance(map_path, config, frame, info["map_sha256"], plants, WORKSPACE)
    prepare_vegetation_layers(map_path, report, options, clearance)
    if BAKER.is_file():
        prepare_vegetation(None, None, crop_layer=crops)

    cars = parked_cars(json.loads((LEVEL / "parking.json").read_bytes()), terrain, frame, info,
                       config["roads"]["offset_m"])
    map_path.with_name("abandoned_cars.instances.json").write_text(
        json.dumps(cars, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    report.update(output=str(OUTPUT), poles=poles["columns"], streetlights=lights, guardrail_ways=rails["ways"],
                  parked_cars=cars["counts"]["instances"],
                  plants=[{k: p[k] for k in ("id", "crop", "area_m2")} for p in plants])
    map_path.with_name("report.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2, allow_nan=False) + "\n", encoding="utf-8")


def validate_level(map_path):
    assets = RuntimeAssets(ROOT)
    collect_level_assets(assets, map_path, trees=True, forests=True, vegetation="osm-tuned2")
    if not collect_navigation(assets, map_path):
        raise ValueError("Máriabesnyő requires campaign navigation")
    if prepared_path(map_path).exists():
        verify_prepared_map(prepared_path(map_path), assets.files[map_path])


def publish_level(staged, output, originals):
    validate_level(staged)
    if prepared_path(output).exists() and not prepared_path(staged).exists():
        raise ValueError("Build prepare_map to replace the installed binary scene")
    pending = {output.parent / p.relative_to(staged.parent): p
               for p in staged.parent.rglob("*") if p.is_file()}
    for path in pending:
        path.parent.mkdir(parents=True, exist_ok=True)

    def check_inputs():
        for path in pending:
            if (file_sha256(path) if path.exists() else None) != originals.get(path):
                raise ValueError(f"Level changed during generation: {path}")

    publish_files(pending, check_inputs=check_inputs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--offline", action="store_true", help="Use cached sources only")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(message)s")
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    originals = {p: file_sha256(p) for p in OUTPUT.parent.rglob("*") if p.is_file()}
    # A sibling directory preserves relative references to shared assets.
    with tempfile.TemporaryDirectory(dir=OUTPUT.parent.parent, prefix=".mariabesnyo-") as directory:
        staged = Path(directory) / OUTPUT.name
        build_level(staged, offline=args.offline)
        publish_level(staged, OUTPUT, originals)
    print(f"Published {OUTPUT}")


if __name__ == "__main__":
    main()
