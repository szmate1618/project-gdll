# Drawing nearby foliage into depth first

The [tree renderer](../../src/tree_renderer.cpp) sorts visible trees
by camera depth. Batching can still send the first upright card of a distant
tree to the GPU before the second upright card of a nearby tree. Finishing
nearby cards first helps the depth test reject more work.

A diagnostic run in two forest interiors attributed 88–90% of tree fragment
shader invocations to the two upright broadleaf cards. Depth draws accounted
for 70–72% of all tree invocations, including many on those same cards.
Single-card distant trees accounted for about 1%. These figures count shader
invocations, including discarded fragments. They do not measure shading time.

The [three groups](../VIEWER.md#trees) use counts within 16, 32 and 64 m
to divide the sorted full-detail list for each asset. The depth pass draws
the first slice for every asset, then the second and third. Only the color
pass needs the entire list. An old forest has an additional opportunity.
The previous renderer skipped the tree depth pass under a distance cutoff,
and the 2,048-instance threshold would have excluded the view anyway.
With at least 32 nearby trees or shrubs, the new pass uses the current
camera and a leaf mask that clips fragments to the forest radius.

## Fixed views

I compared Release builds of `ea77a3c2` and the grouped pass on a Radeon
660M with Mesa 24.2.8 at 1280 × 720. The [map benchmark](../../tests/benchmark_render_wins.cpp)
used CPU tree selection, default fitted cards, nearest texels and mip levels,
full shadows, building appearance, the 1 km distant cache and world shading.
Ambient occlusion was off here. Each value is the median completed time per
frame over four rounds, each with 60 warmup and 80 timed frames. Tree counts
cover depth and color in the camera view.

| Fixed view | Tree draws | Tree triangles | Before, ms | After, ms | Change |
|---|---:|---:|---:|---:|---:|
| East | 18 → 25 | 43,328 → 23,950 | 2.821 | 2.631 | -6.7% |
| West | 18 → 27 | 30,656 → 17,486 | 2.773 | 2.574 | -7.2% |
| Old forest, 100 m | 8 → 29 | 5,642 → 8,178 | 4.057 | 2.994 | -26.2% |
| Old forest, unrestricted | 18 → 30 | 53,812 → 29,442 | 3.287 | 3.075 | -6.5% |
| East, flashlight | 16 → 25 | 23,950 | 2.900 | 2.753 | -5.1% |
| East, flashlight and shadows | 16 → 25 | 23,950 | 3.386 | 3.217 | -5.0% |
| Clearing | 9 | 16,374 | 1.758 | 1.780 | +1.3% |
| Aerial | 5 | 7,232 | 2.894 | 2.921 | +0.9% |
| Street | 6 | 5,054 | 1.726 | 1.729 | +0.2% |

The grouped pass won all four rounds in each of the eight forest views.
Across those views the mean of the per-view medians fell from 3.170 to
2.888 ms (−8.9%). The other twelve views averaged 1.995 → 2.004 ms
(+0.5%). All 20 screenshots matched byte for byte. The number of visible
trees matched in all 80 timed rounds.

In the 100 m forest, more triangles reached the GPU. The extra mask pass
prevented expensive color work on hidden leaves. In a separate prototype
run with wind, the same view went from 5.64 to 2.83 million tree color
shader invocations, while the combined count including depth rose to
6.64 million.

## Gameplay

The [viewer walks](../../src/gameplay_walk.hpp) ran windowed and hidden at
1280 × 720 with ambient occlusion enabled, all shadow casters, a 1 km distant
cache, no audio and isolated saves. Both builds read identical graphics
settings. Each route used a single launch per build with 1,320 fixed steps
at 60 Hz. After 120 settling frames, ten blocks each contained 24 warmup and
96 timed frames. The table shows mean completed milliseconds per frame,
including simulation and a GPU drain. Wins count faster matched blocks.

| Walk | Travel, m | Mean visible zombies | Before, ms | After, ms | Change | Wins |
|---|---:|---:|---:|---:|---:|---:|
| East, noon, 100 zombies | 3.16 | 49.0 | 4.156 | 3.917 | -5.7% | 10/10 |
| East, midnight, 100 zombies | 3.16 | 49.0 | 5.507 | 5.340 | -3.0% | 10/10 |
| East, noon, wind | 38.44 | 0.0 | 3.714 | 3.467 | -6.7% | 10/10 |
| Old forest, noon, wind | 38.44 | 0.0 | 5.058 | 3.848 | -23.9% | 10/10 |
| Old forest, midnight, wind | 38.44 | 0.0 | 6.659 | 4.742 | -28.8% | 10/10 |

The east routes start at X 2354.35, Z −1250.22, yaw 180°. The old forest
starts 105 m west at X 2249.35. The clock stays at noon or midnight.
The crowded routes use 100 zombies within 150 m. Collisions limit travel
on these routes. The others use `--no-zombies --no-weather --tree-wind`.
All 80 sampled pairs of pre-HUD color and depth hashes matched. Camera
positions, visibility and cache counters also agreed. Three final screenshots
including the HUD matched exactly. The other two (east with wind and east
at midnight) differed by at most one 8-bit channel value in HUD regions.

## Checks

The [tree depth tests](../../tests/test_tree_depth_renderer.cpp) compare
alpha holes, coplanar leaves, wind, distant billboards and night camera cuts.
The [forest cutoff test](../../tests/test_forest_visibility_renderer.cpp)
places one card across a 20 m radius and compares 31 and 32 coincident
instances. This activates the extra pass without changing visible geometry.
Comparing depth as well as color catches invisible writes outside the radius.

The [GPU trials](../BENCHMARKS.md) compare color triangles separately
because the CPU and GPU selectors now submit different depth geometry.
Each sampled image and depth buffer matched across 156 comparisons while
turning with wind and 72 fixed GPU scenery comparisons. These use full
terrain material resolution. A preliminary rotating prototype had three
color differences in 96 samples with adaptive terrain. All depth values
matched, and the differences disappeared with fixed terrain resolution and
synchronized frames. The cause remains uncertain.

The [100,000-zombie control](../../tests/benchmark_zombie_crowd.cpp) kept
all actors visible in ten draws with six million triangles. I used four
independent copies per build with each build running first in two pairs.
Each copy ran six rounds of 32 warmup and 64 measured frames. Each build
won two pairs. Median time across 24 rounds was 4.591 → 4.516 ms. All four
screenshot pairs matched.

An earlier build added eight bytes to the renderer for the triangle counter
and averaged 3.6% slower in the crowd control. Grouping existing tree flags
keeps the original renderer size and crowd field offsets on this build.
[Executable placement](crowd-code-pages-2026-12-19.md) can also affect the
crowd loop, so these runs cannot isolate the cause.

A [follow-up with the saved builds](renderer-offset-2026-12-21.md) found
no repeatable penalty. The two versions with the foliage change averaged
4.579 and 4.581 ms per completed frame. Moving the renderer within one
process also had little effect on crowd preparation.
