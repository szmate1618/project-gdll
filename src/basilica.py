"""Máriabesnyő church and cloister, registered to the complete OSM relation.

X goes right along the front as seen from the road, Y back towards the
cloister and Z up from the existing shell's eaves. All distances are metres.
"""
from collections import defaultdict
from functools import lru_cache
import json
from pathlib import Path

import numpy as np
from shapely.geometry import LineString, Polygon
import trimesh

from .architectural_solids import roof_materials
from .basilica_facade import church_facades
from .basilica_roof import roofscape
from .config import coordinate_frame

SOURCE = Path(__file__).resolve().parents[1] / "assets/buildings/mariabesnyo-basilica/exterior.json"
MATERIALS = roof_materials("basilica")


@lru_cache(maxsize=1)
def definition():
    return json.loads(SOURCE.read_text(encoding="utf-8"))


def basilica_exterior(feature, polygon, config):
    data = definition()
    if feature["id"] != data["osm_id"]:
        return None
    frame = coordinate_frame(config)

    def project(ring):
        return np.array([frame["transformer"].transform(*p) for p in ring]) - frame["origin"]

    outer = project(data["outline_lonlat"])
    reference = Polygon(outer, [project(data["courtyard_lonlat"])])
    if not frame["clip"].covers(reference):
        return None  # A neighbouring map may contain only part of the relation.
    if len(polygon.interiors) != 1 or reference.boundary.hausdorff_distance(polygon.boundary) > .05:
        raise ValueError("Máriabesnyő basilica footprint or courtyard differs from the authored outline")
    return Basilica(outer[data["front_edge"]], data)


class Basilica:
    def __init__(self, anchors, data):
        self.data = data
        self.origin = anchors.mean(axis=0)
        right = anchors[1] - anchors[0]
        right /= np.linalg.norm(right)
        self.axes = np.array([right, [-right[1], right[0]]])
        # Fix both pairs of doors to the street and rear walls even if the
        # nearest mapped path changes. The campaign uses their lower leaves.
        self.front = LineString(anchors - self.axes[1])

    def shell_tags(self, tags):
        # The closed cap remains the runtime ceiling and footprint. All
        # pitched roofs and the belfry sit above it without adding storeys.
        return {**tags, "height": self.data["eaves_above_floor_m"], "roof:shape": "flat"}

    def window_centers(self, facade):
        middle = ((facade.start + facade.end) * .5 - self.origin) @ self.axes.T
        if middle[1] < 34.0:
            return ()  # The nave has its own tall windows.
        count = max(1, round(facade.length / 3.75))
        return (np.arange(count) + .5) * facade.length / count

    @staticmethod
    def finish_shell(wall, detailed_wall, roof):
        # A single warm tint on the standard palace wall finish keeps both
        # levels of detail out of the viewer's random house paint selection.
        for mesh in (wall, detailed_wall):
            mesh.visual.vertex_attributes["color"] = np.tile([255, 234, 189, 255], (len(mesh.vertices), 1))
        roof.visual = trimesh.visual.TextureVisuals(material=MATERIALS["tiles"])

    def ornaments(self, polygon, roof, elevation):
        transform = np.eye(4)
        transform[:2, :2] = self.axes.T
        transform[:2, 3] = self.origin
        transform[2, 3] = roof.vertices[0, 2]

        def grade(x, y):
            return float(elevation(*(self.origin + [x, y] @ self.axes))) - transform[2, 3]

        batches = defaultdict(list)
        church_facades(batches, polygon, self, grade)
        roofscape(batches, self.data)
        result = {}
        for name, solids in batches.items():
            mesh = trimesh.util.concatenate(solids)
            mesh.apply_transform(transform)
            mesh.vertices = mesh.vertices.astype(np.float32).astype(float)
            mesh.merge_vertices(merge_tex=True, merge_norm=True)
            if not mesh.is_volume or mesh.area_faces.min() < 1e-10:
                raise ValueError(f"Invalid basilica {name} ornament after float32 export")
            # Keep the tower corners and roof ridges sharp, the domes smooth.
            mesh = trimesh.graph.smooth_shade(mesh, angle=np.radians(38), facet_minarea=None)
            mesh.metadata.pop("original_components", None)
            mesh.visual = trimesh.visual.TextureVisuals(material=MATERIALS[name])
            result[name] = mesh
        return result
