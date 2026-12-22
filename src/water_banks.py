"""Fit the dry side of a carved bank to the edge of the published pavement."""

import numpy as np
import shapely
import trimesh
from trimesh.visual.texture import TextureVisuals

from .roads import road_footprint
from .terrain_surfaces import geometry_parts
from .water_crossings import can_span, route_dimensions

# Give even a path overlapping the mapped water a short, steep bank. Splitting
# the mesh at both edges keeps this independent of the terrain grid alignment.
MIN_RUN = .15


def _split_banks(triangles, ramps):
    """Insert both ramp edges into the original planes, including angled paths."""
    cells = shapely.polygons(triangles[:, :, :2])
    i, j = shapely.STRtree(ramps).query(cells, predicate="intersects")
    if not len(i):
        return triangles
    ids, first, counts = np.unique(i, return_index=True, return_counts=True)
    ramps = np.asarray(ramps)
    masks = ramps[j[first]]
    for k in np.flatnonzero(counts > 1):
        masks[k] = shapely.union_all(ramps[j[i == ids[k]]])
    parts = np.concatenate((shapely.intersection(cells[ids], masks), shapely.difference(cells[ids], masks)))
    pieces, parents = shapely.get_parts(shapely.constrained_delaunay_triangles(parts), return_index=True)
    xy = shapely.get_coordinates(pieces).reshape(-1, 4, 2)[:, :3]
    original = triangles[ids[parents % len(ids)]]
    a, b, c = original.transpose(1, 0, 2)
    normal = np.cross(b - a, c - a)
    slope = -normal[:, :2] / normal[:, 2:]
    z = a[:, None, 2] + np.sum((xy - a[:, None, :2]) * slope[:, None, :], axis=2)
    return np.concatenate((np.delete(triangles, ids, axis=0), np.dstack((xy, z))))


def _bank_heights(vertices, ground, waters, paths):
    """Compress only the bank between a channel and a nearby pavement edge."""
    points = shapely.points(vertices[:, :2])
    roads = shapely.STRtree(paths)
    (ids, path), run = roads.query_nearest(points, max_distance=max(w.bank_run for w in waters),
                                           all_matches=False, return_distance=True)
    if not len(ids):
        return
    sources = shapely.STRtree([w.axis if w.axis is not None else w.wet for w in waters])
    nearest = sources.nearest(points[ids])
    rays = shapely.shortest_line(points[ids], sources.geometries[nearest])
    shore = np.maximum(0, shapely.length(rays) - np.array([w.radius for w in waters])[nearest])
    cut = ground[ids] - vertices[ids, 2]
    # The wet edge retains the original bed. Between there and the path,
    # distribute the rise over the horizontal distance actually available.
    depth = np.array([w.incision for w in waters])[nearest]
    lake_level = np.array([w.level for w in waters])[nearest]
    drop = np.where(depth > 0, depth, ground[ids] - lake_level + .16)
    limit = np.maximum(drop, cut) * run / np.maximum(MIN_RUN, run + shore)
    center = shapely.get_point(rays, -1)
    edge = shapely.get_point(shapely.shortest_line(points[ids], roads.geometries[path]), -1)
    toward_stream = shapely.get_coordinates(center) - vertices[ids, :2]
    toward_road = shapely.get_coordinates(edge) - vertices[ids, :2]
    limit[np.sum(toward_stream * toward_road, axis=1) > 0] = np.inf
    # A cut must also stop on the far side of the path. Otherwise a narrow
    # trail through a broad bank would be left sitting on a freestanding ridge.
    blocked, barrier = roads.query(rays, predicate="intersects")
    # Where a road overlaps the centre of a small drain, keep the exposed
    # portion wet right up to its edge.
    beyond = ~shapely.covers(roads.geometries[barrier], center[blocked])
    limit[blocked[beyond]] = 0
    limit[run < .001] = 0
    vertices[ids, 2] = np.fmax(vertices[ids, 2], ground[ids] - limit)


def fit_banks(patch, terrain, waters, routes, config, supports, paving):
    """Retain the base terrain under roads and rails except on real slabs."""
    if patch is None:
        return None
    pavement = [part for part, _, _ in paving]
    for route in routes:
        size = route_dimensions(route["tags"], config)
        if size and can_span(route["tags"]):
            pavement.append(road_footprint(route["geometry"], size[0]))
    triangles = patch.triangles
    changed = terrain(*patch.vertices[:, :2].T) - patch.vertices[:, 2] > .00001
    active = np.any(changed[patch.faces], axis=1)
    cells = shapely.polygons(triangles[active, :, :2])
    tree = shapely.STRtree(pavement)
    affected = np.unique(tree.query(cells, predicate="intersects")[1])
    if not len(affected):
        return patch
    dry = shapely.union_all(tree.geometries[affected]).difference(shapely.union_all(list(supports.values())))
    paths = list(geometry_parts(dry, "Polygon"))
    if not paths:
        return patch
    ramps = dry.buffer(MIN_RUN, quad_segs=3).difference(dry)
    split = _split_banks(triangles[active], list(geometry_parts(ramps, "Polygon")))
    xyz = np.concatenate((triangles[~active], split)).astype(np.float32).astype(float)
    # Remove zero-area slivers on the exported float32 lattice and keep all
    # terrain triangles facing up for both rendering and collision.
    area = np.cross(xyz[:, 1] - xyz[:, 0], xyz[:, 2] - xyz[:, 0])[:, 2]
    xyz[area < 0] = xyz[area < 0, ::-1]
    vertices, remap = np.unique(xyz[area != 0].reshape(-1, 3), axis=0, return_inverse=True)
    _bank_heights(vertices, terrain(*vertices[:, :2].T), waters, paths)
    w, s, e, n = terrain.bounds
    uv = (vertices[:, :2] - [w, s]) / [e - w, n - s]
    return trimesh.Trimesh(vertices=vertices, faces=remap.reshape(-1, 3), process=False, visual=TextureVisuals(uv=uv))
