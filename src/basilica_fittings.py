"""Fixed church furnishings in plan metres, batched into the map by finish.

Z is relative to each walking surface. Large fittings reserve the same space
in the room graph that their solid geometry occupies in player collision.
"""
from collections import defaultdict

import numpy as np
from shapely.geometry import Polygon, box
import trimesh
from trimesh.visual.material import PBRMaterial

from .architectural_solids import Relief, loft

FINISHES = {
    "limestone": (202, 177, 137), "ivory": (238, 227, 199), "ochre": (162, 95, 42),
    "walnut": (61, 26, 13), "oak": (100, 54, 28), "brass": (227, 141, 37),
    "slate": (33, 39, 43), "wine": (139, 14, 18), "blue": (92, 143, 166),
    "glass": (205, 230, 239),
}


class Fittings:
    def __init__(self, plan, level, batches):
        self.batches = batches
        self.rooms = [r for r in plan["rooms"] if r["storey"] == level]
        self.z = [.01, *plan["upper_floors"]][level]
        self.height = [*plan["upper_floors"], plan["ceiling"]][level] - self.z

    def block(self, x, y, width, length):
        area = box(x-width/2, y-length/2, x+width/2, y+length/2)
        for room in self.rooms:
            if area.intersection(Polygon(room["polygon"])).area > .001:
                room.setdefault("fixtures", []).append(list(area.bounds))

    def solid(self, finish, x, y, width, length, bottom, top):
        mesh = trimesh.creation.box([width, length, top-bottom])
        mesh.apply_translation([x, y, self.z+(bottom+top)/2])
        self.batches[finish].append(mesh)

    def column(self, finish, x, y, r, bottom, top):
        self.batches[finish].append(loft((x, y), (r, r), [(self.z+bottom, 1), (self.z+top, 1)], 10))

    def arch(self, finish, x, y, radius, spring, rise, band, depth, side=False):
        # Elliptical ribs or continuous vaults. Local depth points toward the entrance.
        angles = np.linspace(0, np.pi, 17)
        inner = [(radius*np.cos(a), self.z+spring+rise*np.sin(a)) for a in angles]
        outer = [((radius+band)*np.cos(a), self.z+spring+(rise+band)*np.sin(a)) for a in angles]
        face = Relief(self.batches, (x, y), (0, 1) if side else (1, 0))
        face.shape(finish, inner + outer[::-1], depth/2, -depth/2)

    def panel(self, finish, x, y, width, bottom, spring, rise):
        radius = width/2
        arc = [(radius*np.cos(a), self.z+spring+rise*np.sin(a)) for a in np.linspace(0, np.pi, 13)]
        Relief(self.batches, (x, y)).shape(finish, [(-radius, self.z+bottom), (radius, self.z+bottom), *arc], .05)

    def cross(self, x, y, z, height, finish="brass"):
        w = height*.08
        self.solid(finish, x, y, w, w, z, z+height)
        self.solid(finish, x, y, height*.66, w*1.1, z+height*.60, z+height*.68)


def _pews(f, x, width, rows):
    """Two banks on a central aisle. Keep the cross aisle between groups open."""
    for sign in (-1, 1):
        cx = sign*x
        f.block(cx, (rows[0]+rows[-1])/2, width+.08, rows[-1]-rows[0]+.72)
        for y in rows:
            f.solid("oak", cx, y, width, .44, .39, .49)
            f.solid("walnut", cx, y-.23, width, .10, .09, .95)
            for end in (-1, 1):
                f.solid("walnut", cx+end*(width/2-.055), y, .125, .64, 0, .74)


def _shrine(f, y):
    # The small central case and its gilded oval distinguish this altar
    # from the crucifix in the lower church. Suggest the rays in silhouette.
    relief = Relief(f.batches, (0, y-.19))
    for finish, radius, depth in (("brass", 1., .09), ("ochre", .69, .14)):
        rim = []
        for i, a in enumerate(np.linspace(0, 2*np.pi, 32, endpoint=False)):
            r = radius * (.82 if finish == "brass" and i%2 else 1.)
            rim.append((r*np.cos(a), f.z+2.94+1.24*r*np.sin(a)))
        relief.shape(finish, rim, depth)
    f.solid("brass", 0, y-.40, .68, .21, 2.44, 3.44)
    f.solid("ivory", 0, y-.51, .51, .07, 2.52, 3.36)
    f.cross(0, y-.59, 2.64, .62, "ochre")


