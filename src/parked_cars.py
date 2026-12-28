"""Fit authored parking spots to the published level's triangle surface."""

import math

import numpy as np
from scipy.spatial.transform import Rotation
from shapely import contains_xy


def parking_pose(spot, terrain, clip, paving_offset):
    """Runtime X east, Y up, Z south. Positive yaw turns +Z toward +X."""
    x, z = spot["xz"]
    yaw = math.radians(spot["yaw_degrees"])
    forward = np.array([math.sin(yaw), math.cos(yaw)])
    right = np.array([forward[1], -forward[0]])
    # The game assigns a vehicle type at load time. Fit a passenger car's
    # footprint, with extra support samples at the centre and edge midpoints.
    probes = np.array([[u, 0, v] for u in (-1, 0, 1) for v in (-2.35, 0, 2.35)])
    offsets = probes[:, [0, 2]] @ np.stack((right, forward))
    east, south = (offsets + [x, z]).T
    north = -south
    if not contains_xy(clip, east, north).all():
        raise ValueError(f"Parking spot outside the level: {spot['id']}")
    heights = terrain(east, north)
    if not np.isfinite(heights).all():
        raise ValueError(f"Missing ground at parking spot: {spot['id']}")
    design = np.column_stack((offsets, np.ones(len(offsets))))
    dx, dz, base = np.linalg.lstsq(design, heights, rcond=None)[0]
    residual = heights - (base + offsets @ [dx, dz])
    if math.hypot(dx, dz) > math.tan(math.radians(12)) or max(abs(residual)) > .12:
        raise ValueError(f"Steep or uneven parking spot: {spot['id']}")
    up = np.array([-dx, 1., -dz])
    up /= np.linalg.norm(up)
    front = np.array([forward[0], forward @ [dx, dz], forward[1]])
    front /= np.linalg.norm(front)
    rotation = Rotation.from_matrix(np.column_stack((np.cross(up, front), up, front)))
    # Recheck the tilted underside, since rotation moves its corners in X/Z.
    bottom = rotation.apply(probes)
    east, north = x + bottom[:, 0], -z - bottom[:, 2]
    ground = terrain(east, north)
    if not contains_xy(clip, east, north).all() or not np.isfinite(ground).all():
        raise ValueError(f"Unsupported tilted parking spot: {spot['id']}")
    height = max(ground - bottom[:, 1])
    return {"id": spot["id"], "position": [x, height + paving_offset, z],
            "rotation_xyzw": rotation.as_quat().tolist()}


def parked_cars(spots, terrain, frame, metadata, paving_offset):
    instances = [parking_pose(s, terrain, frame["clip"], paving_offset) for s in spots]
    ids = {car["id"] for car in instances}
    if not all(isinstance(key, str) and key for key in ids) or len(ids) != len(instances):
        raise ValueError("Parking spots require unique, nonempty IDs")
    return {"schema": "godollo.abandoned-car-placements", "version": 1, "map": metadata,
            "transforms": {"units": "meters", "asset_axes": {"forward": "+Z", "up": "+Y", "right": "+X"}},
            "instances": instances, "counts": {"instances": len(instances)}}
