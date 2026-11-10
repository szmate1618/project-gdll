"""Add source-use metadata to a published map with validated companion updates."""
import hashlib
import json
from pathlib import Path

from .authored_scene_update import update_authored_building
from .building_use import prepare_building_use_patch
from .glb import read_glb
from .road_scene_update import _refresh_map_hash


def update_building_use(map_path, config, osm_path, companions=()):
    payload = json.loads(Path(osm_path).read_text())
    original = Path(map_path).read_bytes()
    patched, stats = prepare_building_use_patch(original, payload)
    if patched == original:
        fingerprint = hashlib.sha256(original).hexdigest()
        for companion in companions:
            path = Path(companion)
            content = path.read_bytes()
            document = read_glb(content)[0] if path.suffix == '.glb' else json.loads(content)
            if not _refresh_map_hash(document, fingerprint, fingerprint):
                raise ValueError(f"No map fingerprint in companion: {path}")
        return {"changed": False, "map_sha256": fingerprint, **stats}

    def prepare(candidate, terrain, options):
        if candidate != original:
            raise ValueError("Map changed during source-use preparation")
        return patched, stats

    # Reuse the building publisher's terrain/geometry checks, navigation bake,
    # fingerprint guards, backup and rollback. Geometry itself is unchanged.
    return update_authored_building(map_path, config, companions, prepare,
                                   'building-use', report_key='osm_building_use')
