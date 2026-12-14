"""One-shot entries for the facing-relative diagonals, mirrored at runtime."""
from tools.player_locomotion.directions import pose
from tools.player_locomotion.transitions import transition


def diagonal_clips():
    idle = pose((0, 0), (0, 0, 0), (2, 0, 0), (4, 10, 17), (4, 10, 17))
    # The right foot opens. Lead the hips into the travel direction while
    # looking forward. Reverse the shoulder drive when stepping backwards.
    start = transition(.36,
        ((.2, .2, "LR"), idle),
        ((.61, .61, "L"), pose((3, -4), (3, -3, -3), (6, -2, 1), (2, 20, 32), (10, 12, 31))),
        ((1.02, 1.02, "L"), pose((4, -8), (5, -8, -2), (13, 3, 5), (-6, 25, 50), (23, 16, 44))),
        ((1.43, 1.43, "L"), pose((1, -6), (7, -13, 1), (16, 8, 8), (-15, 29, 68), (31, 20, 56))),
        ((1.84, 1.84, "R"), pose((-2, -8), (6, -10, 4), (14, 7, 7), (-10, 27, 73), (37, 24, 61))),
        ((2.12, 2.12, "R"), pose((-4, -7), (4, -4, 4), (12, 3, 4), (1, 21, 64), (26, 22, 65))),
        ((2.12, 2.12, "R"), pose((-2, -3), (2, 0, 2), (9, -4, 3), (15, 18, 59), (10, 20, 63))))
    retreat = transition(.36,
        ((-.2, .2, "LR"), idle),
        ((-.61, .61, "L"), pose((3, -4), (-1, 3, -3), (2, -2, 1), (14, 18, 34), (-2, 12, 26))),
        ((-1.02, 1.02, "L"), pose((4, -8), (-3, 8, -1), (-3, -8, 4), (25, 27, 49), (-7, 17, 43))),
        ((-1.43, 1.43, "L"), pose((1, -7), (-4, 12, 1), (-7, -14, 7), (31, 32, 54), (-12, 21, 56))),
        ((-1.84, 1.84, "R"), pose((-3, -9), (-3, 8, 4), (-4, -10, 6), (27, 31, 62), (-7, 24, 65))),
        ((-2.12, 2.12, "R"), pose((-4, -6), (-2, 4, 3), (-1, -5, 5), (18, 25, 60), (3, 20, 60))),
        ((-2.12, 2.12, "R"), pose((-1, -3), (0, 0, 1), (2, 3, 2), (6, 17, 58), (17, 22, 53))))

    def stop(d, sprint):
        # Brake on the outside foot. At sprint speed allow another
        # footfall before the shoulders settle over both soles.
        peak = (3.98 if d > 0 else 3.45) if sprint else 2.12
        shift = -1 if sprint else 1
        frames = [
            ((d * peak, peak, "L" if sprint else "R"),
             pose((-2 * shift, -5), (4, -7*d, 3), (9*d, 7*d, 2), (-10, 22, 63), (26, 21, 54)))]
        if sprint:
            frames.extend([
                ((d * (peak - .95), peak - .95, "L"),
                 pose((4, -10), (4, -11*d, -4), (11*d, 10*d, 3), (35, 29, 74), (-17, 24, 84))),
                ((d * (peak - 1.9), peak - 1.9, "-"),
                 pose((1, -7), (1, -4*d, 1), (6*d, 3*d, 1), (10, 32, 77), (12, 34, 79)))])
        mid = max(.5, peak - (2.85 if sprint else .81))
        frames.extend([
            ((d * mid, mid, "R"), pose((-4, -10), (-2*d, 5*d, 3), (3, -8*d, -3), (-13, 27, 66), (33, 38, 62))),
            ((d * .36, .36, "R"), pose((-6, -15), (-4*d, 8*d, 1), (3-6*d, -13*d, -7), (-11, 33, 59), (24, 43, 51))),
            ((0, 0, "R"), pose((-4, -12), (-3*d, 4*d, -1), (2-5*d, -8*d, -6), (-3, 23, 45), (9, 33, 39))),
            ((0, 0, "LR"), pose((-2, -6), (0, 1, -1), (1, 2*d, -2), (6, 16, 32), (1, 20, 28))),
            ((0, 0, "LR"), pose((0, -2), (1, 0, 0), (3, 1, 0), (6, 12, 22), (2, 12, 20))),
            ((0, 0, "LR"), idle)])
        return transition(.56 if sprint else .36, *frames)

    # Break from straight travel into a right diagonal, or cross from a
    # left diagonal to a right one while preserving the forward component.
    def cut(sprint, cross):
        if cross:
            v = 3.98 if sprint else 2.12
            lateral = ([-v, -2.44, -.9, .32, 1.1, 1.87, 2.64, 3.4, v] if sprint else
                       [-v, -.78, .28, .95, 1.62, v, v])
            path = [(v, y) for y in lateral]
        else:
            path = ([(6, 0), (4.91, .54), (3.98, 1.12), (3.98, 1.89), (3.98, 2.66),
                     (3.98, 3.43), (3.98, 3.98), (3.98, 3.98), (3.98, 3.98)] if sprint else
                    [(3, 0), (2.12, .49), (2.12, 1.16), (2.12, 1.84), (2.12, 2.12),
                     (2.12, 2.12), (2.12, 2.12)])
        twist = 14 if cross else 6
        keys = [
            ("L", pose((1, -4), (4, twist, -3), (10, -twist, 0), (25, 22, 58), (-9, 20, 60))),
            ("L", pose((4, -9), (4, twist, -4), (12, -twist-6, 3), (37, 31, 69), (-13, 24, 66)))]
        if sprint:
            keys.extend([
                ("-", pose((1, -7), (6, 2, 1), (16, -12, 7), (11, 33, 78), (14, 31, 79))),
                ("R", pose((-3, -11), (4, -6, 4), (14, -4, 8), (-14, 25, 83), (33, 37, 70)))])
        keys.extend([
            ("L", pose((6, -16 if cross else -11), (5, 4, -3), (15, -19, 9), (40, 40, 71), (-13, 35, 76))),
            ("L", pose((3, -10), (6, -7, 3), (14, -18, 11), (29, 39, 78), (-6, 36, 76))),
            ("-", pose((0, -5), (5, -12, 5), (13, -7, 9), (10, 28, 73), (15, 31, 68))),
            ("R", pose((-4, -8), (4, -9, 4), (11, 3, 5), (-7, 22, 70), (29, 26, 61))),
            ("R", pose((-2, -4), (3, -4, 2), (9, 6, 3), (2, 19, 63), (24, 23, 59)))])
        return transition(.64 if sprint else .42, *[((*v, feet), key) for v, (feet, key) in zip(path, keys, strict=True)])

    return {"diagonalStart": start, "backDiagonalStart": retreat,
            "diagonalStop": stop(1, False), "diagonalSprintStop": stop(1, True),
            "backDiagonalStop": stop(-1, False), "backDiagonalSprintStop": stop(-1, True),
            "diagonalCut": cut(False, False), "diagonalSprintCut": cut(True, False),
            "crossCut": cut(False, True), "sprintCrossCut": cut(True, True)}
