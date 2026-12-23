#!/usr/bin/env python3
"""Embed original OSM building types/levels without regenerating town geometry."""
import argparse
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from src.building_use_update import update_building_use
from src.config import load_config


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--map', type=Path, default=ROOT / 'output/godollo.glb')
    parser.add_argument('--config', type=Path, default=ROOT / 'config.json')
    parser.add_argument('--osm', type=Path, help='Cached source; defaults to the map report source')
    parser.add_argument('--companion', type=Path, action='append', default=[],
                        help='Also update a matching layer such as an external forest JSON')
    args = parser.parse_args()
    osm = args.osm
    if osm is None:
        report = json.loads(args.map.with_name('report.json').read_text())
        osm = Path(report['sources']['osm']['path'])
        if not osm.is_absolute():
            osm = ROOT / osm
    print(json.dumps(update_building_use(args.map, load_config(args.config), osm, args.companion), indent=2))


if __name__ == '__main__':
    main()
