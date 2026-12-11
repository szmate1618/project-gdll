#!/usr/bin/env python3
"""Fit water, streambeds and concrete crossings to an existing published map."""

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

import requests

from src.config import coordinate_frame, load_config
from src.data import download_water
from src.map_osm import load_map_osm
from src.osm import parse_osm, parse_railways
from src.water_scene import prepare_water


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--map", type=Path, default=ROOT / "output/godollo.glb")
    parser.add_argument("--config", type=Path, default=ROOT / "config.json")
    parser.add_argument("--workspace", type=Path, default=ROOT, help="Map source cache root")
    parser.add_argument("--input", type=Path, help="Local Overpass water extract with geometry")
    parser.add_argument("--output", type=Path, help="Defaults to water.glb beside the town")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--offline", action="store_true")
    mode.add_argument("--refresh", action="store_true")
    args = parser.parse_args()
    config = load_config(args.config)
    config.update(offline=args.offline, refresh=args.refresh)
    town, _ = load_map_osm(args.map, args.workspace, layer="roads")
    frame = coordinate_frame(config)
    geo = (frame["transformer"], frame["origin"], frame["clip"])
    _, roads = parse_osm(town, *geo)
    rails = parse_railways(town, *geo)
    path = args.input
    if path:
        provenance = {
            "path": str(path),
            "source": "OpenStreetMap water extract",
            "attribution": "© OpenStreetMap contributors",
            "license": "ODbL 1.0",
        }
    else:
        cache = args.workspace / "data/raw/osm"
        cache.mkdir(parents=True, exist_ok=True)
        with requests.Session() as session:
            session.headers["User-Agent"] = "godollo-map-water/1.0"
            path, provenance = download_water(config, cache, session)
    stats = prepare_water(
        args.map, config, json.loads(path.read_bytes()), roads, rails, provenance, args.output
    )
    print(json.dumps(stats, indent=2))


if __name__ == "__main__":
    main()
