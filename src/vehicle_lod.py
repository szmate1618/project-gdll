"""Offline static vehicle LoDs. All outputs share one chassis-local frame.

Keep authored originals untouched. Bake scene transforms once, join by material,
then simplify each level independently from the selected near mesh.
"""
from __future__ import annotations
import copy
import hashlib
import io
import math
import numpy as np
from PIL import Image
from .glb import read_glb
from .swift_lamps import SWIFT, swift_body_texture, swift_body_uv
from .swift_materials import swift_material_groups
from .vehicle_assets import compact_document, mesh_transforms, simplify_vehicle, triangle_count, validated_glb
from .vehicle_texture import REFERENCE, filter_base_color, solid_base_color
from .vehicle_wheels import ATLAS_WHEELS, PHOTO_WHEELS, rolling_wheel_faces, wheel_finish
from .zombie_lod import accessor_array, numeric_attribute

LEVELS = ((1., 1024), (.65, 512), (.35, 256), (.15, 128))


def append_array(document, binary, array, kind, component=5126):
    array = np.asarray(array, dtype='<u4' if component == 5125 else '<f4')
    binary.extend(b'\0' * (-len(binary) % 4))
    view = len(document['bufferViews'])
    document['bufferViews'].append({'buffer': 0, 'byteOffset': len(binary), 'byteLength': array.nbytes})
    binary.extend(array.tobytes())
    spec = {'bufferView': view, 'componentType': component, 'count': len(array), 'type': kind}
    if kind == 'VEC3':
        spec.update(min=array.min(0).tolist(), max=array.max(0).tolist())
    document['accessors'].append(spec)
    return len(document['accessors']) - 1


def chassis_model(document, source_binary, yaw_degrees, length=3.6, bottom=-.68):
    """Fit static complete car to its reference length: Y up, -Z forward, meters.

    Yaw is an explicitly reviewed input, never guessed from an AABB. This
    uniform fit precedes the body and wheel adjustments shared by all levels.
    """
    if not math.isfinite(length) or length <= 0 or not math.isfinite(bottom) or not math.isfinite(yaw_degrees):
        raise ValueError('Invalid vehicle fit')
    if document.get('skins') or document.get('animations'):
        raise ValueError('Expected a static vehicle')
    angle = math.radians(yaw_degrees)
    rotation = np.array([[math.cos(angle), 0, math.sin(angle)], [0, 1, 0],
                         [-math.sin(angle), 0, math.cos(angle)]])
    groups = {}
    points = []
    for mesh, transforms in mesh_transforms(document).items():
        for primitive in document['meshes'][mesh]['primitives']:
            if primitive.get('mode', 4) != 4:
                raise ValueError('Expected triangles')
            attrs = primitive['attributes']
            positions = numeric_attribute(document, source_binary, attrs['POSITION'])
            indices = accessor_array(document, source_binary, primitive['indices']).reshape((-1, 3)) if 'indices' in primitive else np.arange(len(positions)).reshape((-1, 3))
            for transform in transforms:
                linear = rotation @ transform[:3, :3]
                p = positions @ linear.T + rotation @ transform[:3, 3]
                faces = indices[:, ::-1] if np.linalg.det(linear) < 0 else indices
                if 'NORMAL' in attrs:
                    normals = numeric_attribute(document, source_binary, attrs['NORMAL']) @ np.linalg.inv(linear)
                else:
                    import trimesh
                    normals = trimesh.Trimesh(vertices=p, faces=faces, process=False).vertex_normals
                normals = normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-10)
                uv = numeric_attribute(document, source_binary, attrs['TEXCOORD_0']) if 'TEXCOORD_0' in attrs else np.zeros((len(p), 2))
                color = numeric_attribute(document, source_binary, attrs['COLOR_0']) if 'COLOR_0' in attrs else np.ones((len(p), 4))
                if color.shape[1] == 3:
                    color = np.column_stack((color, np.ones(len(p))))
                groups.setdefault(primitive.get('material', -1), []).append((p, normals, uv, color, faces))
                points.append(p)
    all_points = np.concatenate(points)
    lo, hi = all_points.min(0), all_points.max(0)
    if not np.isfinite(all_points).all() or hi[2] - lo[2] <= 0:
        raise ValueError('Invalid vehicle bounds')
    scale = length / (hi[2] - lo[2])
    offset = -(lo + hi) / 2
    offset[1] = -lo[1] + bottom / scale
    result = copy.deepcopy(document)
    binary = bytearray(source_binary)
    result['nodes'] = [{'mesh': 0, 'name': 'chassis-local static vehicle'}]
    result['scenes'] = [{'nodes': [0]}]
    result['scene'] = 0
    primitives = []
    for material, parts in groups.items():
        arrays = [[] for _ in range(5)]
        count = 0
        for p, normals, uv, color, faces in parts:
            for out, value in zip(arrays, ((p + offset) * scale, normals, uv, color, faces + count)):
                out.append(value)
            count += len(p)
        arrays = [np.concatenate(a) for a in arrays]
        attrs = {name: append_array(result, binary, a, kind) for name, a, kind in
                 zip(('POSITION', 'NORMAL', 'TEXCOORD_0', 'COLOR_0'), arrays[:4], ('VEC3', 'VEC3', 'VEC2', 'VEC4'))}
        p = {'attributes': attrs, 'indices': append_array(result, binary, arrays[4].ravel(), 'SCALAR', 5125)}
        if material >= 0:
            p['material'] = material
        primitives.append(p)
    result['meshes'] = [{'primitives': primitives}]
    result['buffers'] = [{'byteLength': len(binary)}]
    # Remove extensions that refer to the original nodes/meshes (e.g. lights).
    result.pop('extensions', None)
    # The runtime shades diffuse/base color only. Convert legacy diffuse input
    # explicitly; never relax the model loader's required-extension validation.
    legacy = 'KHR_materials_pbrSpecularGlossiness'
    for material in result.get('materials', []):
        extension = material.get('extensions', {}).pop(legacy, None)
        if extension is not None:
            pbr = material.setdefault('pbrMetallicRoughness', {})
            pbr['baseColorFactor'] = extension.get('diffuseFactor', [1, 1, 1, 1])
            if 'diffuseTexture' in extension:
                pbr['baseColorTexture'] = extension['diffuseTexture']
            pbr['metallicFactor'] = 0
            pbr['roughnessFactor'] = 1 - extension.get('glossinessFactor', 1)
    for key in ('extensionsUsed', 'extensionsRequired'):
        if key in result:
            result[key] = [value for value in result[key] if value != legacy]
    result.setdefault('extras', {})['vehicle_frame'] = {'yaw_degrees': yaw_degrees, 'length_m': length, 'bottom_m': bottom,
                                                       'dimensions': ((hi-lo)*scale).tolist()}
    packed = validated_glb(result, bytes(binary))
    return read_glb(packed)