def _altar(f, y, width, tall=False, backdrop="blue"):
    # Three pairs of columns flank the upper shrine. The lower altar is
    # simpler, with a cross against the gold of the mosaic.
    top = 4.65 if tall else min(2.28, f.height-.5)
    span = width*.5
    f.block(0, y-.60, width, 2.0)
    f.solid("walnut", 0, y+.18, width, .35, 0, top-.18)
    f.panel(backdrop, 0, y-.03, width*.68, .47, top-.2, 1.32 if tall else .41)
    f.solid("brass", 0, y-.10, width*.46, .10, .76, .9)
    for sign in (-1, 1):
        for i in range(3 if tall else 1):
            x = sign*(span-.24-i*.34)
            f.column("ochre", x, y-.20, .14, .26, top-.18)
            for z in (.18, top-.29):
                f.solid("brass", x, y-.21, .33, .39, z, z+.15)
    f.solid("brass", 0, y, width+.12, .77, top-.18, top)
    f.arch("brass", 0, y-.12, width*.34, top-.03, 1.22 if tall else .34, .12, .32)
    if tall:
        _shrine(f, y)
    else:
        f.cross(0, y-.26, 1.1, top-.79, "walnut" if backdrop == "brass" else "brass")
    f.solid("ivory", 0, y-.27, width*.21, .53, .05, 1.32)
    f.panel("oak", 0, y-.56, width*.12, .83, 1.12, .13)
    f.solid("oak", 0, y-1.10, width*.60, .75, .02, .87)
    f.solid("ivory", 0, y-1.10, width*.69, .91, .86, .98)
    for sign in (-1, 1):
        f.column("brass", sign*width*.26, y-1.1, .055, .98, 1.24)
        f.column("ivory", sign*width*.26, y-1.1, .035, 1.23, 1.52)


def _entrance(plan, batches):
    f = Fittings(plan, 0, batches)
    # Enclose the stair through the hillside. The street landing is almost
    # ten metres below the principal floor but the steps need only 2.7 m overhead.
    rise = f.height
    for sign in (-1, 1):
        f.solid("limestone", sign*1.31, 6.32, .22, 12.62, -.20, rise+2.83)
        rail = Relief(batches, (sign*1.14, 0), (0, 1))
        rail.shape("oak", [(1.7, f.z+.87), (12.52, f.z+rise+.87),
                           (12.52, f.z+rise+.98), (1.7, f.z+.98)], .07, -.07)
    side = Relief(batches, (-1.25, 0), (0, 1))
    side.shape("ivory", [(0, f.z+2.7), (1.7, f.z+2.7), (12.6, f.z+rise+2.70),
                         (12.6, f.z+rise+2.9), (0, f.z+2.9)], 2.5, 0)
    for y in (1.7, 7.15, 12.6):
        f.arch("ochre", 0, y, 1.15, rise*(y-1.7)/10.9 + 2., .57, .15, .22)


def _stairwells(plan, batches):
    """Keep the uphill landing open. Enclose the sides and the drop at the low end."""
    for stair in plan["stairs"]:
        level = plan["rooms"][stair["room"]]["storey"]
        if level == 0:
            continue  # The street stair is enclosed by the passage walls.
        upper = Fittings(plan, level+1, batches)
        start, end = np.reshape(stair["opening"], (2, 2))
        center = (start+end)/2
        axis = stair["axis"]
        across = 1-axis
        low = start if stair["ascending"] else end
        for side in (-1, 0, 1):
            pos, size = center.copy(), end-start
            if side:
                pos[across] += side * (size[across]/2-.045)
                size[across] = .105
            else:
                pos[axis] = low[axis] + (.05 if stair["ascending"] else -.05)
                size[axis] = .12
            upper.solid("limestone", *pos, *size, -.025, .86)
            upper.solid("oak", *pos, *(size+.045), .85, .96)
        # Close off the triangular crawlspace underneath the freestanding stairs.
        right = (1, 0) if axis == 0 else (0, 1)
        depth = (end[across]-start[across])/2-.015
        base = stair["bottom"]-.21
        top = [stair["bottom"]-.12, stair["top"]-.12]
        if not stair["ascending"]:
            top.reverse()
        face = Relief(batches, center, right)
        run = (end[axis]-start[axis])/2
        face.shape("limestone", [(-run, base), (run, base), (run, top[1]), (-run, top[0])], depth, -depth)
        for side in (-1, 1):
            edge = side*(depth-.03)
            face.shape("oak", [(-run, top[0]-.04), (run, top[1]-.04),
                               (run, top[1]+.28), (-run, top[0]+.28)], edge+.065, edge-.065)


