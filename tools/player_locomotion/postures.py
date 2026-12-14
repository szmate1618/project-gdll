"""Low locomotion keys. Keep head pitch independent of the folded torso."""
from tools.player_locomotion.directions import clip, opposite, pose


def posture_clips():
    def low(sway, hips, chest, left, right, feet=(0, 0, 0, 0)):
        return pose(sway, hips, chest, left, right, feet, look=(5, 0, 0))

    def symmetric(seconds, half):
        return clip(seconds, half + [opposite(key) for key in half])

    # Keep the elbows outside the thighs. The weight shifts over the
    # leading heel while the trailing foot skims just above the ground.
    idle = symmetric(3.6, [
        low((0, 0), (25, 0, 0), (47, 0, 0), (-42, 16, 68), (-42, 16, 68)),
        low((.5, 1), (24, 1, 0), (46, -1, 0), (-44, 17, 69), (-40, 16, 67)),
    ])
    walk = symmetric(.58, [
        low((1, -3), (25, 6, -1), (47, -6, -2), (-29, 19, 70), (-55, 17, 74)),
        low((4, -5), (27, 4, -3), (49, -4, -3), (-33, 22, 75), (-53, 18, 78), (0, 0, 4, 12)),
        low((5, 1), (24, 0, -2), (46, 1, -1), (-42, 19, 77), (-42, 20, 77), (0, 0, 8, 9)),
        low((2, 0), (24, -4, 0), (46, 5, 1), (-54, 17, 75), (-30, 20, 71), (0, 0, 4, -4)),
    ])
    back = symmetric(.62, [
        low((1, -2), (24, 4, -1), (46, -5, -1), (-51, 21, 64), (-31, 19, 68)),
        low((4, -4), (26, 3, -3), (48, -3, -3), (-49, 23, 71), (-36, 20, 70), (0, 0, 3, -7)),
        low((4, 0), (24, 0, -2), (46, 1, -2), (-39, 20, 67), (-43, 21, 72), (0, 0, 6, 3)),
        low((2, -1), (23, -3, 0), (45, 4, 0), (-32, 19, 66), (-51, 22, 69), (0, 0, 4, 11)),
    ])
    side = clip(.48, [
        low((2, -5), (25, 4, -3), (47, -5, -4), (-27, 32, 64), (-45, 19, 71)),
        low((5, -7), (27, 2, -5), (49, -2, -6), (-33, 34, 69), (-41, 18, 74), (0, 0, 4, 5)),
        low((6, -3), (25, -2, -4), (48, 4, -5), (-42, 28, 73), (-36, 20, 75), (0, 0, 6, 6)),
        low((3, -2), (24, -4, -2), (46, 6, -3), (-48, 23, 74), (-29, 23, 70), (0, 0, 3, 3)),
        low((-1, -4), (25, -3, 0), (47, 4, 0), (-49, 19, 74), (-28, 26, 67)),
        low((-3, -6), (27, -2, 1), (49, 0, 2), (-44, 21, 74), (-33, 29, 68), (4, 6, 0, 0)),
        low((-4, -3), (25, 0, 1), (48, -3, 2), (-35, 29, 70), (-41, 23, 69), (7, 9, 0, 0)),
        low((-1, -2), (24, 2, -1), (46, -6, -1), (-28, 32, 64), (-47, 21, 72), (3, 4, 0, 0)),
    ])

    def prone(sway, hips, chest, left, right, lift=0):
        return pose(sway, hips, chest, left, right, (lift, 0, 0, 0), look=(28, 0, 0))

    # Forearms brace the idle pose. Each stroke rolls one shoulder forward
    # and draws the opposing knee out. The live solver fits each support.
    rest = symmetric(3.8, [
        prone((0, 0), (93, 0, 0), (81, 0, 0), (-106, 28, 80), (-106, 28, 80)),
        prone((0, 0), (93, 0, 0), (79.5, 1, 0), (-108, 27, 81), (-105, 28, 80)),
    ])
    crawl = symmetric(1.12, [
        prone((0, 0), (93, 0, 0), (81, 0, -2), (-113, 36, 69), (-101, 28, 86), 4.7),
        prone((-2.9, .4), (92, 0, 4), (80, 0, -5), (-127, 29, 55), (-94, 31, 93), 3.2),
        prone((-3.9, 0), (93, 0, 6), (81, 0, -6), (-137, 23, 44), (-89, 36, 99)),
        prone((-2.5, -.5), (94, 0, 3), (82, 0, -3), (-120, 26, 64), (-97, 39, 82)),
    ])
    return {"crouchIdle": idle, "crouchWalk": walk, "crouchBack": back,
            "crouchSide": side, "proneIdle": rest, "crawl": crawl}
