"""Areas in local east/north metres that must stay clear of generated trunks."""

from shapely import box, union_all
from shapely.geometry import Polygon

from .crop_fields import water_footprint
from .map_osm import load_map_osm
from .osm import parse_osm, parse_railways
from .roads import ROAD_WIDTHS, railway_parts, road_footprint, road_width
from .vegetation_selection import CROP_CELL_METERS as CELL


def tree_clearance(map_path, config, frame, map_hash, plants, workspace):
    """Match the level's mapped surfaces, including widened pedestrian bridges."""
    payload, _ = load_map_osm(map_path, workspace)
    args = (payload, frame["transformer"], frame["origin"], frame["clip"])
    buildings, roads = parse_osm(*args)
    railways = parse_railways(*args)
    routes = [road_footprint(r["geometry"], road_width(r["tags"], config["roads"]["lane_width_m"]))
              for r in roads if r["tags"].get("highway") in ROAD_WIDTHS]
    routes.extend(bed for _, _, bed in railway_parts(railways, config["railways"]))
    water = water_footprint(map_path.with_name("water.glb").read_bytes(), map_hash)
    # Leave space for trunk flares and handrails. Retain the exact plant
    # boundaries, including unplanted holes in partially covered cells.
    keep_clear = [union_all(routes).buffer(1.25, quad_segs=2), water.buffer(.7, quad_segs=2)]
    keep_clear.extend(b["geometry"] for b in buildings)
    for field in plants:
        for i, j, *partial in field.get("cells", []):
            if partial:
                rings = partial[0]
                keep_clear.append(Polygon(rings[0], rings[1:]))
            else:
                keep_clear.append(box(i * CELL, j * CELL, (i + 1) * CELL, (j + 1) * CELL))
    return union_all(keep_clear)
