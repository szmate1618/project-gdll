"""Carve traversable banks into only the affected published terrain triangles.

Work in east/north/up metres. A bounded fine triangulation supplies a grade
envelope from the underwater bed. Keep only the subdivisions needed to match
that envelope, sharing edge split decisions between neighbouring triangles.
"""

import math

import numpy as np
import shapely
import trimesh
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import dijkstra
from trimesh.visual.texture import TextureVisuals

from .tree_map import _accessor, _document, _terrain_primitive
from .water_features import BANK_GRADE


def published_terrain(map_path):
    with map_path.open("rb") as stream:
        doc, binary = _document(stream)
        scene = doc["scenes"][doc.get("scene", 0)]
        prim = _terrain_primitive(doc, scene)
        xyz = _accessor(stream, doc, binary, prim["attributes"]["POSITION"], positions=True)
        faces = _accessor(stream, doc, binary, prim["indices"]).reshape(-1, 3)
    return xyz, faces, scene["extras"]


def _edges(a, b):
    lo, hi = np.minimum(a, b).astype(np.int64), np.maximum(a, b).astype(np.int64)
    return (lo << 32) | hi


def _subdivide(vertices, roots, levels):
    # Each parent is ordered with its longest edge between slots 0 and 2.
    xyz = vertices[roots]
    longest = np.argmax(np.sum((xyz - np.roll(xyz, -1, axis=1)) ** 2, axis=2), axis=1)
    faces = np.take_along_axis(roots, (longest[:, None] + [1, 2, 0]) % 3, axis=1)
    history = []
    for _ in range(levels):
        codes, pairs = np.unique(_edges(faces[:, 0], faces[:, 2]), return_inverse=True)
        middle = len(vertices) + pairs.astype(np.int32)
        vertices = np.vstack((vertices, (vertices[codes >> 32] + vertices[codes & 0xFFFFFFFF]) * 0.5))
        history.append((faces, middle, pairs.astype(np.int32), len(codes)))
        a, b, c = faces.T
        faces = np.stack((b, middle, a, c, middle, b), axis=1).reshape(-1, 3)
    return vertices, faces, history


def _envelope(xy, edges, cost, indices, height):
    # A virtual source folds all bed elevations into one shortest-path pass.
    # Every edge from a lowered point may rise by at most BANK_GRADE * length.
    source = len(xy)
    offset = float(height.min()) - 1
    rows = np.concatenate((edges >> 32, np.full(len(indices), source)))
    cols = np.concatenate((edges & 0xFFFFFFFF, indices))
    graph = coo_matrix((np.r_[cost, height - offset], (rows, cols)), shape=(source + 1, source + 1)).tocsr()
    return dijkstra(graph, directed=False, indices=source)[:source] + offset


def _grade(vertices, faces, waters, terrain, spacing):
    xy = vertices[:, :2]
    ground = vertices[:, 2]
    seeds = np.full(len(xy), np.inf)
    narrow = np.zeros(len(xy), dtype=bool)
    for water in waters:
        halo = water.wet.buffer(max(water.bank_run, spacing * 1.5), quad_segs=3)
        w, s, e, n = halo.bounds
        subset = np.flatnonzero((xy[:, 0] >= w) & (xy[:, 0] <= e) & (xy[:, 1] >= s) & (xy[:, 1] <= n))
        selected = subset[shapely.contains_xy(halo, xy[subset, 0], xy[subset, 1])]
        if len(selected):
            bed = water.bed_seeds(shapely.points(xy[selected]), ground[selected])
            seeds[selected] = np.minimum(seeds[selected], bed)
            if water.axis is not None and water.radius < spacing * 1.1:
                narrow[selected] = True
    source = np.flatnonzero(seeds < ground)
    if not len(source):
        return ground.copy(), narrow
    codes = np.concatenate([_edges(faces[:, i], faces[:, (i + 1) % 3]) for i in range(3)])
    edges, counts = np.unique(codes, return_counts=True)
    del codes
    length = np.linalg.norm(xy[edges >> 32] - xy[edges & 0xFFFFFFFF], axis=1)
    cost = BANK_GRADE * length
    carved = np.minimum(ground, _envelope(xy, edges, cost, source, seeds[source]))
    boundary_edges = edges[counts == 1]
    boundary = np.unique(np.r_[boundary_edges >> 32, boundary_edges & 0xFFFFFFFF])
    w, s, e, n = terrain.bounds
    bx, by = xy[boundary].T
    # Allow a channel to continue through the edge of the published map.
    fixed = boundary[(bx > w + 0.001) & (bx < e - 0.001) & (by > s + 0.001) & (by < n - 0.001)]
    if len(fixed) and np.any(carved[fixed] < ground[fixed] - 0.00001):
        rim = -_envelope(xy, edges, cost, fixed, -ground[fixed])
        carved = np.minimum(ground, np.maximum(carved, rim))
        carved[fixed] = ground[fixed]
    return carved, narrow


