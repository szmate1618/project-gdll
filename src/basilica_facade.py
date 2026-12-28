"""Plain church window bays and the ramp to the north terrace."""
from .architectural_solids import Relief
from .building_details import _facades


def _terrace(batches, grade):
    # Use one slope like the palace approaches. The north door is decorative.
    landing = -12.45
    bottom = min(grade(-8.6, 0), grade(-11.8, 0)) - .65
    foot = grade(-9.7, 12.)
    if max(bottom, foot) < landing:
        face = Relief(batches, (-8.56, 0), (0, -1))
        face.shape("plaster", [(0, bottom), (0, landing), (-6., landing),
                               (-12., foot), (-12., bottom)], 3.21)


def church_facades(batches, polygon, basilica, grade):
    """Align the windows to the two slightly skewed sides of the nave."""
    front = Relief(batches, (0, 0))
    street = grade(0, 0)
    for x in (-5.59, 0, 5.59):
        front.window(x, -11.42, -8.13, 1.91, .76)
        if x and street < -14:
            front.window(x, -15.68, -13.69, 1.76, .27)
    # Leave the central balcony door clear below the window.
    front.window(0, -5.70, -3.21, 1.84, .76)

    for facade in _facades(polygon):
        start = (facade.start - basilica.origin) @ basilica.axes.T
        right = facade.direction @ basilica.axes.T
        length = facade.length
        depth = start[1] + right[1]*length*.5
        if depth < 1 or depth >= 34 or length < 1.8:
            continue  # Street front or a wing with regular window openings.
        face = Relief(batches, start, right)
        if depth >= 22:
            for x in (length*.25, length*.75):
                for z in (-4.2, -7.2):
                    face.window(x, z, z+1.6, 1.08)
            continue

        def along(y):
            return (y - start[1]) / right[1]

        for pos in (3.14, 10.77, 19.65):
            face.window(along(pos), -7.81, -3.03, 1.84, .76)
            if start[0] > 0 and street < -14:
                sill = max(-15.53, grade(8.65, pos)+.54)
                face.window(along(pos), sill, sill+1.95, 1.78, .25)
        if start[0] > 0:
            face.window(along(3.14), -11.54, -8.87, 1.68, .68)
        else:
            _terrace(batches, grade)
            face.window(along(3.14), -12.45, -9.68, 1.60)
            for pos in (28.5, 32):
                face.window(along(pos), -4.64, -3.12, 1.07)