def _open_image(document, binary, spec):
    view = document['bufferViews'][spec['bufferView']]
    start = view.get('byteOffset', 0)
    return Image.open(io.BytesIO(binary[start:start + view['byteLength']]))


def _store_png(document, binary, spec, image):
    encoded = io.BytesIO()
    image.save(encoded, format='PNG', optimize=True)
    binary.extend(b'\0' * (-len(binary) % 4))
    spec['bufferView'] = len(document['bufferViews'])
    spec['mimeType'] = 'image/png'
    document['bufferViews'].append({'buffer': 0, 'byteOffset': len(binary), 'byteLength': encoded.tell()})
    binary.extend(encoded.getvalue())


def _thumbnail(image, maximum):
    if max(image.size) > maximum:
        image = image.convert('RGBA')
        image.thumbnail((maximum, maximum), Image.Resampling.LANCZOS)
    return image


def _set_solid_color(material, slug):
    rgb = solid_base_color(slug, material.get('name', ''))
    if rgb is not None:
        pbr = material.setdefault('pbrMetallicRoughness', {})
        alpha = pbr.get('baseColorFactor', [1, 1, 1, 1])[3]
        pbr['baseColorFactor'] = [*rgb, alpha]


def muted_appearance(document, source_binary, slug):
    """Prepare a shared color source for all four levels, after legacy material conversion."""
    if slug == REFERENCE:
        return document, source_binary
    result = copy.deepcopy(document)
    binary = bytearray(source_binary)
    images, textures = {}, {}
    for material in result.get('materials', []):
        pbr = material.get('pbrMetallicRoughness', {})
        color = pbr.get('baseColorTexture')
        if color is None:
            _set_solid_color(material, slug)
            continue

        # A texture can also supply non-color data, or share its source with
        # another sampler. Redirect only base-color uses and compact unused data.
        index = color['index']
        texture = document['textures'][index]
        source = texture['source']
        if source not in images:
            spec = document['images'][source].copy()
            with _open_image(document, source_binary, spec) as image:
                # Bound the filter's working set even for the 4096² Octavia.
                filtered = filter_base_color(slug, _thumbnail(image, LEVELS[0][1]))
            _store_png(result, binary, spec, filtered)
            images[source] = len(result['images'])
            result['images'].append(spec)
        if index not in textures:
            textures[index] = len(result['textures'])
            result['textures'].append({**texture, 'source': images[source]})
        color['index'] = textures[index]
    return compact_document(result, bytes(binary))


