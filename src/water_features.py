"""Playable water profiles. All widths, levels and depths are local metres."""

import math
from dataclasses import dataclass

import numpy as np
import shapely

from .roads import parse_width
from .terrain_surfaces import geometry_parts

# The zombie controller accepts 45 degrees. This rise/run is about 30 degrees;
# it leaves headroom for the diagonal facets of the graded terrain.
BANK_GRADE = 0.57


@dataclass
class Water:
    source: str
    name: str
    wet: object
    axis: object
    level: float
    incision: float
    depth: float
    radius: float
    bank_run: float

    def surface_z(self, ground):
        return self.level if self.axis is None else ground - self.incision + self.depth

    def bed_seeds(self, points, ground):
        if self.axis is None:
            distance = shapely.distance(points, self.wet.boundary)
            distance = np.where(shapely.covers(self.wet, points), -distance, distance)
        else:
            distance = shapely.distance(points, self.axis) - self.radius
        # A small submerged lip keeps sub-grid channels visible between samples.
        return self.surface_z(ground) + np.maximum(-self.depth, BANK_GRADE * distance - 0.16)


def water_profiles(features, terrain, clip):
    result = []
    for item in features:
        tags, geometry = item["tags"], item["geometry"]
        name = tags.get("name", "")
        if tags.get("intermittent") == "yes" or tags.get("seasonal") not in (None, "no"):
            continue
        measured = parse_width(tags.get("depth"))
        if geometry.geom_type in ("Polygon", "MultiPolygon"):
            for polygon in geometry_parts(geometry, "Polygon"):
                visible = polygon.intersection(clip)
                if visible.area < 0.1:
                    continue
                middle = visible.representative_point()
                boundary = polygon.boundary.intersection(clip)
                if boundary.is_empty:
                    boundary = visible.boundary
                distances = np.linspace(
                    0, boundary.length, min(256, max(8, math.ceil(boundary.length / 5))), endpoint=False
                )
                xy = np.vstack(
                    (
                        shapely.get_coordinates(boundary),
                        shapely.get_coordinates(shapely.line_interpolate_point(boundary, distances)),
                    )
                )
                heights = terrain(xy[:, 0], xy[:, 1])
                heights = heights[np.isfinite(heights)]
                if not len(heights):
                    continue
                # The low shore contains a level surface even where the coarse
                # elevation raster crosses a slope. Avoid coincident dry ground.
                level = float(np.fmin(terrain(middle.x, middle.y), heights.min())) - 0.12
                depth = measured or (1.0 if tags.get("water") in ("basin", "wastewater") else 2.2)
                run = max(2.0, (float(heights.max()) - level) / BANK_GRADE + 2.0)
                result.append(Water(item["id"], name, polygon, None, level, 0.0, depth, 0.0, run))
            continue
        culvert = tags.get("tunnel") == "culvert"
        # Short mapped culverts are represented by open mouths and a slab.
        # Long underground conduits must not slice through streets or houses.
        if (
            (culvert and item.get("source_length_m", geometry.length) > 30)
            or tags.get("tunnel") not in (None, "no", "culvert")
            or tags.get("covered") == "yes"
            or (not culvert and tags.get("location") == "underground")
        ):
            continue
        kind = tags["waterway"]
        deep = name.casefold() == "rákos-patak" or kind == "river"
        if deep:
            default_width, default_depth, bank_height = 4.0, 0.35, 2.65
        elif kind in ("stream", "canal"):
            default_width, default_depth, bank_height = 2.4, 0.22, 1.25
        else:
            # A 60 cm road deck above a narrow drain still leaves room for
            # the player's 45 cm prone box and the slope under its footprint.
            default_width, default_depth, bank_height = 1.4, 0.22, 1.12
        width = parse_width(tags.get("width")) or default_width
        depth = measured or default_depth
        incision = depth + bank_height
        wet = geometry.buffer(width / 2, quad_segs=3)
        result.append(
            Water(item["id"], name, wet, geometry, 0.0, incision, depth, width / 2, incision / BANK_GRADE + 1.0)
        )
    return result
