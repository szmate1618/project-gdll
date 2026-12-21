#!/usr/bin/env python3
"""Compress a published map and bake the vegetation selected by the client."""
import argparse
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from src.map_compression import prepare_map
from src.vegetation_preparation import BAKER, prepare_vegetation
from src.vegetation_selection import VEGETATION_PRESETS, vegetation_paths


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--map", type=Path, default=ROOT / "output/godollo.glb")
    parser.add_argument("--vegetation", choices=VEGETATION_PRESETS, default="osm-tuned2")
    parser.add_argument("--baker", type=Path, default=BAKER)
    args = parser.parse_args()
    source = args.map.resolve()
    try:
        trees, forests = vegetation_paths(ROOT, source, args.vegetation)
        if (trees or forests) and not args.baker.is_file():
            parser.error("Build the encoder with cmake --build build --target prepare_vegetation")
        packed = prepare_map(source)
        report = {"map": str(packed), "source_bytes": source.stat().st_size,
                  "compressed_bytes": packed.stat().st_size}
        report.update(prepare_vegetation(trees, forests, args.baker.resolve()))
        print(json.dumps(report, indent=2))
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"Asset preparation failed: {error}\n")


if __name__ == "__main__":
    main()
