"""Regression checks for the fitted rig mesh and articulated grip patterns."""
from dataclasses import replace
from itertools import product
import tomllib
import unittest

import numpy as np

from tools.player_locomotion import clothing, headwear, wardrobe


class PlayerClothingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.skin = clothing.read_skin(clothing.PLAYER / "skin.gdp")
        with (clothing.PLAYER / "work_gloves.toml").open("rb") as stream:
            cls.pattern = tomllib.load(stream)
        with (clothing.PLAYER / "wardrobe.toml").open("rb") as stream:
            cls.settings = tomllib.load(stream)
        cls.normals = clothing.shell_normals(cls.skin.points, cls.skin.triangles)
        cls.body = wardrobe.cut_body(cls.skin, cls.normals, cls.settings["cut"])

    def test_published_gloves_match_skin_and_pattern(self):
        generated = clothing.generate(self.skin, self.pattern)
        self.assertEqual((clothing.PLAYER / "work_gloves.hpp").read_text(encoding="utf-8"), generated)
        self.assertEqual(set(self.pattern["styles"]),
                         {"leather", "tactical", "gardening", "rubber", "winter", "fingerless"})

    def test_published_clothing_matches_skin_and_pattern(self):
        generated = wardrobe.generate(self.skin, self.normals, self.settings)
        self.assertEqual((clothing.PLAYER / "wardrobe.hpp").read_text(encoding="utf-8"), generated)

    def test_hat_shapes(self):
        hats = headwear.hats(self.skin)
        self.assertEqual(set(hats), {"baseballcap", "reversedcap", "watchcap", "tophat", "beanie", "beret", "fedora"})
        for name, hat in hats.items():
            with self.subTest(hat=name):
                self.assertLessEqual(len(hat.points), 256)
                self.assertEqual(len(hat.faces), len(hat.accent))
                self.assertFalse(clothing.boundary(hat.faces))
                a, b, c = hat.points[hat.faces].transpose(1, 0, 2)
                normal = np.cross(b - a, c - a)
                self.assertTrue(np.all(np.linalg.norm(normal, axis=1) > 0))
                self.assertGreater((a * normal).sum(), 0)
                self.assertGreater(hat.points[:, 1].max(), 1800)
                # Leave the face opening clear even for the low watch cap.
                front = hat.points[:, 2] > 130
                self.assertGreater(hat.points[front, 1].min(), 1695)
        cap, back = hats["baseballcap"], hats["reversedcap"]
        np.testing.assert_array_equal(cap.faces, back.faces)
        np.testing.assert_array_equal(cap.points[:, 1], back.points[:, 1])
        np.testing.assert_array_equal(cap.points[:, 0], -back.points[:, 0])
        self.assertLessEqual(np.ptp(cap.points[:, 2] + back.points[:, 2]), 1)
        self.assertGreater(cap.points[:, 2].max(), 245)
        self.assertLess(back.points[:, 2].min(), -115)

    def test_continuous_panels_and_coverage(self):
        points = list(self.skin.points)
        bones = [set(j[w > 0]) for j, w in zip(self.skin.joints, self.skin.weights)]
        for a, b, t in self.body.cuts:
            self.assertTrue(0 < t < 1)
            bones.append(bones[a] | bones[b])
            self.assertLessEqual(len(bones[-1]), 4)
            points.append((1 - t) * points[a] + t * points[b])
        masks, faces = zip(*(piece for parts in self.body.panels for piece in parts))
        faces = np.array(faces)
        self.assertFalse(clothing.boundary(faces))
        triangles = np.array(points)[faces]
        centers = triangles.mean(axis=1)

        def covered(name):
            return (np.array(masks) & wardrobe.BITS[name]) != 0

        for name in wardrobe.BITS:
            x = centers[covered(name), 0]
            self.assertLess(x.min(), 0, name)
            self.assertGreater(x.max(), 0, name)
        for name in ("tshirt", "longsleeve", "shorts", "underwear", "jeans", "trousers", "socks"):
            self.assertFalse(np.any(covered(name) & (np.abs(centers[:, 0]) > .26) & (centers[:, 1] < .90)))
        self.assertTrue(np.all(covered("longsleeve")[covered("tshirt")]))
        self.assertTrue(np.all(covered("shorts")[covered("underwear")]))
        self.assertTrue(np.all(covered("jeans")[covered("shorts")]))
        self.assertTrue(np.array_equal(covered("jeans"), covered("trousers")))
        self.assertTrue(np.any(covered("socks") & ~covered("jeans")))
        self.assertTrue(np.all(centers[covered("kneepads"), 2] > -.09))
        self.assertTrue(np.all(centers[covered("elbowpads"), 2] < -.045))
        # A single opening at eye height on the front, with the back covered.
        eye = (centers[:, 1] > 1.656) & (centers[:, 1] < 1.706)
        exposed = centers[eye & ~covered("balaclava")]
        self.assertTrue(len(exposed) and np.all(exposed[:, 2] > .13))

    def test_outfit_offsets_preserve_winding_and_floor(self):
        # Test all legal layer combinations on the original triangles. Every
        # new point is a convex interpolation within one of these triangles.
        options = [[None] + [k for k, s in wardrobe.SLOTS.items() if s == slot]
                   for slot in sorted(set(wardrobe.SLOTS.values()))]
        offsets = {name: np.where(self.body.coverage & bit, self.settings["garments"][name]["mm"], 0)
                   for name, bit in wardrobe.BITS.items()}
        offsets[None] = np.zeros(len(self.skin.points))
        normals = clothing.surface_normals(self.skin.points, self.skin.triangles)
        for outfit in product(*options):
            mm = np.maximum.reduce([offsets[k] for k in outfit])
            points = self.skin.points + self.body.normals / 127 * mm[:, None] / 1000
            displaced = clothing.surface_normals(points, self.skin.triangles)
            self.assertTrue(np.all(np.sum(displaced * normals, axis=1) > 0), outfit)
            self.assertAlmostEqual(points[:, 1].min(), self.skin.points[:, 1].min())

    def test_bad_cut_and_palette(self):
        for group, values in (("cut", {"shorts": 800}), ("garments", {"socks": {"rgb": [1], "mm": 2}})):
            settings = dict(self.settings)
            settings[group] = dict(settings[group], **values)
            with self.assertRaises(ValueError):
                wardrobe.generate(self.skin, self.normals, settings)

    def test_hand_shells_and_forearm_anchors(self):
        for side in (0, 1):
            glove = clothing.cut_glove(self.skin, side, .002)
            source = self.skin.triangles.ravel()[glove.sources]
            # Every rigid finger appears once, with the original joint binding.
            hand = self.skin.influence(18 + side)
            self.assertTrue(set(np.flatnonzero(hand == 100)).issubset(source))
            self.assertTrue(np.all(hand[source] > 0))
            self.assertEqual(len(set(source)), len(source))
            self.assertEqual(len(glove.faces), len(glove.materials))
            self.assertIn("rubber", glove.materials)
            self.assertIn("suede", glove.materials)
            pts = self.skin.points[source]
            # Thumb and longest finger point in different directions.
            for tip in (pts[:, 1].argmin(), pts[:, 2].argmax()):
                for face, material, exposed in zip(glove.faces, glove.materials, glove.tips):
                    if tip in face:
                        self.assertEqual(material, "rubber")
                        self.assertTrue(exposed)
            a, b, c = pts[glove.faces].transpose(1, 0, 2)
            outward = np.cross(b - a, c - a)
            change = glove.offsets[glove.faces].mean(axis=1)
            self.assertTrue(np.all((change * outward).sum(axis=1) > 0))
            # The only free edges are the eight that meet the cuff.
            wrist, forearm = np.array(glove.cuff).T
            edges = {tuple(sorted(pair)) for pair in zip(wrist, np.roll(wrist, 1))}
            self.assertEqual(clothing.boundary(glove.faces), edges)
            anchors = self.skin.triangles.ravel()[forearm]
            self.assertEqual(len(set(anchors)), 8)
            self.assertTrue(np.all(self.skin.influence(8 + 5 * side)[anchors] == 100))
            self.assertTrue(np.all(np.linalg.norm(self.skin.points[anchors] - pts[wrist], axis=1) > .065))

    def test_fit_range_and_profiles(self):
        thin, thick = [clothing.generate(self.skin, dict(self.pattern, thickness_mm=t, cuff_mm=c))
                       for t, c in ((.5, 34), (3., 65))]
        self.assertNotEqual(thin, thick)
        for profile in clothing.grip_profiles():
            rows = np.array([s[:3] for s in profile])
            self.assertEqual((rows[0, 0], rows[-1, 0]), (0, 4))
            self.assertTrue(np.all(np.diff(rows[:, 0]) > 0))
            self.assertTrue(np.all(rows[:, 1:] > 0))

    def test_reject_broken_seam_and_bad_pattern(self):
        skin = self.skin
        wrist = skin.influence(18)[skin.triangles].sum(axis=1)
        damaged = replace(skin, triangles=np.delete(skin.triangles, np.flatnonzero(wrist == 55)[0], axis=0))
        with self.assertRaisesRegex(ValueError, "wrist"):
            clothing.generate(damaged, self.pattern)
        for settings in (dict(cuff_mm=80), dict(thickness_mm=0),
                         dict(colors=dict(self.pattern["colors"], canvas=[0, 0, 256]))):
            with self.assertRaises(ValueError):
                clothing.generate(skin, dict(self.pattern, **settings))


if __name__ == "__main__":
    unittest.main()
