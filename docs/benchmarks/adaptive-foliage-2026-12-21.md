# When to draw nearby foliage into depth

The [grouped depth pass](foliage-depth-2026-12-21.md) used to require
2,048 visible trees and shrubs, including at least 32 full-detail roots
within 80 m. At the eastern forest edge with wind enabled, turning around
changed the visible count from 3,800 to 42. Both views had eight roots
within 16 m. Facing out, the renderer skipped the pass even though the
closest branches still covered much of the screen.

The [renderer](../../src/tree_renderer.cpp) now uses the existing count of
visible full-detail roots within 80 m. At 24 it draws the three depth groups.
Counts within 16, 32 and 64 m still set the size of those groups. The
old-forest cutoff keeps its threshold of 32. The ungrouped pass still checks
the total because it draws the entire list. GPU selection is unchanged.

## Choosing the rule

I compared Release builds on a Radeon 660M with Mesa 24.2.8 at 1280 × 720.
The baseline was `b57c80d5`. A temporary version of the
[map benchmark](../../tests/benchmark_render_wins.cpp) surveyed eight
headings at 53 locations. At 89 selected poses I tried zero, one, two or
all three groups to choose candidates. I then compared the candidates on
52 other views from separate sites, including parks, roads, groves, forest
edges and town. The turning set revisited some calibration sites.

| Rule | 52 fixed views | 12 full turns | Fixed views changed | Faster among changed |
|---|---:|---:|---:|---:|
| Weight roots by distance | −0.7% | −2.7% | 27 | 17 |
| At least 16 nearby | −0.9% | −2.7% | 27 | 19 |
| **At least 24 nearby** | **−0.7%** | **−2.8%** | **7** | **7** |
| Estimate projected coverage | −0.8% | −2.7% | 28 | 19 |
| Also vary the number of groups | −0.6% | −2.6% | 28 | 16 |

The 24-root rule saved 0.125 ms on average where it changed the decision.
The 16-root rule did slightly better overall but slowed one roadside view
by 3.9%. Small differences between averages are within the variation seen
on unchanged views. The extra projection work bought little here.

The distance score weighted roots in successive rings by 16, 4 and 1,
with a threshold of 40. The coverage estimate summed screen-clipped
rectangles around nearby trees, counting overlap, with a threshold of one
screen. The variable version drew all three groups if the outer ring
contributed at least 24% of a screen. Otherwise it drew two groups if the
middle ring contributed at least 15%, or just the first group. These three
alternatives required eight roots within 64 m to enable an extra pass and
preserved existing passes.

The trials used wind, full terrain materials, fitted cards, CPU selection,
building appearance, world shading and a 1 km distant cache. Each rule ran
in the same executable with rotating order. Fixed views used three rounds of
20 warmup and 36 timed frames. Turns used two rounds of 60 warmup and 240
timed frames at 90°/s and 60 simulated frames/s. The table compares means
of per-view median completed frame times. Separate readbacks matched RGB
and depth in 640 fixed comparisons (including 12 extra calibration views)
and 780 turning comparisons across all five candidates.

## Release builds

The regular benchmark used adaptive terrain, no wind and no ambient
occlusion. Each build ran four rounds of 60 warmup and 80 timed frames per
view. To reproduce the [extra cameras](../../tests/foliage_views.txt), use
a separate output directory for each build.

```bash
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json tests/foliage_views.txt shaders \
  build/benchmarks/foliage-local 4 80 foliage- --throughput \
  --building-appearance --distant-cache --world-shading-cache
```

In the [standard 20 views](../../tests/outdoor_views.txt) only the clearing
changed its tree draws. Here the renderer submitted 13 draws and 16,738
triangles, up from 9 and 16,374. Median frame time fell from 1.786 to
1.622 ms (−9.2%), winning all four rounds. The other 19 views averaged
2.394 → 2.378 ms (−0.7%) with unchanged tree draws. All 20 screenshots
matched byte for byte.

| Extra camera | Tree draws | Before, ms | After, ms | Change |
|---|---:|---:|---:|---:|
| East facing out | 4 → 16 | 2.205 | 1.740 | −21.1% |
| East facing in | 24 | 2.550 | 2.547 | −0.1% |
| West facing out | 10 → 26 | 2.029 | 2.059 | +1.4% |
| West side | 11 → 27 | 1.953 | 1.994 | +2.1% |
| Park | 13 → 34 | 1.805 | 1.633 | −9.5% |
| Park side | 13 → 30 | 1.712 | 1.511 | −11.7% |
| Road | 13 → 33 | 1.558 | 1.582 | +1.5% |
| Sparse road | 10 | 1.989 | 1.976 | −0.7% |

All eight screenshots matched. The count is only a proxy for overlap. In
the western views and the road view, the extra draws cost more than the
shading they saved. These cameras deliberately cover both extremes.

## Gameplay walks

The [fixed-step walks](../../src/gameplay_walk.hpp) started at the X, Z
and yaw of the corresponding extra cameras. The clock stayed at noon or
midnight. Each build used the same graphics settings with ambient occlusion,
all shadow casters, a 1 km distant cache, isolated saves, and
`--no-audio --no-zombies --no-weather --tree-wind`. Each launch ran 1,320
frames at a simulated 60 Hz. After settling for 120 frames, ten blocks
each had 24 warmup and 96 timed frames. Travel during measurement was about
38.4 m. Times are mean completed milliseconds per frame, including the
simulation and final GPU wait. Wins count faster matched blocks.

| Route | Before, ms | After, ms | Change | Wins |
|---|---:|---:|---:|---:|
| East facing out, noon | 2.690 | 2.359 | −12.3% | 10/10 |
| East facing out, midnight | 4.209 | 3.633 | −13.7% | 10/10 |
| Park, noon | 2.857 | 2.668 | −6.6% | 10/10 |
| Park, midnight | 4.323 | 3.995 | −7.6% | 10/10 |
| Road, noon | 2.626 | 2.511 | −4.4% | 20/20 |
| West facing out, noon | 2.451 | 2.459 | +0.4% | 5/10 |

I ran the road twice with opposite launch orders. In the first 96-frame
block the new build submitted two fewer town draws in one run and three
more in the other. The remaining blocks matched. The
[adaptive terrain shader](../../src/terrain_shading.cpp) uses asynchronous
coverage results to decide whether to add a lower-resolution material draw.
With `--terrain-material full`, the town counts matched in every block and
the road walk still improved from 2.713 to 2.589 ms (−4.6%, 10/10).

Across all eight walk pairs, 140 sampled pairs of pre-HUD color and depth
hashes matched. Positions, sun caster counts and scenery cache counters
also agreed. Three final screenshots including the HUD matched exactly.
The other five differed by at most one level per 8-bit channel.

## Controls

The [density boundary test](../../tests/test_tree_depth_renderer.cpp)
keeps 24 cards visible as one root moves outside 80 m and back. The
pass switches off and on while its geometry budget excludes the distant
root. The [cutoff test](../../tests/test_forest_visibility_renderer.cpp)
checks 31 and 32 coincident instances in an old forest.

The [open crowd control](../../tests/benchmark_zombie_crowd.cpp) rendered
all 100,000 actors in ten draws with six million triangles. All four
screenshot pairs matched. Each build went first twice and won two pairs.
Each launch ran six rounds of 32 warmup and 64 measured frames. Across
24 rounds per build the medians were 4.593 → 4.500 ms. This scene has no
trees and the baseline launch medians ranged from 4.470 to 4.932 ms, so
there is no evidence of a foliage benefit here.
