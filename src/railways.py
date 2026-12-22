"""Terrain-following OSM railway beds in local east/north/up metres."""

from __future__ import annotations

from collections import Counter
import logging
import math
from typing import Callable

import numpy as np
from shapely.geometry import box
import trimesh
from trimesh.visual.texture import TextureVisuals

from .roads import railway_parts
from .railway_texture import track_material, track_phases, track_uv
from .terrain_surfaces import surface_mesh, visible_footprints
from .terrain import Terrain


LOG = logging.getLogger(__name__)


def add_railways(scene: trimesh.Scene, features: list, elevation: Callable, config: dict, *, trim_overlaps=True) -> dict:
    """Add buffered railway centerlines with a shared metric track texture.

    Each OSM way represents a mapped track; ``tracks`` and ``passenger_lines``
    tags do not multiply its width. A usable OSM ``width`` overrides the default
    ``railways.width_m``. Track beds follow the rendered terrain sampler, with
    the configured clearance in metres; bridge and tunnel structures are not
    inferred from path tags. Top-level ``_clip_polygon`` or ``_clip_bounds``
    constrains buffered edges to the terrain footprint.
    """
    settings = config.get("railways", {})
    width = float(settings.get("width_m", 4.0))
    spacing = float(settings.get("sample_spacing_m", 8.0))
    offset = float(settings.get("offset_m", 0.001))
    if not math.isfinite(width) or width <= 0:
        raise ValueError("railways.width_m must be a positive finite number")
    if not math.isfinite(spacing) or spacing <= 0:
        raise ValueError("railways.sample_spacing_m must be a positive finite number")
    if not math.isfinite(offset) or offset < 0:
        raise ValueError("railways.offset_m must be a nonnegative finite number")
    clipping = config.get("_clip_polygon")
    if clipping is None and config.get("_clip_bounds") is not None:
        clipping = box(*config["_clip_bounds"])

    meshes = []
    source_ids = []
    categories = Counter()
    accepted = set()
    parts = list(railway_parts(features, settings))
    phases = track_phases([line for _, line, _ in parts])
    beds = [bed for _, _, bed in parts]
    if trim_overlaps:
        # Keep the longer track continuous through a turnout. Each surviving
        # piece retains the UVs and sleeper phase of its original centreline.
        priorities = [(line.length, str(features[i].get("id", i))) for i, line, _ in parts]
        beds = visible_footprints(beds, priorities)
    for (index, line, _), phase, buffered in zip(parts, phases, beds):
        if clipping is not None:
            buffered = buffered.intersection(clipping)
        mesh = surface_mesh(buffered, elevation, spacing, offset)
        if mesh is None:
            continue
        mesh.visual = TextureVisuals(uv=track_uv(mesh.vertices, line, phase))
        meshes.append(mesh)
        source_ids.append(str(features[index].get("id", index)))
        categories[features[index]["tags"]["railway"]] += 1
        accepted.add(index)

    triangle_count = 0
    if meshes:
        mesh = trimesh.util.concatenate(meshes)
        uv = np.vstack([part.visual.uv for part in meshes])
        mesh.visual = TextureVisuals(uv=uv, material=track_material())
        mesh.metadata.update({
            "kind": "railway",
            "trim_overlaps": trim_overlaps,
            "source": "OpenStreetMap",
            "osm_ids": source_ids,
            "railway_categories": dict(categories),
            "terrain_conforming": isinstance(elevation, Terrain),
        })
        scene.add_geometry(mesh, geom_name="railways_ballast", node_name="railways_ballast")
        triangle_count = len(mesh.faces)
    LOG.info("Created %d railway segments in %d ballast meshes", len(meshes), int(bool(meshes)))
    return {
        "railway_segments": len(meshes),
        **({"width_m": width, "offset_m": offset} if meshes else {}),
        "railway_meshes": int(bool(meshes)),
        "railway_triangles": triangle_count,
        "railway_categories": dict(categories),
        "railways_skipped": len(features) - len(accepted),
    }
