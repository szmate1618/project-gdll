# Drawing forests and buildings before terrain

Try **`--before-terrain shading`** for a route through woods and town.
It saved 0.40–0.81 ms of GPU time inside two forests and 1.22–1.58 ms
above the canopy at 1080p. Moving both buildings and forests ahead of
all terrain work also helped those views, but it cost 0.32 ms in a
clearing and 0.21 ms on a street. The usual order remains the default.
The standalone viewer accepts `--before-terrain` with these
[mode names](../../src/terrain_order.hpp).

## What moves

The [live forward pass](../../src/renderer.cpp) normally draws terrain
before the town, then tree cards and forest columns. In all twelve daytime
views with the wide scenery cache enabled, the [terrain policy](../../src/renderer_water.cpp)
already wrote terrain depth, drew buildings and roads, then shaded ground
only where its depth still matched. Moving buildings ahead of that first
depth pass gives them little extra ground shading to save. Buildings
hidden by hills can also cost more to draw.

Trees normally arrive after ground shading. Where the canopy covers much of
the view, the solid parts of the cards can reject ground pixels early.
On a hillside or behind walls, the opposite order can save tree work.
These are explanations consistent with the timings. The benchmark measures
whole renders and does not count rejected fragments.

* `normal` keeps the existing order.
* `buildings` advances the opaque and cutout building batches immediately
  following terrain, stopping before paving or water.
* `columns` advances just the textured forest volumes.
* `trees` advances the full tree pass, including street trees, shrubs
  and distant single cards.
* `forest` advances trees and then columns.
* `both` draws buildings, trees and columns in that order before terrain.
* `shading` moves the tree cards to just before the deferred terrain colour
  pass. Where terrain is shaded in a single pass, it keeps the normal order.

The viewer keeps shadow maps, scenery captures, glass and the optional
surface buffer on their existing paths. Only scenes with a leading terrain
draw are eligible. Terrain retains priority at equal depth against moved
geometry, such as a flat foundation. Strict depth testing resumes for roads.

## GPU time at 1920 × 1080

Release build on AMD Radeon 660M integrated graphics, Mesa 24.2.8,
OpenGL 4.6. Each camera used six rounds of all six orders, with each order
in every timing slot once. Each block had 60 warmup and 72 timed frames.
The benchmark used the published Gödöllő map, OSM forest patches, building
finishes, the world shading cache, terrain horizon and sun receiver culling,
nearest vegetation filtering and the 1 km adaptive scenery cache. The clock
advanced at 60 Hz. The separate close vegetation cache and crops were off.
The map benchmark excludes gameplay updates, audio and presentation.

The normal column gives milliseconds per render. The other columns give
the change from normal, calculated from unrounded medians of round means.
Negative values are faster. Treat differences of a few hundredths of a
millisecond cautiously, particularly in views with no draws to move.
The first run stopped partway through the road camera. The last five
views, starting with the road, use complete replacement runs. Each
camera's six orders were measured together.

| View | Normal | Buildings | Columns | Trees | Forest | Both |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Forest 4,2 | 6.778 | +0.184 | +0.113 | −0.629 | −0.626 | −0.381 |
| Forest −6,−5 | 7.439 | −0.021 | +0.158 | −0.596 | −0.600 | −0.547 |
| Above forest | 7.479 | +0.007 | −0.020 | −1.108 | −1.107 | −1.141 |
| Clearing | 3.928 | +0.057 | +0.006 | +0.469 | +0.464 | +0.322 |
| Shop | 3.979 | +0.040 | +0.092 | +0.376 | +0.395 | +0.064 |
| Façade | 2.816 | +0.205 | −0.030 | +0.003 | +0.033 | +0.261 |
| Industrial yard | 4.115 | +0.314 | +0.013 | +0.223 | +0.207 | +0.339 |
| Road | 2.788 | 0.000 | +0.033 | −0.022 | −0.013 | −0.020 |
| Street | 3.408 | +0.229 | −0.011 | +0.077 | +0.061 | +0.206 |
| Above town | 2.006 | −0.046 | −0.042 | −0.148 | −0.143 | −0.164 |
| Angled town | 3.049 | −0.046 | −0.029 | −0.171 | −0.177 | −0.206 |
| Angled forest | 9.620 | +0.091 | −0.005 | −1.632 | −1.659 | −1.716 |

