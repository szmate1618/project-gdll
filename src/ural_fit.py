"""Fit the selected Ural-4320 once, before reducing its runtime meshes.

Landmarks below are measured on the 7.366 m, yaw-corrected source in metres
from the ground, with X right and -Z forward. See assets/vehicles/DIMENSIONS.md.
"""
import copy

import numpy as np

from .glb import read_glb
from .vehicle_assets import components, validated_glb
from .vehicle_lod import append_array
from .zombie_lod import accessor_array, numeric_attribute

_FREE_RADIUS = .630  # OI-25 unloaded, in metres
_HALF_BOGIE = .700   # each rear suspension point sits midway between its two tires
_CAB_BACK = 1.625    # behind the front axle, factory drawing Fig. 5


def _map_axis(values, source, target):
    """Piecewise affine fit and its local scale for inverse-transpose normals."""
    scale = np.diff(target) / np.diff(source)
    if not np.isfinite(scale).all() or np.any(scale <= 0):
        raise ValueError('Invalid Ural landmark order')
    index = np.searchsorted(source[1:-1], values)
    return (np.asarray(target)[index] + (values - np.asarray(source)[index]) * scale[index],
            scale[index])


def _rubber_scale(offsets, diameter):
    # Keep the 20-inch rim and hub detail. Grow the rubber radially, limiting
    # outlying tread vertices on the simplified mesh to the new circumference.
    distance = np.linalg.norm(offsets, axis=1)
    return np.where(distance > .28, _FREE_RADIUS / np.maximum(distance, diameter / 2), 1)[:, None]


def _fit_wheels(points, fitted, scales, groups, wheels, bottom):
    width = wheels['width_m']
    if not 0 < width < _FREE_RADIUS or not 0 < wheels['radius_m'] <= _FREE_RADIUS:
        raise ValueError('Invalid Ural tire dimensions')
    tires, hubs, spare = {}, [], []
    for group in groups:
        part = points[group]
        low, high = part.min(0), part.max(0)
        center = (low + high) / 2
        if np.allclose(high - low, [1.161, 1.161, .475], atol=.002):
            spare.append(group)
        elif (low[0] > .9 or high[0] < -.9) and high[1] < 1.17:
            axle = np.searchsorted([0., 1.88], center[2])
            key = (axle, center[0] > 0)
            if low[1] < .001:
                if key in tires or not np.allclose(high - low, [.476, 1.161, 1.161], atol=.002):
                    raise ValueError('Unexpected Ural road tire')
                tires[key] = (group, center, high - low)
            else:
                hubs.append((key, group))
    if len(tires) != 6 or len(spare) != 1:
        raise ValueError('Expected six Ural road tires and one transverse spare')

    for (axle, right), (group, center, size) in tires.items():
        anchor = ('rear_' if axle else 'front_') + ('right' if right else 'left')
        target = np.array(wheels[anchor], dtype=float)
        target[1] -= bottom
        target[2] += (0., -_HALF_BOGIE, _HALF_BOGIE)[axle]
        if not np.isclose(target[1], wheels['radius_m']):
            raise ValueError('Ural axle height must match the loaded radius')
        # Carry each detached hub and its fittings with the corresponding tire.
        indices = np.concatenate([group] + [p for key, p in hubs if key == (axle, right)])
        offsets = points[indices] - center
        scales[indices, 0] = width / size[0]
        scales[indices, 1:] = _rubber_scale(offsets[:, 1:], size[1])
        fitted[indices] = target + offsets * scales[indices]
        # A loaded tire has a flat contact patch under the axle.
        fitted[indices, 1] = np.maximum(0, fitted[indices, 1])

    # The spare has its axle along Z. Seat its bottom on the original cradle.
    group = spare[0]
    low, high = points[group].min(0), points[group].max(0)
    offsets = points[group] - (low + high) / 2
    scales[group, :2] = _rubber_scale(offsets[:, :2], high[1] - low[1])
    scales[group, 2] = width / (high[2] - low[2])
    cab_back = wheels['front_left'][2] + _CAB_BACK
    fitted[group] = [.61, low[1] + _FREE_RADIUS, cab_back + .215] + offsets * scales[group]


def _fit_mirrors(points, fitted, scales, groups, width):
    # The source has two detached mirror housings, with no arms. At the real
    # span each needs a slender two-sided bracket to reach the door pillar.
    brackets = []
    for group in groups:
        low, high = points[group].min(0), points[group].max(0)
        if low[1] < 2.2 or high[2] > -1.6 or high[0] - low[0] < .15:
            continue
        side = np.sign(low[0])
        outer = np.max(side * points[group, 0])
        fitted[group, 0] = points[group, 0] + side * (width / 2 - outer)
        scales[group, 0] = 1
        x = side * (width / 2 - .09)
        brackets.extend([[side * .82, 2.08, -1.813], [x, 2.345, -1.891], [x, 2.405, -1.891]])
    if len(brackets) != 6:
        raise ValueError('Expected two separate Ural mirrors')
    faces = np.array(brackets).reshape(2, 3, 3)
    # The outward-only vehicle material needs opposite winding and normals.
    faces = np.concatenate([faces, faces[:, ::-1]])
    normals = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
    return faces.reshape(-1, 3), np.repeat(normals, 3, axis=0)


