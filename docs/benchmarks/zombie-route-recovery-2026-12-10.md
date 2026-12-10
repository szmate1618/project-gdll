# Zombie route recovery on the published town

The [crowd and terrain follow-up](#crowd-and-terrain-follow-up) recorded
**zero stalls** at 60, 120, 180 and 240 seconds. The earlier comparisons
below show the effects of corner, railing and tree avoidance changes.

The 60-second comparison went from **13 stalled travelers to zero**.
At 120 seconds the count fell from **34 to 10**, with no new stalled IDs.
The 13 affected actors moved 3.64–6.01 m in the final five seconds of the
new run. The lowest displacement among the other actors was 5.25 cm (ID 489),
just above the cutoff in both builds. A single time window cannot establish
that every route finishes.

## Measurement

I used the [October definition](zombie-route-progress-2026-10-24.txt).
A traveler must be active at both ends of the five-second window, have more
than 1 m left to the goal and move less than 5 cm horizontally between the
two samples. This counts a long wait or a return to the same spot as a stall.
It measures net displacement, including lateral movement.

The control used revision `14953dc` with the same 12 significant digits for
final coordinates as for starting coordinates. The old six-digit output could
round away several millimetres at map scale. The fixture used the [unchanged
published town](prefab-walk-2026-12-10.md), its matching `godollo.navmesh`
(SHA-256 `a72e140d79b9fdcb2e4e987c2fac6696bc69aba89a8213c3c2f8070dd7beeb08`),
seed 42 and 1,600 scenario travelers. The two builds produced byte-identical
start and goal tables. 1,584 actors qualified for the distance comparison.
The final two runs, with profiling off and on, had identical final poses.
No runtime path searches or active endpoint mesh escapes occurred. Final
blocking contacts fell from two to zero. This run checks endpoints and does
not measure frame rate or every intermediate contact.

| Change applied cumulatively | Stalls | IDs still below 5 cm |
| --- | ---: | --- |
| Control | 13 | 766, 911, 1006, 1027, 1087, 1111, 1208, 1242, 1286, 1346, 1382, 1418, 1447 |
| Additional representable points near tangent turns and on stored segments | 4 | 766, 911, 1208, 1447 |
| Reconnect a displaced traveler from up to 50 cm | 3 | 766, 1208, 1447 |
| Bounded physical sidestep, including a rejected slide | 0 | None |

## What stopped the current actors

- **1006, 1027, 1242, 1286, 1346 and 1382** stopped 15–40 micrometres
  from the next portal. The rounded position could not make a covered
  connection through the turn. **1418** stopped 13 cm from the turn.
  **1087** had lost a clear connection to the next waypoint. **1111**
  was moving tangent to a wall. All nine resumed with the additional
  candidate positions. A rotated map-scale regression stalls on the old
  implementation and reaches its goal on the new implementation.
- **911** was 35.5 cm off its original leg with no clear connection to the
  waypoint 55.6 m away. Rejoining that leg required a wider local reach
  than the 15 cm corner neighborhood. The actor walks back under the
  original speed limit and still has to clear both segments.
- **766, 1208 and 1447** walked nearly perpendicular to the side railings
  of buildings 308353923, 558333194 and 292576929 respectively. Their
  horizontal routes were covered. A standing body hit the rail, with a
  building wall on one side. No nearby trunk or other traveler explained
  the stop. For 766 the physical slide also failed mesh validation, so
  recovery needed the original intended direction even though no motion
  was accepted.

After 0.75 s of persistent effort with negligible motion, scenario travel
checks for a short static barrier. A side probe and forward probes identify
a possible way around the edge. Real movement uses the normal speed limit,
full body and crowd solver, ground support and mesh checks. A continuous wall
still blocks travel. Ordinary pursuit and normal queue waits do not request
this maneuver. The per-traveler movement cache grew from 88 to 104 bytes,
25 KiB more for these 1,600 travelers. The [runtime guide](../ZOMBIE_NAVIGATION_RUNTIME.md)
describes the limits and invalidation rules.

## Longer run

I repeated the comparison at 120 seconds with 6,900 warm-up steps, 300 measured
steps and one round per build. Of 1,576 eligible travelers, 34 stalled in the
control and 10 in the revised build. All 10 were also stalled in the control.
The original 13 from the 60-second control had all resumed. Blocking contacts
at the endpoint fell from two to zero. The maximum difference from the ground
sample stayed at 18.2 cm in both builds.

A diagnostic replay at 119 seconds found a clear mesh segment to the next
waypoint for all 10. The remaining cases fall into three groups.

- **240 and 582** stood 60 cm apart and each had two trunks in steering
  range. The pair was at the body-spacing limit.
- **489, 659, 702, 949, 1314, 1317 and 1508** each had a trunk within the
  40 cm probe radius. In particular 489 moved just 2.3 cm in the last five
  seconds. Nearby trees and the available space for passing need a separate
  steering check. These measurements do not establish that the tree was the
  sole cause in each case.
- **754** had no trunk nearby. Its steep contact had a vertical normal
  component of 0.586 and its feet were 18.2 cm above the sampled ground.
  Check the supported step and slope at (81.038, −11.448, 1048.552).

## Tree avoidance follow-up

I replayed the same 1,600 routes after adding local trunk recovery. The
five-second displacement rule above, scenario seed and map were unchanged.
Every run used a byte-identical route table. For the 180-second control I
linked the navigation and travel implementations from `3e29215` into the
same benchmark. Use 10,500 warm-up steps and one 300-step round to repeat
that window.

| Window | Previous stalls | New stalls | Newly stalled IDs |
| --- | ---: | ---: | ---: |
| 55–60 s | 0 | 0 | 0 |
| 115–120 s | 10 | 1 | 0 |
| 175–180 s | 19 | 8 | 0 |

All nine previously stalled travelers near trees moved **3.41–6.00 m**
in the 115–120 s window. ID 949 had a turn inside a trunk. The new
approach steers outside the bend when both legs are covered. IDs 702 and
1317 initially needed to move away from the waypoint to get around a
trunk beside a boundary. A single sideways step returned them to the
same spot. Holding the turn around the tree let them advance another
72 and 67 m respectively between 120 and 180 s.

ID 754 remained at the steep contact described above. At 180 s the
additional stops were 240, 268 and 582 in one group, 730 and 1425 in
another, and two isolated travelers, 907 and 1199. The groups had about
60 cm of center spacing. These samples do not establish the causes of the
two isolated stops. All 1,600 feet were on the mesh with zero blocking
contacts at all three endpoints. No runtime path searches occurred.
The two 60-second rounds produced identical final poses.

## Crowd and terrain follow-up

The control for this comparison was `c9bb4ce`. I used the same five-second
windows and added a four-minute run with 14,100 warm-up steps and 300
measured steps. At 240 seconds all eight previous stalls persisted in the
control, joined by 21, 100, 837 and 1383.

| Window | Eligible travelers | Control stalls | Revised stalls | Smallest revised displacement |
| --- | ---: | ---: | ---: | ---: |
| 55–60 s | 1,584 | 0 | 0 | 3.64 m |
| 115–120 s | 1,576 | 1 | 0 | 3.32 m |
| 175–180 s | 1,571 | 8 | 0 | 3.62 m |
| 235–240 s | 1,568 | 12 | 0 | 2.20 m |

Between 180 and 240 seconds the eight original travelers each got
**67.2–71.8 m closer to their goals**. All twelve who stalled in the
four-minute control gained 4.59–5.98 m toward their goals in the final
five seconds of the revised run.

The route tables were byte-identical across runs. Active and finished
flags matched the control at each endpoint. All 1,600 travelers were on
the mesh at every checkpoint, with zero blocking contacts and at most
4.8 cm of ground height difference. No runtime path searches occurred.
The two 60-second rounds had identical final poses. These checks cover
four windows on one seed. They cannot rule out stops between samples.

The 180-second replay exposed four different problems.

- **240, 268 and 582** gathered at a gap narrower than a body between two
  trunks. Brief changes of direction kept resetting the old slow timer.
  Recovery now measures displacement from the start of the slowdown and
  checks that the traveler is still slow before turning.
- **730 and 1425** met head-on. A sustained blockage now triggers a check
  for room to pass. Both try the same side relative to their own heading.
  Short queues still wait for the other body to move.
- **754** hit a raised edge. The physical slide would have left the mesh.
  **1199** stopped where two terrain triangles meet. Both can now probe
  for a supported sideways step while keeping the original route.
- **907** stopped at a corner where the requested step rounded to zero on
  X and 7.6 micrometres on Z. The body ignored that tiny step. Navigation
  now tries another covered connection when rounding leaves a step at or
  below the movement cutoff.

## What happened to October's 23 IDs

I checked the archived final positions, travel totals and nearest neighbors
in `quality-final-short` from the October run. I also probed the current town
at those positions with a 40 cm trunk query and a padded standing capsule.
These are diagnostic associations. The older traces lack the live path,
contact normals and movement intent needed to prove each original cause.

| Evidence at the archived endpoints | October IDs |
| --- | --- |
| Pairs about 60 cm apart, consistent with a crowd wait | 31 and 150, 1288 and 1467 |
| Trunk within the probe radius | 46, 463, 700, 727, 836, 1260 |
| Other steep surface within the padded probe | 1001, 1466 |
| No nearby blocker in these checks, cause unresolved | 152, 278, 489, 688, 695, 867, 965, 1116, 1329, 1433, 1541 |

Only 31, 46, 150, 152, 278, 463 and 489 still have the same starting
coordinates. None fell below 5 cm at 60 seconds in the current control.
For the other 16, even the nearest current spawn was 19–214 m from the
archived start. This is why the paired comparison starts at 13.

## Reproduction

```bash
cmake --build build -j4 --target benchmark_zombie_updates test_zombie_navigation test_zombie_travel
ctest --test-dir build -R '^viewer_zombie_(navigation|travel)$' --output-on-failure
./build/multiplayer/benchmark_zombie_updates output/godollo.glb scenarios/test-horde/scenario.toml \
    build/route-check -526.465 296.095 optimized --warmup-steps 3300 --steps 300 --rounds 2
```

For the longer check, use a separate output directory, `--warmup-steps 6900`
and `--rounds 1`. Run the following from the repository root to list the
stalled IDs for the selected directory.

```python
import csv
import math
from pathlib import Path

folder = Path("build/route-check")

def read(name):
    with (folder / (name + ".csv")).open() as stream:
        return {int(row["id"]): row for row in csv.DictReader(stream)}

def xz(row, prefix=""):
    return [float(row[prefix + axis]) for axis in "xz"]

start, end, routes = map(read, ("window-start", "quality", "routes"))
print([i for i, a in start.items()
       if int(a["active"]) and int(end[i]["scenario_active"])
       and math.dist(xz(end[i]), xz(routes[i], "goal_")) > 1
       and math.dist(xz(end[i]), xz(a)) < .05])
```
