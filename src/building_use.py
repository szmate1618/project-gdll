"""Retain original OSM use and level evidence independently of generated geometry."""
from __future__ import annotations

import re
from .glb import read_glb, pack_glb


def building_use_metadata(tags):
    activity_keys = ("shop", "amenity", "healthcare", "industrial", "craft", "office", "service",
                     "man_made", "building:use", "building:usage", "parking", "landuse", "name", "operator",
                     "disused:shop", "disused:amenity", "abandoned:shop", "disused:building", "abandoned:building")
    return {"version": 2, "type": str(tags.get("building", "")),
            "levels": str(tags.get("building:levels", "")),
            "activity_tags": {key: str(tags[key]) for key in activity_keys if key in tags}}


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
