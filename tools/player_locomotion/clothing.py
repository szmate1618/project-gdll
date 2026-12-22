#!/usr/bin/env python3
"""Cut fitted clothing and glove profiles from the player's packed bind pose."""
from __future__ import annotations

import argparse
import tomllib
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import zstandard

if __package__:
    from . import wardrobe
    from .prepare import INDICES, ROOT, VERTEX, VERTICES
else:
    import wardrobe
    from prepare import INDICES, ROOT, VERTEX, VERTICES

PLAYER = ROOT / "assets/player"

MATERIALS = ("canvas", "suede", "leather", "rubber", "webbing", "binding")


@dataclass(frozen=True)
class Skin:
    points: np.ndarray
    joints: np.ndarray
    weights: np.ndarray
    triangles: np.ndarray

    def influence(self, joint):
        return np.sum(np.where(self.joints == joint, self.weights, 0), axis=1)


def read_skin(path: Path) -> Skin:
    """Inverse of prepare.pack. Keep original bind points and integer joint percentages."""
    split = VERTICES * VERTEX.size
    size = split + 2 * INDICES
    planes = zstandard.decompress(path.read_bytes(), max_output_size=size)
    if len(planes) != size:
        raise ValueError("Unexpected player skin size")
    data = np.frombuffer(planes, np.uint8)
    vertices = data[:split].reshape(VERTEX.size, VERTICES).T.copy()
    points = vertices[:, :12].view("<f4").astype(float)
    joints, weights = vertices[:, 12:16], vertices[:, 16:20]
    triangles = data[split:].reshape(2, INDICES).T.copy().view("<u2").reshape(-1, 3)
    if (triangles.max() >= VERTICES or not np.isfinite(points).all()
            or np.any(weights.sum(axis=1) != 100) or np.any(joints >= 20)
            or np.any((joints == 0) & (weights > 0))):
        raise ValueError("Invalid player bind geometry")
    return Skin(points, joints, weights, triangles)


def unit(vectors):
    lengths = np.linalg.norm(vectors, axis=-1, keepdims=True)
    if np.any(lengths < 1e-10):
        raise ValueError("Degenerate clothing geometry")
    return vectors / lengths


def surface_normals(points, faces):
    a, b, c = points[faces].transpose(1, 0, 2)
    return unit(np.cross(b - a, c - a))


def shell_normals(points, faces):
    """Angle weighting avoids bias towards the long diagonals of triangulated quads."""
    normals = surface_normals(points, faces)
    smooth = np.zeros_like(points)
    for i in range(3):
        a, b, c = np.roll(faces, i, axis=1).T
        cosine = np.sum(unit(points[b] - points[a]) * unit(points[c] - points[a]), axis=1)
        np.add.at(smooth, a, normals * np.arccos(cosine.clip(-1, 1))[:, None])
    return unit(smooth)


def boundary(faces):
    edges = Counter(tuple(sorted((a, b))) for face in faces for a, b in zip(face, np.roll(face, -1)))
    if max(edges.values()) > 2:
        raise ValueError("Non-manifold garment")
    return {edge for edge, count in edges.items() if count == 1}


@dataclass(frozen=True)
class Glove:
    # Each source is a corner in the triangle-ordered bind mesh. Never bake
    # copies of the player's coordinates or override its animation weights.
    sources: np.ndarray
    offsets: np.ndarray
    thickness_scale: np.ndarray
    faces: np.ndarray
    materials: list[str]
    tips: np.ndarray
    # Ordered pairs of local wrist index and source forearm corner.
    cuff: list[tuple[int, int]]


