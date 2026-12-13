#!/usr/bin/env python3
"""Run the development demo with a local copy of Human+LowPoly1.fbx."""
from __future__ import annotations

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

from prepare import ROOT, prepare


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fbx", type=Path)
    parser.add_argument("options", nargs=argparse.REMAINDER, help="Options passed to player_locomotion_demo")
    args = parser.parse_args()
    try:
        with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="private-player-") as work:
            path, key = Path(work) / "player.gdr", Path(work) / "player.key"
            prepare(args.fbx, path, key)
            return subprocess.run([ROOT / "build/player_locomotion_demo", "--mannequin", path, key,
                                   *args.options], check=False).returncode
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    sys.exit(main())
