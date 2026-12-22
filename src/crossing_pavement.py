"""Fill missing pavement at crossing joints and on widened bridges."""

from collections import defaultdict

import numpy as np
import shapely
import trimesh
from shapely import STRtree
from shapely.geometry import MultiPoint, Point
from trimesh.visual.texture import TextureVisuals

from .roads import PATHS, PATH_BRIDGE_WIDTH_M, road_footprint, road_material, road_surface, road_width
from .terrain_surfaces import geometry_parts, surface_mesh

PAVEMENT_CLEARANCE = 0.008


def collect_ends(ends, line, width, finish, additions):
    xy = np.asarray(line.coords)
    steps = np.diff(xy, axis=0)
    steps = steps[np.any(steps != 0, axis=1)]
    if not len(steps):
        return
    for end, (dx, dy) in ((xy[0], steps[0]), (xy[-1], -steps[-1])):
        size = max((target for strip, target in additions if strip.distance(Point(end)) < .001), default=width)
        side = np.array([-dy, dx]) * (size / (2 * np.hypot(dx, dy)))
        # The original wider approach still determines the joint material.
        ends[tuple(end)].append((end - side, end + side, width, finish))


def _uncovered_parts(footprint, surfaces):
    neighbors = surfaces.query(footprint, predicate="intersects")
    exposed = footprint.difference(shapely.union_all(surfaces.geometries[neighbors]))
    for part in geometry_parts(exposed, "Polygon"):
        if part.area >= 1e-4:
            yield part


def _widen_segment(line, segment, width, target):
    """Keep the full width over the cut and taper into a narrower approach."""
    parts = [road_footprint(segment, target)]
    for end, sign in ((0, -1), (-1, 1)):
        base = np.array(segment.coords[end])
        distance = line.project(Point(base))
        room = distance if sign < 0 else line.length - distance
        if room < .1:
            continue
        tip = np.array(line.interpolate(distance + sign * min(room, 4.)).coords[0])
        delta = tip - base
        length = np.linalg.norm(delta)
        if length > .01:
            side = np.array([-delta[1], delta[0]]) / (2 * length)
            parts.append(MultiPoint([base - side * target, base + side * target,
                                      tip - side * width, tip + side * width]).convex_hull)
    return shapely.union_all(parts)


def bridge_pavement(decks, pavements, road_settings, published_width, clip):
    """Return each span's extensions and only the paving absent from the town."""
    spans = defaultdict(list)
    for rect, metadata in decks:
        for member in metadata["span_routes"]:
            spans[member].append((rect, metadata["road_width_m"]))
    extensions = {member: [] for member in spans}
    offset = float(road_settings.get("offset_m", 0.001))
    lane_width = road_settings.get("lane_width_m", 3.0)
    original, wider = [], defaultdict(list)
    for route, (width, _, _, top_offset), footprint in pavements:
        # A railway drawn at a different height cannot fill part of the path.
        if top_offset != offset - PAVEMENT_CLEARANCE:
            continue
        tags = route["tags"]
        for rect, target in spans.get(route["id"], ()):
            if target <= width:
                continue
            line = route["geometry"]
            span = line.intersection(rect) if tags.get("bridge", "no") == "no" else line
            for segment in geometry_parts(span, "LineString"):
                strip = _widen_segment(line, segment, width, target)
                extensions[route["id"]].append((strip, target))
                wider[road_surface(tags)].append(strip)
        if tags.get("highway") in PATHS and published_width != PATH_BRIDGE_WIDTH_M:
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
    return extensions, patches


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