def cuff_anchors(skin, side, ids, faces, strip):
    """Return matching loops of local glove and original forearm indices."""
    def edges(ring):
        return {tuple(sorted((a, b))) for a, b in zip(ring, np.roll(ring, -1))}

    rim = boundary(faces)
    wrist = sorted({v for edge in rim for v in edge})
    if len(wrist) != 8 or len(rim) != 8 or len(strip) != 16:
        raise ValueError("Expected one eight-sided wrist seam")

    # Match playerRig::Side::palmFrame. The bind fingers point 82 mm down
    # and 20 mm forward. Begin at +X of the closed fist's palm space.
    sign = 1 if side == 0 else -1
    points = skin.points[ids]
    radial = points[wrist] - points[wrist].mean(axis=0)
    across = unit(np.array([0., -.020, -.082]))
    angle = np.arctan2(-sign * radial[:, 0], sign * (radial @ across))
    loop = np.array(wrist)[np.argsort((angle + np.pi / 8) % (2 * np.pi))]
    if edges(loop) != rim:
        raise ValueError("Twisted wrist")

    # The arm vertex opposite each wrist edge is shared by its endpoints.
    # Choose one of the two consistent pairings for the entire loop. Picking
    # the closest point independently can reuse a forearm corner.
    anchors = {}
    for tri in strip:
        on_wrist = sorted(set(tri).intersection(ids))
        if len(on_wrist) == 2:
            anchors[tuple(on_wrist)] = next(i for i in tri if i not in on_wrist)
    if set(anchors) != edges(ids[loop]):
        raise ValueError("Forearm does not meet the wrist")
    arm = np.array([anchors[tuple(sorted((a, b)))] for a, b in zip(ids[loop], np.roll(ids[loop], -1))])
    if (len(set(arm)) != 8 or boundary(strip) != (edges(ids[loop]) | edges(arm))
            or np.any(skin.influence(8 + 5 * side)[arm] != 100)):
        raise ValueError("Invalid cuff anchors")
    arm = min((arm, np.roll(arm, 1)), key=lambda a: np.linalg.norm(skin.points[a] - points[loop]))
    return loop, arm


def cut_glove(skin: Skin, side: int, thickness: float) -> Glove:
    """Extract one hand and trace the adjacent forearm strip. Distances are metres."""
    weights = skin.influence(18 + side)[skin.triangles].sum(axis=1)
    # Match the whole-triangle cut in PlayerFistMesh, including the blended wrist.
    selected = skin.triangles[weights > 155]
    strip = skin.triangles[(weights > 0) & (weights <= 155)]
    if not len(selected) or not len(strip):
        raise ValueError("Missing hand or wrist")
    ids, inverse = np.unique(selected, return_inverse=True)
    faces = inverse.reshape(-1, 3)
    points = skin.points[ids]
    normals = shell_normals(points, faces)
    wrist, arm = cuff_anchors(skin, side, ids, faces, strip)
    sources = {point: i for i, point in enumerate(skin.triangles.ravel())}
    # Anchor inside the wrist strip, which is never subdivided by a sleeve.
    strip_indices = np.flatnonzero((weights > 0) & (weights <= 155))
    strip_sources = {point: 3 * i + k for i in strip_indices for k, point in enumerate(skin.triangles[i])}
    cuff = [(int(k), strip_sources[j]) for k, j in zip(wrist, arm)]

    # Round out the wrist and pad the back of the hand. Keep finger clearance
    # smaller than the palm, especially between adjacent fingertips.
    sign = 1 if side == 0 else -1
    centre = points[wrist].mean(axis=0)
    distance = centre[1] - points[:, 1]
    # In this bind pose the shorter thumb ends forward (+Z) of the palm.
    thumb_tip = (points[:, 2] - centre[2] > .077) & (distance > .078) & (distance < .100)
    fingers = (distance > .105) | thumb_tip
    scale = np.where(fingers, .58, 1.)
    padding = thickness * scale
    padding += .0015 * (normals[:, 0] * sign > .55) * ~fingers
    offsets = normals * padding[:, None]
    offsets[wrist] = unit(points[wrist] - centre) * (thickness + .002)
    offsets = offsets.round(6)
    face_normals = surface_normals(points, faces)
    if np.any(np.sum(surface_normals(points + offsets, faces) * face_normals, axis=1) <= 0):
        raise ValueError("Glove thickness inverts a face")
    materials = []
    for face, normal in zip(faces, face_normals[:, 0] * sign):
        reach = distance[face].mean()
        if reach > .123 or thumb_tip[face].any():
            materials.append("rubber")
        elif reach > .096 or normal < -.35:
            materials.append("leather")
        else:
            materials.append("suede" if normal > .6 else "canvas")
    # Expose complete distal segments, including the shorter, forward thumb.
    tips = (thumb_tip | (distance > .145))[faces].any(axis=1)
    return Glove(np.array([sources[i] for i in ids]), offsets, scale, faces, materials, tips, cuff)


