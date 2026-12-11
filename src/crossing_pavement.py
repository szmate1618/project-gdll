"""Fill missing pavement at crossing joints and on widened mapped path bridges."""

from collections import defaultdict

import numpy as np
import shapely
import trimesh
from shapely import STRtree
from shapely.geometry import MultiPoint
from trimesh.visual.texture import TextureVisuals

from .roads import PATHS, PATH_BRIDGE_WIDTH_M, road_footprint, road_material, road_surface, road_width
from .terrain_surfaces import geometry_parts, surface_mesh

PAVEMENT_CLEARANCE = 0.008


def collect_ends(ends, line, width, finish):
    xy = np.asarray(line.coords)
    steps = np.diff(xy, axis=0)
    steps = steps[np.any(steps != 0, axis=1)]
    if not len(steps):
        return
    for end, (dx, dy) in ((xy[0], steps[0]), (xy[-1], -steps[-1])):
        side = np.array([-dy, dx]) * (width / (2 * np.hypot(dx, dy)))
        ends[tuple(end)].append((end - side, end + side, width, finish))


def _uncovered_parts(footprint, surfaces):
    neighbors = surfaces.query(footprint, predicate="intersects")
    exposed = footprint.difference(shapely.union_all(surfaces.geometries[neighbors]))
    for part in geometry_parts(exposed, "Polygon"):
        if part.area >= 1e-4:
            yield part


def widened_path_bridges(pavements, road_settings, published_width, clip):
    """Supply only pavement missing from a town built with the former defaults."""
    if published_width == PATH_BRIDGE_WIDTH_M:
        return []
    offset = float(road_settings.get("offset_m", 0.001))
    lane_width = road_settings.get("lane_width_m", 3.0)
    original, wider = [], defaultdict(list)
    for route, (width, _, _, top_offset), footprint in pavements:
        # A railway drawn at a different height cannot fill part of the path.
        if top_offset != offset - PAVEMENT_CLEARANCE:
            continue
        tags = route["tags"]
        if tags.get("highway") in PATHS:
            old_width = road_width(tags, lane_width, path_bridge_width_m=published_width)
            if old_width < width:
                wider[road_surface(tags)].append(footprint)
                footprint = road_footprint(route["geometry"], old_width)
        original.append(footprint)

    patches = []
    for surface, strips in sorted(wider.items()):
        target = shapely.union_all(strips).intersection(clip)
        # Exclude original roads and rails and any shared area already filled
        # by a widened way of another material.
        index = STRtree(original)
        patches.extend((part, surface, offset) for part in _uncovered_parts(target, index))
        original.append(target)
    return patches


def missing_joints(ends, pavement):
    # Two flat end caps meeting at an angle leave an uncovered wedge on the
    # outside of the bend. Subtract every existing surface, including branches.
    surfaces = STRtree(pavement)
    for incident in ends.values():
        if len(incident) < 2:
            continue
        hull = MultiPoint([p for left, right, _, _ in incident for p in (left, right)]).convex_hull
        if hull.area < 1e-4:
            continue
        finish = max(incident, key=lambda cap: cap[2])[3]
        for part in _uncovered_parts(hull, surfaces):
            yield part, finish


def add_crossing_pavement(scene, patches, terrain):
    groups = defaultdict(list)
    for part, surface, offset in patches:
        mesh = surface_mesh(part, terrain, 8.0, offset)
        if mesh is not None:
            groups[surface].append(mesh)
    count = 0
    for surface, meshes in sorted(groups.items()):
        mesh = trimesh.util.concatenate(meshes)
        mesh.visual = TextureVisuals(material=road_material(surface))
        mesh.metadata.update(kind="road", terrain_conforming=True)
        name = f"roads_{surface}"
        scene.add_geometry(mesh, geom_name=name, node_name=name)
        count += len(mesh.faces)
    return count