def resize_textures(document, source_binary, maximum):
    result = copy.deepcopy(document)
    binary = bytearray(source_binary)
    for spec in result.get('images', []):
        with _open_image(document, source_binary, spec) as image:
            if max(image.size) <= maximum:
                continue
            _store_png(result, binary, spec, _thumbnail(image, maximum))
    result['buffers'][0]['byteLength'] = len(binary)
    return result, bytes(binary)


def texture_inventory(document, binary):
    """Exact RGBA8 allocation including every mip level, per glTF texture object.

    The current uploader creates one allocation per texture, even when two
    texture objects reference the same image. Encoded size is separate.
    """
    images = []
    for spec in document.get('images', []):
        view = document['bufferViews'][spec['bufferView']]
        start = view.get('byteOffset', 0)
        data = binary[start:start + view['byteLength']]
        with Image.open(io.BytesIO(data)) as image:
            width, height = image.size
        w, h = width, height
        gpu = 0
        while True:
            gpu += w * h * 4
            if w == h == 1:
                break
            w, h = max(1, w // 2), max(1, h // 2)
        images.append({'width': width, 'height': height, 'encoded_bytes': len(data),
                       'rgba8_mip_bytes': gpu, 'sha256': hashlib.sha256(data).hexdigest()})
    textures = document.get('textures', [])
    return {'images': images, 'texture_objects': len(textures),
            'gpu_bytes': sum(images[t['source']]['rgba8_mip_bytes'] for t in textures)}


def _wheel_name(slug):
    if slug == 'lada-2107':
        return 'vehicle-wheel-capped'
    if slug == REFERENCE or slug in ATLAS_WHEELS:
        return 'vehicle-wheel-rolling'
    if slug == 'ural-4320':
        return 'vehicle-wheel-oi25'
    return 'vehicle-wheel-photo' if slug in PHOTO_WHEELS else 'vehicle-wheel-rubber'


def _wheel_mesh(document, wheels, name):
    """Keep the original wheels available for distant zoom and older viewers."""
    if not wheels:
        return
    document['scenes'][0]['nodes'].append(len(document['nodes']))
    document['nodes'].append({'mesh': len(document['meshes']), 'name': name})
    document['meshes'].append({'primitives': wheels})


def _shade_wheels(document, source_binary, slug, near, swift_texture):
    """Split only the near-level wheel draws, keeping every oriented triangle."""
    binary = bytearray(source_binary)
    body, wheels, rims = [], [], []
    for primitive in document['meshes'][0]['primitives']:
        body.append(primitive)
        if 'material' not in primitive:
            continue
        name = document['materials'][primitive['material']].get('name')
        attrs = primitive['attributes']
        positions = numeric_attribute(document, source_binary, attrs['POSITION'])
        faces = accessor_array(document, source_binary, primitive['indices']).reshape((-1, 3))
        tint, tires, metal = wheel_finish(slug, name, positions, faces, near=near)
        if np.any(tint != 1):
            colors = numeric_attribute(document, source_binary, attrs['COLOR_0'])
            colors[:, :3] *= tint
            attrs['COLOR_0'] = append_array(document, binary, colors, 'VEC4')
        if not near:
            continue
        if slug in (REFERENCE, 'ural-4320'):
            tires = rolling_wheel_faces(slug, positions, faces)
        # The Swift's glass split handles its tires. Its rims share the paint
        # slot and keep their original UVs at the blank corner of the map.
        if metal.any():
            target, selected = rims, metal
        elif slug != SWIFT and tires.any():
            target, selected = wheels, tires
        else:
            continue
        if selected.all():
            target.append(body.pop())
        else:
            indices = append_array(document, binary, faces[selected].ravel(), 'SCALAR', 5125)
            target.append({**primitive, 'indices': indices})
            primitive['indices'] = append_array(document, binary, faces[~selected].ravel(), 'SCALAR', 5125)
    document['meshes'][0]['primitives'] = body
    document['buffers'][0]['byteLength'] = len(binary)
    if swift_texture is not None:
        document, binary = _split_swift_materials(document, binary, swift_texture)
        if near:
            wheels.append(document['meshes'][0]['primitives'].pop())
            for rim in rims:
                rim['attributes'] = document['meshes'][0]['primitives'][0]['attributes']
    _wheel_mesh(document, wheels, _wheel_name(slug))
    _wheel_mesh(document, rims, 'vehicle-wheel-rim')
    return bytes(binary)


def _split_swift_materials(document, source_binary, body_texture):
    """Share geometry between material groups and map lamps only on the body."""
    if (len(document['meshes']) != 1 or len(document['meshes'][0]['primitives']) != 1
            or len(document.get('materials', [])) != 1 or document.get('textures')
            or document['materials'][0].get('name') != 'Color_A05'):
        raise ValueError('Expected the merged, solid-color Suzuki Swift')
    primitive = document['meshes'][0]['primitives'][0]
    if numeric_attribute(document, source_binary, primitive['attributes']['TEXCOORD_0']).any():
        raise ValueError('Expected empty Swift texture coordinates')
    positions = numeric_attribute(document, source_binary, primitive['attributes']['POSITION'])
    faces = accessor_array(document, source_binary, primitive['indices']).reshape((-1, 3))
    # The window measurements and lamp atlas use the original 3.86 m frame.
    # Project in that space without changing the fitted vertex buffer.
    fit = document['extras']['vehicle_frame'].get('body_fit')
    if fit:
        positions = positions.copy()
        bottom = document['extras']['vehicle_frame']['bottom_m']
        positions[:, 0] = (positions[:, 0] - fit['offset_x']) / fit['width_scale']
        positions[:, 1] = bottom + (positions[:, 1] - bottom) / fit['height_scale']
    groups = swift_material_groups(positions, faces)
    for name in ('Window glass', 'Tire rubber'):
        material = copy.deepcopy(document['materials'][0])
        material['name'] = name
        _set_solid_color(material, SWIFT)
        document['materials'].append(material)

    binary = bytearray(source_binary)
    primitives = []
    for material, group in enumerate(groups):
        indices = append_array(document, binary, group.ravel(), 'SCALAR', 5125)
        primitives.append({**primitive, 'indices': indices, 'material': material})
    document['meshes'][0]['primitives'] = primitives

    uv = append_array(document, binary, swift_body_uv(positions, faces), 'VEC2')
    primitives[0]['attributes'] = {**primitive['attributes'], 'TEXCOORD_0': uv}
    image = {'name': 'Swift body and lamps'}
    _store_png(document, binary, image, body_texture)
    document['images'] = [image]
    document['samplers'] = [{'wrapS': 33071, 'wrapT': 33071, 'minFilter': 9987, 'magFilter': 9729}]
    document['textures'] = [{'source': 0, 'sampler': 0}]
    # The opaque sRGB map already contains the muted paint underneath the lamps.
    pbr = document['materials'][0]['pbrMetallicRoughness']
    pbr['baseColorFactor'] = [1, 1, 1, 1]
    pbr['baseColorTexture'] = {'index': 0}
    document['buffers'][0]['byteLength'] = len(binary)
    return document, bytes(binary)


def generate_levels(document, binary, helper, *, slug=None):
    if slug is not None:
        document, binary = muted_appearance(document, binary, slug)
    swift_texture = swift_body_texture() if slug == SWIFT else None
    count = triangle_count(document)
    floor = sum(min(6, document['accessors'][p['indices']]['count'] // 3)
                for m in document['meshes'] for p in m['primitives'])
    levels = []
    for level, (ratio, texture_size) in enumerate(LEVELS):
        target = min(count, max(48, floor, int(count * ratio)))
        # Preserve material borders and UV discontinuities. Quality wins
        # over the requested count; LoDs must not tear a texture atlas apart.
        reduced, data, _ = simplify_vehicle(document, binary, helper, maximum=target, strict_budget=False, lock_borders=True,
                                             error_limit=(0., .01, .025, .04)[level])
        if slug is not None and (slug != REFERENCE or level == 0):
            # COLOR_0 participates in mesh reduction. Tint only the result.
            data = _shade_wheels(reduced, data, slug, level == 0, swift_texture)
        reduced, data = resize_textures(reduced, data, texture_size)
        packed = validated_glb(reduced, data)
        doc, data = read_glb(packed)
        levels.append((packed, {'triangles': triangle_count(doc), 'texture_limit': texture_size,
                                'textures': texture_inventory(doc, data)}))
    return levels
