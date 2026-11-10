"""Retain original OSM use and level evidence independently of generated geometry."""
from __future__ import annotations

import re
from .glb import read_glb, pack_glb


def building_use_metadata(tags):
    return {"version": 1, "type": str(tags.get("building", "")),
            "levels": str(tags.get("building:levels", ""))}


def prepare_building_use_patch(original, payload):
    """Patch only wall extras; retain all binary data, transforms and geometry.

    Join by OSM identity, including every clipped component of a feature.
    Missing sources fail instead of silently producing a partially typed town.
    """
    tags = {(element["type"], str(element["id"])): element.get("tags", {})
            for element in payload["elements"]}
    document, binary = read_glb(original)
    count = 0
    for mesh in document.get("meshes", []):
        match = re.fullmatch(r"building_(way|relation)_(\d+)_\d+_walls", mesh.get("name", ""))
        if not match:
            continue
        identity = match.group(1), match.group(2)
        if identity not in tags:
            raise ValueError(f"OSM source is missing {identity}")
        mesh.setdefault("extras", {})["osm_building"] = building_use_metadata(tags[identity])
        count += 1
    if not count:
        raise ValueError("No generated building walls found")
    return pack_glb(document, binary), {"buildings": count}
