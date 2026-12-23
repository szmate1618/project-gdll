"""Offline wheel finishes and component selection for the vehicle fleet."""
import numpy as np

from .vehicle_assets import components


RUBBER = (33, 35, 40)
ALLOY = (146, 150, 154)


def rolling_wheel_faces(slug, positions, faces):
    """Isolate complete LOD0 road wheels, including the Ural's detached fittings.

    Both selected sources use a single atlas. Select whole connected parts
    across UV seams so the axle ends, fenders and transverse spare stay put.
    """
    truck = slug == 'ural-4320'
    if not truck and slug != 'volkswagen-golf-mk1-1983':
        raise ValueError('No rolling wheel fit for ' + slug)
    selected = np.zeros(len(positions), dtype=bool)
    wheels = {}
    size = [.390, 1.213, 1.260] if truck else [.195, .606, .606]
    groups = components(positions, faces)
    for group in groups:
        part = positions[group]
        low, high = part.min(axis=0), part.max(axis=0)
        if low[1] > -.679 or (low[0] < .55 and high[0] > -.55):
            continue
        center = (low + high) / 2
        axle = np.searchsorted([0., 1.789] if truck else [0.], center[2])
        key = (axle, center[0] > 0)
        if key in wheels or not np.allclose(high - low, size, atol=.002):
            raise ValueError('Unexpected road wheel in ' + slug)
        wheels[key] = center
        selected[group] = True
    if len(wheels) != (6 if truck else 4):
        raise ValueError('Incomplete road wheels in ' + slug)
    if truck:
        # The hub and inflation line are separate islands on each outer face.
        # Measure from the loaded axle height, below the tire's bounds center.
        for group in groups:
            part = positions[group]
            if part[:, 0].min() < 1.13 and part[:, 0].max() > -1.13:
                continue
            if any(np.all(np.hypot(part[:, 1] + .097, part[:, 2] - center[2]) < .25)
                   for center in wheels.values()):
                selected[group] = True
    return selected[faces].all(axis=1)

# Footprints of the wheel faces in the graded base-color atlases, in pixels
# from top left. One patch often feeds all wheels. Some UVs squash the face.
# Each entry gives center, radii, fraction occupied by the rim and the sRGB
# levels of a deep recess and a lit spoke in that particular photograph.
_FACES = {
    ('toyota-corolla-1999', 512, 512): [(411, 369, 42, 42, .53, 20, 118)],
    ('volkswagen-golf-v-2006', 512, 512): [(410, 360, 46, 46, .74, 6, 131)],
    ('mercedes-benz-s-500-1995', 512, 512): [(126, 384, 37, 37, .82, 12, 208)],
    ('volvo-v70', 512, 512): [(420, 384, 36, 36, .76, 35, 155)],
    ('suzuki-grand-vitara-2000', 512, 512): [(125, 63, 60, 60, .75, 12, 190)],
    ('ford-focus-2005', 1024, 1024): [(107.4, 759.3, 12.5, 12.5, .69, 17, 179)],
    ('lada-2107', 256, 256): [(155, 158, 98, 98, .97, 60, 111)],
    ('opel-astra-2008', 1024, 1024): [(47, 792, 55, 55, .67, 12, 134)],
    ('skoda-octavia-2001', 1024, 1024): [(620, 914, 56, 56, .72, 53, 176),
                                         (500, 890, 58, 58, .72, 53, 176)],
    ('japanese-kei-truck-1990s', 256, 128): [(229, 73.5, 10.8, 8.4, .65, 65, 160)],
    ('ural-4320', 1024, 1024): [(918, 916, 102, 102, .49, 39, 120)],
}


def _ramp(value, low, high):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def _rubber(luma, midpoint):
    # Keep the tread relief even on light grey tires. Roll off the bright
    # flecks of paint and sky at the edge of the small photographs.
    return RUBBER + (24 * np.tanh((luma - midpoint) / 28))[..., None]


def grade_wheel_atlas(slug, rgb):
    """Adjust the working RGB array in place before making smaller levels."""
    height, width = rgb.shape[:2]
    key = slug, width, height
    for x, y, rx, ry, rim, dark, light in _FACES.get(key, ()):
        left, top = max(0, int(x - 1.1 * rx)), max(0, int(y - 1.1 * ry))
        patch = rgb[top:int(y + 1.1 * ry + 1), left:int(x + 1.1 * rx + 1)]
        v, u = np.ogrid[:patch.shape[0], :patch.shape[1]]
        radius = np.hypot((u + left + .5 - x) / rx, (v + top + .5 - y) / ry)

        # Map brightness, preserving the original spokes, bolts and lettering.
        luma = patch @ [0.26, 0.62, 0.12]
        if np.ptp(luma[radius < rim]) < 8:
            continue
        level = (luma - dark) / (light - dark)
        tone = np.interp(level, [-1, 0, 1, 3], [-.12, 0, 1, 1.2])
        metal = np.array(ALLOY) - 128 * (1 - tone[..., None])
        shoulder = (radius > rim) & (radius < 1)
        rubber = _rubber(luma, np.median(luma[shoulder]) - 5)
        rubber += (15 * np.exp(-((radius - .88) / .057) ** 2))[..., None]
        sidewall = _ramp(radius, rim - .045, rim + .045)[..., None]
        finish = metal + (rubber - metal) * sidewall
        patch += (finish - patch) * (1 - _ramp(radius, .97, 1.05))[..., None]

    # Only these two atlases dedicate a separate strip to the tread. Other
    # models reuse paint or trim pixels there.
    if key == ('lada-2107', 256, 256):
        rgb[:, :60] = _rubber(rgb[:, :60].mean(axis=2), 63)
    if key == ('ural-4320', 1024, 1024):
        rgb[707:815, 798:] = _rubber(rgb[707:815, 798:].mean(axis=2), 60)


