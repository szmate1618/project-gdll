"""Publish a validated map and its generated companions with rollback on error."""
from __future__ import annotations

from collections.abc import Callable
from pathlib import Path
import shutil
import tempfile

from .map_compression import compress_map, compressed_path
from .prepared_map import BAKER, prepared_path, stage_binary_map


def publish_files(pending: dict[Path, Path], *, map_path: Path | None = None,
                  check_inputs: Callable[[], None] | None = None) -> None:
    """Replace staged files, restoring previous outputs if replacement fails.

    Callers validate staged geometry before entering here. In-place updaters
    can recheck their inputs after compression, baking and rollback copies.
    Staging and backups share the output filesystem so each replace is atomic;
    the set of replacements is not a crash-safe filesystem transaction.
    """
    directory = next(iter(pending)).parent
    scratch = Path(tempfile.mkdtemp(prefix=".map-backup-", dir=directory))
    retain_backups = False
    try:
        if map_path is not None:
            packed = scratch / "validated.glb.zst"
            compress_map(pending[map_path], packed)
            pending = {**pending, compressed_path(map_path): packed}
            # In-place geometry updates must refresh an existing binary scene too.
            binary = prepared_path(map_path)
            if binary not in pending and binary.is_file():
                if not BAKER.is_file():
                    raise ValueError(f"Build prepare_map to refresh the existing binary scene: {binary}")
                staged = scratch / binary.name
                stage_binary_map(pending[map_path], staged, BAKER)
                pending[binary] = staged
        backups = {}
        for index, path in enumerate(pending):
            # Prepared layers can have the same basename in different folders
            # (e.g. the active and OSM tree manifests). Keep originals distinct.
            backup = scratch / str(index) / path.name if path.exists() else None
            if backup is not None:
                backup.parent.mkdir()
                shutil.copy2(path, backup)
            backups[path] = backup
        if check_inputs is not None:
            check_inputs()
        published = []
        try:
            for path, staged in pending.items():
                staged.replace(path)
                published.append(path)
        except Exception as error:
            for path in reversed(published):
                backup = backups[path]
                try:
                    if backup is None:
                        path.unlink(missing_ok=True)
                    else:
                        backup.replace(path)
                except OSError:
                    retain_backups = True
            if retain_backups:
                raise RuntimeError(f"Map publication failed and rollback was incomplete; previous files retained in {scratch}") from error
            raise
    finally:
        if not retain_backups:
            shutil.rmtree(scratch)
