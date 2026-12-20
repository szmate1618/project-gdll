# Tree and shrub outlines on Radeon 660M

Fitting polygons to full-detail tree cards reduced completed frame time by
**10.3%** in two forest interiors with the distant cache enabled. Cropping
the canopy to a rectangle saved **6.5%**. The polygon beat the cropped
rectangle in all twelve paired rounds. With [GPU tree selection](gpu-scenery-2026-12-20.md)
and polygons together, the same views averaged 2.766 ms, down from
3.344 ms with the standard renderer. Across five town views the combined
trial cost 2.9% more.

Shrub outlines had a smaller effect. In the old forest they saved 1.1%
at both visibility distances, winning eight of eight rounds at each
distance. Across the two other interiors the average change was −0.1%.
An unrestricted view can draw many distant shrubs that cover very few
pixels. The extra corners still cost vertex work.

The OpenGL 3.3 viewer and multiplayer client now default to **Tree outlines**.
In the tables, **Standard** means the previous trunk split with full-width
canopies. Use `--no-tree-card-outlines` to reproduce it in the viewer.
`--tree-card-rectangles` selects cropped rectangles. Old-forest shrub
outlines remain opt-in with `--shrub-outlines`. GPU selection remains
a separate OpenGL 4.3 benchmark option.

## How the fit works

The [geometry builder](../../src/tree_card_split.cpp) scans the shared alpha
masks at upload. It records the leftmost and rightmost ink on each row,
including faint alpha down to 16/255 on the published assets. The guard
is one sixty-fourth of the longer texture dimension, with a four-texel
minimum. A rectangle bounds the padded rows. For each of its corners,
the builder tests nine line slopes and keeps the line that cuts off the
most empty area without crossing any padded row. It drops cuts smaller
than 1% of the rectangle. Pines get up to two cuts, broadleaf trees and
shrubs up to four.

