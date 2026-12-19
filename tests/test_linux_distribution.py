"""Exercise the training inputs and merge without a map, display or LLVM install."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from tools.build_linux_distribution import train


class TrainingTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.training = self.root / "training"
        self.training.mkdir()
        (self.training / "godollo_viewer").touch()
        self.profile = self.root / "game.profdata"
        self.profile.write_bytes(b"previous")
        (self.root / "stale.profraw").touch()

    def run_workload(self, command, *, env=None, check, cwd=None):
        self.assertTrue(check)
        if command[1] == "merge":
            _, _, option, destination, *inputs = command
            self.assertEqual(option, "-o")
            self.assertEqual([p.read_bytes() for p in inputs], [b"street", b"damaged", b"server", b"visibility"])
            destination.write_bytes(b"merged")
            return

        raw = Path(env["LLVM_PROFILE_FILE"])
        if command[1] == "fixtures":
            label = b"setup"
            fixtures = command[3]
            fixtures.mkdir()
            for count in (500, 5000):
                (fixtures / f"{count}.sav").write_text(str(count))
        elif "--benchmark-walk" in command:
            self.assertIn("--fixed-step", command)
            self.assertNotEqual(Path(command[0]).parent, self.training)
            save = command[command.index("--window-save") + 1]
            self.assertEqual(save.parent, Path(command[0]).parent)
            self.assertEqual(command[command.index("--doodad-save") + 1].parent, save.parent)
            if save.exists():
                self.assertEqual(save.read_text(), "5000")
                label = b"damaged"
            else:
                label = b"street"
        elif command[1] == "server":
            self.assertEqual(command[3].read_text(), "500")
            self.assertEqual(command[4], "100000")
            label = b"server"
        else:
            self.assertEqual(command[0].name, "benchmark_zombie_visibility")
            label = b"visibility"
        raw.write_bytes(label)

    def test_only_fresh_training_workloads_are_merged(self):
        with patch("subprocess.run", side_effect=self.run_workload):
            train(self.training, self.root / "map.glb", "llvm-profdata", self.profile)
        self.assertEqual(self.profile.read_bytes(), b"merged")

    def test_missing_counters_stop_training_before_merge(self):
        def missing_profile(command, **kwargs):
            if command[1] == "fixtures":
                self.run_workload(command, **kwargs)

        with patch("subprocess.run", side_effect=missing_profile):
            with self.assertRaisesRegex(RuntimeError, "No profile recorded for street"):
                train(self.training, self.root / "map.glb", "llvm-profdata", self.profile)
        self.assertEqual(self.profile.read_bytes(), b"previous")