Both interior views improved in every round with trees or the full forest
first. The clearing regressed in all six. Its 3,508 submitted trees lie
between the 2,637 and 4,113 in the two interiors. A tree-count threshold
would be unreliable here. In the straight-down forest view there were
2,151 trees, no visible columns and no live building calls. The differences
between `trees`, `forest` and `both` there give a sense of measurement noise.
The angled forest view included 5,077 trees and four volumes.

Buildings alone were slower in all six rounds at the façade, the street
and the industrial yard. Moving them along with the forest gave back
some of the gain in both interiors. In the shop view they helped shield
trees from view, but the normal order still won overall.

With both layers early, the 95th percentile of GPU time went from
11.75 to 10.01 ms in the angled forest and from 4.46 to 4.66 ms in the
street. CPU render times went from 0.87 to 0.78 ms and from 0.39 to
0.40 ms respectively. CPU times include driver waits and overlap GPU work.

## Forest walk at 1280 × 720

The standalone viewer ran the same walk forward and back in the 4,2
forest, turning up to 24 degrees each way. Run order was normal, trees,
trees, normal. Each launch settled for 120 frames, then ran four blocks
of 120 frames. Discarding the first 24 frames of each block left 768
measured frames per mode. Measured travel was 15.39 m per run. Block
endpoints and eight pre-HUD colour and depth samples matched across all
four runs. The viewer used the HUD and mist with zombies, audio and forest
props disabled.

The same route was then repeated in normal, shading, shading, normal
order. The second series reproduced the endpoints and all eight sample
pairs. Each comparison uses its own normal runs.

| Milliseconds | Normal | Trees first | Normal, second series | Trees before shading |
| --- | ---: | ---: | ---: | ---: |
| Completed frame mean | 4.604 | 4.216 | 4.582 | 4.023 |
| GPU mean | 4.364 | 3.918 | 4.346 | 3.810 |
| GPU p95 | 7.339 | 6.755 | 7.258 | 6.746 |
| CPU render mean | 1.757 | 1.724 | 2.006 | 1.999 |

Mean completed frame time fell by 8.4% with trees first and by **12.2%**
with trees just before terrain colour. These results apply to this forest
route with the workload above.

## Without the wide cache

The same six orders ran for six rounds of 36 measured frames per order at
1920 × 1080. None of these views deferred terrain shading. The shop and
overhead town both benefited from moving buildings before terrain. The
façade and industrial yard still cost more. Disabling the wide cache
also changes visible geometry. For example, the first forest submitted
24,079 trees in this run. Compare orders within each table.

| View | Normal | Buildings | Columns | Trees | Forest | Both |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Forest 4,2 | 7.049 | +0.036 | +0.102 | −0.481 | −0.473 | −0.444 |
| Shop | 4.663 | −0.314 | +0.090 | +0.313 | +0.316 | −0.325 |
| Façade | 3.212 | +0.082 | +0.167 | −0.057 | −0.048 | +0.121 |
| Industrial yard | 4.811 | +0.096 | +0.088 | +0.223 | +0.284 | +0.133 |
| Street | 3.855 | −0.018 | +0.027 | −0.070 | −0.061 | +0.080 |
| Above town | 2.345 | −0.285 | −0.014 | −0.149 | −0.144 | −0.428 |

## Trees after walls and before terrain colour

For mixed travel, `--before-terrain shading` was the best compromise here.
It draws terrain depth, then the opaque town, then tree cards, then visible
ground colour. The hills and walls reject hidden cards, and visible leaves
can still hide ground. This mode only runs where the renderer already has
a deferred terrain pass. It adds no depth pass or screen readback.

A separate 1920 × 1080 run alternated normal and shading over four rounds
of 48 measured frames with the wide cache on. Each has its own baseline.

| View | Normal | Trees before shading | Change | Deferred |
| --- | ---: | ---: | ---: | --- |
| Forest 4,2 | 6.608 | 6.205 | −0.403 | yes |
| Forest −6,−5 | 7.290 | 6.485 | −0.805 | yes |
| Above forest | 7.621 | 6.403 | −1.218 | yes |
| Clearing | 3.897 | 3.823 | −0.073 | yes |
| Shop | 3.868 | 3.900 | +0.033 | yes |
| Façade | 2.809 | 2.674 | −0.135 | yes |
| Industrial yard | 4.088 | 4.106 | +0.018 | yes |
| Road | 2.849 | 2.825 | −0.024 | yes |
| Street | 3.390 | 3.398 | +0.007 | yes |
| Above town | 2.021 | 1.885 | −0.136 | yes |
| Angled town | 3.074 | 2.865 | −0.209 | yes |
| Angled forest | 9.805 | 8.221 | −1.584 | yes |
| Old forest, 100 m | 7.041 | 7.030 | −0.011 | no |
| Old forest, unrestricted | 7.809 | 6.906 | −0.903 | yes |
| Town control | 3.386 | 3.404 | +0.018 | yes |

