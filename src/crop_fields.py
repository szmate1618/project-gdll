"""Clip mapped farmland, hedges, reedbeds and scrub to the published town."""
from __future__ import annotations

import hashlib
import io
import json
import math
import os
from pathlib import Path
import tempfile

import numpy as np
import trimesh
from shapely import box, contains_xy, covers, intersection, intersects, polygons, prepare, set_precision
from shapely.affinity import translate
from shapely.geometry import Polygon, shape
from shapely.geometry.polygon import orient
from shapely.ops import transform, unary_union

from .config import ROOT, load_config
from .map_osm import load_map_osm
from .osm import parse_osm, parse_railways
from .roads import road_width
from .tree_map import load_tree_map
from .vegetation_selection import COVER, CROPS, CROP_CELL_METERS as CELL


def _cover_kind(tags):
    if tags.get("barrier") == "hedge":
        return "hedge"
    if tags.get("wetland") == "reedbed":
        return "reedbed"
    if tags.get("natural") == "scrub":
        return "scrub"
    return None


def scrub_clusters(area, identifier):
    """Reproducible clumps with occasional clearings. Leave room for the crown."""
    seed = int.from_bytes(hashlib.sha256(identifier.encode()).digest()[:8], "little")
    rng = np.random.default_rng(seed)
    planted = set()
    for part in _parts(area):
        x0, y0, x1, y1 = part.bounds
        count = math.ceil((x1-x0)*(y1-y0)/105)
        centers = rng.uniform([x0, y0], [x1, y1], (count, 2))
        points = np.repeat(centers, 9, axis=0) + rng.normal(0, 3.2, (count*9, 2))
        # A horizontal forest card spans four times the scale in each axis.
        # Test even the corners of our largest card against holes and roads.
        inside = part.buffer(-2.85)
        prepare(inside)
        for x, y in points[contains_xy(inside, *points.T)]:
            cell = (math.floor(x/2.2), math.floor(y/2.2))
            if cell in planted:
                continue
            planted.add(cell)
            scale = rng.uniform(.53, 1)
            yield [round(float(v), 3) for v in
                   (x, y, scale, scale*rng.uniform(1.05, 1.65), rng.uniform(0, math.pi))]


def water_footprint(data, map_sha256):
    """Use the published water sheets, including the full width of streams."""
    scene = trimesh.load_scene(io.BytesIO(data), file_type="glb", process=False, skip_materials=True)
    if scene.metadata.get("schema") != "godollo.water" or scene.metadata.get("map_sha256") != map_sha256:
        raise ValueError("Water companion does not match the map")
    surfaces = []
    for node in sorted(scene.graph.nodes_geometry):
        if not node.startswith("water_surface_"):
            continue
        matrix, name = scene.graph[node]
        mesh = scene.geometry[name]
        xyz = trimesh.transform_points(mesh.vertices, matrix)
        en = xyz[:, (0, 2)] * (1, -1)
        surfaces.append(unary_union(polygons(en[mesh.faces])))
    return unary_union(surfaces).simplify(.02)


def fields(document, frame, exclusions, cover=None, water=None):
    """Reserve mapped cover first, then explicit crop tags, then estimates."""
    used = exclusions
    farms = [f for f in document["features"] if f["properties"].get("landuse") == "farmland"]
    farms.sort(key=lambda f: ("crop" not in f["properties"], f["id"]))
    features = [(None, f) for f in farms]
    if cover:
        mapped = [(_cover_kind(f["properties"]), f) for f in cover["features"]]
        features = sorted([(kind, f) for kind, f in mapped if kind],
                          key=lambda pair: (COVER.index(pair[0]), pair[1]["id"])) + features
    for kind, feature in features:
        tags = feature["properties"]
        geometry = transform(frame["transformer"].transform, shape(feature["geometry"]))
        if kind == "hedge":
            if geometry.geom_type not in ("LineString", "MultiLineString"):
                raise ValueError(f"Expected a hedge line in {feature['id']}")
            # Buffer the whole way before tiling, including closed boundaries.
            geometry = geometry.buffer(.55, cap_style="flat", join_style="mitre", mitre_limit=2)
        if geometry.geom_type not in ("Polygon", "MultiPolygon") or not geometry.is_valid:
            raise ValueError(f"Invalid plant geometry in {feature['id']}")
        geometry = translate(geometry, -frame["origin"][0], -frame["origin"][1])
        available = geometry.intersection(frame["clip"]).difference(used)
        if kind and water is not None:
            available = available.difference(water)
        area = set_precision(available, .001)
        if area.is_empty or area.area < 1:
            continue
        # Reserve even unsupported known crops so an estimate never covers them.
        used = used.union(area)
        crop = kind or tags.get("crop", tags.get("estimated_crop"))
        if crop == "corn":
            crop = "maize"
        if not kind and crop not in CROPS:
            continue
        record = {"id": feature["id"], "crop": crop, "estimated": not kind and "crop" not in tags,
                  "area_m2": round(area.area, 2)}
        if kind == "scrub":
            shrubs = list(scrub_clusters(area, feature["id"]))
            if shrubs:
                yield {**record, "shrubs": shrubs}
            continue
        corners = np.asarray(geometry.minimum_rotated_rectangle.exterior.coords)
        edges = np.diff(corners, axis=0)
        axis = edges[np.argmax(np.linalg.norm(edges, axis=1))]
        yield {**record, "row_radians": round(math.atan2(axis[1], axis[0]) % math.pi, 7),
               "cells": list(render_cells(area))}


