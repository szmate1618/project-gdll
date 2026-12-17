#!/usr/bin/env python3
"""Export standalone filtered PNGs from the five small photographic car textures."""
import argparse
from pathlib import Path
import sys

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from src.vehicle_texture import PHOTO_TEXTURES, filter_photo_texture
from tools.download_vehicle_models import atomic
from tools.prepare_vehicle_models import image_bytes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vehicle', choices=PHOTO_TEXTURES, help='Filter only this vehicle')
    parser.add_argument('--strength', type=float, default=1.0,
                        help='Blend from plain bicubic enlargement (0) to muted colors (1)')
    parser.add_argument('--output', type=Path, default=ROOT / 'build/vehicle-textures',
                        help='Directory for the PNGs')
    args = parser.parse_args()
    if not 0 <= args.strength <= 1:
        parser.error('--strength must be between 0 and 1')
    for slug, filename in PHOTO_TEXTURES.items():
        if args.vehicle and args.vehicle != slug:
            continue
        source = ROOT / 'assets/vehicles/source' / slug / 'textures' / filename
        if not source.is_file():
            parser.error(f'Missing original vehicle texture {source}')
        with Image.open(source) as image:
            filtered = filter_photo_texture(image, args.strength, slug=slug)
        destination = args.output / f'{slug}.png'
        atomic(destination, image_bytes(filtered))
        print(destination)


if __name__ == '__main__':
    main()
