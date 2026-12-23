"""Fit the passenger car bodies and their detached wheels before LoD reduction."""
import copy

import numpy as np

from .glb import read_glb
from .vehicle_assets import components, validated_glb
from .vehicle_lod import append_array
from .vehicle_wheels import rolling_wheel_faces, wheel_finish
from .zombie_lod import accessor_array, numeric_attribute


def _parts(slug, material, positions, faces):
    """Use the same islands as the renderer, before any changes to their shape."""
    if slug == 'volkswagen-golf-mk1-1983':
        tires = rolling_wheel_faces(slug, positions, faces)
        rims = np.zeros(len(faces), dtype=bool)
    else:
        _, tires, rims = wheel_finish(slug, material, positions, faces, near=True)
    rubber = np.zeros(len(positions), dtype=bool)
    rubber[faces[tires]] = True
    moving = rubber.copy()
    moving[faces[rims]] = True
    if moving[faces[~(tires | rims)]].any():
        raise ValueError(f'{slug}: road wheel shares vertices with the chassis')
    return rubber, moving


def _fit_wheels(positions, scales, rubber, moving, wheels, bottom):
    # Measure only tread geometry. The hub and trim can project past the
    # sidewall and must follow its transform even in other material slots.
    left = positions[:, 0] < 0
    front = positions[:, 2] < 0
    radius = wheels['radius_m']
    size = np.array([wheels['width_m'], 2 * radius, 2 * radius])
    if not np.isfinite(size).all() or np.any(size <= 0):
        raise ValueError('Invalid wheel size')
    for key in ('front_left', 'front_right', 'rear_left', 'rear_right'):
        is_left, is_front = key.endswith('left'), key.startswith('front')
        corner = moving & (left == is_left) & (front == is_front)
        tread = positions[corner & rubber]
        if not len(tread):
            raise ValueError(f'Missing {key} tire')
        low, high = tread.min(0), tread.max(0)
        center = np.asarray(wheels[key])
        if center.shape != (3,) or not np.isfinite(center).all():
            raise ValueError(f'Invalid {key} wheel center')
        if (center[0] < 0) != is_left or (center[2] < 0) != is_front:
            raise ValueError(f'{key} wheel is on the wrong side of the chassis')
        if abs(center[1] - radius - bottom) > .0001:
            raise ValueError(f'{key} wheel must rest on the ground')
        if np.any(high <= low) or np.any(np.abs(high - low - size) > .06):
            raise ValueError(f'Unexpected {key} tire geometry')
        # Some sources already have slightly oval tires or float above the
        # ground. Match both radial diameters to the configured rolling circle.
        scales[corner] = size / (high - low)
        positions[corner] = (positions[corner] - (low + high) / 2) * scales[corner] + center


def fit_passenger_car(document, source_binary, slug, config):
    """Refit a length-normalized chassis, preserving the ground plane and wheel arches."""
    result = copy.deepcopy(document)
    frame = result['extras']['vehicle_frame']
    dims, wheels = config['dimensions'], config['wheels']
    bottom = frame['bottom_m']
    width, height, _ = frame['dimensions']
    crown = 2 * wheels['radius_m']
    if not np.isfinite([crown, dims['width_m'], dims['height_m']]).all() or (
            dims['width_m'] <= 0 or not 0 < crown < min(height, dims['height_m'])):
        raise ValueError('Invalid passenger car dimensions')
    sx = dims['width_m'] / width
    sy = (dims['height_m'] - crown) / (height - crown)

    positions, normals, rubber, moving, spares = [], [], [], [], []
    primitives = result['meshes'][0]['primitives']
    for primitive in primitives:
        attrs = primitive['attributes']
        p = numeric_attribute(document, source_binary, attrs['POSITION']).astype(float)
        faces = accessor_array(document, source_binary, primitive['indices']).reshape(-1, 3)
        material = document['materials'][primitive['material']].get('name')
        tire, wheel = _parts(slug, material, p, faces)
        if slug == 'suzuki-grand-vitara-2000':
            # The spare is mounted on the tailgate, with its axis along Z.
            for group in components(p, faces):
                if p[group, 2].min() > 1.7 and np.ptp(p[group, 1]) > .6:
                    spares.append(group + sum(map(len, positions)))
        positions.append(p)
        normals.append(numeric_attribute(document, source_binary, attrs['NORMAL']))
        rubber.append(tire)
        moving.append(wheel)

    points = np.concatenate(positions)
    scales = np.ones_like(points)
    road = np.concatenate(moving)
    _fit_wheels(points, scales, np.concatenate(rubber), road, wheels, bottom)
    # Keep the original fender clearance. Take the change in height above
    # the tops of the tires, including the cabin, roof and glass.
    shell = ~road
    if slug == 'suzuki-grand-vitara-2000':
        if len(spares) != 1:
            raise ValueError('Expected one Grand Vitara spare')
        spare = spares[0]
        center = (points[spare].min(0) + points[spare].max(0)) / 2
        scales[spare, :2] = crown / np.ptp(points[spare, :2], axis=0)
        points[spare, :2] = (points[spare, :2] - center[:2]) * scales[spare, :2]
        points[spare, :2] += [center[0] * sx, bottom + crown + (center[1] - bottom - crown) * sy]
        shell[spare] = False
    upper = shell & (points[:, 1] > bottom + crown)
    scales[shell, 0] = sx
    scales[upper, 1] = sy
    points[shell, 0] *= sx
    points[upper, 1] = bottom + crown + (points[upper, 1] - bottom - crown) * sy

    n = np.concatenate(normals) / scales
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-10)
    binary = bytearray(source_binary)
    start = 0
    for primitive, original in zip(primitives, positions):
        end = start + len(original)
        attrs = primitive['attributes']
        attrs['POSITION'] = append_array(result, binary, points[start:end], 'VEC3')
        attrs['NORMAL'] = append_array(result, binary, n[start:end], 'VEC3')
        start = end
    result['buffers'] = [{'byteLength': len(binary)}]
    frame['dimensions'] = np.ptp(points, axis=0).tolist()
    frame['body_fit'] = {'width_scale': sx, 'upper_scale': sy, 'split_y': bottom + crown}
    return read_glb(validated_glb(result, bytes(binary)))
