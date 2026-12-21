# Continuous frustum reuse for buildings, scenery and zombie crowds

**Gray–Scott Corridors took 5.8% less time per frame.** The 100-zombie
street walk and fixed outdoor views were effectively unchanged. Reuse
helped most when a moving camera could skip work across many occupied
blocks. The optimization changes CPU selection and preserves draw order.

## What survives a frame

The [tree prototype](tree-visibility-reuse-2026-12-20.md) gave each branch
its own safe amount of camera motion. The shared [frustum cache](../../src/frustum_cache.cpp)
does this for any visibility BVH and exposes the same plane test for moving
blocks. The output remains in the original order. Nothing reads back GPU depth.

For each normalized plane, measure the change of its normal and the change
in signed distance at a fixed origin near the eye. The largest normal change
or distance change divided by 40 m gives one step. At any point within
`r` metres of the origin, a plane distance can change by at most
`step × (40 m + r)`. Summing the steps handles movement, turns and changes
of projection together. Clearance beyond the numerical guard determines
when to retest a box. Where only one plane can clip it, test that plane
against the current bounds. Ambiguous boxes still get exact tests.

The far plane can jitter as two nearly identical matrix rows are subtracted.
Boxes safely inside a sphere that the current far plane clears can ignore
that jitter. Other boxes track motion including the sixth plane, allowing
the renderer to reject whole branches beyond a short far distance. Replacing
or refitting the index invalidates branch history. On a camera cut the
ordinary index query avoids filling a cache that may be discarded immediately.

- [Buildings](../../src/building_visibility.cpp) reuse the camera hierarchy.
  A grouped batch skipped between distant captures has a second limit, the
  smaller clearance to the live cylinder and to the facade detail threshold.
  The cylinder follows the capture and the detail threshold follows the eye.
  A zoom change resets those limits. Ungrouped sources still go through the
  usual selection. Members at a boundary, horizon coverage and occlusion
  retain their current-view checks.
- [Terrain and roads](../../src/renderer_chunks.cpp) use the cache on indexes
  with at least 128 chunks in foreground and same-view capture passes.
  The initial experiment also kept history for widened predictions. It raised
  median coarse building time on the street from 15.4 to 17.5 µs and the
  median large chunk query from 7.3 to 8.2 µs. Those predictions now use
  ordinary building and chunk traversal. The exact 3D split and the
  [image refresh policy](../DISTANT_SCENE_CACHE.md) stay unchanged. Even
  identical visible IDs can expose previously hidden pixels after a move.
- [Zombie visibility](../../src/zombie_visibility.cpp) reuses separate
  camera, sunlight and flashlight decisions on 160 m blocks. Each refit
  checks the true bounds against a box with 2 m of slack. Escaping that box
  invalidates all three rules. Mixed blocks still test the current bounds,
  20 m groups and individual members as needed. The camera distance limit
  never rejects light-only casters. Fewer than 16 occupied blocks use direct
  tests. Dense block storage is scanned sequentially, with a fallback to
  occupied entries when more than half the slots are free. The measurements
  below include both reuse and this traversal change. Dog rendering is separate.

## Isolated CPU measurements

Release build on a Ryzen 5 7535HS. The [visibility benchmark](../VISIBILITY_BENCHMARK.md)
loads the map and builds the actual 3,947-item camera hierarchy. The previous
path tries the last rejecting plane first. These medians cover six timed
passes of 180 frames per variant after warmup. They exclude batch expansion,
occlusion, rendering and simulation. The benchmark checked ordered IDs
on two passes over every sequence, including the wrap between sequences.

| Building camera | Previous µs | Continuous µs | Time change |
|---|---:|---:|---:|
| 10 km far plane, stationary | 9.82 | 5.42 | −45% |
| 10 km, walking and turning | 8.70 | 5.55 | −36% |
| 10 km, teleport every frame | 6.60 | 6.67 | +1% |
| 900 m, walking and turning | 5.03 | 3.32 | −34% |
| 900 m, walking with 100 m horizontal limit | 1.42 | 0.80 | −44% |

