"""Collect vehicle definitions and the active four-level model publication."""
import json
import math
import sys
import tomllib


def check_frame(config, frame):
    # Match loadVehicleLods. A valid set of file hashes may still describe
    # an old chassis that the client would replace with a prototype.
    with config.open("rb") as stream:
        dimensions = tomllib.load(stream)["dimensions"]
    axes = ("width_m", "height_m", "length_m")
    if "body_fit" in frame and "height_scale" not in frame["body_fit"]:
        raise ValueError(f"Stale vehicle body proportions for {config.stem}. Run tools/prepare_vehicle_lods.py")
    extents = frame["dimensions"]
    if (not math.isclose(frame["bottom_m"], -0.68, abs_tol=0.0001)
            or not isinstance(extents, list) or len(extents) != 3
            or not all(0 < size <= 10 and math.isclose(size, dimensions[axis], abs_tol=0.0002)
                       for axis, size in zip(axes, extents))):
        raise ValueError(f"Stale vehicle LoD dimensions for {config.stem}. Run tools/prepare_vehicle_lods.py")


def collect_vehicles(assets):
    configs = {path.stem: assets.add(path) for path in sorted((assets.root / "vehicles").glob("*.toml"))}
    if not configs:
        raise ValueError("Vehicle configuration files are missing")

    directory = assets.root / "assets/vehicles/models"
    manifest_path = directory / "lods.json"
    catalog = directory.parent / "preparation.json"
    if not manifest_path.exists():
        if any(directory.rglob("*.glb")):
            raise ValueError("Missing vehicle LoD manifest. Run tools/prepare_vehicle_lods.py")
        if catalog.exists():
            print("No prepared vehicle models. This pack will use prototype cars.", file=sys.stderr)
        return

    manifest = assets.document(manifest_path)
    if manifest["version"] != 2 or not manifest["models"]:
        raise ValueError("Missing models or unsupported vehicle LoD manifest")
    models = manifest["models"]
    # Stock variants must travel together. Extra custom definitions can still
    # use the procedural vehicle without an entry in the model publication.
    if catalog.exists():
        variants = json.loads(catalog.read_bytes())["variants"]
        missing = {row["slug"].replace("-", "_") for row in variants} - models.keys()
        if missing:
            raise ValueError(f"Missing vehicle models: {sorted(missing)}. Run tools/prepare_vehicle_lods.py")

    def add_model(relative, digest):
        path = assets.reference(directory, relative)
        path.resolve().relative_to(directory.resolve())
        assets.model(path, digest)

    for name, entry in models.items():
        if name not in configs:
            raise ValueError(f"Missing vehicle configuration for {name}")
        check_frame(configs[name], entry["frame"])
        add_model(entry["source"], entry["source_sha256"])
        if len(entry["levels"]) != 4:
            raise ValueError(f"Expected four vehicle LoDs for {name}")
        for level in entry["levels"]:
            add_model(level["path"], level["sha256"])
    assets.add(directory.parent / "CREDITS.md")
    assets.add(directory.parent / "sources.json")
