"""One real basilica outline on a synthetic hillside, without the campaign map."""
from pathlib import Path
import sys

import numpy as np
from PIL import Image
from shapely.geometry import Polygon
import trimesh

from src.basilica import definition
from src.buildings import add_buildings
from src.config import ROOT, coordinate_frame, load_config
from src.terrain import Terrain


class BasilicaFixture:
    def __init__(self):
        self.config = load_config(ROOT / "maps/mariabesnyo/config.json")
        frame = coordinate_frame(self.config)

        def project(ring):
            return np.array([frame["transformer"].transform(*p) for p in ring]) - frame["origin"]

        outer = project(definition()["outline_lonlat"])
        self.court = Polygon(project(definition()["courtyard_lonlat"]))
        self.polygon = Polygon(outer[::-1], [self.court.exterior])
        self.feature = {"id": "relation/4124682", "geometry": self.polygon,
                        "tags": {"building": "basilica", "amenity": "place_of_worship"}}
        self.front = outer[[12, 13]].mean(axis=0)
        self.rear = outer[[20, 21]].mean(axis=0)
        # Rise from the portal to the rear street, then to the north wing.
        x0, y0, x1, y1 = self.polygon.buffer(15).bounds
        x, y = np.meshgrid(np.linspace(x0, x1, 81), np.linspace(y1, y0, 81))
        u = outer[12] - outer[13]
        u /= np.linalg.norm(u)
        right = (x-self.front[0])*u[0] + (y-self.front[1])*u[1]
        back = (y-self.front[1])*u[0] - (x-self.front[0])*u[1]
        z = 10 + np.clip(back*.105, 0, 6.1) + np.clip(-right-16, 0, 25)*.14*np.clip(back/35, 0, 1)
        self.ground = Terrain(z, (x0, y0, x1, y1), datum=165)

    def write(self, path):
        scene = trimesh.Scene()
        scene.add_geometry(self.ground.mesh(Image.new("RGB", (4, 4))), node_name="terrain", geom_name="terrain")
        stats = add_buildings(scene, [self.feature], self.ground, self.config)
        scene.apply_transform(np.array([[1., 0., 0., 0.], [0., 0., 1., 0.],
                                        [0., -1., 0., 0.], [0., 0., 0., 1.]]))
        scene.export(str(path))
        return stats


if __name__ == "__main__":
    BasilicaFixture().write(Path(sys.argv[1]))