These gains depend on the scene. The synthetic clustered forest with a
10 km far plane and no range limit took 27.1 → 29.9 µs in smooth motion
against plane hints. The viewer already used branch reuse for trees before
this comparison. A single flat forest index has different traversal costs
from the viewer's per-patch trees.

The [zombie visibility benchmark](../../tests/benchmark_zombie_visibility.cpp)
uses a fixed orthographic camera and two lights. Each build ran four launches
in ABBA BAAB order, each with four rounds of 30 warmup and 120 timed steps.
The table gives median query times including refit, traversal and ordered
output. All checksums matched, including light-only IDs. The harness also
compares against a full scan on the first and last timed frames.

| Zombie layout | Previous µs | Updated µs | Time change |
|---|---:|---:|---:|
| 53,000 spread out, stationary | 47.35 | 38.37 | −19.0% |
| 53,000 spread out, 1,000 movers | 163.25 | 150.71 | −7.7% |
| 100,000 visible in one view | 169.65 | 163.72 | −3.5% |
| 1,000 isolated blocks, synthetic extreme | 20.32 | 6.62 | −67.4% |

Including membership updates, the 1,000-mover case went from 179.0 to
166.8 µs. A dense view still has to emit all 100,000 IDs.

To separate the two optimizations, a temporary control kept the new block
layout and sequential traversal but disabled motion rules and the envelope
maintenance in the refit. In a separate ABBA BAAB comparison, enabling
reuse cut query time from 43.15 to 38.36 µs for the stationary spread
(−11.1%), 156.42 to 151.25 µs with 1,000 movers (−3.3%) and 165.87 to
164.40 µs when all 100,000 were visible (−0.9%). The larger before/after
gains in the table include the more efficient access order.

```bash
cmake --build build --target benchmark_visibility benchmark_zombie_visibility -j4
dir=$(mktemp -d build/benchmarks/frustum-XXXXXXXX)
for far in 900 10000; do
  ./build/benchmark_visibility --model output/godollo.glb --frames 180 --repeats 6 \
    --far "$far" > "$dir/visibility-$far.csv"
done
./build/benchmark_visibility --model output/godollo.glb --frames 180 --repeats 6 \
  --range 100 > "$dir/range.csv"
./build/benchmark_zombie_visibility "$dir/zombies.csv"
```

## Walking and turning

The control was `20e1a165`. Both versions used the same map, shaders,
graphics defaults, nearest tree filtering and 1 km adaptive distant cache
on the integrated Radeon 660M with Mesa 24.2.8 and OpenGL 4.6. I used
separate Release executables, matching headers and isolated profiles.
Each [gameplay walk](../BENCHMARKS.md) rendered at 1280 × 720 for 1,320
fixed 1/60 s steps with the clock stopped. After 120 settling frames,
each of ten blocks had 24 warmup and 96 measured frames. GPU completion
bracketed each timed interval. Color and depth samples preceded the HUD
and timed interval.

| Route | Location and heading | Population | Mean on camera | Timed travel |
|---|---|---|---:|---:|
| Street | −526.465, 296.095, −90° | 100 zombies within 150 m | 33 | 4.59 m |
| Gray–Scott Corridors | −700, 300, −142.5° | 53,000 outdoor zombies, 10,000 dormant slots and 500 dogs | 115 zombies | 30.95 m |

The street run used noon, windowed mode and audio off. The crowd blocked
most forward movement. Corridors used the scenario at 13:00, fullscreen
with a 1920 × 1200 GUI and OpenAL's null output. Compare builds within
each route. The camera, movement, town draws, horizon counts, sun casters,
zombie counts, cache refreshes and capture draw totals matched.

### Completed frames

These are means from the ordinary viewer without the extra visibility probes.
Each build contributed two launches and 1,920 timed frames per route. Order
reversed for the second pair. A win compares the same 96-frame block in the
two builds. The CPU render and GPU columns come from frame profiles over the
same timed intervals. CPU and GPU work can overlap.