def _undercroft(f):
    spring = f.height-.96
    # Side flights lead up towards the vestibule. Keep all three approaches
    # open at the front of the lower church.
    for sign in (-1, 1):
        f.solid("limestone", sign*3.54, 12.64, 4.62, .16, -.1, f.height)
        f.solid("limestone", sign*8.15, 12.64, .70, .16, -.1, f.height)
        for x in (5.76, 7.87):
            f.solid("limestone", sign*x, 10.1, .17, 5.2, -.15, f.height)
        f.solid("limestone", sign*6.82, 7.54, 2.24, .20, -.10, f.height)
        f.solid("limestone", sign*5.38, 32.87, .16, 6.85, -.10, f.height)
        edge = 8.53 if sign < 0 else 7.37  # The south wall steps in at the sanctuary.
        f.solid("limestone", sign*(5.3+edge)/2, 29.55, edge-5.3, .17, -.10, f.height)
        for y in (16.9, 21.3, 25.7):
            x = sign*2.85
            f.block(x, y, .85, .85)
            f.solid("ochre", x, y, .62, .62, 0, spring)
            for z in (0, spring-.2):
                f.solid("limestone", x, y, .81, .81, z, z+.23)
            f.arch("ivory", x, y-2.2, 1.89, spring, .61, .19, .45, side=True)
    for x, r in ((-5.58, 2.42), (0, 2.54), (5.25, 1.99)):
        # The side flights rise into the nave through the first bay.
        start = 15.83 if x else 12.6
        f.arch("blue", x, (start+29.45)/2, r, spring, .76, .12, 29.45-start)
        for y in (16.9, 21.3, 25.7):
            f.arch("ivory", x, y, r-.08, spring, .64, .20, .42)
    f.solid("wine", 0, 20.25, 1.46, 15.18, .008, .024)
    _pews(f, 1.69, 1.64, (17.95, 19.08, 20.21))
    _altar(f, 28.84, 4.12, backdrop="brass")
    # Both side altars are on the left. Red stone memorials flank the main altar.
    for y in (19.1, 23.5):
        f.block(-7.93, y, 1.12, 2.14)
        f.solid("walnut", -7.93, y, .92, 1.9, 0, .85)
        f.solid("ivory", -7.93, y, 1., 2.1, .84, .94)
        f.solid("oak", -8.42, y, .20, 1.6, .76, 2.34)
        f.solid("brass", -8.26, y, .13, .09, 1.19, 2.18)
        f.solid("brass", -8.26, y, .15, .66, 1.8, 1.89)
    for sign in (-1, 1):
        f.solid("wine", sign*5.96, 29.41, 1.13, .18, .38, 2.20)
        f.cross(sign*5.96, 29.25, 1., .77)
    f.solid("limestone", 0, 36.22, 10.8, .18, -.07, f.height)
    # Family tomb behind the altar, between the two connecting doors.
    f.block(0, 33, 2.6, 2.25)
    f.solid("slate", 0, 33, 2.55, 2.20, .01, .22)
    f.solid("walnut", 0, 33, 2.16, 1.84, .21, 1.20)
    f.solid("slate", 0, 33, 2.42, 2.06, 1.19, 1.39)
    f.solid("brass", 0, 32.06, 1.16, .08, .53, .88)
    f.cross(0, 33.65, 1.38, 1.)
    for sign in (-1, 1):
        f.block(sign*4.82, 33.1, .92, 5.9)
        for y in (31.22, 33.1, 34.98):
            for z in (.12, 1.06):
                f.solid("slate", sign*4.88, y, .86, 1.77, z, z+.84)
                f.solid("brass", sign*4.44, y, .04, .76, z+.31, z+.52)
    # The second street entrance is a separate stair hall under the convent.
    f.solid("limestone", -10.2, 68.6, 11.9, .2, -.12, f.height)
    for x in (-16.10, -4.30):
        f.solid("limestone", x, 70.5, .2, 3.6, -.12, f.height)


