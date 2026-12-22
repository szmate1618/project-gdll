"""Buffered OSM road surfaces, sampled in the scene's local metric frame.

All geometry in this module uses east/north/up coordinates. The exporter is
responsible for rotating the completed scene into glTF's Y-up coordinates.
"""

from __future__ import annotations

from collections import Counter, defaultdict
import logging
import math
import re
from typing import Callable

from shapely.geometry import box
import trimesh
from trimesh.visual.material import PBRMaterial
from trimesh.visual.texture import TextureVisuals

from .crosswalks import RoadPart, add_crosswalks
from .osm import RAILWAY_TYPES
from .terrain_surfaces import geometry_parts as _parts, surface_mesh as _surface_mesh, visible_footprints
from .terrain import Terrain


LOGGER = logging.getLogger(__name__)

PATHS = frozenset({"footway", "path", "pedestrian", "cycleway", "bridleway", "steps"})
PATH_BRIDGE_WIDTH_M = 5.5

ROAD_WIDTHS = {
    "motorway": 12.0,
    "motorway_link": 5.0,
    "trunk": 10.0,
    "trunk_link": 5.0,
    "primary": 8.0,
    "primary_link": 5.0,
    "secondary": 7.0,
    "secondary_link": 5.0,
    "tertiary": 6.0,
    "tertiary_link": 4.5,
    "residential": 5.5,
    "living_street": 4.0,
    "unclassified": 5.0,
    "service": 3.5,
    "track": 3.0,
    "pedestrian": 4.0,
    "footway": 1.8,
    "path": 1.5,
    "cycleway": 2.5,
    "bridleway": 2.0,
    "steps": 1.5,
}

SURFACE_COLORS = {
    "asphalt": [62, 65, 69, 255],
    "gravel": [145, 136, 117, 255],
    "dirt": [133, 108, 75, 255],
    "paving_stones": [160, 151, 136, 255],
}


def parse_width(value: object) -> float | None:
    """Read an OSM length in metres, including feet/inches when specified."""
    if value is None:
        return None
    raw = str(value).strip().lower().replace(",", ".")
    metric = re.fullmatch(r"(?:~\s*)?(\d+(?:\.\d+)?)\s*(?:m|metres?|meters?)?", raw)
    if metric:
        number = float(metric.group(1))
        return number if math.isfinite(number) and number > 0 else None
    imperial = re.fullmatch(
        r"(\d+(?:\.\d+)?)\s*(?:ft|feet|foot|')"
        r"(?:\s*(\d+(?:\.\d+)?)\s*(?:in|inches?|\"))?",
        raw,
    )
    if imperial:
        number = float(imperial.group(1)) * 0.3048
        number += float(imperial.group(2) or 0) * 0.0254
        return number if math.isfinite(number) and number > 0 else None
    return None


def road_width(
    tags: dict, lane_width_m: float = 3.0, *, path_bridge_width_m: float | None = PATH_BRIDGE_WIDTH_M
) -> float:
    """Prefer a mapped width or lane count, then the bridge or highway default.

    Older town meshes used the highway class default on bridges (`path_bridge_width_m=None`).
    """
    explicit = parse_width(tags.get("width"))
    if explicit is not None:
        return explicit
    try:
        lanes = float(str(tags.get("lanes", "")).split(";")[0])
    except (ValueError, TypeError):
        lanes = 0.0
    if math.isfinite(lanes) and lanes > 0:
        return lanes * lane_width_m
    highway = tags.get("highway")
    if path_bridge_width_m is not None and highway in PATHS:
        bridge = str(tags.get("bridge") or "").strip().lower()
        if bridge not in {"", "no", "false", "0"}:
            return path_bridge_width_m
    return ROAD_WIDTHS.get(highway, 4.0)


def road_footprint(line, width):
    # Flat ends meet the neighboring OSM way without round end-cap bumps.
    return line.buffer(width / 2, cap_style="flat", quad_segs=3)


def railway_width(tags, settings):
    return parse_width(tags.get("width")) or settings.get("width_m", 4.0)


def railway_parts(features, settings):
    """Use exactly the same track outlines for the ballast and the gaps in roads."""
    for index, feature in enumerate(features):
        tags = feature.get("tags", {})
        if tags.get("railway") not in RAILWAY_TYPES or feature.get("geometry") is None:
            continue
        for line in _parts(feature["geometry"], "LineString"):
            if line.length >= .01:
                yield index, line, road_footprint(line, railway_width(tags, settings))


def motor_road(tags):
    access = tags.get("motorcar", tags.get("motor_vehicle", tags.get("vehicle")))
    return tags.get("highway") not in PATHS and access != "no"


def road_category(tags: dict) -> str:
    """Group OSM highway values into readable scene statistics."""
    highway = tags.get("highway", "unclassified")
    if highway in {"motorway", "motorway_link", "trunk", "trunk_link", "primary", "primary_link"}:
        return "major"
    if highway in {"secondary", "secondary_link", "tertiary", "tertiary_link"}:
        return "secondary"
    if highway in {"residential", "living_street", "unclassified"}:
        return "residential"
    if highway == "service":
        return "service"
    if highway == "track":
        return "track"
    return "footway"


