"""Bake the original Swift lamp assemblies onto its simplified body.

The source parts are white. Their shapes and reflector divisions supply the
stencils for the editable lamp layer. Only the layer and projection are needed
when building runtime levels.
"""
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import (binary_closing, binary_dilation, binary_erosion,
                           binary_fill_holes, distance_transform_edt)

from .vehicle_assets import components
from .vehicle_texture import AMBER, LAMP, SOLID_MATERIALS
from .zombie_lod import accessor_array, numeric_attribute

SWIFT = 'suzuki-swift-2024'
LAMP_LAYER = Path(__file__).resolve().parents[1] / 'assets/vehicles/swift-lamps.png'
SIZE = (512, 256)
SCALE = 4  # Supersample the stencils and their narrow borders.
TOP_M, HEIGHT_M = .86, 1.56  # Vertical extent of the fitted body map.


def _project(positions):
    # Unfold each corner at 45 degrees so the lenses wrap around the fenders.
    # Left and right share artwork. Front and rear occupy opposite halves.
    x, y, z = positions.T
    u = .5 + np.sign(z) * np.maximum(np.abs(z) - np.abs(x), 0) / 3.86
    return np.column_stack((u, (TOP_M - y) / HEIGHT_M))


def swift_body_uv(positions, faces):
    """Keep the internal shell, rims and spoiler on blank paint in every LoD."""
    uv = np.zeros((len(positions), 2), dtype=np.float32)
    for group in components(positions, faces):
        x, y, z = positions[group].T
        high_stop = y.min() > .68 and np.abs(x).max() < .11 and z.min() > 1.4
        if z.min() < -1.65 or z.max() > 1.72 or high_stop:
            uv[group] = _project(positions[group])
    return uv


def swift_body_texture():
    with Image.open(LAMP_LAYER) as layer:
        if layer.mode != 'RGBA' or layer.size != SIZE:
            raise ValueError('Expected a 512×256 Swift lamp layer with alpha')
        body = Image.new('RGB', SIZE, SOLID_MATERIALS[SWIFT]['Color_A05'])
        body.paste(layer, mask=layer.getchannel('A'))
        return body


def _stencils(document, binary):
    # A source material may also be used for windows, wheels or front trim.
    # Select by assembly in the fitted frame before projecting its right half.
    size = tuple(n * SCALE for n in SIZE)
    masks = {'head': {}, 'fog': {}, 'rear': {}}
    for part in document['meshes'][0]['primitives']:
        name = document['materials'][part['material']]['name']
        vertices = numeric_attribute(document, binary, part['attributes']['POSITION'])
        faces = accessor_array(document, binary, part['indices']).reshape(-1, 3)
        triangles = vertices[faces]
        x, y, z = triangles.mean(axis=1).T
        for assembly, names, region in (
            ('head', ('Color_M08', 'Color_M02', 'Color_M03', 'Color_M04', 'Color_M05',
                      'Color_M00', 'Color_M01'), (x > .46) & (z < -1.36) & (y > -.06)),
            ('fog', ('Color_M09', 'Color_M00', 'Color_M07'), (x > .55) & (z < -1.60) & (y < -.16)),
            ('rear', ('material_17', 'Color_A05', 'Color_A06', 'Color_M05'), (x > 0) & (z > 1.40)),
        ):
            if name not in names:
                continue
            if not region.any():
                raise ValueError(f'Missing Swift {assembly} lamp part {name}')
            # The wheel contact plane moved 7 mm during the original reduction.
            # Account for that difference only when projecting the stencils.
            points = triangles[region].reshape(-1, 3) + [0, .007, 0]
            pixels = _project(points) * size
            image = Image.new('1', size)
            draw = ImageDraw.Draw(image)
            for triangle in pixels.reshape(-1, 3, 2):
                draw.polygon(list(map(tuple, triangle)), fill=1)
            masks[assembly][name] = np.asarray(image)
    return masks


