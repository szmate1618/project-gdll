"""Clip OSM farmland to the published town and divide it into render cells."""
from __future__ import annotations

import hashlib
import json
import math
import os
from pathlib import Path
import tempfile

import numpy as np
from shapely import box, covers, intersection, intersects, prepare, set_precision
from shapely.affinity import translate
from shapely.geometry import Polygon, shape
from shapely.geometry.polygon import orient
from shapely.ops import transform, unary_union

from .config import ROOT, load_config
from .map_osm import load_map_osm
from .osm import parse_osm, parse_railways
from .roads import road_width
from .tree_map import load_tree_map

CELL = 8
CROPS = ("maize", "sunflower", "wheat")


def fields(document, frame, exclusions):
    """Prefer explicit crop tags over estimates, including on overlapping plots."""
    used = exclusions
    features = sorted(document["features"], key=lambda f: ("crop" not in f["properties"], f["id"]))
    for feature in features:
        tags = feature["properties"]
        if tags.get("landuse") != "farmland":
            continue
        geometry = transform(frame["transformer"].transform, shape(feature["geometry"]))
        if geometry.geom_type not in ("Polygon", "MultiPolygon") or not geometry.is_valid:
            raise ValueError(f"Invalid farmland geometry in {feature['id']}")
        geometry = translate(geometry, -frame["origin"][0], -frame["origin"][1])
        area = set_precision(geometry.intersection(frame["clip"]).difference(used), .001)
        if area.is_empty or area.area < 1:
            continue
        # Reserve even unsupported known crops so an estimate never covers them.
        used = used.union(area)
        crop = tags.get("crop", tags.get("estimated_crop"))
        if crop == "corn":
            crop = "maize"
        if crop not in CROPS:
            continue
        corners = np.asarray(geometry.minimum_rotated_rectangle.exterior.coords)
        edges = np.diff(corners, axis=0)
        axis = edges[np.argmax(np.linalg.norm(edges, axis=1))]
        yield {"id": feature["id"], "crop": crop, "estimated": "crop" not in tags,
               "area_m2": round(area.area, 2), "row_radians": round(math.atan2(axis[1], axis[0]) % math.pi, 7),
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


def prepare_crops(config_path: Path, map_path: Path, source: Path, output: Path):
    config = load_config(config_path)
    _, frame, metadata = load_tree_map(map_path, config)
    payload, _ = load_map_osm(map_path, ROOT)
    args = (payload, frame["transformer"], frame["origin"], frame["clip"])
    buildings, roads = parse_osm(*args)
    railways = parse_railways(*args)
    data = source.read_bytes()
    document = json.loads(data)
    # Limit expensive buffering to the vicinity of the fields.
    farms = unary_union([shape(f["geometry"]) for f in document["features"]])
    farms = translate(transform(frame["transformer"].transform, farms), -frame["origin"][0], -frame["origin"][1])
    nearby = farms.buffer(25)
    prepare(nearby)
    obstacles = [f["geometry"].buffer(1, quad_segs=2) for f in buildings if nearby.intersects(f["geometry"])]
    obstacles.extend(f["geometry"].buffer(road_width(f["tags"], config["roads"]["lane_width_m"])/2 + .6,
                                          quad_segs=2) for f in roads if nearby.intersects(f["geometry"]))
    obstacles.extend(f["geometry"].buffer(3, quad_segs=2) for f in railways if nearby.intersects(f["geometry"]))
    records = list(fields(document, frame, unary_union(obstacles)))
    if not records:
        raise ValueError("No supported crops in the published map")
    layer = {"schema": "godollo.crop-fields", "version": 1, "map_sha256": metadata["map_sha256"],
             "crs": frame["crs"], "origin_projected_m": list(frame["origin"]), "cell_m": CELL,
             "source_sha256": hashlib.sha256(data).hexdigest(), "attribution": document["attribution"],
             "fields": records}
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        staged = Path(tmp) / output.name
        staged.write_text(json.dumps(layer, allow_nan=False, separators=(",", ":")) + "\n", encoding="utf-8")
        with map_path.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != layer["map_sha256"] or source.read_bytes() != data:
                raise ValueError("Map or farmland changed during preparation")
        os.replace(staged, output)
    return records
