"""OSM water outlines and centre lines in local east/north metres."""

from shapely import make_valid
from shapely.geometry import LineString, Polygon
from shapely.ops import polygonize_full, unary_union

from .osm import _clipped_line_features, _geometry_reader, _polygonal, _relation_area

CHANNELS = {"river", "stream", "canal", "ditch", "drain"}


def water_query(bbox):
    west, south, east, north = bbox
    bounds = f"({south},{west},{north},{east})"
    selectors = (
        'wr["natural"="water"]',
        'wr["landuse"~"^(reservoir|basin)$"]',
        'wr["waterway"="riverbank"]',
        'way["waterway"~"^(river|stream|canal|ditch|drain)$"]',
    )
    return (
        "[out:json][timeout:90];\n(\n"
        + "".join(f"  {s}{bounds};\n" for s in selectors)
        + ");\nout body geom;\n"
    )


def _area(tags):
    return (
        tags.get("natural") == "water"
        or tags.get("landuse") == "reservoir"
        or tags.get("waterway") == "riverbank"
    )


def parse_water(payload, frame):
    elements, ways, coords = _geometry_reader(payload, frame["transformer"], frame["origin"])
    result, consumed = [], set()

    def area(element, geometry):
        geometry = _polygonal(make_valid(geometry))
        if geometry is not None and geometry.intersects(frame["clip"]):
            # Retain the real shoreline beyond the map boundary for depth grading.
            result.append(
                {"id": f"{element['type']}/{element['id']}", "geometry": geometry, "tags": element["tags"]}
            )

    for relation in elements:
        tags = relation.get("tags", {})
        if relation["type"] != "relation" or tags.get("type") != "multipolygon" or not _area(tags):
            continue
        outer, inner, members = [], [], []
        for member in relation.get("members", []):
            role = member.get("role", "")
            if member["type"] != "way" or role not in ("outer", "inner", ""):
                continue
            ref = member["ref"]
            points = coords(member if member.get("geometry") else ways.get(ref, {}))
            if len(points) < 2:
                raise ValueError(f"Incomplete water relation/{relation['id']}, missing way/{ref}")
            (inner if role == "inner" else outer).append(LineString(points))
            members.append(ref)
        if not outer:
            raise ValueError(f"Water relation/{relation['id']} has no shoreline")
        for lines in (outer, inner):
            if lines and any(not part.is_empty for part in polygonize_full(unary_union(lines))[1:]):
                raise ValueError(f"Unclosed shoreline in water relation/{relation['id']}")
        area(relation, _relation_area(outer, inner))
        consumed.update(members)
    for way in ways.values():
        tags = way.get("tags", {})
        if _area(tags):
            if way["id"] in consumed:
                continue
            points = coords(way)
            if len(points) < 4 or points[0] != points[-1]:
                raise ValueError(f"Water way/{way['id']} has no closed shoreline")
            area(way, Polygon(points))
        elif tags.get("waterway") in CHANNELS:
            points = coords(way)
            if len(points) >= 2:
                length = LineString(points).length
                result.extend(
                    dict(feature, source_length_m=length)
                    for feature in _clipped_line_features(way, points, frame["clip"])
                )
    return sorted(result, key=lambda feature: feature["id"])
