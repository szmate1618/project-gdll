"""Preserve runtime layers across map changes that leave their placement geometry intact."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import shutil

from .forest_comparison import file_sha256
from .glb import pack_glb, read_glb
from .map_compression import compressed_path
from .map_publication import publish_files
from .prepared_map import prepared_path
from .road_scene_update import _refresh_map_hash


def encode_json(document):
    return (json.dumps(document, indent=2, ensure_ascii=False, allow_nan=False) + "\n").encode()


def _layers(map_path, companions, old_hash, new_hash):
    directory = map_path.parent
    # Process the two referenced layers before their dependents. Only runtime
    # paths are discovered here, never historical backups or calibration inputs.
    names = ("poles.instances.json", "water.glb", "streetlights.instances.json", "osm/crops.json",
             "guardrails.glb", "abandoned_cars.instances.json", "trees.instances.json",
             "osm/trees.instances.json", "osm/forest_patches.json",
             "forest_patches.json", "forest_patches_astra.json")
    paths = [directory / name for name in names if (directory / name).exists()]
    reserved = {map_path, directory / "report.json", compressed_path(map_path), prepared_path(map_path),
                map_path.with_suffix(".navmesh"), map_path.with_suffix(".navigation.json"),
                map_path.with_suffix(".navmesh.json")}
    extra = [Path(path).resolve() for path in companions]
    if len(set(extra)) != len(extra):
        raise ValueError("Duplicate placement companion")
    poles, water = directory / "poles.instances.json", directory / "water.glb"
    dependencies = {}
    for path in dict.fromkeys(paths + extra):
        if path in reserved:
            raise ValueError(f"Not a placement companion: {path}")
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
            # Some layers repeat the fingerprint in their source metadata.
            _refresh_map_hash(document, old_hash, new_hash)
            if path == directory / "osm/crops.json" and ("water_sha256" in document or
                    (document.get("version") == 2 and water in dependencies)):
                _refresh_dependency(document, "water_sha256", dependencies.get(water), path)

        updated = data
        if new_hash != old_hash:
            updated = pack_glb(document, binary) if binary is not None else encode_json(document)
        if path in (poles, water):
            dependencies[path] = digest, hashlib.sha256(updated).hexdigest()
        yield path, digest, updated


def _refresh_dependency(document, key, hashes, path):
    if not hashes or document.get(key) != hashes[0]:
        raise ValueError(f"Companion has a stale or missing {key}: {path}")
    document[key] = hashes[1]


def validate_companions(map_path, companions, fingerprint):
    """Check a no-op update without rewriting or reformatting the original files."""
    for _ in _layers(map_path, companions, fingerprint, fingerprint):
        pass


def stage_map_update(map_path, staged_map, old_hash, new_hash, companions):
    """Stage runtime layers separately from the map, navigation and report."""
    layers = staged_map.parent / "layers"
    layers.mkdir()
    originals = {map_path: old_hash}
    pending = {map_path: staged_map}
    for path, digest, data in _layers(map_path, companions, old_hash, new_hash):
        originals[path] = digest
        candidate = layers / f"{len(pending)}{path.suffix}"
        candidate.write_bytes(data)
        pending[path] = candidate
    return originals, pending


def publish_map_update(map_path, originals, pending, backup):
    """Keep long-term originals in addition to the publisher's temporary rollback copies."""
    directory = map_path.parent
    for path in (compressed_path(map_path), prepared_path(map_path)):
        originals[path] = file_sha256(path) if path.exists() else None
    # Stage new backups with the update. A failed attempt can then be retried
    # even if a companion changed while the map itself stayed the same.
    archives = {}
    for path, digest in originals.items():
        if digest is None:
            continue
        relative = (path.relative_to(directory) if path.is_relative_to(directory)
                    else Path("external") / hashlib.sha256(str(path).encode()).hexdigest() / path.name)
        saved = backup / relative
        if saved.exists():
            if file_sha256(saved) != digest:
                raise ValueError(f"An existing backup differs: {saved}")
            continue
        saved.parent.mkdir(parents=True, exist_ok=True)
        candidate = pending[map_path].parent / f"backup-{len(archives)}"
        shutil.copy2(path, candidate)
        if file_sha256(candidate) != digest:
            raise ValueError(f"File changed during backup: {path}")
        archives[saved] = candidate

    def check_inputs():
        if any(saved.exists() for saved in archives):
            raise ValueError("A backup appeared during preparation")
        for path, digest in originals.items():
            if (file_sha256(path) if path.exists() else None) != digest:
                raise ValueError(f"Map or companion changed during preparation: {path}")

    publish_files({**pending, **archives}, map_path=map_path, check_inputs=check_inputs)
