"""Passenger car mirrors in length-normalized chassis space (X right, Y up, −Z forward)."""
import numpy as np

from .vehicle_assets import components


def mirror_vertices(slug, points, faces):
    """Identify the original housings before measuring the mirror-free body."""
    x, y, z = points.T
    # These two shells share triangles with the door at the stalk. Keep
    # those attachment vertices on the body transform.
    if slug == 'opel-astra-2008':
        return (abs(x) > .86) & (y > .18) & (y < .36) & (z > -.58) & (z < -.42)
    if slug == 'opel-corsa-b':
        return (abs(x) > .8) & (y > .22) & (y < .4) & (z > -.55) & (z < -.38)
    mask = np.zeros(len(points), bool)
    # The other housings are separate islands, including the Passat glass
    # and the single left-hand mirror on the three Fiat variants.
    for group in components(points, faces):
        if (abs(x[group]).min() > .64 and y[group].min() > .1 and
                y[group].max() < .49 and z[group].min() > -.9 and z[group].max() < -.2):
            mask[group] = True
    return mask


def fit_mirror_span(points, scales, mask, span):
    """Scale each mirror laterally about its inboard mounting edge."""
    for side in (-1, 1):
        selected = mask & (points[:, 0] * side > 0)
        if not selected.any():
            continue
        x = points[selected, 0] * side
        inner = x.min()
        if inner >= span / 2 or x.max() == inner:
            raise ValueError('Invalid mirror attachment or target span')
        factor = (span / 2 - inner) / (x.max() - inner)
        points[selected, 0] = side * (inner + (x - inner) * factor)
        scales[selected, 0] *= factor