def fit_ural(document, source_binary, config):
    """Refit the chassis, cab, bed and tires, preserving the original artwork."""
    if len(document['meshes']) != 1 or len(document['meshes'][0]['primitives']) != 1:
        raise ValueError('Expected one normalized Ural primitive')
    primitive = document['meshes'][0]['primitives'][0]
    attrs = primitive['attributes']
    points = numeric_attribute(document, source_binary, attrs['POSITION']).astype(float)
    normals = numeric_attribute(document, source_binary, attrs['NORMAL']).astype(float)
    faces = accessor_array(document, source_binary, primitive['indices']).reshape(-1, 3)
    if not np.allclose(np.ptp(points, axis=0), [2.97132, 3.18292, 7.366], atol=.0002):
        raise ValueError('Ural source no longer matches the measured landmarks')
    groups = components(points, faces)
    bottom = document['extras']['vehicle_frame']['bottom_m']
    points[:, 1] -= bottom
    fitted, scales = np.empty_like(points), np.empty_like(points)
    dimensions, wheels, cab = config['dimensions'], config['wheels'], config['cabin']
    cab_height = cab['center'][1] + cab['half_extents'][1] - bottom
    front, rear = wheels['front_left'][2], wheels['rear_left'][2]

    # Retain both bumper endpoints. Move the wheel arches with the axles
    # and reserve space for the spare between the cab and the longer bed.
    scales[:, 0] = dimensions['body_width_m'] / 2.90092
    fitted[:, 0] = points[:, 0] * scales[:, 0]
    fitted[:, 1], scales[:, 1] = _map_axis(points[:, 1],
        [.351, .58043, 1.34523, 2.78614], [.400, wheels['radius_m'], 1.34523, cab_height])
    fitted[:, 2], scales[:, 2] = _map_axis(points[:, 2],
        [-3.683, -2.23418, -.640, -.092, 1.20765, 2.5576, 3.683],
        [-3.683, front, front + _CAB_BACK, -.395, rear - _HALF_BOGIE, rear + _HALF_BOGIE, 3.683])
    # Slide the storage box to the left of the larger spare.
    for group in groups:
        if np.allclose(np.ptp(points[group], axis=0), [1.015, .449, .581], atol=.002):
            fitted[group, 0] -= .125

    # Only the platform, canvas and their fittings share these landmarks.
    # Expand the inside floor to 3.900 x 2.378 m, keeping the latches within
    # the outer width. The sideboards are .885 m high above the 1.420 m deck.
    bed = np.concatenate([g for g in groups if points[g, 2].min() > -.15 and points[g, 1].min() > 1.34])
    x, y, z = points[bed].T
    distance, scales[bed, 0] = _map_axis(np.abs(x),
        [0, 1.36105, 1.48566], [0, 1.189, dimensions['body_width_m'] / 2])
    fitted[bed, 0] = np.copysign(distance, x)
    fitted[bed, 1], scales[bed, 1] = _map_axis(y,
        [1.34523, 1.45119, 2.04254, 3.182925], [1.314, 1.420, 2.305, dimensions['height_m']])
    fitted[bed, 2], scales[bed, 2] = _map_axis(z,
        [-.07819, .03785, 3.5843, 3.683], [-.370, -.3157, 3.5843, 3.683])

    _fit_wheels(points, fitted, scales, groups, wheels, bottom)
    brackets, bracket_normals = _fit_mirrors(points, fitted, scales, groups, dimensions['width_m'])
    fitted = np.vstack([fitted, brackets])
    fitted[:, 1] += bottom
    normals = np.vstack([normals / scales, bracket_normals])
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-10)
    result = copy.deepcopy(document)
    binary = bytearray(source_binary)
    output = result['meshes'][0]['primitives'][0]
    attrs = output['attributes']
    uv = numeric_attribute(document, source_binary, attrs['TEXCOORD_0'])
    colors = numeric_attribute(document, source_binary, attrs['COLOR_0'])
    indices = np.concatenate([faces.ravel(), np.arange(len(points), len(fitted))])
    output['indices'] = append_array(result, binary, indices, 'SCALAR', 5125)
    # Sample the original dark mirror housing for both arms.
    uv = np.vstack([uv, np.tile([.465, .67], (len(brackets), 1))])
    colors = np.vstack([colors, np.ones((len(brackets), 4))])
    attrs['TEXCOORD_0'] = append_array(result, binary, uv, 'VEC2')
    attrs['COLOR_0'] = append_array(result, binary, colors, 'VEC4')
    attrs['POSITION'] = append_array(result, binary, fitted, 'VEC3')
    attrs['NORMAL'] = append_array(result, binary, normals, 'VEC3')
    result['buffers'][0]['byteLength'] = len(binary)
    result['extras']['vehicle_frame']['dimensions'] = np.ptp(fitted, axis=0).tolist()
    return read_glb(validated_glb(result, bytes(binary)))
