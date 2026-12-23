"""Preserve recoverable originals even when a filesystem rejects rollback."""
from pathlib import Path
import hashlib
import tempfile
import unittest
from unittest.mock import patch

from src.map_compression import compressed_path, verify_map
from src.map_publication import publish_files
from src.prepared_map import prepared_path


class MapPublicationTests(unittest.TestCase):
    def test_map_update_refreshes_existing_binary_or_preserves_the_whole_publication(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            target, staged = root / "level.glb", root / "pending.glb"
            binary = prepared_path(target)
            binary.write_bytes(b"old")
            staged.write_bytes(b"glTF" + bytes(range(32)))
            with patch("src.map_publication.BAKER", staged), patch("src.map_publication.stage_binary_map") as bake:
                bake.side_effect = lambda source, output, tool: output.write_bytes(source.read_bytes() + b"cache")
                publish_files({target: staged}, map_path=target)
                self.assertEqual(binary.read_bytes(), target.read_bytes() + b"cache")
                previous = {path: path.read_bytes() for path in (target, binary, compressed_path(target))}
                staged.write_bytes(b"glTF" + bytes(range(64)))
                bake.side_effect = ValueError("invalid scene")
                with self.assertRaisesRegex(ValueError, "invalid scene"):
                    publish_files({target: staged}, map_path=target)
                for path, data in previous.items():
                    self.assertEqual(path.read_bytes(), data)

    def test_map_and_verified_zstd_frame_publish_and_roll_back_together(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            target, staged = root / "town.glb", root / "pending.glb"
            packed = compressed_path(target)
            original = b"glTF" + bytes(range(256)) * 300
            staged.write_bytes(original)
            publish_files({target: staged}, map_path=target)
            self.assertEqual(target.read_bytes(), original)
            digest = hashlib.sha256(original).hexdigest()
            verify_map(packed, len(original), digest)
            frame = packed.read_bytes()
            for bad in (frame[:-1], frame + frame, frame + b"x"):
                corrupt = root / "corrupt.glb.zst"
                corrupt.write_bytes(bad)
                with self.assertRaises(ValueError):
                    verify_map(corrupt, len(original), digest)

            staged.write_bytes(original + b"changed")
            replace = Path.replace

            def fail_frame(path, destination):
                if destination == packed:
                    raise OSError("frame publication failure")
                return replace(path, destination)

            with patch.object(Path, "replace", fail_frame), self.assertRaises(OSError):
                publish_files({target: staged}, map_path=target)
            self.assertEqual(target.read_bytes(), original)
            self.assertEqual(packed.read_bytes(), frame)

    def test_existing_binary_cannot_be_left_stale_without_baker(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            target, staged = root / "level.glb", root / "pending.glb"
            target.write_bytes(b"old map")
            prepared_path(target).write_bytes(b"old scene")
            staged.write_bytes(b"glTF" + bytes(range(32)))
            with patch("src.map_publication.BAKER", root / "absent"), self.assertRaisesRegex(ValueError, "prepare_map"):
                publish_files({target: staged}, map_path=target)
            self.assertEqual(target.read_bytes(), b"old map")
            self.assertEqual(prepared_path(target).read_bytes(), b"old scene")
            self.assertFalse(compressed_path(target).exists())

    def test_incomplete_rollback_retains_backups_and_restores_other_files(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            staging = root / "staging"
            staging.mkdir()
            pending = {}
            for name in ("map.glb", "map.navmesh", "report.json"):
                target = root / name
                target.write_bytes(b"previous " + name.encode())
                source = staging / name
                source.write_bytes(b"new " + name.encode())
                pending[target] = source
            replace = Path.replace

            def fail_publication_and_one_restore(path, destination):
                if destination == root / "report.json":
                    raise OSError("publication failure")
                if path.parent.parent.name.startswith(".map-backup-") and destination == root / "map.navmesh":
                    raise OSError("rollback failure")
                return replace(path, destination)

            with patch.object(Path, "replace", fail_publication_and_one_restore):
                with self.assertRaisesRegex(RuntimeError, "previous files retained in"):
                    publish_files(pending)
            self.assertEqual((root / "map.glb").read_bytes(), b"previous map.glb")
            self.assertEqual((root / "report.json").read_bytes(), b"previous report.json")
            backups = list(root.glob(".map-backup-*"))
            self.assertEqual(len(backups), 1)
            self.assertEqual((backups[0] / "1/map.navmesh").read_bytes(), b"previous map.navmesh")

    def test_rollback_preserves_companions_with_same_basename(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "osm").mkdir()
            first, second, last = root / "trees.json", root / "osm/trees.json", root / "last.json"
            for path, content in [(first, b"first"), (second, b"second"), (last, b"last")]:
                path.write_bytes(content)
            pending = {}
            for i, path in enumerate([first, second, last]):
                source = root / f"pending-{i}"
                source.write_bytes(b"replacement")
                pending[path] = source
            replace = Path.replace

            def fail_last(path, destination):
                if destination == last:
                    raise OSError("publication failure")
                return replace(path, destination)

            with patch.object(Path, "replace", fail_last):
                with self.assertRaises(OSError):
                    publish_files(pending)
            self.assertEqual(first.read_bytes(), b"first")
            self.assertEqual(second.read_bytes(), b"second")
