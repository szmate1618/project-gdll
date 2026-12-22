"""Cut the body into reusable, skinned panels in the player's upright bind pose."""
from __future__ import annotations

from dataclasses import dataclass

import numpy as np

if __package__:
    from . import headwear
else:
    import headwear


# Outer layers take priority. A long trouser leg covers the sock above the ankle.
SLOTS = {
    "elbowpads": "elbows", "kneepads": "knees", "balaclava": "head",
    "tshirt": "shirt", "longsleeve": "shirt", "underwear": "bottoms",
    "shorts": "bottoms", "jeans": "bottoms", "trousers": "bottoms", "socks": "feet",
}
BITS = {name: 1 << i for i, name in enumerate(SLOTS)}


@dataclass
class Pattern:
    # Each new point interpolates two earlier points. The originals are the
    # skin's control points. Shared edges always reuse the exact same cut.
    cuts: list[tuple[int, int, float]]
    # Per source triangle, a list of (coverage bits, triangle) pairs.
    panels: list[list[tuple[int, tuple[int, int, int]]]]
    normals: np.ndarray
    coverage: np.ndarray


def heights(settings):
    limits = {
        "waist": (970, 1040), "short_sleeve": (1240, 1290),
        "underwear": (730, 780), "shorts": (560, 700), "ankle": (110, 150),
        "socks": (180, 315), "eye_bottom": (1650, 1665), "eye_top": (1690, 1715),
        "knee_bottom": (390, 440), "knee_top": (535, 555),
        "elbow_bottom": (1080, 1120), "elbow_top": (1200, 1225),
    }
    for key, (low, high) in limits.items():
        value = settings.get(key)
        if type(value) is not int or not low <= value <= high:
            raise ValueError(f"Expected {key} height in {low}–{high} mm")
    return {key: value / 1000 for key, value in settings.items() if key in limits}


def cut_body(skin, normals, settings):
    h = heights(settings)
    # The arm can be beside the torso at exactly the same height. Use joint
    # regions to isolate it before cutting horizontal hems. The last forearm
    # strip belongs to the hand generator, including the end of a long sleeve.
    def weight(*joints):
        return sum(skin.influence(j) for j in joints)[skin.triangles]

    hand = weight(18, 19).sum(axis=1) > 0
    arm = weight(7, 8, 12, 13).sum(axis=1) > 150
    head = weight(3, 15).min(axis=1) >= 55
    body_heights = ("waist", "underwear", "shorts", "ankle", "socks", "knee_top", "knee_bottom")
    arm_heights = ("short_sleeve", "elbow_top", "elbow_bottom")
    eye_heights = ("eye_bottom", "eye_top")
    ys = list(skin.points[:, 1])
    cuts = []
    edges = {}

    def intersection(a, b, y):
        a, b = sorted((a, b))
        key = (a, b, y)
        if key not in edges:
            t = (y - ys[a]) / (ys[b] - ys[a])
            edges[key] = len(ys)
            cuts.append((a, b, t))
            ys.append(y)
        return edges[key]

    def split(polygon, y):
        if not min(ys[v] for v in polygon) < y < max(ys[v] for v in polygon):
            return [polygon]
        low, high = [], []
        for a, b in zip(polygon, polygon[1:] + polygon[:1]):
            if ys[a] <= y:
                low.append(a)
            if ys[a] >= y:
                high.append(a)
            if (ys[a] - y) * (ys[b] - y) < 0:
                cut = intersection(a, b, y)
                low.append(cut)
                high.append(cut)
        return [low, high]

    shirts = BITS["tshirt"] | BITS["longsleeve"]
    pants = BITS["jeans"] | BITS["trousers"]

    def cover(i, y, z):
        if hand[i]:
            return 0
        if head[i]:
            # Only the two front cheek-to-brow quads expose character paint.
            if h["eye_bottom"] < y < h["eye_top"] and z.min() > .130:
                return 0
            return BITS["balaclava"]
        if arm[i]:
            mask = shirts if y > h["short_sleeve"] else BITS["longsleeve"]
            if h["elbow_bottom"] < y < h["elbow_top"] and z.mean() < -.079:
                mask |= BITS["elbowpads"]
            return mask
        if y > h["waist"]:
            return shirts
        mask = pants if y > h["ankle"] else 0
        if y > h["shorts"]:
            mask |= BITS["shorts"]
        if y > h["underwear"]:
            mask |= BITS["underwear"]
        if y < h["socks"]:
            mask |= BITS["socks"]
        if h["knee_bottom"] < y < h["knee_top"] and z.mean() > -.06:
            mask |= BITS["kneepads"]
        return mask

    panels = []
    for i, tri in enumerate(skin.triangles):
        heights_here = () if hand[i] else eye_heights if head[i] else arm_heights if arm[i] else body_heights
        polygons = [tri.tolist()]
        for key in heights_here:
            polygons = [part for poly in polygons for part in split(poly, h[key])]
        pieces = []
        for poly in polygons:
            mask = cover(i, sum(ys[v] for v in poly) / len(poly), skin.points[tri, 2])
            for a, b in zip(poly[1:], poly[2:]):
                pieces.append((mask, (poly[0], a, b)))
        panels.append(pieces)

    # Fit the original vertices first. Cuts then stay on the displaced
    # triangle, including at a hem passing close to a knee or elbow vertex.
    coverage = np.zeros(len(skin.points), dtype=np.uint16)
    for tri, pieces in zip(skin.triangles, panels):
        for mask, _ in pieces:
            coverage[tri] |= mask
    directions = np.rint(normals * 127).astype(np.int8)
    x, y, _ = skin.points.T
    directions[y < .005, 1] = 0  # Keep soles on the floor.
    # The upper legs meet within 4 mm of the midline at the inseam.
    directions[(abs(x) < .012) & (y > .76) & (y < .85), 0] = 0
    return Pattern(cuts, panels, directions, coverage)


