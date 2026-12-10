# Outdoor rendering experiments on Radeon 660M, 2026-12-10

**Try terrain horizon and sun receiver culling together for direct outdoor
rendering.** The pair cut completed frame time by 24.2% and 13.5% in the
two forest views, 13.2% in the clearing and 8.2% on the street. Sun culling
was the more consistent individual change. Leave late terrain shading
optional. It helped looking down at a road and into the industrial yard,
but added work in both forests, the clearing and the level street view.
The [viewer and client](../VIEWER.md#outdoor-rendering-experiments)
now enable the pair by default. The late terrain pass remains opt-in.
See the [full gameplay comparison](outdoor-gameplay-2026-12-10.md).

## Completed render time

The table uses fresh runs after Firefox closed. The baseline column is
milliseconds per frame. All other columns give
**milliseconds saved per frame** against that baseline. Positive means
faster. Counts in parentheses show how many of six paired rounds improved.
The two forest rows follow the order in [the camera file](../../tests/outdoor_views.txt).

| Camera | Baseline | Horizon | Sun | Late terrain | Horizon + sun | All three |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Forest A | 5.537 | +0.535 (6) | +0.820 (6) | −0.182 (0) | +1.341 (6) | +1.166 (6) |
| Forest B | 5.228 | 0.000 (3) | +0.708 (6) | −0.052 (0) | +0.705 (6) | +0.635 (6) |
| Old forest, 100 m cutoff | 4.577 | +0.007 (4) | +0.577 (6) | −0.003 (2) | +0.568 (6) | +0.575 (6) |
| Aerial | 3.762 | +0.011 (4) | +0.002 (4) | +0.008 (4) | +0.008 (3) | +0.015 (3) |
| Clearing | 2.972 | +0.274 (6) | +0.105 (6) | −0.074 (0) | +0.391 (6) | +0.295 (6) |
| Shop exterior | 2.665 | +0.171 (6) | +0.140 (6) | +0.096 (5) | +0.318 (6) | +0.410 (6) |
| Facade | 2.313 | +0.080 (6) | +0.166 (6) | −0.018 (2) | +0.180 (6) | +0.201 (6) |
| Industrial yard | 2.553 | +0.019 (4) | +0.212 (6) | +0.278 (6) | +0.243 (6) | +0.541 (6) |
| Road, pitched down 34° | 2.179 | +0.007 (5) | +0.105 (6) | +0.360 (6) | +0.103 (6) | +0.491 (6) |
| Street, level | 2.492 | +0.066 (6) | +0.135 (6) | −0.069 (2) | +0.201 (6) | +0.176 (6) |
| Street, full turn | 2.353 | +0.056 (6) | +0.151 (6) | +0.068 (6) | +0.194 (6) | +0.266 (6) |

## Work avoided

The [earlier general occlusion test](camera-occlusion-2026-11-18.md)
found little consistent benefit on the street. Here the terrain can hide
distant buildings even where there is no useful nearby wall. The sunlight
pass can save work even when the horizon finds nothing. These counts come
from the same camera pose with both switches off and then on.

| Camera | Town draw calls | Trees selected for the sun map |
| --- | ---: | ---: |
| Forest A | 701 → 17 | 1,630 → 867 |
| Forest B | 288 → 288 | 1,617 → 919 |
| Old forest, 100 m cutoff | 3 → 3 | 1,041 → 522 |
| Clearing | 466 → 100 | 295 → 215 |
| Shop exterior | 277 → 87 | 148 → 64 |
| Street | 380 → 230 | 140 → 31 |

The road view had just seven town calls. Its late terrain pass added a
draw but saved 0.360 ms (16.5%) where the road covered the ground.
The same extra draw cost 0.069 ms on the level street. Turning in place
changed that result. The pair saved 8.3% over the full turn and all three
saved 11.3%, each improving in six of six rounds. A follow-up could
estimate screen coverage by opaque roads and buildings before paying for
the extra pass. Pitch alone would miss the level industrial view.

## What each switch changes

- `--terrain-horizon` validates the published terrain mesh once, including
  the two triangles of every cell. Each frame it bounds terrain height
  across 96 horizontal intervals at nine distances from 40 to 900 m. The
  minimum vertex height across each interval gives a lower bound. A whole
  building batch can disappear only when its highest possible sightline is
  below a nearer ridge across its full width. This leaves trees, individual
  near walls and shadow queries alone. The code skips unsupported meshes,
  unsafe eye positions, clipped forest views, active camera occlusion,
  zoom and, in this original experiment, distant-cache rendering.
  See the [subsequent cache results](cached-horizon-2026-12-10.md).
- `--sun-receiver-culling` bounds the part of the view within the 120 m
  shadow range in light-space X and Y. It expands the rectangle by three
  texels for filtering and rounding, restricts caster queries, and scissors
  the draw after clearing the whole map. The original snapped transform and
  light-space depth range keep offscreen casters that can shadow the view.
  The flashlight remains independent.
- `--deferred-terrain` masks color on the first terrain draw, lets opaque town
  geometry win strictly closer samples, then shades terrain at equal depth
  with depth writes disabled. Both draws use the same linked program. An
  earlier version used a separate depth shader and requested invariant
  vertex positions. The latter changed a grass-lighting regression even with
  the trial off, so the final version leaves both original shaders untouched.
  Drivers determine how much fragment work they can skip on the masked draw.
  The extra pass only runs for eligible direct daylight terrain.

## Open field with 100,000 zombies

The control renders 100,000 actors in 10 draws with six million camera
triangles. All 21 captures across three launches had the same SHA-256.
The distant observer sees no actors in the sun shadow volume. There are
no building batches to hide. This workload checks overhead and regressions.

| Launch | Baseline | Horizon | Sun | Late terrain | Horizon + sun | All three |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| First | 12.716 | −0.144 (2) | −0.136 (2) | +0.120 (5) | −0.588 (1) | −0.040 (3) |
| Repeat | 13.074 | +0.506 (4) | −0.292 (2) | +0.145 (3) | +0.390 (4) | +0.001 (3) |
| After Firefox closed | 12.852 | +0.185 (5) | +0.157 (4) | −0.094 (2) | +0.019 (3) | +0.188 (5) |

Horizon and sun together went from 4.6% slower to 2.9% faster. A fresh
process after Firefox closed measured a 0.019 ms saving (0.1%), with
three of six pairs faster. Across all 18 pairs the median was 0.113 ms
slower (0.9%), with eight pairs faster. The size and direction of the
effect varied between launches. The follow-up gameplay comparison
includes a populated street with nearby actors.

## Correctness checks

The separate map checks compared RGB channels and floating-point depth
samples against the baseline. All 100 comparisons across 20 static cases
and all 60 comparisons across 12 headings in the street turn matched
exactly. Static cases included the old forest with and without its 100 m
cutoff, night views, a flashlight and driving. Five additional comparisons
with the distant cache enabled also matched. Only the sun optimization
was active in the cached street view and the 100 m forest. These are sampled frames.
Readback was outside the timed blocks.

All 11 focused tests passed. They cover terrain ridges, gaps, map borders,
unsupported meshes, sun filter margins, offscreen casters, scissor state,
coplanar ground and millimetre road offsets, plus existing tree, building,
cache and presentation paths. The terrain tests check all three supported
camera depth conventions.

## Method

The [commands and camera file](../BENCHMARKS.md#outdoor-rendering-experiments)
reproduce the comparison. I used a Release build based on `20446f8` on an
AMD Radeon 660M with radeonsi and Mesa 24.2.8, OpenGL 4.6, 1280×720,
reversed float camera depth, a 1024² sun map, nearest vegetation filtering
and direct rendering. The map, tree and forest SHA-256 prefixes were
`b8226a9e5708`, `20337b092749` and `26450b759f5d`.

Each round ran all six modes in the same process, rotating the order to
balance position and the preceding mode. Each map block warmed 60 frames,
waited for GPU completion, then measured 96 frames at a fixed camera or
240 frames turning at 90°/s on a deterministic 60 Hz timeline. The turn
covered 360° at the street position. Wall time includes CPU submission and
the final GPU fence. The map runs exclude simulation, HUD, audio and
presentation. The crowd run includes idle behavior, pose preparation,
rendering and query collection, with 32 warmup and 64 measured frames
per block. It uses a flat field, no vegetation and a distant observer.

Firefox closed around the earlier experiments. Its exact timing is
unknown, so the main series repeats every timed case after that event.
Each camera has six complete rounds from one process. The earlier series
measured 25.3% and 13.9% savings for the pair in the two forests, 11.1%
in the clearing, 9.5% on the street and 9.1% turning there. That series
also had an interrupted fixed-camera process. I repeated its last three
views in full and changed the harness to flush results after each block.
The comparisons cannot isolate the effect of closing the browser.

For each view, the baseline is the median of six block means. Savings are
the median of the six within-round differences, baseline minus trial.
Percentages use the median of the corresponding within-round fractions.
Small differences that change sign across rounds are inconclusive. The
results describe these workloads on one integrated GPU. The
[gameplay follow-up](outdoor-gameplay-2026-12-10.md) covers walking,
nearby moving actors and the effect of saved graphics settings.
