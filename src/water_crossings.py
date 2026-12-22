"""Concrete backing for mapped road, path and rail surfaces across carved ground."""

from collections import defaultdict

import numpy as np
import shapely
import trimesh
from shapely import STRtree
from shapely.geometry import Point, Polygon
from shapely.ops import unary_union

from .crossing_pavement import PAVEMENT_CLEARANCE, bridge_pavement, collect_ends, missing_joints
from .osm import RAILWAY_TYPES
from .roads import PATHS, PATH_BRIDGE_WIDTH_M, ROAD_WIDTHS, parse_width, road_footprint, road_surface, road_width
from .terrain_surfaces import geometry_parts, surface_mesh


def route_dimensions(tags, config):
    highway = tags.get("highway")
    rail = tags.get("railway") in RAILWAY_TYPES
    if not rail and highway not in ROAD_WIDTHS:
        return None
    settings = config.get("railways" if rail else "roads", {})
    if rail:
        width = parse_width(tags.get("width")) or settings.get("width_m", 4.0)
    else:
        width = road_width(tags, settings.get("lane_width_m", 3.0))
    motor_access = tags.get("motorcar", tags.get("motor_vehicle", tags.get("vehicle")))
    heavy = rail or (highway not in PATHS and motor_access != "no")
    thickness, extra = (0.60, 0.30) if heavy else (0.30, 0.15)
    return width, thickness, extra, float(settings.get("offset_m", 0.001)) - PAVEMENT_CLEARANCE


def can_span(tags):
    return tags.get("tunnel", "no") == "no" and tags.get("ford", "no") == "no"


def _direction(line, at):
    offset = line.project(at)
    a = line.interpolate(max(0.0, offset - 1.0))
    b = line.interpolate(min(line.length, offset + 1.0))
    vector = np.array([b.x - a.x, b.y - a.y])
    length = np.linalg.norm(vector)
    return vector / length if length > 0.001 else None


def _span(route, width, rect, ends):
    """Follow both ends of a crossing through way splits to the first approaches."""
    members = {route["id"]}
    pending = [(route, 0), (route, -1)]
    while pending:
        current, end = pending.pop()
        line = current["geometry"]
        node = line.coords[end]
        # A long through road can meet a much wider road far from the stream.
        if current["tags"].get("bridge", "no") == "no" and not rect.covers(Point(node)):
            continue
        outgoing = _direction(line, Point(node))
        if outgoing is None:
            continue
        outgoing *= -1 if end == 0 else 1
        candidates = []
        for other, start, size in ends[node]:
            if other["id"] in members:
                continue
            incoming = _direction(other["geometry"], Point(node))
            if incoming is not None:
                alignment = outgoing @ incoming * (1 if start == 0 else -1)
                candidates.append((alignment, size, other, start))
        if not candidates:
            continue
        # A sole approach can meet the bridge at a right angle. Match its
        # width, but stop the slab before following it along the bank.
        alignment, size, other, start = max(candidates, key=lambda item: item[:2])
        if len(candidates) == 1 or alignment > .15:
            width = max(width, size)
        if alignment <= .15:
            continue
        members.add(other["id"])
        pending.append((other, -1 if start == 0 else 0))
    return width, sorted(members)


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
    ends = defaultdict(list)
    for route in routes:
        tags = route["tags"]
        if tags.get("highway") in ROAD_WIDTHS and can_span(tags):
            width = route_dimensions(tags, config)[0]
            for end in (0, -1):
                ends[route["geometry"].coords[end]].append((route, end, width))
    result, known = [], set()
    for route in routes:
        line = route["geometry"]
        dimensions = route_dimensions(route["tags"], config)
        if dimensions is None or not can_span(route["tags"]):
            continue
        route_width, thickness, extra, top_offset = dimensions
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
                rect = _rectangle(banks[i], point, direction, route_width + 2 * extra)
                if rect is None:
                    continue
                width, members = route_width, [route["id"]]
                if route["tags"].get("highway") in ROAD_WIDTHS:
                    width, members = _span(route, width, rect, ends)
                    if width > route_width:
                        rect = _rectangle(banks[i], point, direction, width + 2 * extra)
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
                                "span_routes": members,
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
    # Extrude vertically so deck and soffit follow the original road grade.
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


