"""Offline vehicle base colors for the muted town palette.

The image filters operate in 8-bit sRGB without depending on UV coordinates.
Solid materials use the same swatches converted to linear glTF factors.
"""
import numpy as np
from PIL import Image
from scipy.ndimage import binary_opening, gaussian_filter, label, maximum_filter, minimum_filter

from .vehicle_wheels import ALLOY, RUBBER, grade_wheel_atlas


REFERENCE = 'volkswagen-golf-mk1-1983'
PHOTO_TEXTURES = {
    'toyota-corolla-1999': 'Body_baseColor.jpeg',
    'volkswagen-golf-v-2006': 'Body_baseColor.png',
    'mercedes-benz-s-500-1995': 'Body_baseColor.jpeg',
    'suzuki-grand-vitara-2000': 'Body_baseColor.jpeg',
    'volvo-v70': 'volvo_baseColor.jpeg',
}

# Median side glass sampled from the Golf Mk1. Material names are scoped
# to the source vehicle, since several authors used numbered defaults.
GLASS = (82, 106, 129)
TRIM = (43, 46, 53)
LAMP = (207, 204, 185)
STOP = (151, 59, 57)
AMBER = (195, 122, 59)
FIAT_MATERIALS = {
    'fiat_126p': (177, 115, 77), 'fiat_126p_flat': (145, 130, 102),
    'fiat_126p.003': ALLOY, 'windows.002': GLASS, 'windows.003': GLASS,
    'black': TRIM, 'black.004': TRIM, 'black.006': TRIM, 'tire.002': RUBBER,
    'chrome.003': ALLOY, 'chrome.004': ALLOY, 'silver_matte.001': ALLOY,
    'lights_front': LAMP, 'ligts_front_strong': LAMP, 'lights_direction': AMBER,
    'lights_stop': STOP, 'steel.003': ALLOY,
}
SOLID_MATERIALS = {
    'lada-2107': {'.001': TRIM, '.005': ALLOY},
    'opel-corsa-b': {
        'Main_Color': (104, 145, 169), 'Plastic_Parts': TRIM, 'Lights_Front': LAMP,
        'Glass': GLASS, 'Lights_Back': STOP, 'material_0': AMBER,
        'Chrome': ALLOY, 'Ruber_Tires': RUBBER,
    },
    'volkswagen-passat-b8': {
        'material': (92, 104, 119), 'material_1': LAMP, 'material_2': ALLOY,
        'material_3': GLASS, 'material_4': LAMP, 'material_5': TRIM,
        'material_6': LAMP, 'material_7': STOP, 'material_8': TRIM, 'material_9': RUBBER,
    },
    'suzuki-swift-2024': {'Color_A05': (154, 164, 173), 'Window glass': GLASS, 'Tire rubber': RUBBER},
}


def solid_base_color(slug: str, material: str) -> list[float] | None:
    palette = FIAT_MATERIALS if slug.startswith('fiat-126p-maluch-') else SOLID_MATERIALS.get(slug, {})
    color = palette.get(material)
    if color is None:
        return None
    rgb = np.asarray(color) / 255.0
    return np.where(rgb <= 0.04045, rgb / 12.92, ((rgb + 0.055) / 1.055) ** 2.4).tolist()


def _mix(a, b, weight):
    return a + (b - a) * weight


