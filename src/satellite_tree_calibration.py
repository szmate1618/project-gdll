"""Validate a tuned2 reference independently of the map receiving detections."""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
import json

from .config import load_config
from .forest_comparison import file_sha256, load_forest
from .satellite_tree_data import read_satellite, validate_forest_frame
from .satellite_tree_detection import learn_forest_color
from .satellite_tree_precision import validate_precision_profile
from .satellite_tree_recall import validate_recall_profile
from .tree_map import load_tree_map


@dataclass(frozen=True)
class CalibrationReference:
    """Original georeferenced inputs; no coordinates transfer to the target."""
    config_path: Path
    map_path: Path
    image_path: Path


def load_reference_calibration(reference, training_path, recall_path, precision_path, settings):
    paths = [Path(p).resolve() for p in (reference.config_path, reference.map_path,
             reference.image_path, training_path, recall_path, precision_path)]
    config_path, map_path, image_path, training_path, recall_path, precision_path = paths
    fingerprints = {p: file_sha256(p) for p in paths}
    document, geometry = load_forest(training_path)
    terrain, frame, map_info = load_tree_map(map_path, load_config(config_path))
    # A geometry rebuild may retain its original image-based calibration, but
    # the reference forest, image, learned model and geographic frame must match.
    calibration_map = document['source']['map_sha256']
    validate_forest_frame(document, frame, terrain,
                          {**map_info, 'map_sha256': calibration_map}, 'training')
    rgb, _, centres, _, training, _, _ = read_satellite(
        image_path, frame, terrain.bounds, geometry, settings)
    model = learn_forest_color(rgb, training, settings.color_quantile)
    recall = json.loads(recall_path.read_text(encoding='utf-8'))
    precision = json.loads(precision_path.read_text(encoding='utf-8'))
    validate_recall_profile(recall, calibration_map, fingerprints[training_path],
                            fingerprints[image_path], model)
    validate_precision_profile(precision, calibration_map, fingerprints[training_path],
                               fingerprints[image_path], fingerprints[recall_path])
    return {'model': model, 'calibration_map': calibration_map, 'fingerprints': fingerprints,
            'forest_mean_rgb': rgb[centres].mean(axis=0).tolist(),
            'forest_pixels': int(centres.sum()), 'training_pixels': int(training.sum()),
            'source': {'config': str(config_path), 'config_sha256': fingerprints[config_path], 'map': str(map_path),
                       'map_sha256': fingerprints[map_path], 'image': str(image_path),
                       'image_sha256': fingerprints[image_path]}}
