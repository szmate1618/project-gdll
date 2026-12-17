"""Regress layout and color changes in the offline vehicle texture filter."""
import unittest

import numpy as np
from PIL import Image

from src.vehicle_texture import filter_base_color, filter_photo_texture


class VehicleTextureTests(unittest.TestCase):
    def test_preserves_positions_of_thin_trim_and_small_lamp(self):
        source = np.full((128, 128, 3), [113, 174, 178], dtype=np.uint8)
        source[17:61, 43] = [12, 14, 17]
        source[82:86, 101:104] = [195, 32, 24]
        image = Image.fromarray(source)
        result = np.asarray(filter_photo_texture(image))
        np.testing.assert_array_equal(np.asarray(image), source)
        self.assertEqual(result.shape, (512, 512, 3))

        # Sample the original texel centers in the enlarged image.
        centers = result[2::4, 2::4].astype(int)
        np.testing.assert_array_equal(centers[:, :, 1] < 60, source[:, :, 1] < 60)
        red = centers[:, :, 0] - centers[:, :, 1] > 60
        np.testing.assert_array_equal(red, source[:, :, 0] > 180)

    def test_compresses_baked_light_without_creating_features(self):
        image = Image.new('RGB', (128, 128), (12, 57, 54))
        image.paste((120, 182, 180), (64, 0, 128, 128))
        result = np.asarray(filter_photo_texture(image))
        shadow = result[:, :160]
        highlight = result[:, -160:]
        self.assertTrue(np.all(shadow == shadow[0, 0]))
        self.assertTrue(np.all(highlight == highlight[0, 0]))
        self.assertGreater(shadow.mean(), 41)
        self.assertLess(highlight.mean(), 160)
        self.assertGreater(highlight.mean(), shadow.mean())

    def test_strength_and_source_contract(self):
        image = Image.new('RGB', (128, 128), (93, 154, 158))
        image.putpixel((39, 67), (16, 20, 21))
        expected = image.resize((512, 512), Image.Resampling.BICUBIC)
        self.assertEqual(filter_photo_texture(image, 0), expected)
        for value in (-0.1, 1.1, float('nan')):
            with self.assertRaises(ValueError):
                filter_photo_texture(image, value)
        for unsupported in (image.convert('RGBA'), image.resize((256, 256))):
            with self.assertRaises(ValueError):
                filter_photo_texture(unsupported)

    def test_lada_glass_shares_body_red_but_has_an_orange_reflection(self):
        image = Image.new('RGB', (32, 16), (176, 39, 54))
        image.paste((13, 13, 19), (15, 0, 17, 16))
        image.paste((211, 71, 33), (17, 1, 32, 5))
        result = filter_base_color('lada-2107', image)
        paint = result.getpixel((8, 10))
        glass = result.getpixel((23, 10))
        self.assertGreater(paint[0], paint[2])
        self.assertLess(glass[0], glass[2])
        self.assertLess(max(result.getpixel((15, 8))), min(glass))

    def test_kei_glass_tint_excludes_isolated_grey_wheel_pixels(self):
        image = Image.new('RGB', (32, 16), (112, 115, 114))
        image.paste((80, 80, 80), (1, 1, 15, 15))
        image.putpixel((24, 8), (80, 80, 80))
        result = filter_base_color('japanese-kei-truck-1990s', image)
        glass = result.getpixel((8, 8))
        rim = result.getpixel((24, 8))
        self.assertGreater(glass[2] - glass[0], 30)
        self.assertLess(max(rim) - min(rim), 10)
