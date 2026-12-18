#!/usr/bin/env python3
"""Build the optional farmland layer without changing the map."""
import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from src.crop_fields import CROPS, prepare_crops


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path, default=ROOT / "config.json")
    parser.add_argument("--map", type=Path, default=ROOT / "output/godollo.glb")
    parser.add_argument("--input", type=Path, default=ROOT / "assets/crops/farmland.geojson")
    args = parser.parse_args()
    output = args.map.parent / "osm/crops.json"
    records = prepare_crops(args.config, args.map, args.input, output)
    print(f"{output} ({len(records)} OSM fields)")
    for crop in CROPS:
        plots = [r for r in records if r["crop"] == crop]
        print(f"{crop}: {sum(r['area_m2'] for r in plots)/1e4:.2f} ha, "
              f"{len(plots)} fields ({sum(r['estimated'] for r in plots)} inferred)")


if __name__ == "__main__":
    main()