def _parts(geometry):
    if isinstance(geometry, Polygon):
        if geometry.area > .01:
            yield orient(geometry)
    else:
        for part in getattr(geometry, "geoms", ()):
            yield from _parts(part)


def render_cells(area):
    """Full tiles need only two grid indices. Preserve boundary fragments and holes."""
    lo_x, lo_y, hi_x, hi_y = area.bounds
    x, y = np.meshgrid(np.arange(math.floor(lo_x/CELL), math.ceil(hi_x/CELL)),
                       np.arange(math.floor(lo_y/CELL), math.ceil(hi_y/CELL)))
    tiles = box(x * CELL, y * CELL, (x + 1) * CELL, (y + 1) * CELL)
    prepare(area)
    full = covers(area, tiles)
    for i, j in zip(x[full], y[full]):
        yield [int(i), int(j)]
    border = ~full & intersects(area, tiles)
    for i, j, piece in zip(x[border], y[border], intersection(area, tiles[border], grid_size=.001)):
        for polygon in _parts(piece):
            rings = [np.round(ring.coords, 3).tolist() for ring in [polygon.exterior, *polygon.interiors]]
            yield [int(i), int(j), rings]


def prepare_crops(config_path: Path, map_path: Path, source: Path, output: Path,
                  cover_source: Path | None = None, *, root: Path = ROOT):
    config = load_config(config_path)
    _, frame, metadata = load_tree_map(map_path, config)
    payload, _ = load_map_osm(map_path, root)
    args = (payload, frame["transformer"], frame["origin"], frame["clip"])
    buildings, roads = parse_osm(*args)
    railways = parse_railways(*args)
    data = source.read_bytes()
    document = json.loads(data)
    cover_data = cover_source.read_bytes() if cover_source else None
    cover = json.loads(cover_data) if cover_source else None
    # Limit expensive buffering to the vicinity of the fields.
    plants = document["features"] + (cover["features"] if cover else [])
    farms = unary_union([shape(f["geometry"]) for f in plants])
    farms = translate(transform(frame["transformer"].transform, farms), -frame["origin"][0], -frame["origin"][1])
    nearby = farms.buffer(25)
    prepare(nearby)
    obstacles = [f["geometry"].buffer(1, quad_segs=2) for f in buildings if nearby.intersects(f["geometry"])]
    obstacles.extend(f["geometry"].buffer(road_width(f["tags"], config["roads"]["lane_width_m"])/2 + .6,
                                          quad_segs=2) for f in roads if nearby.intersects(f["geometry"]))
    obstacles.extend(f["geometry"].buffer(3, quad_segs=2) for f in railways if nearby.intersects(f["geometry"]))
    water_path = map_path.with_name("water.glb")
    water_data = water_path.read_bytes() if cover and water_path.exists() else None
    water = water_footprint(water_data, metadata["map_sha256"]) if water_data is not None else None
    records = list(fields(document, frame, unary_union(obstacles), cover, water))
    if not records:
        raise ValueError("No supported crops in the published map")
    layer = {"schema": "godollo.crop-fields", "version": 2 if cover else 1, "map_sha256": metadata["map_sha256"],
             "crs": frame["crs"], "origin_projected_m": list(frame["origin"]), "cell_m": CELL,
             "source_sha256": hashlib.sha256(data).hexdigest(), "attribution": document["attribution"],
             "fields": records}
    if cover:
        layer["cover_sha256"] = hashlib.sha256(cover_data).hexdigest()
        layer["cover_attribution"] = cover["attribution"]
    if water_data is not None:
        layer["water_sha256"] = hashlib.sha256(water_data).hexdigest()
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        staged = Path(tmp) / output.name
        staged.write_text(json.dumps(layer, allow_nan=False, separators=(",", ":")) + "\n", encoding="utf-8")
        with map_path.open("rb") as stream:
            if (hashlib.file_digest(stream, "sha256").hexdigest() != layer["map_sha256"]
                    or source.read_bytes() != data or (cover_source and cover_source.read_bytes() != cover_data)):
                raise ValueError("Map or vegetation source changed during preparation")
        if cover and (water_path.read_bytes() if water_path.exists() else None) != water_data:
            raise ValueError("Water companion changed during preparation")
        os.replace(staged, output)
    return records
