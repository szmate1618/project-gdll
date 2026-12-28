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
        names = [asset["file"] for asset in assets]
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


if __name__ == "__main__":
    unittest.main()
