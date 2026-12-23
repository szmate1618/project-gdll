#!/usr/bin/env python3
"""Compress a published map and bake vegetation and zombie animation for the client."""
import argparse
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from src.map_compression import prepare_map
from src.prepared_map import BAKER as MAP_BAKER, prepare_binary_map
from src.vegetation_preparation import BAKER, prepare_vegetation
from src.vegetation_selection import VEGETATION_PRESETS, vegetation_paths
from src.zombie_animation_preparation import BAKER as ANIMATION_BAKER, prepare_animations
from tools.package_multiplayer_assets import RuntimeAssets


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--map", type=Path, default=ROOT / "output/godollo.glb")
    parser.add_argument("--vegetation", choices=VEGETATION_PRESETS, default="osm-tuned2")
    parser.add_argument("--baker", type=Path, default=BAKER)
    parser.add_argument("--map-baker", type=Path, help="Native prepare_map executable (auto-detected when built)")
    parser.add_argument("--animation-baker", type=Path, default=ANIMATION_BAKER)
    parser.add_argument("--zombies", type=Path, help="Zombie GLB or directory (default assets/zombies/models when present)")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--no-zombies", action="store_true", help="Skip zombie animation baking")
    mode.add_argument("--animations-only", action="store_true", help="Skip map and vegetation preparation")
    args = parser.parse_args()
    source = args.map.resolve()
    zombies = (args.zombies or ROOT / "assets/zombies/models").resolve()
    # Preserve the map-only shortcut for levels sharing an existing asset pack.
    bake = not args.no_zombies and (args.animations_only or args.zombies is not None or
                                    (args.vegetation != "none" and any(zombies.glob("*.glb"))))
    report = {}
    try:
        if bake and not args.animation_baker.is_file():
            parser.error("Build the encoder with cmake --build build --target prepare_zombie_animations")
        if not args.animations_only:
            if args.map_baker is not None and not args.map_baker.is_file():
                parser.error("Build the encoder with cmake --build build --target prepare_map")
            trees, forests = vegetation_paths(ROOT, source, args.vegetation)
            if (trees or forests) and not args.baker.is_file():
                parser.error("Build the encoder with cmake --build build --target prepare_vegetation")
            packed = prepare_map(source)
            report.update(map=str(packed), source_bytes=source.stat().st_size, compressed_bytes=packed.stat().st_size)
            if args.map_baker or MAP_BAKER.is_file():
                binary = prepare_binary_map(source, (args.map_baker or MAP_BAKER).resolve())
                report.update(prepared_map=str(binary), prepared_bytes=binary.stat().st_size)
            else:
                print("Skipping binary map. Build the prepare_map target to enable it.", file=sys.stderr)
            crops = source.parent / "osm/crops.json"
            report.update(prepare_vegetation(trees, forests, args.baker.resolve(),
                                             crop_layer=crops if args.vegetation != "none" and crops.exists() else None))
        if bake:
            assets = RuntimeAssets(zombies if zombies.is_dir() else zombies.parent)
            report.update(prepare_animations(assets, zombies, args.animation_baker.resolve()))
        print(json.dumps(report, indent=2))
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"Asset preparation failed: {error}\n")


if __name__ == "__main__":
    main()
