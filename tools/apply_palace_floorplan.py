#!/usr/bin/env python3
"""Apply the authored Gödöllő palace interior and facade to a published map."""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from src.config import load_config
from src.palace_scene_update import update_palace


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--map", type=Path, default=Path("output/godollo.glb"))
    parser.add_argument("--config", type=Path, default=Path("config.json"))
    parser.add_argument("--companion", type=Path, action="append", default=[],
                        help="Also update a matching layer such as an external forest JSON")
    args = parser.parse_args()
    print(json.dumps(update_palace(args.map, load_config(args.config), args.companion), indent=2))


if __name__ == "__main__":
    main()
