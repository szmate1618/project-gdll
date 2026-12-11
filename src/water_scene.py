"""Prepare and atomically publish a map-matched water and crossing companion."""

import hashlib
import tempfile
from collections import defaultdict
from pathlib import Path

import numpy as np
import trimesh
from shapely import STRtree
from shapely.ops import unary_union
from trimesh.visual.material import PBRMaterial
from trimesh.visual.texture import TextureVisuals

from .crossing_pavement import add_crossing_pavement
from .glb import pack_glb, read_glb
from .osm_water import parse_water
from .terrain_surfaces import geometry_parts, surface_mesh
from .tree_map import load_tree_map
from .water_crossings import crossing_decks, crossing_footprints, deck_meshes
from .water_features import water_profiles
from .water_terrain import carve_terrain, published_terrain


def _surfaces(waters, terrain, clip):
    # Give standing water precedence at inlets. Paint each square metre once.
    ordered = sorted(waters, key=lambda w: (w.axis is not None, -w.radius, w.source))
    # Let the opaque sheet terminate inside the sloped bank, including the
    # small submerged edge used when sampling the bed on the terrain lattice.
    margins = [w.wet.buffer(0.65, join_style="mitre") for w in ordered]
    tree = STRtree(margins)
    for i, water in enumerate(ordered):
        area = margins[i].intersection(clip)
        overlaps = [margins[j] for j in tree.query(area, predicate="intersects") if j < i]
        if overlaps:
            area = area.difference(unary_union(overlaps))
        for part in geometry_parts(area, "Polygon"):
            if part.area < 0.001:
                continue
            if water.axis is None:
                xy, faces = trimesh.creation.triangulate_polygon(part, engine="earcut")
                mesh = trimesh.Trimesh(
                    vertices=np.column_stack((xy, np.full(len(xy), water.level))), faces=faces, process=False
                )
                down = mesh.face_normals[:, 2] < 0
                mesh.faces[down] = mesh.faces[down, ::-1]
            else:
                mesh = surface_mesh(part, terrain, 8.0, water.depth - water.incision)
            if mesh is not None:
                yield mesh


def _batches(scene, meshes, name, color):
    groups = defaultdict(list)
    for mesh in meshes:
        if name == "bridge_slab":
            # Each concrete side has its own normal at the deck and soffit.
            mesh.unmerge_vertices()
        # Split long streams in space too; one winding way can cross the map.
        xy = mesh.triangles_center[:, :2]
        cells, group = np.unique(np.floor(xy / 512).astype(int), axis=0, return_inverse=True)
        for index, cell in enumerate(cells):
            part = mesh.submesh([np.flatnonzero(group == index)], append=True, repair=False)
            groups[tuple(cell)].append(part)
    material = PBRMaterial(
        name=name,
        baseColorFactor=color,
        metallicFactor=0,
        roughnessFactor=0.9,
        doubleSided=name == "water_surface",
        alphaMode="OPAQUE",
    )
    triangles = 0
    for (x, y), parts in sorted(groups.items()):
        mesh = trimesh.util.concatenate(parts)
        mesh.visual = TextureVisuals(material=material)
        key = f"{name}_{x}_{y}"
        scene.add_geometry(mesh, geom_name=key, node_name=key)
        triangles += len(mesh.faces)
    return triangles, len(groups)


def prepare_water(map_path, config, payload, roads, rails, provenance, output=None):
    map_path = Path(map_path)
    output = Path(output) if output else map_path.with_name("water.glb")
    if output.resolve() == map_path.resolve():
        raise ValueError("Water companion and base map must have distinct paths")
    terrain, frame, info = load_tree_map(map_path, config)
    waters = water_profiles(parse_water(payload, frame), terrain, frame["clip"])
    scene = trimesh.Scene(base_frame="local_meters")
    xyz, faces, published = published_terrain(map_path)
    removed, patch = carve_terrain(terrain, xyz, faces, waters)
    if patch is not None:
        scene.add_geometry(patch, geom_name="water_terrain_patch", node_name="water_terrain_patch")
    routes = [*roads, *rails]
    # Existing towns can have a different published overlay offset from the
    # current generator settings, including a translated road mesh.
    route_settings = {layer: {**config.get(layer, {}), **published.get(layer, {})} for layer in ("roads", "railways")}
    decks = crossing_decks(routes, waters, route_settings, frame["clip"])
    surface, batches = _batches(
        scene, _surfaces(waters, terrain, frame["clip"]), "water_surface", [20, 53, 46, 255]
    )
    supports, paving = crossing_footprints(
        decks, routes, terrain, patch, route_settings, frame["clip"],
        published_path_bridge_width=published.get("roads", {}).get("path_bridge_width_m"),
    )
    concrete, _ = _batches(scene, deck_meshes(supports, terrain), "bridge_slab", [154, 150, 139, 255])
    pavement = add_crossing_pavement(scene, paving, terrain)
    stats = {
        "water_features": len(waters),
        "crossings": len(decks),
        "surface_triangles": surface,
        "surface_batches": batches,
        "concrete_triangles": concrete,
        "pavement_triangles": pavement,
        "replaced_triangles": len(removed),
        "bed_triangles": len(patch.faces) if patch is not None else 0,
    }
    metadata = {
        "schema": "godollo.water",
        "version": 2 if pavement else 1,
        "map_sha256": info["map_sha256"],
        "source": provenance,
        "terrain_face_count": len(faces),
        "remove_faces": removed,
        "crossings": [d for _, d in decks],
        "stats": stats,
    }
    if scene.geometry:
        scene.graph.update(
            frame_from="world",
            frame_to="local_meters",
            matrix=np.array([[1, 0, 0, 0], [0, 0, 1, 0], [0, -1, 0, 0], [0, 0, 0, 1]]),
        )
        scene.graph.base_frame = "world"
        scene.metadata.update(metadata)
        for mesh in scene.geometry.values():
            if not np.isfinite(mesh.vertices).all() or not len(mesh.faces):
                raise ValueError("Invalid water geometry")
        data = scene.export(file_type="glb")
    else:
        data = pack_glb(
            {
                "asset": {"version": "2.0"},
                "scene": 0,
                "scenes": [{"nodes": [], "extras": metadata}],
                "nodes": [],
                "meshes": [],
                "buffers": [{"byteLength": 0}],
            },
            b"",
        )
    document, _ = read_glb(data)
    if document["scenes"][document.get("scene", 0)]["extras"]["stats"] != stats:
        raise ValueError("Water export lost layer metadata")
    with map_path.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != info["map_sha256"]:
            raise ValueError("Map changed during water preparation")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".water-", dir=output.parent) as scratch:
        pending = Path(scratch) / output.name
        pending.write_bytes(data)
        pending.replace(output)
    return stats