def _nave(f):
    # Both banks stop for the crossing between the two vaulted bays.
    _pews(f, 3.02, 3.54, (9.1, 10.21, 11.32, 12.43, 13.54))
    _pews(f, 3.02, 3.54, (16.88, 17.99, 19.10, 20.21, 21.32))
    f.solid("wine", 0, 17.16, 2.12, 31.7, .009, .025)
    for sign in (-1, 1):
        f.solid("brass", sign*1.01, 17.16, .035, 31.6, .024, .031)
    # Tinted vaults and broad bands stand in for the painted ceilings.
    for y in (10.9, 20.5):
        f.arch("limestone", 0, y, 8.33, 5.2, 2.51, .12, 9.56)
        f.column("brass", 0, y, .039, 5.55, 7.79)
        f.column("brass", 0, y, .57, 5.42, 5.57)
        f.column("ivory", 0, y, .36, 5.14, 5.43)
    for y in (6.28, 15.58, 25.46):
        f.arch("ivory", 0, y, 7.73, 5.04, 2.47, .32, .62)
        f.arch("ochre", 0, y, 7.67, 5.04, 2.41, .12, .22)
        for sign in (-1, 1):
            x = sign*8.09
            f.solid("ivory", x, y, .71, .67, 0, 5.16)
            f.solid("ochre", x, y, .87, .87, 4.77, 5.14)
            f.block(x, y, .77, .70)
    for sign in (-1, 1):
        f.solid("ivory", sign*8.28, 15.9, .51, 19.3, 5.06, 5.22)
        for y in (10.77, 19.65):
            # Inset inner faces match the fixed exterior lights and preserve
            # the closed shell, like the glass on the palace roof.
            x = sign*8.41
            face = Relief(f.batches, (x, y), (0, -sign))
            top = [(1.0*np.cos(a), f.z+4.0+.88*np.sin(a)) for a in np.linspace(0, np.pi, 11)]
            face.shape("glass", [(-1., .42+f.z), (1., .42+f.z), *top], .045)
            f.arch("ochre", x, y, 1.0, 4., .88, .12, .19, side=True)
            f.solid("blue", x-sign*.06, y, .09, .11, .42, 4.88)
            for z in (1.51, 3.53):
                f.solid("blue", x-sign*.07, y, .11, 2.02, z, z+.10)
        # Side altars framing the arch to the sanctuary.
        x = sign*6.11
        f.block(x, 24.62, 3.08, 1.48)
        f.solid("limestone", x, 25.38, 3.95, .53, 0, 5.21)
        f.panel("blue", x, 25.06, 2.44, .75, 3.89, .82)
        f.arch("brass", x, 25.02, 1.22, 3.88, .82, .13, .25)
        for side in (-1, 1):
            f.column("ivory", x+side*1.41, 24.96, .14, .16, 4.77)
            f.solid("brass", x+side*1.41, 24.94, .36, .34, 4.61, 4.78)
        f.solid("oak", x, 24.49, 2.87, 1.04, .02, .87)
        f.solid("ivory", x, 24.49, 3.05, 1.13, .86, 1.)
        f.cross(x, 24.91, 1.66, 1.9)
    # Spandrel above the chancel arch and a solid back to the oratory.
    inner = [(4.18*np.cos(a), f.z+4.33+2.46*np.sin(a)) for a in np.linspace(np.pi, 0, 17)]
    Relief(f.batches, (0, 25.5)).shape("limestone", [
        (-8.25, f.z+4.33), *inner, (8.25, f.z+4.33), (8.25, f.z+7.86), (-8.25, f.z+7.86)
    ], .17, -.17)
    f.solid("ivory", -.55, 34.28, 15.58, .15, f.height-.04, 7.94)
    f.arch("ivory", 0, 25.49, 4.02, 4.33, 2.35, .39, .87)
    f.arch("brass", 0, 25.49, 3.96, 4.33, 2.28, .10, .94)
    f.arch("limestone", 0, 29.92, 4.31, 4.41, 2.49, .24, 8.65)
    for x in (-4.2, 4.2):
        f.column("ivory", x, 25.52, .31, 0, 4.46)
        f.solid("brass", x, 25.42, .78, .82, 4.18, 4.38)
        f.solid("ivory", x, 29.93, .38, 8.57, 4.12, 4.48)
        f.solid("limestone", x, 29.93, .24, 8.56, 4.45, 7.24)
        for y in (28.05, 32.07):
            f.column("ivory", x, y, .21, 0, 4.19)
            f.block(x, y, .46, .46)
        f.block(x, 25.52, .73, .75)
    # Raised pulpit to the right of the chancel, and the freestanding altar.
    f.column("walnut", 4.75, 23.54, .33, .02, 1.48)
    f.column("oak", 4.75, 23.54, .73, 1.44, 2.42)
    f.column("brass", 4.75, 23.54, .77, 2.39, 2.51)
    f.block(4.75, 23.54, 1.57, 1.57)
    _altar(f, 33.65, 4.48, tall=True)
    f.solid("ivory", 0, 27.41, 3.46, 1.14, .91, 1.04)
    for x in (-1.24, 1.24):
        f.solid("limestone", x, 27.41, .38, .89, 0, .92)
    f.block(0, 27.41, 3.47, 1.16)
    _altar(f, 42.96, 2.78)
    _pews(f, 1.86, 1.67, (38.14, 39.42))


