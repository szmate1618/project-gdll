"""Roof silhouettes above the Máriabesnyő eaves, in church-local metres."""
import numpy as np
import trimesh

from .architectural_solids import Relief, loft


def _box(batches, material, center, size, bottom, top):
    mesh = trimesh.creation.box([*size, top-bottom])
    mesh.apply_translation([*center, (bottom+top)/2])
    batches[material].append(mesh)


def _hip(batches, bounds):
    x0, y0, x1, y1, rise = bounds
    x, y = (x0+x1)/2, (y0+y1)/2
    run = min(x1-x0, y1-y0)*.44
    ridge = ([(x0+run, y, rise), (x1-run, y, rise)] if x1-x0 > y1-y0 else
             [(x, y0+run, rise), (x, y1-run, rise)])
    corners = [(a, b, -.06) for a in (x0, x1) for b in (y0, y1)]
    batches["tiles"].append(trimesh.convex.convex_hull(np.array(corners+ridge)))


def _cross(batches, x, y, z, size):
    width = .10*size
    _box(batches, "metal", (x, y), (width, width), z, z+size*1.35)
    _box(batches, "metal", (x, y), (size*.89, width*1.2), z+size*.86, z+size*.96)


def _clock(face):
    # A flat dial and two hands are enough to read against the sky.
    z = 10.42
    dial = [(1.16*np.cos(a), z+1.16*np.sin(a)) for a in np.arange(16)*np.pi/8]
    face.shape("glass", dial, .09)
    face.shape("plaster", [(-.60, z+.30), (-.54, z+.43), (0, z+.09),
                           (.66, z+.65), (.75, z+.54), (0, z-.09)], .13, .07)


def _tower(batches, profile):
    center = (0., 3.05)
    _box(batches, "plaster", center, (6.36, 6.36), -.07, 12.05)
    # One curved shoulder on each side connects the tower to the street wall.
    front = Relief(batches, (0, 0))
    for sign in (-1, 1):
        front.shape("plaster", [(sign*x, z) for x, z in
                    [(3.1, 0), (3.1, 3.6), (4.7, 3.1), (6.2, 1.65), (8.18, 1.2), (8.18, 0)]], .04, -.73)
    for right in ((1, 0), (0, 1), (-1, 0), (0, -1)):
        origin = np.array(center) + np.array([right[1], -right[0]])*3.18
        face = Relief(batches, origin, right)
        face.window(0, 1.14, 2.61, 1.44, .30)
        face.window(0, 5.08, 8.86, 1.99, .86)
        _clock(face)
    batches["metal"].append(loft(center, [1, 1], profile, segments=20, exponent=.53))
    _cross(batches, *center, profile[-1][0]-.05, 2.06)


def roofscape(batches, data):
    for bounds in data["hipped_sections_m"].values():
        _hip(batches, bounds)
    for x, y in data["chimneys_xy_m"]:
        _box(batches, "plaster", (x, y), (.71, .78), 2.78, 5.11)
        _box(batches, "metal", (x, y), (.93, .99), 5.06, 5.22)
    _tower(batches, data["belfry_profile_m"])

    # The long nave cap has a dark skirt. A lower dome covers the sanctuary.
    center = (0, 16.23)
    batches["metal"].append(loft(center, (8.96, 11.18),
        [(-.06, 1), (1.34, .86), (2.54, .81)], segments=24, exponent=.42))
    batches["tiles"].append(loft(center, (8.96, 11.18),
        [(2.46, .83), (3.88, .77), (4.67, .70), (5.42, .47), (6.62, 0)], segments=24, exponent=.42))
    _cross(batches, *center, 6.53, 1.57)
    batches["metal"].append(loft((.45, 37.2), (5.22, 5.36),
        [(1.68, 1), (3.40, .91), (4.54, .69), (5.13, .36), (6.02, 0)], segments=20, exponent=.71))
    _cross(batches, .45, 37.2, 5.94, 1.44)

    turret = (0, 48.72)
    _box(batches, "plaster", turret, (2.42, 2.42), 2.81, 6.51)
    batches["metal"].append(loft(turret, [1.50]*2, [(6.45, 1), (10.16, 0)], 8, .36))
    _cross(batches, *turret, 10.06, .74)
