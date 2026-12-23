"""Runtime file selection shared by vegetation preparation and asset packaging."""
from pathlib import Path

VEGETATION_PRESETS = ('osm-tuned2', 'orthophoto', 'osm', 'sentinel-astra', 'none')
CROP_CELL_METERS = 8
CROPS = ("maize", "sunflower", "wheat")
COVER = ("hedge", "reedbed", "scrub")


def vegetation_paths(root, map_path, preset='osm-tuned2'):
    root, adjacent = Path(root), Path(map_path).parent
    if preset == 'osm-tuned2':
        return adjacent/'trees.instances.json', adjacent/'osm/forest_patches.json'
    if preset == 'orthophoto':
        return adjacent/'trees.original.instances.json', root/'forest_patches.json'
    if preset == 'osm':
        return adjacent/'osm/trees.instances.json', adjacent/'osm/forest_patches.json'
    if preset == 'sentinel-astra':
        return None, root/'forest_patches_astra.json'
    if preset == 'none':
        return None, None
    raise ValueError(f'Unknown vegetation preset: {preset}')


def crop_sources(root, path, layer):
    """Select the same PNGs and processing as loadCropLayer, independently of forests."""
    version = layer.get("version")
    fields = layer.get("fields")
    if (layer.get("schema") != "godollo.crop-fields" or type(version) is not int or version not in (1, 2)
            or layer.get("cell_m") != CROP_CELL_METERS or not isinstance(fields, list) or not fields):
        raise ValueError(f"Unsupported crop layer in {path}")
    kinds = set()
    allowed = CROPS + COVER if version == 2 else CROPS
    for field in fields:
        kind = field.get("crop") if isinstance(field, dict) else None
        if kind not in allowed:
            raise ValueError(f"Unknown crop {kind!r} in {path}")
        kinds.add(kind)
    sources = []
    for kind in sorted(kinds):
        if kind == "scrub":
            sources.append((root / "assets/forests/shrub.png", "forest_shrub"))
            sources.append((root / "assets/forests/top.png", "scrub_top"))
        else:
            sources.append((root / f"assets/crops/{kind}.png", "crop_side"))
            sources.append((root / f"assets/crops/{kind}_top.png", "crop_top"))
    return sources


def forest_sources(config, settings, resolve):
    """Match the C++ forest loader, including the legacy bush atlas name."""
    parent = config.parent
    tree = resolve(parent, settings.get("tree_asset", "assets/tree_impostor.glb"))
    dry = (resolve(parent, settings["dry_tree_asset"])
           if "dry_tree_asset" in settings else tree.parent / "dry_tree_impostor.glb")
    side = resolve(parent, settings.get("side_texture", "assets/forests/side.png"))
    top = resolve(parent, settings.get("top_texture", "assets/forests/top.png"))
    key = "shrub_texture" if "shrub_texture" in settings else "bush_texture"
    shrub = resolve(parent, settings[key]) if key in settings else side.parent / "shrub.png"
    alternate = {"shrub.png": "bush.png", "bush.png": "shrub.png"}.get(shrub.name)
    if not shrub.exists() and alternate and shrub.with_name(alternate).is_file():
        shrub = shrub.with_name(alternate)
    return [(tree, "tree"), (dry, "dry"), (side, "forest_volume"),
            (top, "forest_volume"), (shrub, "forest_shrub")]
