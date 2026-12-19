#!/usr/bin/env python3
"""Build the optional fields and mapped plant cover without changing the map."""
import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from src.crop_fields import COVER, CROPS, prepare_crops


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path, default=ROOT / "config.json")
    parser.add_argument("--map", type=Path, default=ROOT / "output/godollo.glb")
    parser.add_argument("--input", type=Path, default=ROOT / "assets/crops/farmland.geojson")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--cover", type=Path, default=ROOT / "assets/crops/cover.geojson")
    group.add_argument("--fields-only", action="store_true", help="Only prepare farmland")
    args = parser.parse_args()
    output = args.map.parent / "osm/crops.json"
    records = prepare_crops(args.config, args.map, args.input, output, None if args.fields_only else args.cover)
    print(f"{output} ({len(records)} OSM features)")
    for crop in CROPS + COVER:
        plots = [r for r in records if r["crop"] == crop]
        if not plots:
            continue
        detail = f"{sum(r['estimated'] for r in plots)} inferred" if crop in CROPS else "mapped"
        if crop == "scrub":
            detail = f"{sum(len(r['shrubs']) for r in plots)} shrubs"
        print(f"{crop}: {sum(r['area_m2'] for r in plots)/1e4:.2f} ha, "
              f"{len(plots)} features ({detail})")


if __name__ == "__main__":
    main()
