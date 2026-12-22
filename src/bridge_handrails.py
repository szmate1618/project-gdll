"""Dark green fence panels along the exposed edges of concrete water crossings."""

from collections import defaultdict

import numpy as np
from PIL import Image
import shapely
import trimesh
from trimesh.visual.material import PBRMaterial
from trimesh.visual.texture import TextureVisuals

from .fences import fence_panels
from .terrain_surfaces import geometry_parts
from .water_crossings import route_dimensions

HEIGHT = 1.10
POST_SPACING = 2.0
INSET = .075  # Half the overhang on the narrowest path slab.


def _material():
    """One seamless bay of painted steel with a rounded grip and crossed braces."""
    x = (np.arange(512)[None, :] + .5) / 512
    y = HEIGHT * (1 - (np.arange(256)[:, None] + .5) / 256)
    paint = np.array([21, 83, 55])
    pixels = np.full((256, 512, 4), [*paint, 0], dtype=np.uint8)

    def tube(distance, radius):
        u = np.broadcast_to(distance / radius, pixels.shape[:2])
        mask = np.abs(u) <= 1
        v = u[mask]
        light = .5 + .55 * np.sqrt(1 - v * v) + .21 * v
        sheen = 40 * np.exp(-((v - .5) / .2) ** 2)
        pixels[mask, :3] = paint * light[:, None] + sheen[:, None]
        pixels[mask, 3] = 255

    for along in (x, 1 - x):
        tube(np.where((y > .15) & (y < .87), y - (.15 + .72 * along), 1.), .021)
    for bar in (.15, .87):
        tube(y - bar, .025)
    post = (x - np.round(x)) * POST_SPACING
    tube(post, .045)
    tube(np.where(y < .09, post, 1.), .067)
    tube(y - (HEIGHT - .04), .04)
    return PBRMaterial(name="bridge_handrail", baseColorTexture=Image.fromarray(pixels),
                       metallicFactor=.45, roughnessFactor=.55, doubleSided=True, alphaMode="MASK", alphaCutoff=.5)


def handrail_lines(supports, patch, terrain, routes, config, paving):
    """Follow the outside of adjoining slabs, leaving every approach open."""
    if not supports or patch is None:
        return
    # Round caps also keep the end open if a mapped way stops on its bridge.
    pavement = [part for part, _, _ in paving]
    for route in routes:
        size = route_dimensions(route["tags"], config)
        if size:
            pavement.append(route["geometry"].buffer(size[0] / 2, quad_segs=6))
    paths = shapely.STRtree(pavement)
    # Stop on dry land even if the buried slab extends past the abutment.
    low = terrain(*patch.vertices[:, :2].T) - patch.vertices[:, 2] > .25
    faces = patch.faces[np.any(low[patch.faces], axis=1)]
    cuts = shapely.STRtree(shapely.polygons(patch.vertices[faces, :2]))
    outline = shapely.union_all(list(supports.values())).buffer(-INSET, join_style="mitre").boundary
    # Match the order of deck_meshes where two slabs coincide.
    for (_, offset), area in sorted(supports.items(), reverse=True):
        edges = outline.intersection(area)
        outline = outline.difference(area)
        for line in geometry_parts(edges, "LineString"):
            nearby = cuts.query(line, predicate="dwithin", distance=.5)
            if not len(nearby):
                continue
            drop = shapely.union_all(cuts.geometries[nearby]).buffer(.5)
            adjacent = paths.query(line, predicate="dwithin", distance=.025)
            openings = shapely.union_all(paths.geometries[adjacent]).buffer(.025)
            exposed = line.intersection(drop).difference(openings)
            for run in geometry_parts(shapely.line_merge(exposed), "LineString"):
                if run.length >= 1.0:
                    yield run, offset


def _grip(panel):
    """Give the top bar a visible width even when looking along the panel."""
    top = panel.vertices[1::2]
    tangent = np.diff(top[:, :2], axis=0)
    side = np.column_stack((-tangent[:, 1], tangent[:, 0]))
    side /= np.linalg.norm(side, axis=1)[:, None]
    # Share the cross section at each bend, including very short segments.
    half = .035 * np.vstack((side[0], (side[:-1] + side[1:]) / 2, side[-1]))
    vertices = np.repeat(top, 2, axis=0)
    vertices[::2, :2] -= half
    vertices[1::2, :2] += half
    uv = panel.visual.uv.copy()
    uv[::2, 1], uv[1::2, 1] = .94, .99  # Opaque strip of the same top bar.
    return trimesh.Trimesh(vertices=vertices, faces=panel.faces, process=False,
                           visual=TextureVisuals(uv=uv, material=panel.visual.material))


def add_handrails(scene, supports, patch, terrain, routes, config, paving):
    if not supports or patch is None:
        return 0
    groups = defaultdict(list)
    material = _material()
    for line, offset in handrail_lines(supports, patch, terrain, routes, config, paving):
        # Whole repeats place a post at both ends, including short branches.
        spacing = line.length / max(1, round(line.length / POST_SPACING))
        mesh = fence_panels(line, terrain, spacing, HEIGHT, "handrail", material, skirt=.01)
        mesh.vertices[:, 2] += offset
        cell = tuple(np.floor(np.asarray(line.centroid.coords[0]) / 256).astype(int))
        groups[cell].extend((mesh, _grip(mesh)))
    triangles = 0
    for (x, y), parts in sorted(groups.items()):
        mesh = trimesh.util.concatenate(parts)
        mesh.metadata.update(kind="fence")
        name = f"bridge_handrails_{x}_{y}"
        scene.add_geometry(mesh, geom_name=name, node_name=name)
        triangles += len(mesh.faces)
    return triangles