def _slopes(xyz):
    normal = np.cross(xyz[:, 1] - xyz[:, 0], xyz[:, 2] - xyz[:, 0])
    return np.linalg.norm(normal[:, :2], axis=1) / np.maximum(np.abs(normal[:, 2]), 1.0e-12)


def _simplify(vertices, graded, finest, history, narrow):
    changed = vertices[:, 2] - graded > 0.0001
    carved = vertices.copy()
    carved[:, 2] = graded
    active = np.any(changed[finest], axis=1)
    child_splits = np.zeros(len(finest), dtype=bool)
    splits = []
    for level, (faces, mids, pair, count) in enumerate(reversed(history)):
        active = active.reshape(-1, 2).any(axis=1)
        error = np.abs(graded[mids] - (graded[faces[:, 0]] + graded[faces[:, 2]]) * 0.5)
        # Reserve sub-metre facets for channels narrower than the normal bank
        # grid. They keep thin ditches continuously wet between ground samples.
        use_detail = narrow[mids] if level < 2 else True
        refine = child_splits.reshape(-1, 2).any(axis=1) | ((error > 0.055) & use_detail)
        refine |= active & (_slopes(carved[faces]) > math.tan(math.radians(39)))
        shared = np.zeros(count, dtype=bool)
        np.logical_or.at(shared, pair, refine)
        child_splits = shared[pair]
        splits.append(child_splits)
    removed = np.flatnonzero(active)
    leaves = []
    for (faces, _, _, _), split in zip(history, reversed(splits)):
        leaves.append(faces[active & ~split])
        active = np.repeat(active & split, 2)
    leaves.append(finest[active])
    triangles = np.concatenate(leaves)
    used, remap = np.unique(triangles, return_inverse=True)
    return removed, carved[used], remap.reshape(-1, 3)


def carve_terrain(terrain, xyz, faces, waters):
    if not waters:
        return [], None
    shapes = shapely.polygons(xyz[faces, :2])
    tree = shapely.STRtree(shapes)
    collars = [w.wet.buffer(w.bank_run + max(terrain.dx, terrain.dy), quad_segs=3) for w in waters]
    affected = np.unique(tree.query(collars, predicate="intersects")[1])
    del tree, shapes
    if not len(affected):
        return [], None
    # The published GLB may contain duplicate edge vertices after basement cuts.
    vertices, remap = np.unique(xyz[faces[affected]].reshape(-1, 3), axis=0, return_inverse=True)
    half_steps = max(0, math.ceil(math.log2(max(terrain.dx, terrain.dy) / 1.25)))
    vertices, fine, history = _subdivide(
        vertices.astype(float), remap.reshape(-1, 3).astype(np.int32), 2 * half_steps
    )
    spacing = max(terrain.dx, terrain.dy) / (2**half_steps)
    graded, narrow = _grade(vertices, fine, waters, terrain, spacing)
    removed, vertices, triangles = _simplify(vertices, graded, fine, history, narrow)
    if not len(removed):
        return [], None
    w, s, e, n = terrain.bounds
    uv = (vertices[:, :2] - [w, s]) / [e - w, n - s]
    patch = trimesh.Trimesh(vertices=vertices, faces=triangles, process=False, visual=TextureVisuals(uv=uv))
    return affected[removed].tolist(), patch