def road_surface(tags: dict) -> str:
    """Resolve the four reusable road material categories from OSM tags."""
    surface = str(tags.get("surface", "")).lower().split(";")[0].strip()
    if surface in {"gravel", "fine_gravel", "pebblestone", "compacted", "rock"}:
        return "gravel"
    if surface in {"dirt", "earth", "ground", "mud", "grass", "grass_paver", "sand", "unpaved", "woodchips"}:
        return "dirt"
    if surface in {"paving_stones", "sett", "cobblestone", "cobblestone:flattened", "unhewn_cobblestone", "bricks"}:
        return "paving_stones"
    if surface in {"asphalt", "paved", "concrete", "concrete:plates", "concrete:lanes", "chipseal", "metal", "wood"}:
        return "asphalt"
    if tags.get("highway") in {"track", "path", "bridleway"}:
        return "dirt"
    if tags.get("highway") in {"pedestrian", "steps"}:
        return "paving_stones"
    return "asphalt"


def road_material(surface):
    return PBRMaterial(name=f"road_{surface}", baseColorFactor=SURFACE_COLORS[surface],
                       metallicFactor=0.0, roughnessFactor=0.95, doubleSided=True)


def add_roads(scene: trimesh.Scene, features: list, elevation: Callable, config: dict, *, railways=()) -> dict:
    """Add roads from local-XY LineString/MultiLineString features to a scene.

    ``elevation(x, y)`` must return local Z for NumPy coordinate arrays (or a
    broadcastable scalar). Prefer the terrain mesh's piecewise-linear sampler
    so the roads align with the exported terrain, including resampled slopes.
    Configuration lives under ``roads``; optional top-level ``_clip_polygon``
    or ``_clip_bounds`` constrains the buffered edges to the terrain footprint.
    """
    settings = config.get("roads", {})
    spacing = float(settings.get("sample_spacing_m", 10.0))
    offset = float(settings.get("offset_m", 0.001))
    lane_width = float(settings.get("lane_width_m", 3.0))
    if not math.isfinite(spacing) or spacing <= 0:
        raise ValueError("roads.sample_spacing_m must be a positive finite number")
    if not math.isfinite(offset) or not math.isfinite(lane_width) or lane_width <= 0:
        raise ValueError("roads.offset_m must be finite and lane_width_m must be positive")
    clipping = config.get("_clip_polygon")
    if clipping is None and config.get("_clip_bounds") is not None:
        clipping = box(*config["_clip_bounds"])
    parts = []
    accepted = set()
    for index, feature in enumerate(features):
        tags = feature.get("tags", {})
        geometry = feature.get("geometry")
        if geometry is None or tags.get("highway") not in ROAD_WIDTHS:
            continue
        width = road_width(tags, lane_width)
        for line in _parts(geometry, "LineString"):
            if line.length < .01:
                continue
            buffered = road_footprint(line, width)
            if clipping is not None:
                buffered = buffered.intersection(clipping)
            if buffered.area > 1e-10:
                parts.append(RoadPart(str(feature.get("id", index)), tags, line, width, buffered))
                accepted.add(index)

    # Clip before grouping by material. A gravel street takes precedence
    # over an asphalt footpath, even when the path is wider.
    beds = [bed for _, _, bed in railway_parts(railways, config.get("railways", {}))]
    priorities = [(motor_road(p.tags), p.width, p.osm_id) for p in parts]
    visible = visible_footprints([p.surface for p in parts], priorities, reserved=beds)
    groups = defaultdict(list)
    categories = Counter()
    materials = Counter()
    source_ids = defaultdict(list)
    streets, walks = [], []
    for part, surface in zip(parts, visible):
        tags = part.tags
        highway = tags["highway"]
        category = road_category(tags)
        material = road_surface(tags)
        categories[category] += 1
        materials[material] += 1
        # A completely covered crossing way still identifies a zebra crossing.
        if (category in {"major", "secondary", "residential", "service"}
                and material in {"asphalt", "paving_stones"} and motor_road(tags)):
            streets.append(part)
        elif (highway in {"footway", "pedestrian", "path"}
              or (highway == "cycleway" and tags.get("footway") == "crossing")):
            walks.append(part)
        mesh = _surface_mesh(surface, elevation, spacing, offset)
        if mesh is not None:
            groups[material].append(mesh)
            source_ids[material].append(part.osm_id)

    triangle_count = 0
    for material_name, meshes in sorted(groups.items()):
        mesh = trimesh.util.concatenate(meshes)
        mesh.visual = TextureVisuals(material=road_material(material_name))
        mesh.metadata.update({
            "kind": "road",
            "surface": material_name,
            "source": "OpenStreetMap",
            "osm_ids": source_ids[material_name],
            "terrain_conforming": isinstance(elevation, Terrain),
        })
        scene.add_geometry(mesh, geom_name=f"roads_{material_name}", node_name=f"roads_{material_name}")
        triangle_count += len(mesh.faces)
    crossings, paint_triangles = add_crosswalks(scene, streets, walks, elevation, spacing, offset, beds)
    LOGGER.info("Created %d road segments and %d crosswalks", len(parts), crossings)
    return {
        "road_segments": len(parts),
        "road_meshes": len(groups) + int(bool(crossings)),
        "road_triangles": triangle_count + paint_triangles,
        "crosswalks": crossings,
        "road_materials": dict(materials),
        "road_categories": dict(categories),
        "roads_skipped": len(features) - len(accepted),
        "lane_width_m": lane_width,
        "path_bridge_width_m": PATH_BRIDGE_WIDTH_M,
        "offset_m": offset,
    }