def _gallery(f):
    f.solid("walnut", 0, 6.24, 17.1, .14, 0, .9)
    f.solid("brass", 0, 6.24, 17.14, .20, .87, .99)
    f.block(0, 6.24, 17.1, .14)
    f.solid("oak", 0, .87, 5.65, 1.29, .01, 1.25)
    f.block(0, .87, 5.65, 1.32)
    for i in range(-10, 11):
        height = 2.55 + .99*abs(np.cos(i*.37))
        f.column("brass", i*.257, 1.24, .10, 1.23, height)


def _convent(f):
    # The long tables, storage and simple individual cells are inferred.
    def cabinet(x, y, width, height):
        f.block(x, y, width, .74)
        f.solid("walnut", x, y, width, .64, .02, height)
        f.solid("oak", x, y, width+.08, .73, height-.04, height+.1)
        for sign in (-1, 1):
            f.solid("oak", x+sign*width*.24, y, width*.44, .68, .18, height-.1)
            f.solid("brass", x+sign*.14, y, .055, .75, .83, .91)

    for room in f.rooms:
        label = room["label"]
        x0, y0, x1, y1 = Polygon(room["polygon"]).bounds
        x, y = (x0+x1)/2, (y0+y1)/2
        if label.startswith("Cell "):
            bed = x if label == "Cell 4" else x0+.89
            f.solid("oak", bed, y1-1.6, 1.03, 2.17, .01, .34)
            f.solid("ivory", bed, y1-1.6, .96, 2.10, .32, .51)
            f.block(bed, y1-1.6, 1.06, 2.18)
        if label in ("Sacristy", "Robing room"):
            cabinet(8.92, 42.24, 2.85, 2.18)
        if label in ("Library", "Refectory", "Kitchen", "Reading room"):
            cabinet(x, 35.59, 3.1, 2.2 if label == "Library" else 1.02)
        if label in ("Archive", "Store", "Pantry", "Sacristy store", "Linen store"):
            cabinet(x, y1-.84, min(3.2, x1-x0-1.4), 1.86)
        if label in ("Refectory", "Chapter room", "Library", "Community room", "Brothers' hall"):
            long = x1-x0 > y1-y0
            w, d = (5., 1.3) if long else (1.3, 4.)
            f.solid("oak", x, y, w, d, .76, .86)
            for sign in (-1, 1):
                if long:
                    f.solid("walnut", x+sign*w*.39, y, .16, d*.83, .01, .77)
                    f.solid("oak", x, y+sign*1.09, w-.3, .44, .01, .48)
                else:
                    f.solid("walnut", x, y+sign*d*.39, w*.83, .16, .01, .77)
                    f.solid("oak", x+sign*1.09, y, .44, d-.3, .01, .48)
            f.block(x, y, w if long else 2.62, 2.62 if long else d)


def interior_meshes(plan):
    """Emit static solids and add their walking exclusions to the authored rooms."""
    batches = defaultdict(list)
    _entrance(plan, batches)
    _stairwells(plan, batches)
    _undercroft(Fittings(plan, 1, batches))
    _nave(Fittings(plan, 2, batches))
    _gallery(Fittings(plan, 3, batches))
    for level in (2, 3):
        _convent(Fittings(plan, level, batches))
    transform = np.eye(4)
    transform[:3, 0], transform[:3, 1], transform[:3, 3] = plan["u"], plan["v"], plan["origin"]
    result = {}
    for name, pieces in batches.items():
        mesh = trimesh.util.concatenate(pieces)
        mesh.apply_transform(transform)
        mesh.vertices = mesh.vertices.astype(np.float32).astype(float)
        mesh.merge_vertices(merge_tex=True, merge_norm=True)
        if not mesh.is_volume or mesh.area_faces.min() < 1e-10:
            raise ValueError(f"Invalid basilica furnishing after float32 export: {name}")
        mesh = trimesh.graph.smooth_shade(mesh, angle=np.radians(38), facet_minarea=None)
        mesh.metadata.pop("original_components", None)
        material = PBRMaterial(name="basilica_interior_"+name, baseColorFactor=[*FINISHES[name], 255],
                               metallicFactor=.25 if name == "brass" else 0., roughnessFactor=.87)
        mesh.visual = trimesh.visual.TextureVisuals(material=material)
        result[name] = mesh
    return result