| Route | Completed ms before → after | Change | Faster blocks | CPU render ms | GPU ms |
|---|---:|---:|---:|---:|---:|
| Street | 2.506 → 2.514 | +0.35% | 8/20 | 1.050 → 1.057 | 2.428 → 2.425 |
| Gray–Scott | 4.619 → 4.353 | −5.76% | 18/20 | 1.918 → 1.731 | 3.073 → 2.989 |
| Street, prediction off | 2.870 → 2.774 | −3.34% | 10/20 | 1.375 → 1.305 | 2.732 → 2.651 |

The street difference was negligible. Gray–Scott improved in each order
(4.639 → 4.419 ms and 4.599 → 4.286 ms). CPU rendering saved 0.187 ms
per frame. Simulation varied too, from 2.474 to 2.398 ms, despite unchanged
simulation code. The whole 0.266 ms difference cannot be attributed to
frustum tests alone. With prediction off, almost the entire street improvement
came from the first pair (2.971 → 2.783 ms versus 2.769 → 2.766 ms).
The median paired block improved by just 0.5%, with ten wins and ten losses.
There is no clear frame-time benefit in that mode.

The comparison covers one machine and two routes.
All 120 sampled pairs of pre-HUD color and depth hashes matched. The final
screenshots including the HUD differed by at most one 8-bit channel value.

The 20 fixed outdoor views used `benchmark_render_wins` with
`tests/outdoor_views.txt`, one 48-frame throughput round, 60 warmup frames,
building appearance, distant caching and world shading enabled. Mean completed
time over the views was 2.485 → 2.490 ms. All 20 screenshots and geometry
counts matched exactly, including the 100 m and unrestricted old-forest views.

The [open crowd control](../../tests/benchmark_zombie_crowd.cpp) rendered
all 100,000 actors, ten draws and six million triangles in every round.
Two launches per build reversed the order, each with six rounds of 32 warmup
and 64 timed frames. Mean completed time was 4.550 ms for both builds.
The first pair favored the change by 0.141 ms and the second favored the
control by 0.140 ms. The screenshots matched byte for byte in both pairs.

### Visibility probes

For separate diagnostic runs I timed the production building query, zombie
query and static chunk queries with a steady clock, before computing the
counts and ordered ID hashes. Zombie hashes include each actor's camera,
sun and flashlight flags. Two launches per build and route covered every
frame including startup. Temporary probes and CSVs stayed in the benchmark
directory. These timings include memory access and refits. They exclude
the probe's hashing and file writes.

| Route | Median foreground building µs | Median full building µs | Mean building µs/frame | Mean large chunk µs/frame | Median zombie µs |
|---|---:|---:|---:|---:|---:|
| Street | 53.4 → 35.8 | 163.4 → 212.9 | 77.2 → 61.2 | 22.2 → 20.4 | 6.15 → 6.15 |
| Gray–Scott | 61.3 → 45.7 | 142.3 → 157.1 | 76.4 → 62.4 | 23.3 → 21.2 | 553 → 412 |
| Street, prediction off | 62.0 → 45.8 | 149.6 → 205.3 | 88.6 → 90.3 | 23.3 → 23.0 | 6.22 → 6.29 |

Building time per frame sums all full and foreground queries, including
frames with both. The large chunk column sums foreground and capture
queries over the five eligible indexes. The street had one occupied
zombie block. Gray–Scott averaged 1,443 occupied blocks and 704 refits
per frame. The camera hierarchy retested about 92% fewer nodes in both
foreground passes. The full building pass got slower even as its coarse
hierarchy time fell. With prediction on, the foreground savings outweighed
that cost. The street refreshed 84 times and Gray–Scott 83 times per 960
timed frames in both versions.

With `--no-predictive-scenery` the street refreshed 236 times in those
960 frames. The building savings disappeared. One pair cost 6.0 µs more
per frame and the other saved 2.5 µs. The geometry probes matched on all
281,736 query records across the three workloads, including the runs with
prediction disabled. This evidence supports reusing visibility work for
the default cache while keeping image refresh decisions independent.
