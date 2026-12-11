"""A small generated town with a road and a footpath crossing Rákos-patak."""

import sys
from pathlib import Path

import numpy as np
import trimesh
from PIL import Image
from pyproj.enums import TransformDirection
from shapely.geometry import LineString

from src.config import coordinate_frame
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
            "tags": {"highway": "residential", "width": "6"},
            "geometry": LineString([(-32, 0), (32, 0)]),
        },
        {
            "id": "way/2",
            "tags": {"highway": "footway", "width": "2"},
            "geometry": LineString([(-32, 22), (32, 22)]),
        },
    ]
    add_roads(scene, roads, terrain, config)
    scene.graph.update(
        frame_from="world",
        frame_to="local_meters",
        matrix=np.array([[1, 0, 0, 0], [0, 0, 1, 0], [0, -1, 0, 0], [0, 0, 0, 1]]),
    )
    scene.graph.base_frame = "world"
    scene.metadata.update(
        bbox_wgs84=config["bbox"],
        crs=config["crs"],
        units="meters",
        origin_wgs84=list(frame["center"]),
        origin_projected_m=list(frame["origin"]),
        origin_elevation_m=0,
        terrain={"grid_vertices": [13, 17]},
        gltf_axes={"X": "projected east", "Y": "up", "Z": "projected south"},
    )
    directory.mkdir(exist_ok=True, parents=True)
    town = directory / "town.glb"
    town.write_bytes(scene.export(file_type="glb"))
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
                "geometry": channel(0, (-50, 50)),
            },
            {"type": "way", "id": 4, "tags": {"waterway": "ditch"}, "geometry": channel(23, (-20, 15))},
        ]
    }
    return prepare_water(town, config, data, roads, [], {"fixture": True})


if __name__ == "__main__":
    make_fixture(Path(sys.argv[1]))
