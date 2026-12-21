"""Lossless single-frame map storage. Manifests keep the original GLB identity."""
from __future__ import annotations

import hashlib
from pathlib import Path
import tempfile


def compressed_path(path: Path) -> Path:
    return path.with_suffix(path.suffix + ".zst")


def verify_map(packed: Path, size: int, expected: str) -> None:
    import zstandard as zstd

    digest = hashlib.sha256()
    remaining = size
    try:
        with packed.open("rb") as stream:
            header = zstd.get_frame_parameters(stream.read(18))
            if header.content_size != size or not header.has_checksum:
                raise ValueError(f"Incorrect Zstandard frame for {packed}")
            stream.seek(0)
            decoder = zstd.ZstdDecompressor().decompressobj()
            while chunk := stream.read(65536):
                if decoder.eof:
                    raise ValueError(f"Trailing data after compressed map: {packed}")
                decoded = decoder.decompress(chunk)
                remaining -= len(decoded)
                if remaining < 0:
                    raise ValueError(f"Compressed map exceeds declared size: {packed}")
                digest.update(decoded)
    except zstd.ZstdError as error:
        raise ValueError(f"Invalid compressed map {packed}: {error}") from error
    if not decoder.eof or decoder.unused_data or remaining or digest.hexdigest() != expected:
        raise ValueError(f"Compressed map does not match the published GLB: {packed}")


def compress_map(source: Path, packed: Path) -> None:
    """Write into staging, then decode and verify every byte before publishing."""
    import zstandard as zstd

    size = source.stat().st_size
    with source.open("rb") as stream, packed.open("xb") as target:
        if stream.read(4) != b"glTF" or not 20 <= size <= 0xffffffff:
            raise ValueError(f"Expected a binary glTF map: {source}")
        stream.seek(0)
        zstd.ZstdCompressor(level=3, write_checksum=True).copy_stream(stream, target, size=size)
    with source.open("rb") as stream:
        verify_map(packed, size, hashlib.file_digest(stream, "sha256").hexdigest())


def prepare_map(source: Path) -> Path:
    target = compressed_path(source)
    with tempfile.TemporaryDirectory(prefix=".map-zstd-", dir=source.parent) as tmp:
        staged = Path(tmp) / target.name
        compress_map(source, staged)
        staged.replace(target)
    return target
