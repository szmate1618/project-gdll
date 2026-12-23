"""Publish a standalone runtime scene beside the original, fingerprinted GLB."""
from __future__ import annotations

import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BAKER = ROOT / "build" / ("prepare_map.exe" if os.name == "nt" else "prepare_map")
if os.name == "nt" and not BAKER.is_file():
    BAKER = BAKER.parent / "Release" / BAKER.name


def prepared_path(source: Path) -> Path:
    return source.with_suffix(source.suffix + ".gdmap")


def verify_prepared_map(path: Path, source_hash: str) -> None:
    import zstandard as zstd

    invalid = f"Stale or corrupt prepared map: {path}. Rerun tools/prepare_runtime_assets.py"
    with path.open("rb") as stream:
        header = stream.read(72)
        remaining = path.stat().st_size - 72 - 64
        if header != b"GDMAP002" + source_hash.encode("ascii") or not 0 < remaining <= 512 << 20:
            raise ValueError(invalid)
        checksum = hashlib.sha256(header)
        try:
            length = zstd.frame_content_size(stream.read(min(18, remaining)))
            if not 0 < length <= 1024 << 20:
                raise ValueError(f"Invalid prepared map size: {path}")
            stream.seek(len(header))
            decoder = zstd.ZstdDecompressor().decompressobj()
            while remaining:
                chunk = stream.read(min(65536, remaining))
                if not chunk or decoder.eof:
                    raise ValueError(invalid)
                remaining -= len(chunk)
                checksum.update(chunk)
                length -= len(decoder.decompress(chunk))
                if length < 0:
                    raise ValueError(f"Prepared map exceeds declared size: {path}")
            if not decoder.eof or decoder.unused_data or length:
                raise ValueError(f"Incomplete prepared map: {path}")
            if stream.read(65) != checksum.hexdigest().encode("ascii"):
                raise ValueError(invalid)
        except zstd.ZstdError as error:
            raise ValueError(f"Invalid prepared map: {path}") from error


def stage_binary_map(source: Path, staged: Path, baker: Path = BAKER) -> None:
    """The native encoder checks the decoded scene before publication."""
    try:
        subprocess.run([baker, source, staged], check=True, capture_output=True, text=True)
    except subprocess.CalledProcessError as error:
        raise ValueError(f"Cannot prepare {source}. {error.stderr.strip()}") from error
    with source.open("rb") as stream:
        verify_prepared_map(staged, hashlib.file_digest(stream, "sha256").hexdigest())


def prepare_binary_map(source: Path, baker: Path = BAKER) -> Path:
    target = prepared_path(source)
    with tempfile.TemporaryDirectory(prefix=".map-bake-", dir=source.parent) as tmp:
        staged = Path(tmp) / target.name
        stage_binary_map(source, staged, baker)
        staged.replace(target)
    return target