def _headlights(rgb, parts, depth, height):
    # Chrome bowls, pale running-light strip, projector lens and amber corner.
    rgb[depth > 0] = (60, 70, 83)
    rgb[depth > 10] = (131, 143, 154)
    outer = parts['Color_M02']
    rgb[outer] = (98, 110, 120) + np.clip((.19 - height[outer, None]) * 360, -12, 28)
    bowl = parts['Color_M03']
    rgb[bowl] = (93, 104, 116)
    inset = binary_erosion(bowl, iterations=3)
    rgb[inset] = (164, 178, 189) + np.clip((.086 - height[inset, None]) * 850, -53, 43)
    strip = parts['Color_M05'] | parts['Color_M04']
    rgb[binary_dilation(strip, iterations=3)] = (75, 82, 91)
    rgb[strip] = (225, 224, 205)
    lens = parts['Color_M00'] & (height < .144)
    rgb[binary_dilation(lens, iterations=9)] = (48, 57, 70)
    rgb[binary_dilation(lens, iterations=5)] = (85, 98, 110)
    rgb[lens] = (194, 204, 205)
    rgb[parts['Color_M00'] & ~lens] = (228, 231, 219)
    rgb[parts['Color_M01'] & (height > .16)] = AMBER


def _fog_lights(rgb, parts, depth, height):
    rgb[depth > 0] = (44, 50, 59)
    rgb[depth > 10] = (63, 69, 75)
    rgb[parts['Color_M00']] = (25, 33, 40)
    lens = parts['Color_M07']
    rgb[lens] = (108, 119, 131)
    inset = binary_erosion(lens, iterations=5)
    rgb[inset] = LAMP + np.clip((-.264 - height[inset, None]) * 1300, -40, 15)


def _rear_lights(rgb, parts, depth, height):
    rgb[depth > 0] = (91, 42, 49)
    center = depth > 11
    rgb[center] = (141, 51, 55) + np.clip((height[center, None] - .33) * 250, -26, 20)
    rim = center & (depth < 22)
    rgb[rim] = (170, 62, 55) + np.clip((height[rim, None] - .33) * 210, -14, 19)
    for name, color in [('Color_A05', (183, 70, 56)), ('Color_A06', (175, 54, 49)),
                        ('Color_M05', (204, 199, 177))]:
        band = parts[name]
        rgb[binary_dilation(band, iterations=4)] = (84, 44, 52)
        rgb[binary_erosion(band, iterations=2)] = color
        rgb[band & ~np.roll(band, 6, axis=0)] = np.add(color, 21)


def bake_lamp_layer(document, binary):
    """Rasterize the fitted, unmerged original into an antialiased RGBA layer."""
    masks = _stencils(document, binary)
    canvas = np.zeros((SIZE[1] * SCALE, SIZE[0] * SCALE, 4), dtype=np.uint8)
    for name, paint, border in [('head', _headlights, (49, 54, 62)),
                                ('fog', _fog_lights, (49, 54, 62)),
                                ('rear', _rear_lights, (60, 38, 47))]:
        parts = masks[name]
        # Restrict the distance field and edge filters to the assembly bounds.
        silhouette = np.logical_or.reduce(list(parts.values()))
        rows, cols = np.nonzero(silhouette)
        top, left = max(0, rows.min() - 12), max(0, cols.min() - 12)
        box = np.s_[top:rows.max() + 13, left:cols.max() + 13]
        inside = binary_fill_holes(binary_closing(silhouette[box], iterations=3))
        depth = distance_transform_edt(inside)
        height = TOP_M - (np.arange(inside.shape[0]) + top) * HEIGHT_M / len(canvas)
        patch = canvas[box]
        rgb = patch[:, :, :3]
        paint(rgb, {key: mask[box] for key, mask in parts.items()}, depth,
              np.broadcast_to(height[:, None], inside.shape))
        rgb[inside & (depth < 8)] = border
        patch[inside, 3] = 255
    return Image.fromarray(canvas).resize(SIZE, Image.Resampling.LANCZOS)
