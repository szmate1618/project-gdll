# Tree depth bands and opaque scene ordering

The shared renderer now uses both optimizations automatically. The comparison
uses the Release build at `44e06e9` as A and the updated build as B, on Linux
with a Ryzen 5 7535HS, integrated Radeon 660M and Mesa 24.2.8.

## What changed

The [tree sorter](../../src/tree_depth_order.cpp) stores each tree's
conservative center once, after wind padding. SSE2 computes four camera
depths at a time and packs the clamped 8 m band numbers into bytes. The
stable scatter still respects the original visibility order within each
band. The last one to three trees and builds without SSE2 use scalar math.
The extra center storage costs 16 bytes per tree, or 2.77 MiB for 181,385
trees. Shadow lists keep their existing light-query order.

The [opaque scene sorter](../../src/opaque_scene_order.cpp) preserves
ascending source IDs, including the first visible member of each building
batch. Up to 256 draws use comparison sorting. Above that size, a packed
bitset is used when the number of machine words to clear and scan is at
most four times the number of selected IDs. The map benchmark has 67,391 draw IDs,
so a 64-bit build needs 1,053 words (8,424 bytes) and selects the bitset
starting at 264 results. The four-word limit is a heuristic. Sparser
selections and lists with duplicate IDs use the previous radix sort.
Both methods reuse one scratch vector. Near and distant lists are ordered
independently. Transparent draws keep their back-to-front sort.

## CPU ordering cost

A separate CPU check ran the original and integrated sorters on the same
candidate lists from the [nine outdoor cameras](../../tests/outdoor_views.txt).
It repeated them with the 1 km live selection used between distant scenery
captures. The check compared all output IDs after each sort. All 18 tree
lists and 18 opaque lists matched exactly. Each entry below is the median
of six alternating rounds on logical CPU 6 in microseconds per sort.
Visibility queries, preparation of the input copies, verification, tree
upload and GPU work are excluded. The candidate counts precede final draws.

| Selection | Tree IDs | Tree A | Tree B | Opaque IDs | Opaque A | Opaque B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| First forest, full | 24,082 | 154.63 | 101.28 | 2,741 | 18.09 | 4.35 |
| Clearing, full | 17,066 | 112.57 | 70.12 | 1,926 | 12.72 | 3.19 |
| Street, full | 11,044 | 74.81 | 47.59 | 1,580 | 10.54 | 2.64 |
| First forest, live | 4,117 | 46.29 | 21.25 | 169 | 0.62 | 0.69 |
| Street, live | 1,217 | 13.86 | 6.35 | 236 | 1.23 | 1.28 |

Both live examples keep comparison sorting for opaque geometry. Even
eliminating both sorts completely in the live street example could save
only about 0.015 ms of CPU work. CPU and GPU work can overlap.

## Completed frames