def cuff_profile(length, thickness):
    """Distance up the forearm, extra radius and material of each band, in metres."""
    return [
        (length, 0, "rubber"),
        (length - .002, thickness + .002, "rubber"),
        (length - .007, thickness + .002, "leather"),
        (length - .010, thickness + .002, "binding"),
        (length - .012, thickness + .003, "rubber"),
        (.017, thickness + .003, "webbing"),
        (.014, thickness + .002, "rubber"),
        (0, thickness + .002, "canvas"),
    ]


def grip_profiles():
    """Widths, depths, their growth per metre of fabric, and exposed tip segments."""
    palm = [
        (0, .029, .021, "canvas"), (1, .033, .024, "canvas"),
        (2, .041, .022, "canvas"), (2.60, .044, .020, "suede"),
        (2.70, .044, .020, "leather"), (3, .044, .017, "rubber"),
        (4, .039, .012, "leather"),
    ]
    finger = [
        (0, 1.03, 1.12, "leather"), (1, 1, 1.08, "rubber"),
        (1.18, 1, 1.09, "rubber"), (1.82, .96, 1, "suede"),
        (2, .95, 1, "leather"), (2.16, .95, 1, "leather"),
        (2.85, .85, .9, "canvas"), (3, .84, .87, "leather"),
        (3.72, .78, .77, "rubber"), (4, .54, .5, "rubber"),
    ]
    yield [(t, w, h, 1., 1., color, False) for t, w, h, color in palm]
    # Digits are scaled by the actual finger radius at draw time. Pad the
    # backs more than the sides, relative to a typical 10.6 mm finger.
    yield [(t, w, h, .32 / .0106, .72 / .0106, color, t > 2) for t, w, h, color in finger]


