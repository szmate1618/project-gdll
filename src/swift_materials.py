"""Recover the Swift's glass and rubber on the already simplified chassis.

The selected mesh combines the original white parts. Classify whole triangles
in the fitted 3.86 m frame (Y up, -Z forward), independent of index order.
"""
import numpy as np

from .vehicle_assets import components


def _windows(triangles):
    # Measured openings in chassis-local meters. Use the full triangle bounds
    # to leave the roof, pillars, mirrors and narrow strips below the glass alone.
    x, y, z = triangles.transpose(2, 0, 1)
    left = x.mean(axis=1) < 0
    inner, outer = np.abs(x).min(axis=1), np.abs(x).max(axis=1)
    bottom, top = y.min(axis=1), y.max(axis=1)
    front, back = z.min(axis=1), z.max(axis=1)

    windshield = (bottom > .28) & (top < .75) & (back < -.32) & (inner < .55)
    # The low corners extend farther aft than the cowl at the base of the screen.
    windshield &= (top > .34) | (back > -.85)
    hatch = (front > 1.30) & (bottom > .40) & (top < .71) & (outer < .52)
    sides = (bottom > .31) & (top < .74) & (top > .46) & (outer < .74)
    front_doors = sides & (front > -.53) & (back < .36)
    rear_doors = sides & (front > .41) & (back < 1.03)
    for pane in (windshield, hatch, front_doors, rear_doors):
        if not pane[left].any() or not pane[~left].any():
            raise ValueError('Expected Swift windshield, hatch glass and four door windows')
    return windshield | hatch | front_doors | rear_doors


def _tires(positions, faces):
    # At coarse levels simplification can move the top or bottom of a
    # tire by over 10 cm. Distinguish it from the inset rim and bumper
    # by its hub height and diameter along both radial axes.
    rubber = np.zeros(len(positions), dtype=bool)
    wheels = set()
    for indices in components(positions, faces):
        part = positions[indices]
        low, high = part.min(axis=0), part.max(axis=0)
        center = (low + high) / 2
        if abs(center[1] + .35) < .08 and min(high[1:] - low[1:]) > .48:
            corner = (center[0] < 0, center[2] < 0)
            if corner in wheels:
                raise ValueError('Ambiguous Swift tire components')
            wheels.add(corner)
            rubber[indices] = True
    if len(wheels) != 4:
        raise ValueError('Expected four separate Swift tire shells')
    return rubber[faces].all(axis=1)


def swift_material_groups(positions, faces):
    """Partition existing index triples into body, window glass and tire rubber."""
    glass = _windows(positions[faces])
    tires = _tires(positions, faces)
    body = ~(glass | tires)
    if not body.any() or (glass & tires).any():
        raise ValueError('Invalid Swift material regions')
    return faces[body], faces[glass], faces[tires]
