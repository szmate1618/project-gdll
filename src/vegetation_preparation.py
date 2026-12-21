"""Bake shared tree and forest sources once, outside the running game."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from .map_publication import publish_files
from .vegetation_selection import forest_sources

ROOT = Path(__file__).resolve().parents[1]
BAKER = ROOT / "build" / ("prepare_vegetation.exe" if os.name == "nt" else "prepare_vegetation")
if os.name == "nt" and not BAKER.is_file():
    BAKER = BAKER.parent / "Release" / BAKER.name


def prepared_directory(path):
    return path.with_name(path.name + ".vegetation")


def prepare_vegetation(tree_manifest, forest_config, baker=BAKER, *, exclusions_only=False):
    sources = {}
    if tree_manifest:
        document = json.loads(tree_manifest.read_text(encoding="utf-8"))
        for key, record in document["assets"].items():
            path = (tree_manifest.parent / record["path"]).resolve()
            with path.open("rb") as stream:
                if hashlib.file_digest(stream, "sha256").hexdigest() != record["sha256"]:
                    raise ValueError(f"Stale tree source: {path}")
            sources[path] = "pine" if key == "pine" else "tree"
    if forest_config:
        settings = json.loads(forest_config.read_text(encoding="utf-8")).get("runtime", {})
        for path, kind in forest_sources(forest_config, settings, lambda parent, value: (parent / value).resolve()):
            # A tree survey can supply a polygon-only exclusion file without
            # installing the optional forest rendering assets.
            if not exclusions_only or path.is_file():
                sources.setdefault(path, kind)
    total = 0
    for source, kind in sources.items():
        dest = prepared_directory(source)
        with tempfile.TemporaryDirectory(prefix=".vegetation-", dir=source.parent) as tmp:
            stage = Path(tmp) / "prepared"
            try:
                subprocess.run([baker, kind, source, stage], check=True, stdout=sys.stderr)
            except subprocess.CalledProcessError as error:
                raise ValueError(f"Failed to prepare vegetation from {source}") from error
            dest.mkdir(exist_ok=True)
            files = sorted(stage.glob("*.ktx2"))
            total += sum(path.stat().st_size for path in files)
            # Publish the manifest last. Hash mismatches fall back to source.
            publish_files({dest / f.name: f for f in [*files, stage / "manifest.json"]})
    return {"sources": len(sources), "ktx2_bytes": total}
