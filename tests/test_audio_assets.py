"""Check shipped recordings and generated radio audio offline."""

import array
import hashlib
import json
from pathlib import Path
import sys
import unittest
import wave

from tools.create_audio_assets import RATE, car_radio


DIRECTORY = Path(__file__).resolve().parents[1] / "assets/audio"


class AudioAssetsTests(unittest.TestCase):
    def test_radio_loop_has_beeps_woofs_and_quiet_gaps(self):
        samples = car_radio()
        self.assertEqual((samples[0], samples[-1]), (0, 0))
        self.assertLess(max(map(abs, samples)), 32767)
        # Count upward zero crossings in loud 50 ms slices. A low woof
        # and a high beep should be distinguishable even on a mono speaker.
        size = RATE // 20
        pitches = []
        pauses = 0
        for i in range(0, len(samples) - size + 1, size):
            block = samples[i:i + size]
            peak = max(map(abs, block))
            if not peak:
                pauses += 1
            elif peak > 4000:
                pitches.append(20 * sum(a <= 0 < b for a, b in zip(block, block[1:])))
        self.assertTrue(any(80 <= hz <= 240 for hz in pitches))
        self.assertTrue(any(480 <= hz <= 720 for hz in pitches))
        self.assertGreater(pauses, len(pitches))

    def test_shipped_files_are_credited_and_match_manifest(self):
        manifest = json.loads((DIRECTORY / "sources.json").read_text())
        self.assertEqual(manifest["version"], 1)
        assets = manifest["assets"]
        names = [asset["file"] for asset in assets + manifest["originals"]]
        self.assertEqual(len(names), len(set(names)))
        self.assertEqual(set(names), {path.name for path in DIRECTORY.glob("*.wav")})
        self.assertIn("huh.wav", names)
        self.assertIn("intrigued.wav", names)
        credits = (DIRECTORY / "CREDITS.md").read_text()
        for asset in assets:
            with self.subTest(file=asset["file"]):
                self.assertEqual(Path(asset["file"]).name, asset["file"])
                clips = [asset]
                if "layer" in asset:
                    self.assertGreater(asset["layer"]["relative_peak"], 0)
                    clips.append(asset["layer"])
                for clip in clips:
                    source = manifest["sources"][clip["source"]]
                    self.assertTrue(source["used"])
                    self.assertIn(source["license"], ("CC0-1.0", "CC-BY-3.0"))
                    self.assertIn(source["page"], credits)
                    self.assertIn(source["license_url"], credits)
                    self.assertEqual(len(source["sha256"]), 64)
                path = DIRECTORY / asset["file"]
                self.assertEqual(hashlib.sha256(path.read_bytes()).hexdigest(), asset["sha256"])
                with wave.open(str(path), "rb") as wav:
                    self.assertEqual(wav.getnchannels(), 1)
                    self.assertEqual(wav.getsampwidth(), 2)
                    self.assertEqual(wav.getframerate(), 48000)
                    self.assertEqual(wav.getnframes(), asset["frames"])
                    self.assertGreater(wav.getnframes(), 0)
                    self.assertLessEqual(wav.getnframes(), 480000)
                    samples = array.array("h", wav.readframes(wav.getnframes()))
                if sys.byteorder != "little":
                    samples.byteswap()
                self.assertEqual(samples[0], 0)
                self.assertEqual(samples[-1], 0)
                self.assertGreater(max(abs(value) for value in samples), 1000)
                self.assertLess(max(abs(value) for value in samples), 32767)

    def test_original_effects_and_weather(self):
        manifest = json.loads((DIRECTORY / "sources.json").read_text())
        credits = (DIRECTORY / "CREDITS.md").read_text()
        self.assertEqual({clip["file"] for clip in manifest["originals"]},
                         {"rain.wav", "window_break.wav", "horn_car.wav", "horn_ural.wav", "horn_kei.wav"})
        for clip in manifest["originals"]:
            name = clip["file"]
            rain = name == "rain.wav"
            with self.subTest(file=name), wave.open(str(DIRECTORY / name), "rb") as wav:
                self.assertIn(name, credits)
                self.assertTrue(clip["edit"])
                self.assertEqual(hashlib.sha256((DIRECTORY / name).read_bytes()).hexdigest(), clip["sha256"])
                self.assertEqual(wav.getnchannels(), 2 if rain else 1)
                self.assertEqual(wav.getframerate(), 24000 if rain else 48000)
                self.assertEqual(wav.getsampwidth(), 2)
                self.assertEqual(wav.getnframes(), clip["frames"])
                self.assertLessEqual(wav.getnframes(), wav.getframerate() * (60 if rain else 10))
                samples = array.array("h", wav.readframes(wav.getnframes()))
                if sys.byteorder != "little":
                    samples.byteswap()
                self.assertEqual(len(samples), wav.getnchannels() * wav.getnframes())
                self.assertLess(max(map(abs, samples)), 32767)
                self.assertGreater(max(map(abs, samples)), 1000)
                if rain:
                    # Individual drops stand out well above the intervening patter.
                    rms = (sum(x*x for x in samples) / len(samples)) ** .5
                    self.assertGreater(max(map(abs, samples)), 8 * rms)
                elif name.startswith("horn_"):
                    self.assertLess(abs(samples[-1] - samples[0]), 1000)
                    block = wav.getframerate() // 20
                    for i in range(0, len(samples) - block + 1, block):
                        self.assertGreater(max(map(abs, samples[i:i+block])), 1000)
                else:
                    self.assertEqual((samples[0], samples[-1]), (0, 0))


if __name__ == "__main__":
    unittest.main()
