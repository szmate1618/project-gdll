"""A small generated town with a road and a footpath crossing Rákos-patak."""

import hashlib
import sys
from pathlib import Path

import numpy as np
import trimesh
from PIL import Image
from pyproj.enums import TransformDirection
from shapely.geometry import LineString, Point

from src.config import coordinate_frame
from src.fences import add_fences
from src.guardrails import add_guardrails
from src.roads import add_roads
from src.terrain import Terrain
from src.water_scene import prepare_water


def make_fixture(directory):
    config = {"bbox": [19.34, 47.59, 19.342, 47.592], "crs": "EPSG:32634", "terrain": {"spacing_m": 15}}
    frame = coordinate_frame(config)
    terrain = Terrain(np.zeros((17, 13)), frame["bounds"])
    scene = trimesh.Scene(base_frame="local_meters")
    scene.add_geometry(
        terrain.mesh(Image.new("RGB", (4, 4), (95, 116, 68))), geom_name="terrain", node_name="terrain"
    )
    roads = [
        {
            "id": "way/1",
            "tags": {"highway": "residential", "lanes": "2"},
            "geometry": LineString([(-32, 0), (1, 0)]),
        },
        {
            "id": "way/2",
            "tags": {"highway": "footway", "width": "2"},
            "geometry": LineString([(-32, 22), (32, 22)]),
        },
        {"id": "way/11", "tags": {"highway": "residential", "width": "8"},
         "geometry": LineString([(1, 0), (32, 0)])},
        {"id": "way/12", "tags": {"highway": "cycleway", "width": "2"},
         "geometry": LineString([(-18, -28), (1, -28)])},
        {"id": "way/13", "tags": {"highway": "footway", "width": "2.4", "surface": "gravel"},
         "geometry": LineString([(1, -28), (4, -23), (16, -23)])},
        {"id": "way/14", "tags": {"highway": "path"},
         "geometry": LineString([(2.6, 55), (2.6, 90)])},
    ]
    road_stats = add_roads(scene, roads, terrain, config)
    add_fences(scene, [
        {"id": "way/5", "tags": {"barrier": "fence"}, "geometry": LineString([(-16, 36), (16, 36)])},
        {"id": "way/6", "tags": {"barrier": "fence"}, "geometry": LineString([(-16, 40), (16, 40)]),
         "openings": [{"id": "node/7", "tags": {"barrier": "gate", "width": "2"}, "geometry": Point(-4, 40)}]},
        {"id": "way/15", "tags": {"barrier": "fence"}, "geometry": LineString([(-16, 75), (16, 75)]),
         "openings": [{"id": "node/16", "tags": {"barrier": "gate", "width": "1.5"}, "geometry": Point(2.6, 75)}]},
    ], terrain, config)
    y_up = np.array([[1, 0, 0, 0], [0, 0, 1, 0], [0, -1, 0, 0], [0, 0, 0, 1]])
    scene.graph.update(frame_from="world", frame_to="local_meters", matrix=y_up)
    scene.graph.base_frame = "world"
    scene.metadata.update(
        bbox_wgs84=config["bbox"],
        crs=config["crs"],
        units="meters",
        origin_wgs84=list(frame["center"]),
        origin_projected_m=list(frame["origin"]),
        origin_elevation_m=0,
        terrain={"grid_vertices": [13, 17]},
        roads=road_stats,
        gltf_axes={"X": "projected east", "Y": "up", "Z": "projected south"},
    )
    directory.mkdir(exist_ok=True, parents=True)
    town = directory / "town.glb"
    town.write_bytes(scene.export(file_type="glb"))
    rails = trimesh.Scene(base_frame="local_meters")
    stats = add_guardrails(rails, [
        {"id": "way/8", "tags": {}, "geometry": LineString([(-12, 44), (12, 44)])},
        {"id": "way/9", "tags": {}, "geometry": LineString([(-12, 22.9), (12, 22.9)])},
        {"id": "way/10", "tags": {}, "geometry": LineString([(1, 18), (1, 26)])},
    ], terrain)
    rails.graph.update(frame_from="world", frame_to="local_meters", matrix=y_up)
    rails.graph.base_frame = "world"
    rails.metadata.update(schema="godollo.guardrails", version=1, map_sha256=hashlib.sha256(town.read_bytes()).hexdigest(),
                          guardrails=stats)
    (directory / "guardrails.glb").write_bytes(rails.export(file_type="glb"))
    ox, oy = frame["origin"]

    def channel(east, ends):
        geometry = []
        for north in ends:
            lon, lat = frame["transformer"].transform(
                ox + east, oy + north, direction=TransformDirection.INVERSE
            )
            geometry.append({"lon": lon, "lat": lat})
        return geometry

    data = {
        "elements": [
            {
                "type": "way",
                "id": 3,
                "tags": {"waterway": "stream", "name": "Rákos-patak"},
                "geometry": channel(0, (-50, 95)),
            },
            {"type": "way", "id": 4, "tags": {"waterway": "ditch"}, "geometry": channel(23, (-20, 15))},
        ]
    }
    # The published pavement stays authoritative after a config edit.
    return prepare_water(town, {**config, "roads": {"offset_m": .1, "lane_width_m": 2}}, data, roads, [], {"fixture": True})


if __name__ == "__main__":
    make_fixture(Path(sys.argv[1]))