def rgb(value, name):
    if (not isinstance(value, list) or len(value) != 3
            or any(type(x) is not int or not 0 <= x <= 255 for x in value)):
        raise ValueError(f"Expected three RGB bytes for {name}")
    return "{" + ",".join(f"{x / 255:.6f}f" for x in value) + "}"


def generate(skin, normals, settings):
    pattern = cut_body(skin, normals, settings.get("cut", {}))
    # First-person grips follow a solved arm. Transfer the same cut heights
    # to fractions of shoulder-to-elbow and elbow-to-wrist (player_rig.hpp).
    h = heights(settings["cut"])
    shoulder, elbow, wrist = 1.425, 1.167, .895
    garments = settings.get("garments", {})
    if set(garments) != set(BITS):
        raise ValueError(f"Expected garments: {', '.join(BITS)}")
    # Match the order of control points from the decoded triangle stream.
    order = 2166136261
    for i in skin.triangles.flat:
        order = ((order ^ int(i)) * 16777619) & 0xffffffff
    lines = [
        "// Generated by tools/player_locomotion/clothing.py. Distances in metres.",
        "#pragma once",
        '#include "player_clothing.hpp"',
        "",
        "namespace viewer::wardrobe {",
        f"inline constexpr unsigned order = {order}u;",
        f"inline constexpr float sleeveEnd = {(shoulder - h['short_sleeve']) / (shoulder - elbow):.6f}f;",
        f"inline constexpr float padStart = {(shoulder - h['elbow_top']) / (shoulder - elbow):.6f}f;",
        f"inline constexpr float padEnd = {(elbow - h['elbow_bottom']) / (elbow - wrist):.6f}f;",
        "inline constexpr Garment garments[] = {",
    ]
    for name, bit in BITS.items():
        garment = garments[name]
        mm = garment.get("mm")
        if type(mm) not in (int, float) or not 0 < mm <= (16 if name.endswith("pads") else 8):
            raise ValueError(f"Invalid clearance for {name}")
        color = rgb(garment.get("rgb"), name)
        lines.append(f'    {{"{name}", Garment::{SLOTS[name]}, {bit}, {mm / 1000:.6f}f, {color}}},')
    lines += [
        "};",
        "struct Fit { signed char x, y, z; unsigned short coverage; };",
        "struct Cut { unsigned short a, b; float t; };",
        "struct Panel { unsigned short face, coverage, a, b, c; };",
    ]

    def array(name, entries, columns):
        lines.append(f"inline constexpr {name}[] = {{")
        for i in range(0, len(entries), columns):
            lines.append("    " + ", ".join(entries[i:i + columns]) + ",")
        lines.append("};")

    array("Fit points", [f"{{{x},{y},{z},{m}}}" for (x, y, z), m in
                         zip(pattern.normals, pattern.coverage)], 5)
    array("unsigned short coverage", [str(p[0][0]) for p in pattern.panels], 20)
    array("Cut cuts", [f"{{{a},{b},{t:.9f}f}}" for a, b, t in pattern.cuts], 4)
    array("Panel panels", [f"{{{i},{mask},{a},{b},{c}}}" for i, pieces in enumerate(pattern.panels)
                           if len(pieces) > 1 for mask, (a, b, c) in pieces], 4)
    lines += [
        "struct HatPoint { short x, y, z; }; // Millimetres in the bind pose.",
        "struct HatFace { unsigned char a, b, c, accent; };",
        "struct Hat { std::string_view name; const HatPoint* points; const HatFace* faces;",
        "             unsigned count; glm::vec3 colors[2]; };",
    ]
    hats = headwear.hats(skin)
    colors = settings.get("hats", {})
    if set(colors) != set(hats) - {"reversedcap"}:
        raise ValueError("Expected one palette per hat, shared by both baseball caps")
    items = []
    for name, hat in hats.items():
        palette = colors["baseballcap" if name == "reversedcap" else name]
        main = rgb(palette.get("rgb"), name)
        accent = rgb(palette.get("accent"), name) if hat.accent.any() else main
        array(f"HatPoint {name}Points", [f"{{{x},{y},{z}}}" for x, y, z in hat.points], 6)
        array(f"HatFace {name}Faces", [f"{{{a},{b},{c},{int(trim)}}}"
                                      for (a, b, c), trim in zip(hat.faces, hat.accent)], 7)
        items.append(f'{{"{name}", {name}Points, {name}Faces, {len(hat.faces)}, {{{main}, {accent}}}}}')
    array("Hat hats", items, 1)
    lines += ["} // namespace viewer::wardrobe", ""]
    return "\n".join(lines)
