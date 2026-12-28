"""Palace and basilica roof materials and closed solids in local metres, +Z up."""
import numpy as np
from shapely.geometry import Polygon
import trimesh
from trimesh.visual.material import PBRMaterial


def roof_materials(name):
    """Keep the same four flat finishes on both landmarks."""
    return {
        "tiles": PBRMaterial(name=f"{name}_terracotta_roof", baseColorFactor=[153, 77, 51, 255], roughnessFactor=.9),
        "metal": PBRMaterial(name=f"{name}_roof_metal", baseColorFactor=[69, 76, 72, 255],
                             metallicFactor=.35, roughnessFactor=.7),
        "plaster": PBRMaterial(name=f"{name}_roof_plaster", baseColorFactor=[224, 213, 193, 255], roughnessFactor=.92),
        "glass": PBRMaterial(name=f"{name}_dormer_glass", baseColorFactor=[53, 76, 89, 255], roughnessFactor=.3),
    }


def loft(center, radius, profile, segments=32, exponent=1):
    """Closed elliptical rings with explicit end caps and one apex vertex."""
    angles = np.arange(segments) * 2 * np.pi / segments
    circle = np.column_stack([np.cos(angles), np.sin(angles)])
    circle = np.sign(circle) * np.abs(circle) ** exponent
    vertices, faces, rings = [], [], []
    for height, scale in profile:
        ring = list(range(len(vertices), len(vertices) + segments)) if scale else [len(vertices)]
        if scale:
            vertices.extend([*p, height] for p in circle * np.array(radius) * scale + center)
        else:
            vertices.append([*center, height])
        rings.append(ring)
    # Counterclockwise rings are seen from above. The lower cap faces down.
    for i in range(1, len(rings[0]) - 1):
        faces.append([rings[0][0], rings[0][i + 1], rings[0][i]])
    for lower, upper in zip(rings[:-1], rings[1:]):
        for i, a in enumerate(lower):
            b = lower[(i + 1) % len(lower)]
            if len(upper) == 1:
                faces.append([a, b, upper[0]])
            else:
                c, d = upper[(i + 1) % len(upper)], upper[i]
                faces.extend([[a, b, c], [a, c, d]])
    for i in range(1, len(rings[-1]) - 1):
        faces.append([rings[-1][0], rings[-1][i], rings[-1][i + 1]])
    return trimesh.Trimesh(vertices=vertices, faces=faces, process=False)


class Relief:
    """Horizontal and vertical metres as seen from outside, depth out of the wall."""

    def __init__(self, batches, origin, right=(1, 0)):
        self.batches = batches
        x, y = right
        self.matrix = np.array([[x, 0, y, origin[0]], [y, 0, -x, origin[1]],
                                [0, 1, 0, 0], [0, 0, 0, 1]], dtype=float)

    def shape(self, material, points, depth, back=-.02):
        mesh = trimesh.creation.extrude_polygon(Polygon(points), depth - back, engine="earcut")
        mesh.apply_translation([0, 0, back])
        self.batches[material].append(mesh.apply_transform(self.matrix))

    def window(self, x, bottom, top, width, rise=0.):
        """One plain pane with an optional shallow arch."""
        r = width / 2
        arc = [(x + r*np.cos(a), top - rise + rise*np.sin(a))
               for a in np.linspace(0, np.pi, 7 if rise else 2)]
        self.shape("glass", [(x-r, bottom), (x+r, bottom), *arc], .04)
