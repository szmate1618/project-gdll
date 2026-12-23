"""Publish a geometry-preserving railway material change and its runtime layers."""
from __future__ import annotations

import hashlib
import json

from .forest_comparison import file_sha256
from .map_companions import encode_json, publish_map_update, stage_map_update
from .navmesh_preparation import prepare_navmesh
from .railway_texture import GAUGE_M, TIE_SPACING_M


def _navigation(map_path, staged_map, old_hash, originals, pending):
    mesh = map_path.with_suffix(".navmesh")
    replay = map_path.with_suffix(".navigation.json")
    sidecar = map_path.with_suffix(".navmesh.json")
    if not (replay.exists() or sidecar.exists()):
        return None  # Older standalone navigation has no map references.
    for path in (mesh, replay, sidecar):
        originals[path] = file_sha256(path)
    metadata = json.loads(sidecar.read_bytes())
    with mesh.open("rb") as stream:
        header = stream.read(128)
    if (metadata["map_sha256"] != old_hash or json.loads(replay.read_bytes())["map_sha256"] != old_hash
            or metadata["source_sha256"] != originals[replay] or metadata["output_sha256"] != originals[mesh]
            or header[96:].hex() != originals[replay]):
        raise ValueError("Navigation has stale map, replay or mesh fingerprints")
    # The binary header embeds the replay hash, which changes with the GLB.
    result = prepare_navmesh(staged_map, staged_map.with_suffix(".navmesh"))
    for path in (mesh, replay, sidecar):
        pending[path] = staged_map.parent / path.name
    return result


def publish_railway_texture(map_path, staged_map, old_hash, new_hash, verification, companions):
    """Update the verified map and every installed runtime dependency in one transaction."""
    directory = map_path.parent
    staging = staged_map.parent
    backup = directory / "railway-texture-backups" / old_hash
    originals, pending = stage_map_update(map_path, staged_map, old_hash, new_hash, companions)
    report = directory / "report.json"
    navigation = _navigation(map_path, staged_map, old_hash, originals, pending)
    if report.exists():
        data = report.read_bytes()
        originals[report] = hashlib.sha256(data).hexdigest()
        document = json.loads(data)
        document["verification"] = verification
        document.setdefault("railways", {})["track_texture"] = {"gauge_m": GAUGE_M, "tie_spacing_m": TIE_SPACING_M}
        if navigation:
            document["navigation"] = navigation
        pending[report] = staging / report.name
        pending[report].write_bytes(encode_json(document))
    publish_map_update(map_path, originals, pending, backup)
    return backup, directory / "trees.instances.json" in pending
