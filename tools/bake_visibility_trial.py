"""Bake the shop portal graph and two from-region visibility sets for the camera benchmark."""
import argparse
from collections import defaultdict
from itertools import product
import json
from pathlib import Path
from time import perf_counter

import numpy as np
import shapely
from shapely.geometry import Polygon, box


# Each connected opaque sheet is eroded by its measured plane error divided
# by the smallest incidence cosine accepted by the runtime.
plane_tolerance = .045
minimum_cosine = .10


def components(triangles):
    """Exact shared world-space edges keep deformed, disconnected sheets separate."""
    parent = list(range(len(triangles)))

    def root(i):
        while i != parent[i]:
            parent[i] = i = parent[parent[i]]
        return i

    edges = {}
    for i, tri in enumerate(triangles):
        points = list(map(tuple, tri))
        for a, b in zip(points, points[1:] + points[:1]):
            previous = edges.setdefault(tuple(sorted((a, b))), i)
            parent[root(i)] = root(previous)
    groups = defaultdict(list)
    for i, tri in enumerate(triangles):
        groups[root(i)].append(tri)
    return groups.values()


def opaque_area(triangles, axes, axis, level):
    patches = []
    for group in components(triangles):
        # Odd coverage guarantees a hit even if the projection of this
        # continuous patch develops a fold. Erode its actual boundary.
        error = max(np.max(np.abs(t[:, axis]-level)) for t in group)
        inset = error/minimum_cosine + .006
        faces = [Polygon(t[:, axes]) for t in group]
        planar = faces[0]
        for face in faces[1:]:
            planar = planar.symmetric_difference(face)
        if not planar.is_empty:
            patches.append(planar.buffer(-inset, join_style="mitre"))
    return shapely.union_all(patches)


def portal_grid(data):
    world = np.array(data["indoor"])
    footprint = np.array(data["footprint"])
    edges = np.roll(footprint, -1, axis=0) - footprint
    side = edges[np.argmax(np.linalg.norm(edges, axis=1))]
    # Fit one common frame to the actual shell orientation. The room footprint
    # is a slightly different quadrilateral. Each sheet's measured deviation
    # from its grid face controls its own conservative aperture padding.
    side /= np.linalg.norm(side)
    u = np.array([side[0], 0, side[1]])
    v = np.array([-side[1], 0, side[0]])
    origin = np.array([footprint[0, 0], 0, footprint[0, 1]])
    local = (world - origin) @ np.array([u, [0, 1, 0], v]).T
    cuts, solids = [], []
    for axis in range(3):
        # Only actual coplanar triangles can close an interface. Oblique
        # geometry and all unknown or moving surfaces leave an open portal.
        flat = local[np.ptp(local[:, :, axis], axis=1) < plane_tolerance]
        groups = []
        for t in sorted(flat, key=lambda t: np.mean(t[:, axis])):
            at = float(np.mean(t[:, axis]))
            if not groups or at-groups[-1][0] > plane_tolerance:
                groups.append((at, []))
            groups[-1][1].append(t)
        lines, shapes = [], []
        axes = [k for k in range(3) if k != axis]
        for level, group in groups:
            accepted = [t for t in group if np.max(np.abs(t[:, axis]-level)) < plane_tolerance
                        and Polygon(t[:, axes]).area > 1.e-8]
            shape = opaque_area(accepted, axes, axis, level)
            if not shape.is_empty and shape.area > .04:
                lines.append(level)
                shapes.append(shape)
        # Outer escape faces remain fully open where material ends.
        low, high = local[:, :, axis].min(), local[:, :, axis].max()
        if not lines or lines[0] > low + .08:
            lines.insert(0, low-.01)
            shapes.insert(0, Polygon())
        if lines[-1] < high-.08:
            lines.append(high+.01)
            shapes.append(Polygon())
        cuts.append(lines)
        solids.append(shapes)

    dims = tuple(len(lines)-1 for lines in cuts)
    count = int(np.prod(dims))
    if count > 2048:
        raise ValueError(f"Unexpected prototype grid size {dims}")
    faces = []
    for axis in range(3):
        a, b = (k for k in range(3) if k != axis)
        for level, plane in enumerate(cuts[axis]):
            for i, j in product(range(dims[a]), range(dims[b])):
                def vertex(x, y):
                    p = [0.] * 3
                    p[axis], p[a], p[b] = plane, x, y
                    return p

                x0, x1 = cuts[a][i:i+2]
                y0, y1 = cuts[b][j:j+2]
                domain = box(x0, y0, x1, y1)
                free = domain.difference(solids[axis][level])
                openings = []
                for t in shapely.get_parts(shapely.constrained_delaunay_triangles(free)):
                    openings.append([vertex(x, y) for x, y in list(t.exterior.coords)[:3]])
                links = []
                for step in (0, 1):
                    c = [0] * 3
                    c[a], c[b], c[axis] = i, j, level-step
                    if not 0 <= c[axis] < dims[axis]:
                        continue
                    n = c.copy()
                    n[axis] += 1 if step else -1
                    dst = int(np.ravel_multi_index(n, dims)) if 0 <= n[axis] < dims[axis] else count
                    links.append([int(np.ravel_multi_index(c, dims)), axis*2+step, dst])
                faces.append(dict(links=links, corners=[vertex(x,y) for x,y in
                                 ((x0,y0),(x1,y0),(x1,y1),(x0,y1))], open=openings))
    return dict(origin=origin.tolist(), u=u.tolist(), v=v.tolist(), cuts=cuts, faces=faces)


