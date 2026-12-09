#!/usr/bin/env python3
"""Bake optional night lighting beside the pole manifest using only cached map data."""

import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from src.streetlight_placements import prepare_streetlights


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path, default=ROOT / "config.json")
    parser.add_argument("--map", type=Path, default=ROOT / "output/godollo.glb")
    parser.add_argument("--poles", type=Path, help="Defaults to poles.instances.json beside the map")
    args = parser.parse_args()
    try:
        path, counts = prepare_streetlights(args.map, args.poles or args.map.with_name("poles.instances.json"),
                                            args.config)
    except (OSError, KeyError, ValueError) as error:
        parser.error(str(error))
    print(f"Saved {path}  {counts}")


if __name__ == "__main__":
    main()