def crossing_footprints(decks, routes, terrain, patch, config, clip, *, published_path_bridge_width=PATH_BRIDGE_WIDTH_M):
    if not decks and published_path_bridge_width == PATH_BRIDGE_WIDTH_M:
        return {}, []
    pavements = []
    for route in routes:
        dimensions = route_dimensions(route["tags"], config)
        if dimensions is not None:
            pavements.append((route, dimensions, road_footprint(route["geometry"], dimensions[0])))
    extensions, patches = bridge_pavement(decks, pavements, config.get("roads", {}), published_path_bridge_width, clip)
    if not decks:
        return {}, patches
    # Follow the full disturbed footprint up to stable ground. A crossing way
    # often ends mid-bank, changes width, bends, or meets a separately mapped path.
    zones = [rect for rect, _ in decks]
    if patch is not None:
        xy = patch.vertices[:, :2]
        lowered = terrain(*xy.T) - patch.vertices[:, 2] > 0.001
        faces = patch.faces[np.any(lowered[patch.faces], axis=1)]
        if len(faces):
            cut = shapely.union_all(shapely.polygons(xy[faces]))
            # A trail can follow the bank all the way to the next bridge.
            # Only extend a deck around its own bends and approaches.
            approaches = unary_union(zones).buffer(8, join_style="bevel")
            zones.append(cut.buffer(1.0, join_style="bevel").intersection(approaches))
    zone = unary_union(zones).intersection(clip)
    nearby = STRtree(list(geometry_parts(zone, "Polygon")))
    groups = defaultdict(list)
    ends, pavement_surfaces = defaultdict(list), []
    for route, dimensions, pavement in pavements:
        width, thickness, extra, offset = dimensions
        if not len(nearby.query(pavement, predicate="dwithin", distance=extra)):
            continue
        pavement_surfaces.append(pavement)
        if route["id"] not in extensions:
            continue
        additions = extensions[route["id"]]
        for strip, _ in additions:
            pavement_surfaces.append(strip)
            groups[thickness, extra, offset].append(strip)
        if route["tags"].get("highway") in ROAD_WIDTHS:
            finish = road_surface(route["tags"]), thickness, extra, offset
            collect_ends(ends, route["geometry"], width, finish, additions)
        groups[thickness, extra, offset].append(pavement)

    joints = []
    for gap, (surface, thickness, extra, offset) in missing_joints(ends, pavement_surfaces):
        for part in geometry_parts(gap.intersection(zone), "Polygon"):
            joints.append((part, surface, offset + PAVEMENT_CLEARANCE))
            groups[thickness, extra, offset].append(part)

    # Offset the finished pavement edge once. Buffering each seam separately
    # would leave protruding corners on the outside of a turn.
    areas = {(depth, offset): unary_union(parts).buffer(extra, quad_segs=3).intersection(zone)
             for (depth, extra, offset), parts in groups.items()}
    centers = STRtree([Point(metadata["center"]) for _, metadata in decks])
    # Keep only strips connected to an actual crossing over the cut.
    spans = unary_union([part for part in geometry_parts(unary_union(list(areas.values())), "Polygon")
                         if len(centers.query(part, predicate="intersects"))])
    patches.extend((part, surface, offset) for part, surface, offset in joints if spans.covers(part.representative_point()))
    return {key: area.intersection(spans) for key, area in areas.items()}, patches


def deck_meshes(areas, terrain):
    occupied = unary_union([])
    for (depth, offset), area in sorted(areas.items(), reverse=True):
        for part in geometry_parts(area.difference(occupied), "Polygon"):
            top = surface_mesh(part, terrain, 8.0, offset)
            if top is not None:
                yield _solid(top, depth)
        occupied = occupied.union(area)
