"""Publish a geometry-preserving railway material change and its runtime layers."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import shutil

from .forest_comparison import file_sha256
from .glb import pack_glb, read_glb
from .map_compression import compressed_path
from .map_publication import publish_files
from .navmesh_preparation import prepare_navmesh
from .prepared_map import prepared_path
from .railway_texture import GAUGE_M, TIE_SPACING_M
from .road_scene_update import _refresh_map_hash


def _encode(document):
    return (json.dumps(document, indent=2, ensure_ascii=False, allow_nan=False) + "\n").encode()


def _layers(directory, companions, old_hash, new_hash):
    # Process the two referenced layers before their dependents. Only runtime
    # paths are discovered here, never historical backups or calibration inputs.
    names = ("poles.instances.json", "water.glb", "streetlights.instances.json", "osm/crops.json",
             "guardrails.glb", "abandoned_cars.instances.json", "trees.instances.json",
             "osm/trees.instances.json", "osm/forest_patches.json",
             "forest_patches.json", "forest_patches_astra.json")
    paths = [directory / name for name in names if (directory / name).exists()]
    paths.extend(Path(path).resolve() for path in companions)
    poles, water = directory / "poles.instances.json", directory / "water.glb"
    dependencies = {}
    for path in dict.fromkeys(paths):
        data = path.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        binary = None
        if path.suffix == ".glb":
            document, binary = read_glb(data)
            reference = document["scenes"][document.get("scene", 0)].get("extras", {})
        else:
            document = json.loads(data)
            reference = document.get("map", document.get("source", document))

        if path == directory / "streetlights.instances.json":
            _refresh_dependency(document, "poles_sha256", dependencies.get(poles), path)
        else:
            if path.name == "trees.instances.json" and document.get("map", {}).get("map_sha256") != old_hash:
                raise ValueError("Tree manifest does not match the current map")
            if not isinstance(reference, dict) or "map_sha256" not in reference:
                raise ValueError(f"No map fingerprint in companion: {path}")
            _refresh_map_hash(reference, old_hash, new_hash)
            if path == directory / "osm/crops.json" and ("water_sha256" in document or
                    (document.get("version") == 2 and water in dependencies)):
                _refresh_dependency(document, "water_sha256", dependencies.get(water), path)

        updated = pack_glb(document, binary) if binary is not None else _encode(document)
        if path in (poles, water):
            dependencies[path] = digest, hashlib.sha256(updated).hexdigest()
        yield path, digest, updated


def _refresh_dependency(document, key, hashes, path):
    if not hashes or document.get(key) != hashes[0]:
        raise ValueError(f"Companion has a stale or missing {key}: {path}")
    document[key] = hashes[1]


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


def _back_up(directory, backup, originals):
    # Keep distinct backups for the two tree layers and external forests,
    # even when their basenames coincide.
    for path, digest in originals.items():
        relative = (path.relative_to(directory) if path.is_relative_to(directory)
                    else Path("external") / hashlib.sha256(str(path).encode()).hexdigest() / path.name)
        saved = backup / relative
        saved.parent.mkdir(parents=True, exist_ok=True)
        if not saved.exists():
            shutil.copy2(path, saved)
        if file_sha256(saved) != digest:
            raise ValueError(f"An existing backup differs: {saved}")
    if any(file_sha256(path) != digest for path, digest in originals.items()):
        raise ValueError("Map or companion changed during preparation; retry after that work completes")


def publish_railway_texture(map_path, staged_map, old_hash, new_hash, verification, companions):
    """Update the verified map and every installed runtime dependency in one transaction."""
    directory = map_path.parent
    staging = staged_map.parent
    layers = staging / "layers"
    layers.mkdir()
    backup = directory / "railway-texture-backups" / old_hash
    originals = {map_path: old_hash}
    pending = {map_path: staged_map}
    report = directory / "report.json"
    packed, binary = compressed_path(map_path), prepared_path(map_path)
    for path, digest, data in _layers(directory, companions, old_hash, new_hash):
        if path in (map_path, report, packed, binary):
            raise ValueError(f"Not a placement companion: {path}")
        originals[path] = digest
        candidate = layers / f"{len(pending)}{path.suffix}"
        candidate.write_bytes(data)
        pending[path] = candidate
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
        pending[report].write_bytes(_encode(document))
    for path in (packed, binary):
        if path.exists():
            originals[path] = file_sha256(path)
    _back_up(directory, backup, originals)
    publish_files(pending, map_path=map_path)
    return backup, directory / "trees.instances.json" in pending
