"""Read the cached source snapshot recorded in a published map."""

import json
from pathlib import Path

from .tree_map import _document


def load_map_osm(map_path, root, *, layer="osm"):
    """Reuse the town's recorded OSM extract, including after moving a checkout."""
    with Path(map_path).open("rb") as stream:
        document, _ = _document(stream)
    sources = document["scenes"][document.get("scene", 0)].get("extras", {}).get("sources", {})
    source = sources.get(layer) or sources.get("osm")
    if not source:
        return {"elements": []}, {}  # Terrain-only map.
    recorded = Path(source["path"])
    cached = Path(root) / "data/raw/osm" / recorded.name
    path = cached if cached.is_file() else recorded
    payload = json.loads(path.read_text(encoding="utf-8"))
    timestamp = source.get("timestamp_osm_base")
    if timestamp and payload.get("osm3s", {}).get("timestamp_osm_base") != timestamp:
        raise ValueError("Cached OSM extract differs from the town's recorded OSM snapshot")
    return payload, source