The two interiors, the overhead forest and the angled forest all improved
in four out of four rounds. The small clearing difference favoured the new
order in three rounds. The 100 m old-forest case and eight night views,
including both driving controls, kept single-pass terrain. The town control
repeats the street pose. Its small change gives a second measurement there.

## Checks and controls

Two frames per order at each of 23 cameras matched the corresponding
normal RGB and depth buffers exactly. The cameras include both forest
distance settings, night, flashlight shadows and driving. Tree counts,
tree triangles and draw counts also matched. All 72 daytime screenshots
from the six-order timings matched a separate pass with the final build.
The six uncached views also matched within their own comparison.
The [GL fixture](../../tests/test_distant_scene_renderer.cpp) covers a
ground-level foundation, a raised road, a wall, a tree and a forest volume
with conventional 24-bit, conventional float and reversed float depth.

The separate `zombies-open-100k-v1` control submitted all 100,000 actors
in 10 calls and six million triangles. Six 64-frame rounds at 1280 × 720
measured 4.459 ms GPU, 5.989 ms GPU p95 and 5.849 ms CPU render.
That open field contains no buildings or forest.

## Reproduce

From the repository root with the published map and a hardware GL context,
run one benchmark at a time. See the [benchmark guide](../BENCHMARKS.md)
for build dependencies. These commands create a fresh output directory.

```bash
cmake --build build --target benchmark_render_wins benchmark_zombie_crowd godollo_viewer -j4
mkdir -p build/benchmarks
dir=$(mktemp -d build/benchmarks/terrain-order-XXXXXXXX)
cat tests/outdoor_views.txt tests/terrain_order_views.txt > "$dir/views.txt"
sed -n '1p;5,7p;9,10p' "$dir/views.txt" > "$dir/direct.txt"

measure_terrain_order() {
  local cameras=$1
  shift
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json "$cameras" shaders "$@" \
    --1080p --building-appearance --world-shading-cache
}
measure_terrain_order "$dir/views.txt" "$dir/cached" 6 72 trial- --compare-terrain-order --distant-cache
measure_terrain_order "$dir/direct.txt" "$dir/direct" 6 36 trial- --compare-terrain-order
measure_terrain_order "$dir/views.txt" "$dir/shading" 4 48 all --compare-terrain-shading --distant-cache
measure_terrain_order "$dir/views.txt" "$dir/checks" 1 4 all --compare-terrain-order --distant-cache
./build/benchmark_zombie_crowd assets/zombies/models "$dir/open"
for group in cached direct shading open; do
  .venv/bin/python tools/summarize_render_benchmark.py "$dir/$group"
done
```

The [map benchmark](../../tests/benchmark_render_wins.cpp) records
`terrain-order.csv` outside the timed blocks. It compares RGB and depth
at frames 0 and 3 of the first round and fails on any changed pixel.
`geometry.csv` includes the tree and draw counts. Use the
`gpu_ms_round_mean_median` column in `summary.csv` to compute the
differences from each camera's own `normal` run.

Use a separate viewer copy for the [walk](../../src/gameplay_walk.hpp)
to isolate settings. For the shading comparison, repeat in another directory
with `normal1 shading1 shading2 normal2` as the four names.

```bash
mkdir "$dir/walk"
cp build/godollo_viewer "$dir/walk/"
for name in normal1 trees1 trees2 normal2; do
  "$dir/walk/godollo_viewer" output/godollo.glb --hidden --fixed-step \
    --frames 600 --windowed --resolution 1280x720 --time-of-day 12 --day-length 0 \
    --no-audio --no-zombies --no-doodads --spawn 2354.35 -1250.22 \
    --benchmark-walk 180 --before-terrain "${name%?}" \
    --screenshot "$dir/walk/$name.ppm" --frame-profile "$dir/walk/$name.csv" \
    > "$dir/walk/$name.log" 2>&1
done
```

Average the `WALK_BLOCK` times and compare `WALK_SAMPLE` hashes. For the
one-based CSV frame numbers, retain frames after 120 where
`(frame - 121) % 120 >= 24`.
