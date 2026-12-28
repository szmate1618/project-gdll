"""Fit the passenger car bodies and their detached wheels before LoD reduction."""
import copy

import numpy as np

from .glb import read_glb
from .vehicle_assets import components, validated_glb
from .vehicle_lod import append_array
from .vehicle_mirrors import fit_mirror_span, mirror_vertices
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
    """Fit the entire original shell once per axis around the neutral road plane."""
    result = copy.deepcopy(document)
    frame = result['extras']['vehicle_frame']
    dims, wheels = config['dimensions'], config['wheels']
    bottom = frame['bottom_m']
    width = dims.get('body_width_m', dims['width_m'])
    crown = 2 * wheels['radius_m']
    if not np.isfinite([crown, width, dims['width_m'], dims['height_m']]).all() or (
            not 0 < width <= dims['width_m'] or not 0 < crown < dims['height_m']):
        raise ValueError('Invalid passenger car dimensions')

    positions, normals, rubber, moving, spares, mirrors = [], [], [], [], [], []
    primitives = result['meshes'][0]['primitives']
    for primitive in primitives:
        attrs = primitive['attributes']
        p = numeric_attribute(document, source_binary, attrs['POSITION']).astype(float)
        faces = accessor_array(document, source_binary, primitive['indices']).reshape(-1, 3)
        material = document['materials'][primitive['material']].get('name')
        tire, wheel = _parts(slug, material, p, faces)
        mirrors.append(mirror_vertices(slug, p, faces) if width < dims['width_m']
                       else np.zeros(len(p), bool))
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
    mirror = np.concatenate(mirrors)
    shell = ~(road | mirror)
    if slug == 'suzuki-grand-vitara-2000':
        if len(spares) != 1:
            raise ValueError('Expected one Grand Vitara spare')
        shell[spares[0]] = False

    # Width is measured across the sheet metal, even where the tire faces
    # are the widest part of the donor. A single left mirror offsets the
    # body to the right in the centred, full-width chassis frame.
    left, right = points[shell, 0].min(), points[shell, 0].max()
    mirror_x = points[mirror, 0]
    if width < dims['width_m'] and not len(mirror_x):
        raise ValueError(f'{slug}: missing mirrors for requested span')
    single = len(mirror_x) and (mirror_x.min() > 0 or mirror_x.max() < 0)
    center_x = -np.sign(mirror_x[0]) * (dims['width_m'] - width) / 2 if single else 0.
    sx = width / (right - left)
    offset_x = center_x - (left + right) * sx / 2
    # The suspension preload places the wheel centres one loaded radius
    # above bottom at rest. Include the clearance below the sills exactly once.
    sy = dims['height_m'] / (points[shell, 1].max() - bottom)
    fixed = shell | mirror
    scales[fixed, :2] = [sx, sy]
    points[fixed, 0] = points[fixed, 0] * sx + offset_x
    points[fixed, 1] = bottom + (points[fixed, 1] - bottom) * sy
    fit_mirror_span(points, scales, mirror, dims['width_m'])
    if spares:
        spare = spares[0]
        center = (points[spare].min(0) + points[spare].max(0)) / 2
        scales[spare, :2] = crown / np.ptp(points[spare, :2], axis=0)
        points[spare, :2] = (points[spare, :2] - center[:2]) * scales[spare, :2]
        points[spare, :2] += [center[0] * sx + offset_x, bottom + (center[1] - bottom) * sy]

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
    if width < dims['width_m'] and not np.allclose(
            [points[:, 0].min(), points[:, 0].max()], np.array([-.5, .5]) * dims['width_m'], atol=.0002):
        raise ValueError(f'{slug}: missing or misaligned mirrors')
    result['buffers'] = [{'byteLength': len(binary)}]
    frame['dimensions'] = np.ptp(points, axis=0).tolist()
    frame['body_fit'] = {'width_scale': sx, 'offset_x': offset_x, 'height_scale': sy}
    return read_glb(validated_glb(result, bytes(binary)))
