#!/usr/bin/env python3
"""Recreate the Swift lamp layer from the original, unmerged vehicle."""
import argparse
import hashlib
import json
from pathlib import Path
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from src.glb import read_glb
from src.swift_lamps import LAMP_LAYER, SWIFT, bake_lamp_layer
from src.vehicle_lod import chassis_model
from tools.download_vehicle_models import atomic
from tools.prepare_vehicle_models import image_bytes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=LAMP_LAYER)
    args = parser.parse_args()
    root = ROOT / 'assets/vehicles'
    preparation = json.loads((root / 'preparation.json').read_text())
    settings = json.loads((root / 'lod-settings.json').read_text())
    row = next(item for item in preparation['variants'] if item['slug'] == SWIFT)
    source = (root / row['original_glb']).read_bytes()
    if hashlib.sha256(source).hexdigest() != row['original_sha256']:
        raise ValueError('Stale Swift original, run tools/prepare_vehicle_models.py')
    with (ROOT / 'vehicles/suzuki_swift_2024.toml').open('rb') as stream:
        length = tomllib.load(stream)['dimensions']['length_m']
    doc, binary = chassis_model(*read_glb(source), settings['yaw_degrees'][SWIFT], length, settings['bottom_m'])
    atomic(args.output, image_bytes(bake_lamp_layer(doc, binary)))
    print(args.output)


if __name__ == '__main__':
    main()