def blocker_patches(triangles):
    # A pair can certify a larger target than either triangle separately.
    # Merge only shared diagonals of convex, coplanar source triangles.
    edges = defaultdict(list)
    patches = list(triangles)
    for i, tri in enumerate(triangles):
        for k in range(3):
            a, b = tuple(tri[k]), tuple(tri[(k+1) % 3])
            edges[tuple(sorted((a, b)))].append((i,k))
    for matches in edges.values():
        if len(matches) != 2:
            continue
        (i,k),(j,l) = matches
        t, s = triangles[i], triangles[j]
        q = np.array([t[(k+1)%3], t[(k+2)%3], t[k], s[(l+2)%3]])
        normal = np.cross(q[1]-q[0], q[2]-q[0])
        length = np.linalg.norm(normal)
        if length < .01 or abs((q[3]-q[0]) @ normal) > length*1.e-6:
            continue
        edges4 = np.roll(q,-1,axis=0)-q
        if np.min(np.cross(edges4,np.roll(edges4,-1,axis=0)) @ normal) > 0:
            patches.append(q)
    return patches


def street_set(entry, bounds, item_count):
    low, high = np.asarray(entry["region"],dtype=float)
    eyes = np.array(list(product(*zip(low, high))))
    centers, radii = bounds.mean(axis=1), (bounds[:,1]-bounds[:,0])*.5
    ranked = []
    for poly in blocker_patches(np.asarray(entry["triangles"],dtype=float)):
        sep = np.maximum(0., np.maximum(low - poly.max(axis=0), poly.min(axis=0) - high))
        if np.linalg.norm(sep) < 2:
            continue
        normal = np.cross(poly[1]-poly[0], poly[2]-poly[0])
        size = np.linalg.norm(normal)
        if size < .1:
            continue
        normal /= size
        distance = (eyes-poly[0]) @ normal
        if distance.max() < -.05:
            normal = -normal
        elif distance.min() < .05:
            continue
        area = sum(np.linalg.norm(np.cross(poly[i]-poly[0],poly[i+1]-poly[0]))*.5
                   for i in range(1, len(poly)-1))
        ranked.append((area/(1+sep@sep),poly,normal))
    ranked.sort(key=lambda item: -item[0])
    hidden = np.zeros(len(bounds), dtype=bool)
    for _,poly,normal in ranked[:96]:
        # Orient normals so that the solid shadow is positive on every plane.
        planes = [(-normal, poly[0])]
        for eye in eyes:
            for a,b in zip(poly, np.roll(poly,-1,axis=0)):
                n = np.cross(a-eye,b-eye)
                n /= np.linalg.norm(n)
                if (poly.mean(axis=0)-eye) @ n < 0:
                    n = -n
                planes.append((n,eye))
        candidates = np.flatnonzero(~hidden)
        for n, origin in planes:
            # Minimum signed distance of the complete batch, with a 5 cm
            # inward guard. The same real patch must work for all eight eyes.
            distance = (centers[candidates]-origin) @ n - radii[candidates] @ np.abs(n)
            candidates = candidates[distance > .05]
            if not len(candidates):
                break
        hidden[candidates] = True
    return dict(region=entry["region"], hidden=np.flatnonzero(hidden[:item_count]).tolist(),
                sources=np.flatnonzero(hidden[item_count:]).tolist(),
                tested_blockers=min(96,len(ranked)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("geometry", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = json.loads(args.geometry.read_text())
    start = perf_counter()
    grid = portal_grid(data)
    indoor_seconds = perf_counter()-start
    bounds = np.asarray(data["bounds"])
    all_bounds = np.concatenate([bounds,np.asarray(data["sources"])])
    start = perf_counter()
    streets = [street_set(e,all_bounds,len(bounds)) for e in data["streets"]]
    outdoor_seconds = perf_counter()-start
    args.output.write_text(json.dumps(dict(item_count=len(bounds),source_count=len(data["sources"]),
                                           map_sha256=data["map_sha256"],batch_bounds_sha256=data["batch_bounds_sha256"],grid=grid,streets=streets),
                                      separators=(",", ":")))
    print("grid dimensions", [len(c)-1 for c in grid["cuts"]], "faces", len(grid["faces"]),
          "portal triangles", sum(len(f["open"]) for f in grid["faces"]), "seconds", indoor_seconds)
    print("street hidden / total", [len(c["hidden"]) for c in streets], len(bounds),
          "blockers", [c["tested_blockers"] for c in streets], "seconds", outdoor_seconds)
    print("street hidden sources", [len(c["sources"]) for c in streets], "of", len(data["sources"]))
    print("baked bytes", args.output.stat().st_size)


if __name__ == "__main__":
    main()
