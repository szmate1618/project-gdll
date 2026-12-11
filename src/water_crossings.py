"""Rectangular concrete decks underneath mapped road, path and rail crossings."""

from collections import defaultdict

import numpy as np
import trimesh
from shapely import STRtree
from shapely.geometry import Point, Polygon
from shapely.ops import unary_union

from .osm import RAILWAY_TYPES
from .roads import ROAD_WIDTHS, parse_width, road_width
from .terrain_surfaces import geometry_parts, surface_mesh

PATHS = {"footway", "path", "pedestrian", "cycleway", "bridleway", "steps"}


def _direction(line, at):
    offset = line.project(at)
    a = line.interpolate(max(0.0, offset - 1.0))
    b = line.interpolate(min(line.length, offset + 1.0))
    vector = np.array([b.x - a.x, b.y - a.y])
    length = np.linalg.norm(vector)
    return vector / length if length > 0.001 else None


def _rectangle(bank, point, forward, width):
    origin = np.array(point.coords[0])
    across = np.array([-forward[1], forward[0]]) * (width / 2)
    w, s, e, n = bank.bounds
    along = forward * (np.hypot(e - w, n - s) + width + 2)
    corridor = Polygon(
        [origin - along - across, origin + along - across, origin + along + across, origin - along + across]
    )
    for part in geometry_parts(bank.intersection(corridor), "Polygon"):
        if part.distance(point) > 0.001:
            continue
        distances = (np.array(part.exterior.coords) - origin) @ forward
        start = origin + forward * (distances.min() - 1.0)
        end = origin + forward * (distances.max() + 1.0)
        return Polygon([start - across, end - across, end + across, start + across])
    return None


def crossing_decks(routes, waters, config, clip):
    banks = [w.wet.buffer(w.bank_run, quad_segs=3) for w in waters]
    tree = STRtree([w.wet if w.axis is None else w.axis for w in waters])
    result, known = [], set()
    for route in routes:
        tags, line = route["tags"], route["geometry"]
        highway = tags.get("highway")
        rail = tags.get("railway") in RAILWAY_TYPES
        if (
            (not rail and highway not in ROAD_WIDTHS)
            or tags.get("tunnel", "no") != "no"
            or tags.get("ford", "no") != "no"
        ):
            continue
        if rail:
            width = parse_width(tags.get("width")) or config.get("railways", {}).get("width_m", 4.0)
        else:
            width = road_width(tags, config.get("roads", {}).get("lane_width_m", 3.0))
        heavy = rail or highway not in PATHS
        thickness, extra = (0.60, 0.30) if heavy else (0.30, 0.15)
        settings = config.get("railways" if rail else "roads", {})
        top_offset = float(settings.get("offset_m", 0.001)) - 0.008
        for i in sorted(tree.query(line, predicate="intersects")):
            water = waters[i]
            if water.axis is None:
                # Require two shores. A ramp or fishing pier ending in water is not a bridge.
                segments = geometry_parts(line.intersection(water.wet), "LineString")
                points = [
                    g.interpolate(0.5, normalized=True)
                    for g in segments
                    if g.length > 0.1
                    and all(water.wet.boundary.distance(Point(p)) < 0.01 for p in (g.coords[0], g.coords[-1]))
                ]
            else:
                points = geometry_parts(line.intersection(water.axis), "Point")
            for point in points:
                direction = _direction(line, point)
                if direction is None:
                    continue
                if water.axis is not None:
                    stream = _direction(water.axis, point)
                    if stream is None or abs(direction[0] * stream[1] - direction[1] * stream[0]) < 0.08:
                        continue
                rect = _rectangle(banks[i], point, direction, width + 2 * extra)
                if rect is None:
                    continue
                key = (rect.normalize().wkb, thickness)
                if key in known:
                    continue
                known.add(key)
                footprint = rect.intersection(clip)
                if footprint.area > 0.01:
                    result.append(
                        (
                            footprint,
                            {
                                "route": route["id"],
                                "water": water.source,
                                "name": water.name,
                                "center": list(point.coords[0]),
                                "direction": direction.tolist(),
                                "road_width_m": width,
                                "thickness_m": thickness,
                                "side_extension_m": extra,
                                "top_offset_m": top_offset,
                            },
                        )
                    )
    return result


def _solid(top, thickness):
    # Keep the plan rectangular. Split at the road's existing terrain planes
    # to meet the road continuously, even where an embankment crests mid-span.
    top.merge_vertices(digits_vertex=6)
    faces, xyz = top.faces, top.vertices
    edges = np.vstack((faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]))
    _, first, counts = np.unique(np.sort(edges, axis=1), axis=0, return_index=True, return_counts=True)
    a, b = edges[first[counts == 1]].T
    k = len(xyz)
    sides = np.vstack((np.c_[b, a, a + k], np.c_[b, a + k, b + k]))
    return trimesh.Trimesh(
        vertices=np.vstack((xyz, xyz - [0, 0, thickness])),
        faces=np.vstack((faces, faces[:, ::-1] + k, sides)),
        process=False,
    )


def deck_meshes(decks, terrain):
    groups = defaultdict(list)
    for footprint, metadata in decks:
        groups[metadata["thickness_m"], metadata["top_offset_m"]].append(footprint)
    occupied = unary_union([])
    for (depth, offset), footprints in sorted(groups.items(), reverse=True):
        area = unary_union(footprints)
        for part in geometry_parts(area.difference(occupied), "Polygon"):
            top = surface_mesh(part, terrain, 8.0, offset)
            if top is not None:
                yield _solid(top, depth)
        occupied = occupied.union(area)
