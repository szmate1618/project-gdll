"""Refit the selected kei truck's body, mirrors and separate wheel components.

Input is normalized chassis-local geometry: X right, Y up, -Z forward, meters.
Downloaded and selected source assets are untouched; only runtime LoDs use this
explicit correction. Reject replacement meshes with a different component layout.
"""
import copy
import numpy as np

from .glb import read_glb
from .vehicle_assets import validated_glb
from .vehicle_lod import append_array
from .zombie_lod import accessor_array, numeric_attribute


def components(positions, faces):
    # Join topology across UV/normal seams without merging render attributes.
    _, unique = np.unique(np.round(positions, 6), axis=0, return_inverse=True)
    parent = np.arange(int(unique.max()) + 1)

    def root(index):
        while parent[index] != index:
            parent[index] = parent[parent[index]]
            index = parent[index]
        return index

    for face in faces:
        a, b, c = (root(int(unique[i])) for i in face)
        parent[b] = parent[c] = a
    groups = {}
    for i, value in enumerate(unique):
        groups.setdefault(root(int(value)), []).append(i)
    return [np.asarray(indices) for indices in groups.values()]


def fit_kei_truck(document, source_binary, config):
    """Match the Acty body dimensions, wheelbase, tracks and nominal tires.

    Preserve bumper endpoints when moving axles. Resize tires separately so
    stretching the cab never stretches their radial cross-sections vertically.
    """
    if len(document['meshes']) != 1 or len(document['meshes'][0]['primitives']) != 1:
        raise ValueError('Kei truck refit requires one normalized material primitive')
    primitive = document['meshes'][0]['primitives'][0]
    positions = numeric_attribute(document, source_binary, primitive['attributes']['POSITION']).astype(float)
    normals = numeric_attribute(document, source_binary, primitive['attributes']['NORMAL']).astype(float)
    faces = accessor_array(document, source_binary, primitive['indices']).reshape((-1, 3))
    parts = components(positions, faces)
    if len(parts) != 7:
        raise ValueError('Kei truck refit requires body, two mirrors and four separate tires')
    bounds = [(positions[p].min(0), positions[p].max(0)) for p in parts]
    body = max(range(len(parts)), key=lambda i: bounds[i][1][2] - bounds[i][0][2])
    bottom = document['extras']['vehicle_frame']['bottom_m']
    wheels = [i for i, (_, hi) in enumerate(bounds) if hi[1] < bottom + .6]
    if len(wheels) != 4 or body in wheels:
        raise ValueError('Cannot identify the kei truck wheel components')
    target_wheels = np.array([config['wheels'][key] for key in ('front_left', 'front_right', 'rear_left', 'rear_right')])
    dimensions = config['dimensions']
    sizes = [dimensions['body_width_m'], dimensions['height_m'], config['wheels']['width_m'], config['wheels']['radius_m']]
    if not np.isfinite(sizes).all() or min(sizes) <= 0 or dimensions['height_m'] <= .2 or not np.isfinite(target_wheels).all():
        raise ValueError('Invalid truck fitting dimensions')
    body_lo, body_hi = bounds[body]
    scale_x = dimensions['body_width_m'] / (body_hi[0] - body_lo[0])
    # The reference has 0.2 m ground clearance beneath the body.
    scale_y = (dimensions['height_m'] - .2) / (body_hi[1] - body_lo[1])
    offset_y = bottom + .2 - body_lo[1] * scale_y
    centers = np.array([(bounds[i][0] + bounds[i][1]) / 2 for i in wheels])
    old_z = [positions[:, 2].min(), centers[centers[:, 2] < 0, 2].mean(),
             centers[centers[:, 2] > 0, 2].mean(), positions[:, 2].max()]
    new_z = [old_z[0], target_wheels[:2, 2].mean(), target_wheels[2:, 2].mean(), old_z[-1]]
    if np.any(np.diff(new_z) <= 0):
        raise ValueError('Truck axles must fit between its bumpers')
    for i, indices in enumerate(parts):
        points = positions[indices].copy()
        if i in wheels:
            lo, hi = bounds[i]
            center = (lo + hi) / 2
            wheel = (0 if center[2] < 0 else 2) + (0 if center[0] < 0 else 1)
            radial = config['wheels']['radius_m'] / ((hi[1] - lo[1]) / 2)
            scale = np.array([config['wheels']['width_m'] / (hi[0] - lo[0]), radial, radial])
            positions[indices] = (points - center) * scale + target_wheels[wheel]
            normals[indices] /= scale
        else:
            segments = np.clip(np.searchsorted(old_z, points[:, 2], side='right') - 1, 0, 2)
            scale_z = np.diff(new_z)[segments] / np.diff(old_z)[segments]
            positions[indices, 0] *= scale_x
            positions[indices, 1] = points[:, 1] * scale_y + offset_y
            positions[indices, 2] = np.interp(points[:, 2], old_z, new_z)
            normals[indices] /= np.column_stack((np.full(len(indices), scale_x), np.full(len(indices), scale_y), scale_z))
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-10)
    result = copy.deepcopy(document)
    binary = bytearray(source_binary)
    attrs = result['meshes'][0]['primitives'][0]['attributes']
    attrs['POSITION'] = append_array(result, binary, positions, 'VEC3')
    attrs['NORMAL'] = append_array(result, binary, normals, 'VEC3')
    result['buffers'] = [{'byteLength': len(binary)}]
    result['extras']['vehicle_frame']['dimensions'] = (positions.max(0) - positions.min(0)).tolist()
    return read_glb(validated_glb(result, bytes(binary)))