# The six solid-color cars use separate material slots for rubber and metal
# or share them with trim. Measured in the fitted chassis frame, in meters:
# hub height relative to the pivot, front and rear Z, tire radius, rim slot.
# The Swift is still one white primitive at this point in preparation.
_SOLID = {
    'opel-corsa-b': (-.37, -1.13, 1.23, .30, 'Chrome'),
    'fiat-126p-maluch-basic': (-.40, -1.05, .88, .28, 'silver_matte.001'),
    'fiat-126p-maluch-flat': (-.40, -1.03, .87, .28, 'silver_matte.001'),
    'fiat-126p-maluch-tuned': (-.38, -1.02, .92, .295, 'silver_matte.001'),
    # Left and right hubs are staggered by 37 mm. Use the axle midpoints
    # so both the donor and the grounded tires fit the selection cylinders.
    'volkswagen-passat-b8': (-.304, -1.509, 1.272, .376, 'material_2'),
    'suzuki-swift-2024': (-.35, -1.16, 1.30, .33, 'Color_A05'),
}


# Flat, octagonal tires with both faces on a single photographic patch.
PHOTO_WHEELS = frozenset({
    'toyota-corolla-1999', 'volkswagen-golf-v-2006', 'mercedes-benz-s-500-1995',
    'volvo-v70', 'suzuki-grand-vitara-2000', 'japanese-kei-truck-1990s',
})

# These already have complete textured wheel shells. Keep their tread and
# rim together instead of projecting the face onto a replacement tire.
ATLAS_WHEELS = frozenset({'ford-focus-2005', 'opel-astra-2008', 'skoda-octavia-2001'})


def _solid_parts(slug, material, positions, faces, tint, tires, metal):
    y0, front, rear, radius, rim = _SOLID[slug]
    if material not in (rim, 'Ruber_Tires', 'tire.002', 'material_9', 'black.004', 'black.006'):
        return
    x, y, z = positions.T
    height = (y - y0) / radius
    distance = np.hypot(height, (z - np.where(z < 0, front, rear)) / radius)
    # Test whole connected parts. The exhaust, seats and inner shell share
    # wheel colors and can extend partway into a wheel's bounding cylinder.
    for part in components(positions, faces):
        if len(part) < 3 or np.abs(x[part]).min() < .24:
            continue
        outer = distance[part].max()
        if material == rim and outer < .83:
            metal[part] = True
        elif material in ('black.004', 'black.006') and 1.16 < outer < 1.4:
            # The Fiats have separate wheel well liners.
            tint[part] *= .68
        elif outer < 1.20 and distance[part].min() > .48 and (material != rim or material == 'Color_A05'):
            tires[part] = True

    shade = .64 + .36 * _ramp(distance[tires], .68, .90)
    shade *= 1 - .44 * _ramp(height[tires], .35, 1)
    tint[tires] *= shade[:, None]
    # Each wheel has its own outer plane. Darken the recessed metal.
    for left in (True, False):
        for forward in (True, False):
            mask = metal & ((x < 0) == left) & ((z < 0) == forward)
            if not mask.any():
                continue
            lateral = np.abs(x[mask])
            depth = (lateral.max() - lateral) / radius
            tint[mask] *= (1 - .65 * _ramp(depth, 0, .18))[:, None]
    if material == 'Color_A05':
        # The Swift rims sample the plain paint in its lamp map.
        tint[metal] *= [.89, .82, .77]


def wheel_finish(slug, material, positions, faces, *, near=False):
    """Return linear RGB multipliers, tire triangles and separate rim triangles."""
    tint = np.ones_like(positions)
    tires = np.zeros(len(positions), dtype=bool)
    metal = np.zeros(len(positions), dtype=bool)
    if slug in _SOLID:
        _solid_parts(slug, material, positions, faces, tint, tires, metal)
    elif any(key[0] == slug for key in _FACES):
        # Shade the upper and inner surfaces of each detached wheel only,
        # including both rear axles of the Ural. Its loaded OI-25 is 1.213 m high.
        max_height = 1.27 if slug == 'ural-4320' else 1.2
        for indices in components(positions, faces):
            part = positions[indices]
            low, high = part.min(axis=0), part.max(axis=0)
            width, height, length = high - low
            if low[1] > -.52 or width < .05 or not .46 <= height <= max_height or abs(length - height) > .12:
                continue
            x, y, _ = part.T
            up = (y - low[1]) / height
            inset = (np.abs(x).max() - np.abs(x)) / width
            shade = 1 - .5 * _ramp(inset, .35, 1)
            # On rotating shells the upper arch shadow would orbit the axle.
            if not (near and slug in ATLAS_WHEELS):
                shade *= 1 - .38 * _ramp(up, .68, 1)
            tint[indices] *= shade[:, None]
            if slug in PHOTO_WHEELS or slug in ATLAS_WHEELS or slug == 'lada-2107':
                tires[indices] = True
    return tint, tires[faces].all(axis=1), metal[faces].all(axis=1)
