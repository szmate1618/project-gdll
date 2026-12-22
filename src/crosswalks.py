"""Detect at-grade pedestrian crossings and paint them in local east/north metres."""

from collections import defaultdict
from dataclasses import dataclass

import numpy as np
from PIL import Image
from shapely import LineString, Polygon, STRtree, union_all
from shapely.geometry.base import BaseGeometry
import trimesh
from trimesh.visual.material import PBRMaterial
from trimesh.visual.texture import TextureVisuals

from .terrain import Terrain
from .terrain_surfaces import geometry_parts, surface_mesh, visible_footprints


@dataclass
class RoadPart:
    """An accepted centerline with its actual, map-clipped road surface."""

    osm_id: str
    tags: dict
    line: LineString
    width: float
    surface: BaseGeometry


def _allows_marking(part):
    tags = part.tags
    return (tags.get("bridge", "no") == "no" and tags.get("tunnel", "no") == "no"
            and tags.get("area") != "yes"
            and tags.get("crossing") not in {"no", "unmarked", "informal"}
            and tags.get("crossing:markings") != "no")


def _intersections(streets, walks):
    """Group shared junctions before fitting, including ways split at the crossing."""
    streets = [s for s in streets if _allows_marking(s)
               and s.tags["highway"] not in {"motorway", "motorway_link"}
               and s.tags.get("motor_vehicle") != "no"]
    index = STRtree([s.line for s in streets])
    sites = defaultdict(lambda: ({}, {}))
    for i, walk in enumerate(walks):
        if not _allows_marking(walk) or walk.tags.get("foot") == "no":
            continue
        layer = str(walk.tags.get("layer", 0))
        for j in sorted(index.query(walk.line, predicate="intersects")):
            street = streets[j]
            if str(street.tags.get("layer", 0)) != layer:
                continue
            for point in geometry_parts(walk.line.intersection(street.line), "Point"):
                roads_here, walks_here = sites[point, layer]
                roads_here[j] = street
                walks_here[i] = walk
    for (point, _), (roads_here, walks_here) in sites.items():
        yield point, list(roads_here.values()), list(walks_here.values())


def _ends(line, point, reach):
    station = line.project(point)
    return np.array([line.interpolate(max(0, station - reach)).coords[0],
                     line.interpolate(min(line.length, station + reach)).coords[0]])


def _footprint(point, streets, walks):
    """Skew the crossing with the walk, keeping individual bars parallel to traffic."""
    center = np.array(point.coords[0])
    street = max(streets, key=lambda s: s.width)
    a, b = _ends(street.line, point, 1.5)
    length = np.linalg.norm(b - a)
    if length < .01:
        return None
    along = (b - a) / length
    across = np.array([-along[1], along[0]])
    tagged = [w for w in walks if w.tags.get("footway") == "crossing"
              or w.tags.get("crossing") or w.tags.get("crossing:markings")]
    paths = tagged or walks
    approaches = np.vstack([_ends(w.line, point, street.width) for w in paths]) - center
    distances = approaches @ across
    if not tagged:
        # A sidewalk touching the centerline or turning back is not a crossing.
        # Allow some slack for estimated road widths and short mapped approaches.
        if distances.min() > -.4 * street.width or distances.max() < .4 * street.width:
            return None
        if street.tags.get("service") in {"driveway", "parking_aisle"}:
            return None
        # Also reject a side street ending at a through sidewalk.
        traffic = (np.vstack([_ends(s.line, point, 1.5) for s in streets]) - center) @ along
        if traffic.min() > -1 or traffic.max() < 1:
            return None
    direction = approaches[distances.argmax()] - approaches[distances.argmin()]
    span = direction @ across
    if span < .01 or span < .5 * np.linalg.norm(direction):
        return None  # Overlap or a glancing angle under 30 degrees.

    half_walk = along * (.5 * max(3., max(w.width for w in paths)))
    half_road = direction * (.5 * street.width / span)
    quad = Polygon([center + u * half_walk + v * half_road
                    for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
    # A split street can supply one half of the same marking from each way.
    footprint = quad.intersection(union_all([s.surface for s in streets]))
    return footprint, across, street.width


def _paint():
    # One centered white bar and transparent shoulders per repeat. A cutoff
    # above the mean alpha prevents distant mip levels becoming solid white.
    tile = Image.new("RGBA", (32, 1), (235, 234, 224, 0))
    tile.paste((235, 234, 224, 255), (8, 0, 24, 1))
    return PBRMaterial(name="road_crosswalk", baseColorTexture=tile, alphaMode="MASK",
                       alphaCutoff=.55, metallicFactor=0., roughnessFactor=.9, doubleSided=True)


def add_crosswalks(scene, streets, walks, elevation, spacing, road_offset, railway_beds=()):
    """Batch crosswalks into a single textured road overlay 1 mm above the paving."""
    markings = []
    for point, roads_here, walks_here in _intersections(streets, walks):
        result = _footprint(point, roads_here, walks_here)
        if result is not None:
            footprint, across, width = result
            markings.append((footprint, point, across, width, roads_here + walks_here))

    # The paint sits above the pavement, but never covers the tracks.
    meshes, uvs, sources = [], [], set()
    visible = visible_footprints([m[0] for m in markings], [m[3] for m in markings], reserved=railway_beds)
    for footprint, (_, point, across, width, parts) in zip(visible, markings):
        mesh = surface_mesh(footprint, elevation, spacing, road_offset + .001)
        if mesh is None:
            continue
        # Fit whole repeats (roughly 50 cm paint / 50 cm gap) between kerbs.
        transverse = (mesh.vertices[:, :2] - point.coords[0]) @ across
        u = (transverse / width + .5) * max(1, round(width))
        uvs.append(np.column_stack((u, np.full_like(u, .5))))
        meshes.append(mesh)
        sources.update(part.osm_id for part in parts)
    if not meshes:
        return 0, 0
    mesh = trimesh.util.concatenate(meshes)
    mesh.visual = TextureVisuals(uv=np.vstack(uvs), material=_paint())
    mesh.metadata.update(kind="road", surface="crosswalk", source="OpenStreetMap",
                         osm_ids=sorted(sources), terrain_conforming=isinstance(elevation, Terrain))
    scene.add_geometry(mesh, geom_name="roads_crosswalk", node_name="roads_crosswalk")
    return len(meshes), len(mesh.faces)
