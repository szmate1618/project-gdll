"""Opaque water sheets and their material coordinates in local east/north metres."""

import numpy as np
import shapely
import trimesh
from shapely import STRtree
from shapely.ops import unary_union
from trimesh.visual.texture import TextureVisuals

from .terrain_surfaces import geometry_parts, surface_cells, surface_mesh
from .water_features import BANK_GRADE


def _level_mesh(part, level):
    # Triangulate on the same float32 lattice that the GLB will store; thin
    # shoreline ears can otherwise invert when a long lake edge is rounded.
    part = shapely.transform(part, lambda coords: coords.astype(np.float32).astype(float))
    xy, faces = trimesh.creation.triangulate_polygon(part, engine="earcut")
    if not len(faces):
        return None
    mesh = trimesh.Trimesh(vertices=np.column_stack((xy, np.full(len(xy), level))), faces=faces, process=False)
    down = mesh.face_normals[:, 2] < 0
    mesh.faces[down] = mesh.faces[down, ::-1]
    return mesh


def _flow_paths(waters):
    axes = [water.axis for water in waters if water.axis is not None]
    if not axes:
        return {}
    # Keep one downstream coordinate across OSM way splits, including the
    # rounded caps where both ways cover the same cross-section.
    paths = shapely.get_parts(shapely.line_merge(shapely.multilinestrings(axes), directed=True))
    sources, merged = STRtree(paths).query(axes, predicate="covered_by")
    return {axes[i]: paths[j] for i, j in zip(sources, merged)}


def _current_frame(flow, xy, points, radius):
    station = shapely.line_locate_point(flow, points)
    # Sample both sides of the station to turn gradually across a bend. A
    # per-triangle UV gradient leaves visible creases along triangulation edges.
    reach = max(1.0, 2.0 * radius)
    before = shapely.get_coordinates(shapely.line_interpolate_point(flow, np.maximum(station - reach, 0.0)))
    after = shapely.get_coordinates(shapely.line_interpolate_point(flow, station + reach))
    tangent = after - before
    tangent /= np.maximum(np.linalg.norm(tangent, axis=1, keepdims=True), 1e-8)
    center = shapely.get_coordinates(shapely.line_interpolate_point(flow, station))
    station += np.sum((xy - center) * tangent, axis=1)
    # Opaque materials ignore vertex alpha. Store the heading in viewer X/Z
    # (east/south) there, keeping ordinary glTF viewers' RGB tint intact.
    heading = np.arctan2(-tangent[:, 1], tangent[:, 0]) / (2 * np.pi)
    return 1.0 + np.clip(station, 0.0, flow.length), np.rint(255 * np.mod(heading, 1.0)).astype(np.uint8)


def _bends(flow, radius):
    xy = np.asarray(flow.coords)
    segments = np.diff(xy, axis=0)
    lengths = np.linalg.norm(segments, axis=1)
    distinct = lengths > 0
    directions = segments[distinct] / lengths[distinct, None]
    joints = xy[1:][distinct][:-1]
    corners = joints[np.sum(directions[1:] * directions[:-1], axis=1) < .985]
    # Give curved phase coordinates interior samples at turns over ten degrees.
    # Straight reaches keep their terrain triangulation.
    reach = max(4.0, 3.0 * radius)
    x, y = corners.T
    return shapely.union_all(shapely.box(x - reach, y - reach, x + reach, y + reach))


def _shaded_surface(water, area, wet, flow, terrain):
    # Cut the sheet at the inner edge of the shallows. Large lake triangles
    # otherwise have only shoreline vertices, including around islands.
    width = min(4.0, water.depth / BANK_GRADE)
    if flow is not None:
        width = min(width, .65 * water.radius)
        bends = _bends(flow, water.radius)
    core = wet.buffer(-width, quad_segs=3)

    for zone in (area.difference(core), area.intersection(core)):
        for part in geometry_parts(zone, "Polygon"):
            if part.area < .001:
                continue
            if flow is None:
                mesh = _level_mesh(part, water.level)
            else:
                if part.intersects(bends):
                    curved = part.intersection(bends)
                    cells = surface_cells(curved, max(2.0, water.radius))
                    part = shapely.GeometryCollection([part.difference(bends), *cells])
                mesh = surface_mesh(part, terrain, 8.0, water.depth - water.incision)
            if mesh is None:
                continue
            xy = mesh.vertices[:, :2]
            points = shapely.points(xy)
            shallow = np.ones(len(points)) if core.is_empty else shapely.distance(points, core) / width
            along = np.zeros(len(points))
            colors = np.full((len(points), 4), 255, dtype=np.uint8)
            if flow is not None:
                # OSM waterway vertices are ordered downstream. Reserve zero
                # for still water and for older companions without UVs.
                along, heading = _current_frame(flow, xy, points, water.radius)
                colors[:, 3] = heading
            # Trimesh flips V on glTF export: the shader receives 1 at the
            # mapped bank and 0 in open water. Let the buried rim extrapolate
            # above 1 so the interpolation reaches full silt at the true bank.
            mesh.visual = TextureVisuals(uv=np.column_stack((along, 1.0 - shallow)))
            mesh.visual.vertex_attributes["color"] = colors
            yield mesh


def surface_meshes(waters, terrain, clip):
    # Extend the opaque sheet into the carved bank. At inlets let the lake
    # own the overlap, so every square metre is drawn only once.
    ordered = sorted(waters, key=lambda w: (w.axis is not None, -w.radius, w.source))
    flows = _flow_paths(ordered)
    margins = [w.wet.buffer(.65, join_style="mitre") for w in ordered]
    tree = STRtree(margins)
    for i, water in enumerate(ordered):
        area = margins[i].intersection(clip)
        neighbors = tree.query(area, predicate="intersects")
        overlaps = [margins[j] for j in neighbors if j < i]
        if overlaps:
            area = area.difference(unary_union(overlaps))
        if not area.is_empty:
            # A stream mouth or a boundary between mapped ways is not a bank.
            wet = unary_union([ordered[j].wet for j in neighbors]) if len(neighbors) > 1 else water.wet
            yield from _shaded_surface(water, area, wet, flows.get(water.axis, water.axis), terrain)
