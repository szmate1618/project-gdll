"""Select the same zombie GLBs for offline baking and runtime packaging."""
from __future__ import annotations

import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

from .map_publication import publish_files

ROOT = Path(__file__).resolve().parents[1]
BAKER = ROOT / "build" / ("prepare_zombie_animations.exe" if os.name == "nt" else "prepare_zombie_animations")
if os.name == "nt" and not BAKER.is_file():
    BAKER = BAKER.parent / "Release" / BAKER.name


def zombie_sources(assets, zombies):
    """Collect and validate original GLBs and gameplay companions exactly once."""
    sources = {}
    models = sorted(zombies.glob("*.glb")) if zombies.is_dir() else [zombies]
    if not models or (zombies.is_dir() and list(zombies.glob("*.gltf"))):
        raise ValueError(f"Expected prepared GLB zombie models in {zombies}")
    manifest_path = (zombies if zombies.is_dir() else zombies.parent) / "lods.json"
    manifest = assets.document(manifest_path) if manifest_path.exists() else None
    if manifest is not None and manifest["version"] != 1:
        raise ValueError(f"Unsupported zombie LoD manifest: {manifest_path}")
    for model in models:
        assets.model(model)
        sources[model] = "base"
        capsules = model.with_suffix(".capsules.json")
        if capsules.exists():
            body_hits = assets.document(capsules)
            if body_hits.get("schema") != "godollo.zombie_bone_capsules" or body_hits.get("version") != 1:
                raise ValueError(f"Unsupported zombie capsule manifest: {capsules}")
            assets.add(model, body_hits["source_sha256"])
        hitboxes = model.with_suffix(".hitboxes.json")
        if hitboxes.exists():
            hits = assets.document(hitboxes)
            if hits.get("schema") != "godollo.zombie_joint_hits" or hits.get("version") != 1:
                raise ValueError(f"Unsupported zombie joint manifest: {hitboxes}")
            assets.add(model, hits["source_sha256"])
            for joint in hits["joints"]:
                mesh = assets.reference(model.parent, joint["mesh"])
                mesh.resolve().relative_to(model.parent.resolve())
                assets.model(mesh, joint["mesh_sha256"])
                sources[mesh] = "severed"
        entry = manifest["models"].get(model.name) if manifest else None
        if entry is None:
            continue
        assets.add(model, entry["source_sha256"])
        if len(entry["levels"]) != 3:
            raise ValueError(f"Expected three zombie LoDs for {model}")
        for level in entry["levels"]:
            lod = assets.reference(model.parent, level["path"])
            lod.resolve().relative_to(model.parent.resolve())
            assets.model(lod, level["sha256"])
            sources[lod] = "lod"
    return sources


def animation_path(model):
    return model.with_name(model.name + ".zanim")


def verify_animation(path, kind, source_hash):
    with path.open("rb") as stream:
        magic, source, digest = stream.read(8), stream.read(64), stream.read(64)
        if (magic != b"GDZA001" + kind[0].upper().encode("ascii") or source != source_hash.encode("ascii")
                or hashlib.file_digest(stream, "sha256").hexdigest().encode("ascii") != digest):
            raise ValueError(f"Stale or corrupt zombie animation: {path}. Rerun prepare_runtime_assets.py --animations-only")


def prepare_animations(assets, zombies, baker=BAKER):
    sources = zombie_sources(assets, zombies)
    pending = {}
    buffers = total = 0
    directory = zombies if zombies.is_dir() else zombies.parent
    with tempfile.TemporaryDirectory(prefix=".animations-", dir=directory) as tmp:
        for model, kind in sources.items():
            stage = Path(tmp) / f"{len(pending)}.zanim"
            try:
                result = subprocess.run([baker, kind, model, stage], check=True, capture_output=True, text=True)
            except subprocess.CalledProcessError as error:
                raise ValueError(f"Failed to bake zombie animation for {model}. {error.stderr.strip()}") from error
            verify_animation(stage, kind, assets.files[model.resolve()])
            pending[animation_path(model)] = stage
            buffers += int(result.stdout)
            total += stage.stat().st_size
        publish_files(pending)
    return {"zombie_meshes": len(sources), "animation_buffers": buffers, "animation_bytes": total}