The [tree renderer](../../src/tree_renderer.cpp) submits the fitted
canopy and the original narrow trunk in one instanced draw. Both
horizontal cards also get a fitted range. These measurements kept the
original distant cards. A [later trial](plant-silhouettes-2026-12-20.md#distant-trees)
led to cropping the distant top card. The [shrub atlas](../../src/forest_shrub.cpp)
already crops each rectangular view. The experiment trims corners inside
each of those UV regions, retaining one draw for the two upright cards
and the top. It only changes a rendering copy. Source meshes, collision,
zombie sight, culling bounds, instance order, texture filtering, the
alpha test, dry trees and the separate mapped scrub renderer are unchanged.

The same range feeds the color, masked depth and shadow draws, including
the [indirect commands](../../src/gpu_trees.cpp). For wind, the
[vertex shader](../../shaders/basic.vert) interpolates the original
canopy's two capped displacements. Capping the new corners independently
initially warped taller trees. On the east forest's first windy frame,
that produced 15,863 pixels with an RGB channel change of at least 16.
Interpolating between the original endpoints reduced this to 314.

### Card area removed relative to the existing split

These are areas on the card before projection, occlusion and shading.
The triangle counts include the trunk on upright trees. Shrub counts
refer to one card at a time.

| Texture | Rectangle | Polygon | Triangles before → after |
| --- | ---: | ---: | ---: |
| Broadleaf front | 0.1% | 13.9% | 4 → 7 |
| Broadleaf side | 4.4% | 18.0% | 4 → 7 |
| Broadleaf top, middle | 17.0% | 31.1% | 2 → 6 |
| Broadleaf top, upper | 40.3% | 50.1% | 2 → 6 |
| Pine front | 33.4% | 47.2% | 4 → 6 |
| Pine side | 34.9% | 48.4% | 4 → 6 |
| Pine top, middle | 75.3% | 78.6% | 2 → 4 |
| Pine top, upper | 83.7% | 85.6% | 2 → 4 |
| Shrub side, twice | 0% | 12.5% | 2 → 4 |
| Shrub top | 0% | 16.1% | 2 → 6 |

## Frame times

Each cell gives milliseconds per completed render frame. A negative
change means faster rendering relative to the split baseline in the
same run. Each camera contributes the median of its block means.
Groups give each camera equal weight. The two interiors are east and
west. The five town views are shop, facade, industrial yard, road and
street. The harness also derives a duplicate street camera, omitted
from the tables and averages.

### OpenGL 3.3 default check

After enabling tree outlines by default, we repeated six rounds with
the distant cache enabled. Outlines reduced frame time in all six rounds
at each camera. Visible instances and tree draw calls stayed the same.
At the east forest camera, 4,113 instances still took 18 draws while
the triangle count increased from 38,512 to 43,328.

| Camera | Standard | Tree outlines | Frame time change |
| --- | ---: | ---: | ---: |
| East forest | 3.294 | 2.976 | −9.7% |
| West forest | 3.411 | 3.074 | −9.9% |
| Two interiors | 3.353 | 3.025 | −9.8% |
| Pines | 1.794 | 1.513 | −15.6% |
| Street | 1.981 | 1.929 | −2.6% |

The west forest had the most pixels with a color channel change of at
least 16 levels, at 644 of 921,600 pixels (0.07%). The separate
100,000-zombie control took 5.041 ms per completed frame with native
OpenGL 4.6. It submitted all actors in ten draws on every measured frame.

On a 240-frame fixed-step walk through the east forest, the default
viewer and `--tree-card-outlines` produced identical color and depth
samples and identical final captures. With `--no-tree-card-outlines`,
1,264 of 2,073,600 final pixels changed by at least 16 levels in one
channel. All three runs ended with 4,067 visible instances in 18 draws.

### Fixed cameras with the distant cache enabled

Six rounds in one process on OpenGL 4.3. The first three columns use
CPU selection. GPU columns change selection while leaving the respective
geometry unchanged. In the pine view, the rectangle already captured
most of the benefit. The two interiors gained another 4.1% from the
extra polygon corners relative to the rectangle.

| Camera | Standard | Rectangle | Tree outlines | GPU split | GPU rectangle | GPU outline |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| East forest | 3.288 | 3.087 (-6.1%) | 2.964 (-9.9%) | 2.930 (-10.9%) | 2.837 (-13.7%) | 2.771 (-15.7%) |
| West forest | 3.399 | 3.168 (-6.8%) | 3.037 (-10.6%) | 2.937 (-13.6%) | 2.830 (-16.7%) | 2.761 (-18.8%) |
| Aerial | 3.422 | 3.435 (+0.4%) | 3.455 (+1.0%) | 3.448 (+0.8%) | 3.438 (+0.5%) | 3.485 (+1.8%) |
| Clearing | 2.326 | 2.252 (-3.2%) | 2.213 (-4.8%) | 2.299 (-1.2%) | 2.235 (-3.9%) | 2.224 (-4.4%) |
| Shop | 2.295 | 2.310 (+0.7%) | 2.279 (-0.7%) | 2.326 (+1.3%) | 2.338 (+1.9%) | 2.319 (+1.1%) |
| Facade | 1.554 | 1.550 (-0.3%) | 1.546 (-0.5%) | 1.614 (+3.8%) | 1.636 (+5.3%) | 1.623 (+4.5%) |
| Industrial yard | 2.301 | 2.305 (+0.2%) | 2.303 (+0.1%) | 2.387 (+3.8%) | 2.362 (+2.7%) | 2.364 (+2.7%) |
| Road | 1.594 | 1.564 (-1.9%) | 1.561 (-2.1%) | 1.647 (+3.3%) | 1.617 (+1.4%) | 1.622 (+1.8%) |
| Street | 1.925 | 1.941 (+0.9%) | 1.928 (+0.2%) | 2.031 (+5.5%) | 2.024 (+5.2%) | 2.018 (+4.9%) |
| Pines | 1.801 | 1.535 (-14.8%) | 1.542 (-14.4%) | 1.808 (+0.4%) | 1.599 (-11.2%) | 1.560 (-13.4%) |
| Old, 100 m | 4.410 | 4.283 (-2.9%) | 4.221 (-4.3%) | 4.228 (-4.1%) | 4.169 (-5.5%) | 4.133 (-6.3%) |
| Old, unrestricted | 3.712 | 3.525 (-5.0%) | 3.377 (-9.0%) | 3.426 (-7.7%) | 3.279 (-11.7%) | 3.203 (-13.7%) |
| Two interiors | 3.344 | 3.128 (-6.5%) | 3.001 (-10.3%) | 2.933 (-12.3%) | 2.834 (-15.3%) | 2.766 (-17.3%) |
| Five town views | 1.934 | 1.934 (+0.0%) | 1.923 (-0.5%) | 2.001 (+3.5%) | 1.995 (+3.2%) | 1.989 (+2.9%) |

### Fixed cameras with the distant cache disabled

Six rounds on OpenGL 3.3. The two interiors averaged 7.7% less time with
polygons and 5.0% less with rectangles. The east forest submitted the
same 24,079 trees in 18 camera draws. Camera triangles including the
masked depth pass rose from 198,240 to 203,056.

| Camera | Standard | Rectangle | Tree outlines |
| --- | ---: | ---: | ---: |
| East forest | 4.121 | 3.939 (-4.4%) | 3.810 (-7.6%) |
| West forest | 4.174 | 3.944 (-5.5%) | 3.851 (-7.7%) |
| Aerial | 3.988 | 3.944 (-1.1%) | 3.964 (-0.6%) |
| Clearing | 2.730 | 2.663 (-2.4%) | 2.601 (-4.7%) |
| Street | 2.371 | 2.346 (-1.0%) | 2.345 (-1.1%) |
| Pines | 2.971 | 2.702 (-9.0%) | 2.663 (-10.4%) |
| Old, 100 m | 4.522 | 4.398 (-2.8%) | 4.302 (-4.9%) |
| Old, unrestricted | 4.575 | 4.410 (-3.6%) | 4.283 (-6.4%) |
| Two interiors | 4.148 | 3.941 (-5.0%) | 3.830 (-7.7%) |

### Full camera turns with the distant cache enabled

Six rounds on OpenGL 4.3. With wind disabled, tree outlines saved
8.0% across the two interior turns. Adding GPU selection brought
the saving to 11.6%.

| Camera | Standard | Rectangle | Tree outlines | GPU split | GPU rectangle | GPU outline |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| East forest | 3.345 | 3.177 (-5.0%) | 3.082 (-7.9%) | 3.122 (-6.7%) | 3.012 (-10.0%) | 2.959 (-11.5%) |
| West forest | 3.481 | 3.297 (-5.3%) | 3.196 (-8.2%) | 3.229 (-7.2%) | 3.126 (-10.2%) | 3.072 (-11.7%) |
| Two interiors | 3.413 | 3.237 (-5.2%) | 3.139 (-8.0%) | 3.175 (-7.0%) | 3.069 (-10.1%) | 3.016 (-11.6%) |

### Shrubs and trees together

These are separate OpenGL 3.3 runs. In the 100 m old forest view, shrub
outlines took the camera from 3,248 to 4,416 submitted triangles for
the same 397 instances and eight draws. Each shrub went from six to
fourteen triangles. The additional corner cuts reduced the area of each
shrub side by 12.5% and the horizontal card by 16.1%.

**Fixed views, distant cache enabled, eight rounds**

| Camera | Standard | Tree outlines | Shrub outlines | Both |
| --- | ---: | ---: | ---: | ---: |
| East forest | 3.374 | 3.063 (-9.2%) | 3.365 (-0.3%) | 3.075 (-8.8%) |
| West forest | 3.471 | 3.139 (-9.6%) | 3.471 (+0.0%) | 3.135 (-9.7%) |
| Aerial | 3.383 | 3.371 (-0.4%) | 3.404 (+0.6%) | 3.400 (+0.5%) |
| Clearing | 2.390 | 2.273 (-4.9%) | 2.409 (+0.8%) | 2.276 (-4.8%) |
| Street | 1.961 | 1.942 (-1.0%) | 1.976 (+0.8%) | 1.946 (-0.8%) |
| Pines | 1.788 | 1.491 (-16.6%) | 1.788 (-0.0%) | 1.490 (-16.7%) |
| Old, 100 m | 4.499 | 4.341 (-3.5%) | 4.447 (-1.1%) | 4.302 (-4.4%) |
| Old, unrestricted | 3.691 | 3.382 (-8.4%) | 3.652 (-1.1%) | 3.355 (-9.1%) |
| Two interiors | 3.422 | 3.101 (-9.4%) | 3.418 (-0.1%) | 3.105 (-9.3%) |

**Fixed views, distant cache disabled, four rounds**

| Camera | Standard | Tree outlines | Shrub outlines | Both |
| --- | ---: | ---: | ---: | ---: |
| East forest | 4.140 | 3.836 (-7.3%) | 4.106 (-0.8%) | 3.878 (-6.3%) |
| West forest | 4.183 | 3.855 (-7.8%) | 4.166 (-0.4%) | 3.863 (-7.6%) |
| Aerial | 3.969 | 3.951 (-0.4%) | 3.989 (+0.5%) | 3.983 (+0.4%) |
| Clearing | 2.715 | 2.604 (-4.1%) | 2.705 (-0.4%) | 2.607 (-4.0%) |
| Old, 100 m | 4.479 | 4.280 (-4.4%) | 4.401 (-1.7%) | 4.264 (-4.8%) |
| Old, unrestricted | 4.611 | 4.304 (-6.6%) | 4.568 (-0.9%) | 4.293 (-6.9%) |
| Two interiors | 4.161 | 3.845 (-7.6%) | 4.136 (-0.6%) | 3.871 (-7.0%) |

**Full camera turns with wind, distant cache enabled, four rounds**

The two interiors saved 5.6% with tree outlines alone. Shrub outlines
saved 1.6% on the 100 m old forest turn and 0.8% with unrestricted
visibility. In the other two interiors the shrub-only difference was
within 0.2%.

| Camera | Standard | Tree outlines | Shrub outlines | Both |
| --- | ---: | ---: | ---: | ---: |
| East forest | 2.992 | 2.833 (-5.3%) | 2.998 (+0.2%) | 2.842 (-5.0%) |
| West forest | 3.108 | 2.925 (-5.9%) | 3.111 (+0.1%) | 2.945 (-5.3%) |
| Aerial | 3.357 | 3.353 (-0.1%) | 3.358 (+0.0%) | 3.362 (+0.1%) |
| Clearing | 1.416 | 1.388 (-2.0%) | 1.422 (+0.4%) | 1.395 (-1.5%) |
| Old, 100 m | 4.396 | 4.256 (-3.2%) | 4.326 (-1.6%) | 4.209 (-4.3%) |
| Old, unrestricted | 3.212 | 3.035 (-5.5%) | 3.186 (-0.8%) | 3.016 (-6.1%) |
| Two interiors | 3.050 | 2.879 (-5.6%) | 3.055 (+0.2%) | 2.894 (-5.1%) |

## Image and geometry checks

A CPU check of the uploaded triangle ranges found all four corners of
every full-resolution texel passing the 0.35 alpha cutoff inside the
fitted mesh. It tested 3,069,683 texels across eight tree cards and the
three shrub cards, including the side image on both uprights.

Outside the timer, the harness read back frames 0 and 3. For turns it
also checked headings at 30° intervals through 330°. All 156 matching
CPU and GPU selection pairs agreed exactly in color and depth. Tree
levels, total visibility and sun caster counts matched across shapes.

The fitted geometry changes interpolation rounding, particularly for
floating-point depth, and a coarse mip can extend beyond the padded
full-resolution silhouette. Across 613 comparisons of alternate shapes
to the standard cards, the largest number of pixels with an RGB channel
change of 16 or more was 1,403 of 921,600 (0.15%). This was the windy
unrestricted old-forest turn with both fits at frame 140. The largest
mean absolute channel difference was 0.0562 on a scale of 0–255.
On the east forest's initial fixed frame the tree outline changed 793
pixels in RGB, 193 by at least 16 levels, and 372,766 depth samples
by some amount. An exact depth inequality counts even a single bit.
The original intersecting planes can still be visible from grazing
angles. The fit keeps those same planes.

Twenty focused tests passed, including mask coverage, winding,
reflections, distant billboards, wind, shadows, blast bending, visibility
and tree collision. The graphics tests used Mesa limited to OpenGL 3.3.
A standalone viewer check at 1920 × 1080 rendered four fixed steps at
the old-forest camera location with both outlines and wind enabled.

The [100,000-zombie control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
took 5.237 ms per completed frame, the median of six 64-frame rounds.
Every frame submitted 100,000 actors, ten draws and six million triangles.
There is no vegetation in that control.

## Measurement

Linux Release build on a Ryzen 5 7535HS with integrated Radeon 660M,
Mesa 24.2.8 radeonsi, 1280 × 720, nearest vegetation filtering,
1,024-pixel sun shadows, terrain horizon and sun receiver culling,
full-resolution terrain materials, building appearance and world shading
cache. The distant cache switch enables the adaptive 1 km image. The
100 m old-forest view, aerial and downward road views do not use that
image at the initial heading, even when enabled.

The [map harness](../../tests/benchmark_render_wins.cpp) uses the same
daylight scene and deterministic 60 Hz clock for each variant. Within
a run, the [trial order](../../tests/tree_card_trials.hpp) balances
each position over the rounds. Each block has 60 warmup frames, a GPU
fence and 96 fixed or 240 turning frames. Turns cover 360° at 90°/s
starting 90° past the original heading after warmup. Timing includes
the final GPU fence. It excludes geometry preparation, capture, readback,
presentation, AI, physics and audio. These are rendering measurements
on one machine. Small differences can reflect clock and shared-memory
variation. Compare variants within each run.

## Reproduce

Run from the repository root with the published map and assets. The
extra pine camera faces a cluster of mapped pines. The harness derives
the old-forest pair from the aerial camera. The Mesa overrides below
limit the exposed versions on this machine.

```bash
cmake -S . -B build
cmake --build build --target benchmark_render_wins benchmark_zombie_crowd godollo_viewer -j4
mkdir -p build/benchmarks
run=$(mktemp -d build/benchmarks/tree-outlines-XXXXXXXX)
cat tests/outdoor_views.txt > "$run/views.txt"
echo '9 trial-pines eye -1801 38 -17 yaw -10 pitch 5' >> "$run/views.txt"
sed -n '1,4p;9,10p' "$run/views.txt" > "$run/forest-views.txt"
head -n 4 tests/outdoor_views.txt > "$run/forests.txt"
sed -n '1,2p;9p;10p' "$run/views.txt" > "$run/turns.txt"
map=(output/godollo.glb output/trees.instances.json output/osm/forest_patches.json)
options=(--throughput --building-appearance --world-shading-cache)
(
  export MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330
  ./build/benchmark_render_wins "${map[@]}" "$run/turns.txt" shaders "$run/default-check" 6 96 trial- --compare-tree-cards "${options[@]}" --distant-cache
  ./build/benchmark_render_wins "${map[@]}" "$run/forest-views.txt" shaders "$run/shrub-cache" 8 96 all --compare-shrub-cards "${options[@]}" --distant-cache
  MESA_GL_VERSION_OVERRIDE=4.3 MESA_GLSL_VERSION_OVERRIDE=430 ./build/benchmark_render_wins "${map[@]}" "$run/views.txt" shaders "$run/cache" 6 96 all --compare-tree-cards "${options[@]}" --gpu-trees --distant-cache
  ./build/benchmark_render_wins "${map[@]}" "$run/forests.txt" shaders "$run/shrub-turn" 4 240 all --compare-shrub-cards "${options[@]}" --distant-cache --turn --tree-wind
  ./build/benchmark_render_wins "${map[@]}" "$run/forest-views.txt" shaders "$run/direct" 6 96 all --compare-tree-cards "${options[@]}"
  ./build/benchmark_render_wins "${map[@]}" "$run/forests.txt" shaders "$run/shrub-direct" 4 96 all --compare-shrub-cards "${options[@]}"
  MESA_GL_VERSION_OVERRIDE=4.3 MESA_GLSL_VERSION_OVERRIDE=430 ./build/benchmark_render_wins "${map[@]}" "$run/turns.txt" shaders "$run/turn" 6 240 trial-osm --compare-tree-cards "${options[@]}" --gpu-trees --turn --distant-cache
)
./build/benchmark_zombie_crowd assets/zombies/models "$run/crowd"
```

See `throughput.csv` for completed frames, `geometry.csv` for draw
counts, `tree-cards.csv` for the untimed checks and the PPM captures
for the initial headings. Tree counts include shrubs and dry trees.
An indirect list can contain empty commands.
