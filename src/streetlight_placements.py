"""Bake cosmetic streetlights and terrain-fitted pools from the published pole layer."""

import hashlib
import json
from pathlib import Path
import tempfile

from shapely import Point, STRtree, box

from .config import ROOT, load_config
from .map_osm import load_map_osm
from .osm import parse_osm
from .roads import road_category, road_width
from .terrain_surfaces import surface_mesh
from .tree_map import load_tree_map

ROADSIDE_METERS = 5.0
POOL_RADIUS = 6.0


def lamp_sites(columns, roads, lane_width):
    """Measure from the road surface in east/north metres, including flat ends."""
    lines, surfaces = [], []
    for road in roads:
        tags, line = road["tags"], road["geometry"]
        if road_category(tags) not in {"major", "secondary", "residential", "service"} or line.length < .01:
            continue
        lines.append(line)
        surfaces.append(line.buffer(road_width(tags, lane_width) / 2, cap_style=2, join_style=1, quad_segs=3))
    index = STRtree(surfaces)
    for column in columns:
        kind = column["kind"]
        if kind not in {"street_lamp", "power_pole", "utility_pole"}:
            continue
        x, _, z = column["position"]
        base = Point(x, -z)
        nearest = index.nearest(base)
        mapped = kind == "street_lamp" or column.get("tags", {}).get("highway") == "street_lamp"
        near = nearest is not None and base.distance(surfaces[nearest]) <= ROADSIDE_METERS
        if not mapped and not near:
            continue
        # Bias the light toward the carriageway, keeping the pole inside the pool.
        center = base
        if near:
            line = lines[nearest]
            target = line.interpolate(line.project(base))
            scale = min(.65, 3.5 / max(.01, base.distance(target)))
            center = Point(x + (target.x - x) * scale, -z + (target.y + z) * scale)
        yield column, center, mapped


def bake_lamps(sites, buildings, terrain, offset):
    # Rank by stable ID so source ordering cannot reshuffle working lamps.
    def key(site):
        return hashlib.sha256(site[0]["id"].encode()).digest()

    footprints = STRtree([building["geometry"] for building in buildings])
    lamps = []
    for i, site in enumerate(sorted(sites, key=key)[:round(.40 * len(sites))]):
        column, center, _ = site
        x, y, z = column["position"]
        r = POOL_RADIUS
        patch = box(center.x - r, center.y - r, center.x + r, center.y + r)
        for j in footprints.query(patch):
            patch = patch.difference(footprints.geometries[j].buffer(.12))
        # Clip to the actual NW/SE terrain planes so slopes never cut through
        # the pool. Leave a small clearance above both asphalt and grass.
        mesh = surface_mesh(patch, terrain, 2., offset + .012)
        pool = []
        if mesh is not None:
            for east, north, up in mesh.triangles.reshape(-1, 3):
                pool.append([round(float(east), 4), round(float(up), 4), round(float(-north), 4)])
        lamps.append({"id": column["id"], "bulb": [x, y + column["height_m"] + .10, z],
                      "center": [center.x, -center.y], "pool": pool,
                      "flicker": i < round(.05 * len(sites)),
                      "phase": int.from_bytes(key(site)[-2:], "big") / 65536})
    return lamps


def prepare_streetlights(map_path, poles_path, config_path=ROOT / "config.json", root=ROOT):
    config = load_config(config_path)
    terrain, frame, metadata = load_tree_map(map_path, config)
    raw = poles_path.read_bytes()
    poles = json.loads(raw)
    if (poles.get("schema") != "godollo.pole-instances"
            or type(poles.get("version")) is not int or poles["version"] != 2
            or poles["map"]["map_sha256"] != metadata["map_sha256"]):
        raise ValueError("Pole layer does not match the published map")
    payload, source = load_map_osm(map_path, root)
    if not source:
        raise ValueError("Streetlight placement requires the map's recorded road extract")
    buildings, roads = parse_osm(payload, frame["transformer"], frame["origin"], frame["clip"])
    sites = list(lamp_sites(poles["columns"], roads, config["roads"]["lane_width_m"]))
    lamps = bake_lamps(sites, buildings, terrain, config["roads"]["offset_m"])
    mapped = sum(site[2] for site in sites)
    flickering = sum(lamp["flicker"] for lamp in lamps)
    counts = dict(mapped=mapped, roadside=len(sites) - mapped, broken=len(sites) - len(lamps),
                  steady=len(lamps) - flickering, flickering=flickering)
    data = {"schema": "godollo.streetlights", "version": 1, "poles_sha256": hashlib.sha256(raw).hexdigest(),
            "counts": counts, "pool_radius": POOL_RADIUS, "lamps": lamps}
    output = poles_path.with_name("streetlights.instances.json")
    if output.resolve() in (poles_path.resolve(), map_path.resolve()):
        raise ValueError("Streetlights must not replace the input map or poles")
    encoded = json.dumps(data, allow_nan=False, separators=(",", ":")) + "\n"
    with tempfile.TemporaryDirectory(prefix=".streetlights-", dir=output.parent) as tmp:
        staged = Path(tmp) / output.name
        staged.write_text(encoded, encoding="utf-8")
        # Fitting the pools can outlast a concurrent map or pole update.
        with Path(map_path).open("rb") as stream:
            if (hashlib.file_digest(stream, "sha256").hexdigest() != metadata["map_sha256"]
                    or poles_path.read_bytes() != raw):
                raise ValueError("Map or poles changed during streetlight preparation")
        staged.replace(output)
    return output, counts