def generate(skin: Skin, pattern: dict) -> str:
    thickness_mm, cuff_mm = pattern.get("thickness_mm"), pattern.get("cuff_mm")
    if (type(thickness_mm) not in (int, float) or type(cuff_mm) not in (int, float)
            or not 0.5 <= thickness_mm <= 3. or not 34 <= cuff_mm <= 65):
        raise ValueError("Expected 0.5–3 mm thickness and 34–65 mm cuff")
    palette = pattern.get("colors")
    if not isinstance(palette, dict) or set(palette) != set(MATERIALS):
        raise ValueError(f"Expected colors for {', '.join(MATERIALS)}")
    thickness = thickness_mm / 1000
    gloves = [cut_glove(skin, i, thickness) for i in range(2)]
    lines = [
        "// Generated by tools/player_locomotion/clothing.py. Distances in metres.",
        "#pragma once",
        "#include <glm/glm.hpp>",
        "#include <string_view>",
        "",
        "namespace viewer::gloves {",
        f"inline constexpr float padding = {thickness:.6f}f;",
    ]

    def vector(v):
        return "{" + ",".join(f"{x:.6f}f" if x else "0" for x in v) + "}"

    def array(name, entries, columns=1):
        lines.append(f"inline constexpr {name}[] = {{")
        for i in range(0, len(entries), columns):
            lines.append("    " + ", ".join(entries[i:i + columns]) + ",")
        lines.append("};")

    lines += [
        "enum Material { " + ", ".join(MATERIALS) + " };",
        "struct Style { std::string_view name; float thickness; bool fingerless; glm::vec3 colors[6]; };",
    ]
    colors = ", ".join(wardrobe.rgb(palette[k], k) for k in MATERIALS)
    styles = ['{"work", padding, false, {' + colors + '}}']
    for name, style in pattern.get("styles", {}).items():
        mm = style.get("mm")
        if (not name.isascii() or not name.isalpha() or name in {"work", *wardrobe.BITS}
                or type(mm) not in (int, float) or not .5 <= mm <= 3):
            raise ValueError(f"Invalid glove style or thickness: {name}")
        shell, grip = [wardrobe.rgb(style.get(k), name) for k in ("shell", "grip")]
        colors = ", ".join([shell, shell, grip, grip, shell, grip])
        tips = "true" if name == "fingerless" else "false"
        styles.append(f'{{"{name}", {mm / 1000:.6f}f, {tips}, {{{colors}}}}}')
    array("Style styles", styles)
    lines.append("struct Band { float distance, padding; Material material; };")
    array("Band cuff", [f"{{{s:.6f}f, {p:.6f}f, {c}}}" for s, p, c in cuff_profile(cuff_mm / 1000, thickness)])
    lines.append("struct Section { float along, width, depth, widthScale, depthScale; Material material; bool tip; };")
    for name, profile in zip(("palm", "digit"), grip_profiles()):
        array(f"Section {name}", [
            f"{{{t:.2f}f, {w:.6f}f, {d:.6f}f, {sw:.6f}f, {sd:.6f}f, {c}, {str(tip).lower()}}}"
            for t, w, d, sw, sd, c, tip in profile])

    lines += [
        "struct Point { unsigned short source; glm::vec3 offset; float scale; };",
        "struct Panel { unsigned char corners[3]; Material material; bool tip; };",
        "struct Anchor { unsigned short wrist, forearm; };",
    ]
    for name, glove in zip(("left", "right"), gloves):
        array(f"Point {name}Points", [f"{{{i},{vector(v)},{scale:.2f}f}}"
              for i, v, scale in zip(glove.sources, glove.offsets, glove.thickness_scale)], 2)
        array(f"Panel {name}Panels", [f"{{{{{a},{b},{c}}},{m},{str(bool(tip)).lower()}}}"
              for (a, b, c), m, tip in zip(glove.faces, glove.materials, glove.tips)], 4)
        array(f"Anchor {name}Rim", [f"{{{a},{b}}}" for a, b in glove.cuff], 8)
    lines += ["} // namespace viewer::gloves", ""]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--skin", type=Path, default=PLAYER / "skin.gdp")
    parser.add_argument("--pattern", type=Path, default=PLAYER / "work_gloves.toml")
    parser.add_argument("--output", type=Path, default=PLAYER / "work_gloves.hpp")
    parser.add_argument("--wardrobe", type=Path, default=PLAYER / "wardrobe.toml")
    args = parser.parse_args()
    try:
        skin = read_skin(args.skin)
        with args.pattern.open("rb") as stream:
            pattern = tomllib.load(stream)
        data = generate(skin, pattern)
        body_path = args.output.with_name("wardrobe.hpp")
        if args.output == body_path:
            raise ValueError("The glove output must be distinct from wardrobe.hpp")
        with args.wardrobe.open("rb") as stream:
            settings = tomllib.load(stream)
        if set(pattern.get("styles", {})) & {"reversedcap", *settings.get("hats", {})}:
            raise ValueError("Gloves and hats must have distinct names")
        body = wardrobe.generate(skin, shell_normals(skin.points, skin.triangles), settings)
        args.output.write_text(data, encoding="utf-8", newline="\n")
        body_path.write_text(body, encoding="utf-8", newline="\n")
    except (ValueError, OSError, zstandard.ZstdError) as exc:
        parser.error(str(exc))
    print(f"Generated gloves at {args.output} and clothing at {body_path}")


if __name__ == "__main__":
    main()