def _ramp(values, low, high):
    t = np.clip((values - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def _blur(values, sigma):
    return gaussian_filter(values, sigma, axes=(0, 1), mode='nearest')


def _town_colors(rgb, luma, detail, saturation):
    # Compress baked lighting and keep some of the contrast across thin trim.
    tone = np.interp(luma, [0, 12, 24, 44, 80, 140, 200, 255],
                           [10, 23, 39, 62, 90, 127, 162, 210])
    return tone + saturation * (rgb - luma) + [-2, 0, 4] + 0.32 * detail


def _grade(rgb):
    red, green, blue = np.split(rgb, 3, axis=2)
    luma = 0.26 * red + 0.62 * green + 0.12 * blue
    detail = luma - _blur(luma, 3.8)
    result = _town_colors(rgb, luma, detail, 0.77)

    # Saturated turquoise paint spans almost the entire brightness range
    # on the Corolla. Keep its hue distinct from cooler glass reflections.
    cyan = _ramp((green + blue) * 0.5 - red, 21, 39) * _ramp(green - blue, -13, -1)
    teal = [85, 123, 119] + 0.22 * (luma - 90) + 0.78 * np.clip(detail, -48, 18)
    result = _mix(result, teal, 0.96 * cyan)

    # Favor cool midtones surrounded by similar colors.
    cool = _ramp(blue - red, 1, 15) * _ramp(green - blue, -18, -2)
    cool *= _ramp(luma, 53, 92) * (1 - _ramp(luma, 151, 200)) * (1 - cyan)
    glass = np.clip(0.36 * cool + 1.52 * _blur(cool, 6), 0, 1)
    glass *= (1 - cyan ** 2) * _ramp(luma, 33, 67)
    blue_grey = GLASS + 0.22 * (luma - 105) + 0.04 * detail
    result = _mix(result, blue_grey, 0.96 * glass)

    # Lift detail in deep shadow (especially rims) without lifting every
    # isolated dark line on a bright panel.
    shadow = 1 - _ramp(_blur(luma, 8.4), 15, 28)
    lifted = np.interp(luma, [0, 10, 15, 21, 30, 44, 100, 255],
                             [14, 24, 36, 68, 124, 150, 165, 220])
    return _mix(result, lifted + [0, 2, 6], 0.97 * shadow).astype(np.float32)


def _bilateral(rgb):
    """Smooth similar colors in a 7×7 window on the enlarged image."""
    height, width, _ = rgb.shape
    padded = np.pad(rgb, ((3, 3), (3, 3), (0, 0)), mode='edge')
    total = np.zeros_like(rgb)
    weights = np.zeros_like(rgb[:, :, :1])
    for dy in range(-3, 4):
        for dx in range(-3, 4):
            row, col = 3 + dy, 3 + dx
            neighbor = padded[row:row + height, col:col + width]
            distance = (dx * dx + dy * dy) / 1.72 ** 2
            difference = np.mean((neighbor - rgb) ** 2, axis=2, keepdims=True) / 12 ** 2
            weight = np.exp(-0.5 * (distance + difference))
            total += weight * neighbor
            weights += weight
    return total / weights


def filter_photo_texture(image: Image.Image, strength: float = 1.0, *, slug=None) -> Image.Image:
    """Return a separate 4× PNG-ready image. Zero strength gives bicubic scaling alone."""
    if image.size != (128, 128) or image.mode != 'RGB' or 'transparency' in image.info:
        raise ValueError('Expected an opaque 128×128 RGB vehicle texture')
    if not 0 <= strength <= 1:
        raise ValueError('Filter strength must be between 0 and 1')

    enlarged = image.resize((512, 512), Image.Resampling.BICUBIC)
    if strength == 0:
        return enlarged
    source = np.asarray(enlarged, dtype=np.float32)
    smooth = _bilateral(_grade(source))

    # Bound sharpening by the nearby extrema to avoid halos along trim.
    sharpened = smooth + 1.5 * (smooth - _blur(smooth, 2.4))
    low = minimum_filter(smooth, size=(9, 9, 1))
    high = maximum_filter(smooth, size=(9, 9, 1))
    graded = np.clip(sharpened, low, high)
    grade_wheel_atlas(slug, graded)
    filtered = _mix(source, graded, strength)
    return Image.fromarray(np.rint(filtered).clip(0, 255).astype(np.uint8))


def _lada_glass(red, green, blue):
    # The glass shares a red swatch with the body. Only the panes contain
    # broad orange reflections bounded by dark trim.
    regions, count = label(((red > 105) & (red > 2 * green) & (blue < 80))[:, :, 0])
    orange = (red > 200) & (green > 60) & (green < 105) & (blue < 54)
    highlights = np.bincount(regions[orange[:, :, 0]], minlength=count + 1)
    panes = highlights > 0.1 * np.bincount(regions.ravel(), minlength=count + 1)
    panes[0] = False
    return panes[regions][:, :, None]


def _glass_weight(slug, red, green, blue, luma):
    # Use the authored colors to distinguish glass from similarly bright paint.
    if slug == 'lada-2107':
        return _lada_glass(red, green, blue)
    if slug == 'skoda-octavia-2001':
        # Isolate broad lilac panes from noisy silver paint and reflections.
        pane = _blur(_ramp(blue - green, 6, 10), 4)
        return _ramp(pane, 0.16, 0.35) * _ramp(luma, 110, 169)
    if slug == 'opel-astra-2008':
        return _ramp(green - red, 2, 12) * _ramp(green - blue, 0, 9)
    if slug == 'japanese-kei-truck-1990s':
        # The truck samples a continuous grey gradient for its glass.
        # Remove isolated grey pixels in the wheel and body photos.
        neutral = (red == green) & (green == blue) & (luma > 10)
        return binary_opening(neutral, structure=np.ones((5, 5, 1)))
    if slug == 'ford-focus-2005':
        cool = _ramp(_blur(blue - red, 2), 5, 12)
        return cool * _ramp(luma, 3, 25) * (1 - _ramp(luma, 145, 190))
    return None


def filter_base_color(slug: str, image: Image.Image) -> Image.Image:
    """Grade one diffuse map, including its original glass and paint detail."""
    if slug in PHOTO_TEXTURES:
        return filter_photo_texture(image, slug=slug)
    rgba = image.convert('RGBA')
    rgb = np.asarray(rgba, dtype=np.float32)[:, :, :3]
    red, green, blue = np.split(rgb, 3, axis=2)
    luma = 0.26 * red + 0.62 * green + 0.12 * blue
    result = _town_colors(rgb, luma, luma - _blur(luma, 1.5), 0.62)
    if slug == 'skoda-octavia-2001':
        # Deepen the light grey tires and trim without dulling the silver body.
        result *= 0.56 + 0.44 * _ramp(luma, 60, 185)
    glass = _glass_weight(slug, red, green, blue, luma)
    if glass is not None:
        reflection = np.clip(0.19 * (luma - 120), -16, 12)
        result = _mix(result, GLASS + reflection, glass)
    grade_wheel_atlas(slug, result)
    filtered = Image.fromarray(np.rint(result).clip(0, 255).astype(np.uint8))
    if 'A' in image.getbands() or 'transparency' in image.info:
        filtered.putalpha(rgba.getchannel('A'))
    return filtered