The [map benchmark](../BENCHMARKS.md#other-isolated-renderer-comparisons)
ran at 1280 × 720 with building appearance and the world shading cache.
The 1 km single-image cache comparison includes 20 cameras covering forest
interiors, both old-forest distance policies, aerial, clearing, town and
eight night controls. The uncached comparison uses the nine outdoor
cameras. The benchmark renders 60 warmup frames per round, waits for the
GPU, then times 96 frames through GPU completion. Each camera contributes
the median of three rounds per launch. Group means weight cameras equally.
These render-only cases exclude simulation, HUD and presentation.

The [street walk](../BENCHMARKS.md#first-person-gameplay-walk) ran at
1920 × 1080 with 100 zombies, daytime lighting and the 1 km cache. Each
launch used 1,080 fixed steps at 60 Hz. After 120 settling frames, eight
blocks each contained 24 warmup and 96 timed frames. Wall time includes
simulation, render preparation, scene rendering, HUD and GPU completion.
Audio and presentation were disabled. Color and depth samples were read
before the HUD and outside the timed interval.

The [open-field control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
uses the median of six 64-frame rounds per launch, following 32 warmup
frames each. It has no trees or buildings and only a single ground draw.

The two launches per build ran in A B B A order for each workload. Times
are milliseconds per completed frame. The first four columns show why
small differences between the means need a paired check.

| Workload | A1 | B1 | B2 | A2 | A mean | B mean |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 20 cached views | 3.492 | 3.505 | 3.150 | 3.161 | 3.327 | 3.328 |
| 9 uncached views | 3.500 | 3.446 | 3.119 | 3.070 | 3.285 | 3.283 |
| Street walk | 5.298 | 4.967 | 4.376 | 4.576 | 4.937 | 4.671 |
| 100,000 idle zombies | 7.515 | 7.488 | 6.963 | 6.538 | 7.027 | 7.226 |

The cached and uncached map means both moved by less than 0.1%. The
standalone walk averaged 5.4% less time with B. One slow block in A1
accounted for nearly half the total difference. Even the open-field
control, which uses neither optimized path, varied by almost 1 ms between
the two A launches. This [integrated GPU shares resources with the CPU](cpu-gpu-overlap-2026-10-22.txt).

All 29 map captures, geometry counts and the open-field capture matched
across the four launches. All crowd frames submitted 100,000 characters
and six million triangles in ten draws. Both pairs of walks had identical
scene color and depth hashes at each of 16 sample times, along with
matching camera positions, visible counts and cache logs.

## Alternating comparisons

To reduce variation between launches, a separate local diagnostic build
included both versions in the same process. It switched only the two
ordering calls. It kept the new renderer layout and allocated centers in
both modes. There is no benchmark switch in the production renderer.

The first forest, clearing, facade and street cameras each ran eight
pairs, alternating which version went first. Each measurement used 60
warmup and 96 timed frames through GPU completion. The diagnostic compared
scene color and depth at frames 0 and 3 of the first pair for each
camera and cache setting, outside the timed interval.

| Four-camera average | A ms/frame | B ms/frame | Median paired change (B − A) | B faster |
| --- | ---: | ---: | ---: | ---: |
| Cache on | 2.6826 | 2.6857 | −0.0025 ms | 18/32 |
| Cache off | 3.1072 | 3.0858 | +0.0059 ms | 13/32 |

All paired color and depth samples and draw counts matched. The apparent
uncached mean improvement came from the street view. The other three
uncached cameras each differed by less than 0.01 ms in the opposite
direction. Neither cache configuration showed consistent frame savings.

The walk diagnostic alternated the sorting methods every 120 frames, before each
block's warmup. Four launches began with A, B, B and A respectively, so
each block of the same route was measured twice per algorithm. Each run
used the same controls and settings as the separate builds above.

The alternating walk averaged 5.161 ms per frame with A and 5.028 ms
with B. B was faster in 7 of 16 matched blocks. The median paired
difference was **0.073 ms slower** with B. A few slow control blocks
pulled the average in the other direction. The scene color and depth
samples matched across all walks. Final screenshots including the HUD
varied by up to two 8-bit levels per channel around the top and bottom
overlays, including between repeats of the same build.

The smaller CPU ordering costs are repeatable in the isolated comparison.
These full-frame tests do not establish a consistent gameplay speedup.

## Reproducing the separate builds

Run these commands from the repository root in each Release build. Use
the same map, shaders and assets, and alternate the launch order. Copying
the viewer into the trial directory gives it fresh default preferences.

```bash
cmake --build build --parallel 6 --target benchmark_render_wins benchmark_zombie_crowd godollo_viewer
mkdir -p build/benchmarks
trial=$(mktemp -d build/benchmarks/order-XXXXXXXX)
map=(output/godollo.glb output/trees.instances.json output/osm/forest_patches.json tests/outdoor_views.txt shaders)
options=(--throughput --building-appearance --world-shading-cache)
./build/benchmark_render_wins "${map[@]}" "$trial/cached" 3 96 all "${options[@]}" --distant-cache
./build/benchmark_render_wins "${map[@]}" "$trial/uncached" 3 96 trial- "${options[@]}"
./build/benchmark_zombie_crowd assets/zombies/models "$trial/crowd" --world-shading-cache
cp build/godollo_viewer "$trial/"
"$trial/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 1080 \
  --windowed --resolution 1920x1080 --time-of-day 12 --day-length 0 --no-audio \
  --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 100 --zombie-radius 150 \
  --doodad-save "$trial/walk-doodads.json" --shader-dir shaders --screenshot "$trial/walk.ppm" \
  --world-shading-cache --opaque-crowd > "$trial/walk.log" 2>&1
```
