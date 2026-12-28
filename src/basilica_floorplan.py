"""Section through the hillside church, in the exterior's local metre axes.

The street stair, lower church, principal floor and gallery have different
footprints. Only the principal floor occupies the whole mapped shell.
"""
from functools import lru_cache
import json
from pathlib import Path

import numpy as np
from shapely import constrained_delaunay_triangles
from shapely.geometry import Polygon, Point, box
from shapely.ops import unary_union

from .authored_building_layout import _rooms, _partitions

LAYOUT = Path(__file__).resolve().parents[1] / "assets/buildings/mariabesnyo-basilica/layout.json"


@lru_cache(maxsize=1)
def definition():
    return json.loads(LAYOUT.read_text(encoding="utf-8"))


def _levels(basilica, doors, roof):
    # The lower leaves extend 8 cm below the approach. Put the stone
    # thresholds slightly above grade but within one walking step.
    depth = (doors.vertices[:, :2] - basilica.origin) @ basilica.axes[1]
    front, rear = (doors.vertices[mask, 2].min() for mask in (depth < 1, depth > 71))
    principal = roof.vertices[0, 2] - basilica.data["eaves_above_floor_m"]
    levels = np.array([front + .21, rear + .21, principal, principal + definition()["gallery_rise_m"]])
    if np.min(np.diff(levels)) < 2.4:
        raise ValueError("Check basilica entrance elevations against the hillside section")
    return levels


def _storeys(outline):
    data = definition()
    for key in ("entrance", "lower"):
        requested = data[key]
        yield outline.intersection(unary_union([box(*r[2:]) for r in requested])), requested
    common = data["cloister"]
    yield outline, data["church"] + common + data["monastery"] + data["north_wing"]
    gallery = box(-9, -1, 9, 6.35).union(box(-42, 34.25, 18, 74))
    yield outline.intersection(gallery), data["gallery"] + common + data["residence"] + data["north_wing"]


def _flight(rooms, levels, row):
    level, label, axis, ascending, *ramp = row
    room = next(i for i, r in enumerate(rooms) if r["storey"] == level and r["label"] == label)
    middle = np.mean(np.reshape(ramp, (2, 2)), axis=0)
    if levels[level+1] - levels[level] > (ramp[axis+2] - ramp[axis]) * .8:
        raise ValueError(f"Stair too steep at {label}")
    for landing in (0, 1):
        p = middle.copy()
        high = landing == ascending
        p[axis] = ramp[axis + 2] + .55 if high else ramp[axis] - .55
        if not any(r["storey"] == level + landing and Polygon(r["polygon"]).contains(Point(p)) for r in rooms):
            raise ValueError(f"Missing landing at {label} {p}")
    return {"room": room, "ramp": ramp, "opening": ramp, "axis": axis, "ascending": ascending,
            "bottom": levels[level], "top": levels[level + 1]}


def prepare_interior(basilica, polygon, doors, roof):
    def local(ring):
        return (np.asarray(ring.coords) - basilica.origin) @ basilica.axes.T

    outline = Polygon(local(polygon.exterior), [local(h) for h in polygon.interiors])
    floors = _levels(basilica, doors, roof)
    origin = floors[0] - .01  # Ground walking surfaces use a 1 cm clearance.
    rooms, partitions = [], []
    for storey, (region, requested) in enumerate(_storeys(outline)):
        fitted = _rooms(region, requested)
        fitted_area = sum(Polygon(r["polygon"]).area for r in fitted)
        if abs(region.area - fitted_area) > .001:
            raise ValueError(f"Uncovered basilica slab on storey {storey}")
        for room in fitted:
            room["storey"] = storey
        for wall in _partitions(fitted, storey, region):
            # Leave clear ways around the high altar and the lower reredos.
            if wall["axis"] == 1 and wall["position"] in (29.5, 34.25) and wall["low"] < -4 and wall["high"] > 4:
                wall["openings"] = [[-4., -2.65], [2.65, 4.]]
            if storey == 2 and wall["axis"] == 1 and wall["position"] == 43.8 and wall["low"] < 0 < wall["high"]:
                wall["openings"] = [[2.55, 3.8]]  # Beside the Loreto altar.
            partitions.append(wall)
        rooms.extend(fitted)
    stairs = [_flight(rooms, floors - origin, row) for row in definition()["stairs"]]
    return {"version": 3, "finish": "limestone", "origin": [*basilica.origin.tolist(), origin],
            "u": [*basilica.axes[0].tolist(), 0], "v": [*basilica.axes[1].tolist(), 0],
            "ceiling": roof.vertices[0, 2] - origin - .02, "upper_floors": (floors[1:] - origin).tolist(),
            "footprint": np.array(outline.exterior.coords)[:-1].tolist(),
            "courtyards": [np.array(h.coords)[:-1].tolist() for h in outline.interiors],
            "floor_regions": [np.array(t.exterior.coords)[:-1].tolist()
                              for t in constrained_delaunay_triangles(outline).geoms],
            "door_height": 2.25, "rooms": rooms, "partitions": partitions, "stairs": stairs}
