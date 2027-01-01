# Indoor depth prepass on the Radeon 660M

The upstairs monastery walk took **14.46 ms per completed frame with the
prepass disabled and 7.57 ms with it enabled**. The slowest timed block
dropped from 17.80 to 8.19 ms. These are uncapped standalone viewer
measurements. The multiplayer client, replay capture and VSync were outside
the test.

## What changed

The [camera pass](../../src/renderer.cpp) draws opaque, fixed
[floorplan meshes](../../src/floorplan_renderer.cpp) into the existing
depth buffer before shading the town. A wall can hide distant scenery as
well as other interior surfaces. Moving panels, the regular colour draws
and both shadow passes keep their order. The usual camera transform and a
small bias away from the eye preserve which surface wins a depth tie.

In the Rear walk, drawing depth immediately before the interior colour pass
saved about 3.1 ms. Moving it ahead of town shading saved 6.1 ms. Both
measurements include the extra draws. The exact sunlight and courtyard
checks remain in use for visible surfaces.

For comparison, two estimates of skipping hidden rooms saved 0.13–0.56 ms
and 0.84–1.35 ms across the three daylight monastery views. The first
kept both rooms adjoining a visible partition. The second tested visibility
just inside each room. Both grouped triangles by their centres and retained
all unassigned triangles and all triangles known to be visible. These tests
prepared the draw lists from the completed depth image outside the timed
loop. They exclude live portal traversal and give no estimate of savings
on top of the new prepass. See the [deferred room-culling task](../../tasks/suggested-optimizations.md#15-evaluate-room-and-doorway-culling-in-large-interiors).

## Upstairs walk

Linux Release, GCC 14.2, Ryzen 5 7535HS, Radeon 660M, Mesa 24.2.8,
1280 × 720, OpenGL reversed depth. The renderer was built from `fa269364`
with this change. The prepared Máriabesnyő map matched the mission package
from `e21f8fd6`. The control used the same executable with
`Renderer::setFloorplanDepthPrepass(false)`.

The [fixed-step walk](../BENCHMARKS.md#first-person-gameplay-walk) used a
local copy of the viewer entry point to start on the upper floor after
parked-car placement. It pinned `building_relation_4124682_0`, resumed the
walking controller at feet (−262.994, 22.95, 3.431) m and applied the
checkpoint door angles. Of 77 interior panels, 51 were more than 0.1 radian
from closed. The flashlight was on. The viewer used noon, a stopped day
clock, 100 nearby zombies within 100 m and normal streamed interiors.
Audio and replay were disabled.

Run order was on, off, off, on. Each run used `--fixed-step --frames 600`
and `--benchmark-walk -7`. After 120 settling frames, four 120-frame
blocks each excluded 24 warm-up frames. Both runs per setting completed
384 measured frames apiece and covered 14.95 m each during timing.
Block endpoints, actor counts, eight sampled colour and depth hashes per
run and final screenshots matched.

| Metric | Off | On |
|---|---:|---:|
| Mean completed frame time by run, ms | 14.46, 14.46 | 7.55, 7.58 |
| GPU samples from 768 timed frames | 753 | 760 |
| GPU mean, ms | 14.02 | 7.14 |
| GPU p95, ms | 17.74 | 10.03 |
| GPU p99, ms | 20.71 | 10.75 |
| GPU samples above 16.67 ms | 177 | 0 |
| Mean CPU simulation, ms | 1.12 | 1.01 |
| Mean CPU preparation including waits, ms | 8.86 | 3.59 |
| Mean CPU rendering, ms | 2.09 | 1.69 |

CPU and GPU intervals overlap. The hidden window skipped swaps. The
presentation column includes the GPU drain at each block boundary,
with a median of 0.003 ms in both variants. Busy asynchronous timer slots
skip samples.

## Fixed cameras

The isolated renderer used the same map, checkpoint angles and flashlight
without live actors, furniture or HUD. The palace used its packaged map
and closed doors. Each setting had six alternating rounds of six warm-up
and 28 timed frames. Values are medians of the round medians in GPU ms.

| View | Off | On | Extra draws |
|---|---:|---:|---:|
| Monastery West walk | 8.88 | 5.58 | 5 |
| Cell 5 | 12.93 | 5.83 | 5 |
| Rear walk | 11.67 | 5.59 | 5 |
| West walk at night | 5.66 | 3.30 | 5 |
| Open courtyard | 3.35 | 3.34 | 0 |
| Grassalkovich Palace ceremonial hall | 9.09 | 6.31 | 5 |
| Gizella wing corridor | 13.36 | 7.30 | 5 |

All seven views matched in colour and depth. A further 378 comparisons
covered six camera orientations per view and conventional 24-bit,
conventional 32-bit and reversed 32-bit depth. Each used the starting,
closed and open door settings. The palace started with closed doors.
Every RGB byte and depth sample matched. The [renderer test](../../tests/test_floorplan_renderer.cpp)
compares full frames with and without the pass in a house and apartment
block, checks eviction and checks an exterior camera.

## Open crowd control

The [100,000-zombie case](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submitted all actors in ten draws, six million triangles, with identical
captures. It contains no floorplans. An initial 4.93 ms control and
5.98–6.74 ms rebuilt runs prompted matched checks. Two byte-identical
copies of the rebuilt executable averaged 4.92 and 5.00 ms per frame.
The previous rendering code compiled against the same headers and libraries
averaged 5.01 and 5.58 ms. Alternating the switch within a single build
gave 5.43 ms off and 5.33 ms on. The timings varied between launches
without a consistent effect from the switch.
