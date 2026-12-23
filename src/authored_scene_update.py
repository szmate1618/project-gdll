"""Transactional publication of a single authored building and its companions."""
import hashlib
import json
from pathlib import Path
import tempfile

import numpy as np

from .forest_comparison import file_sha256
from .map_companions import encode_json, publish_map_update, stage_map_update
from .navmesh_preparation import prepare_navmesh
from .tree_map import load_tree_map
from .verify import inspect_glb


def update_authored_building(map_path: Path, config: dict, companions, prepare_patch, name, *, report_key=None):
    """Validate and back up the map, navigation and matching placement companions.

    Trees, poles, vehicles and guardrails can retain their positions because the
    terrain and every other building stay unchanged. Refresh only companions
    proven to match the exact original map; navigation is rebaked separately.
    """
    map_path = Path(map_path).resolve()
    terrain, _, _ = load_tree_map(map_path, config)
    original = map_path.read_bytes()
    old_hash = hashlib.sha256(original).hexdigest()
    patched, stats = prepare_patch(original, terrain, config)
    new_hash = hashlib.sha256(patched).hexdigest()
    report_path = map_path.with_name("report.json")
    report_bytes = report_path.read_bytes() if report_path.exists() else None
    report = json.loads(report_bytes) if report_bytes else {}
    with tempfile.TemporaryDirectory(prefix=f".{name}-", dir=map_path.parent) as directory:
        staging = Path(directory)
        pending = staging / map_path.name
        pending.write_bytes(patched)
        stats["verification"] = inspect_glb(pending)
        after, _, _ = load_tree_map(pending, config)
        if not (np.array_equal(terrain.heights, after.heights) and np.array_equal(terrain.x_axis, after.x_axis)
                and np.array_equal(terrain.y_axis, after.y_axis) and terrain.datum == after.datum):
            raise ValueError("Authored building update changed the published terrain")
        originals, changes = stage_map_update(map_path, pending, old_hash, new_hash, companions)
        originals[report_path] = hashlib.sha256(report_bytes).hexdigest() if report_bytes is not None else None
        for suffix in (".navmesh", ".navigation.json", ".navmesh.json"):
            destination = map_path.with_suffix(suffix)
            originals[destination] = file_sha256(destination) if destination.exists() else None
            changes[destination] = pending.with_suffix(suffix)
        report["navigation"] = prepare_navmesh(pending, pending.with_suffix(".navmesh"))
        key = report_key or name + "_interior"
        report.update({key: stats, "update": key, "verification": stats["verification"]})
        changes[report_path] = staging / report_path.name
        changes[report_path].write_bytes(encode_json(report))
        backup = map_path.parent / (name + "-backups") / old_hash
        publish_map_update(map_path, originals, changes, backup)
    return {"map_sha256": new_hash, "backup": str(backup), **stats}
