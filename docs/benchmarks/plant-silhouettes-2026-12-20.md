# Vegetation geometry on the Radeon 660M

**Cropping the top-facing tree cards saved 4.5% in moving aerial views**
at the same triangle count. The viewer and multiplayer client now use
the cropped rectangle for distant top cards by default. The side-facing
cards showed no consistent benefit and retain their previous geometry.

On the ground, fitting the three cards per mapped bush saved
0.066 ms per frame at five fixed cameras and 0.028 ms on four short walks.
The prototype needed an extra 12.3 MiB of mesh data to keep the current
single-card geometry at a distance. The other vegetation defaults are
unchanged.

## Mapped plants and grass

The baseline uses the renderer at `da337ccf`, before the change to
distant top cards. Times are milliseconds per completed 1920 × 1080
render frame. A negative change means faster rendering. The last column
counts paired rounds in which the trial finished faster. The reed, hedge, maize and sunflower
rows break down the same ten field views.

| Geometry change | Views | Baseline | Trial | Change | Faster rounds |
| --- | ---: | ---: | ---: | ---: | ---: |
| Skip grass candidates outside the visible radius | 4 | 2.977 | 2.982 | +0.1% | 12/24 |
| Mapped scrub, close | 5 | 2.934 | 2.868 | −2.3% | 27/30 |
| Mapped scrub, moving | 4 | 3.104 | 3.076 | −0.9% | 18/24 |
| Fit both near and distant scrub, wider views | 4 | 2.719 | 2.740 | +0.8% | 9/24 |
| Field rows and outer faces | 10 | 2.756 | 2.810 | +2.0% | 14/60 |
| Reeds | 3 | 3.205 | 3.262 | +1.8% | 4/18 |
| Hedges | 2 | 3.397 | 3.488 | +2.7% | 0/12 |
| Maize | 4 | 2.195 | 2.250 | +2.5% | 6/24 |
| Sunflowers | 1 | 2.370 | 2.336 | −1.4% | 4/6 |
| Row edges only, moving with wind | 6 | 2.678 | 2.696 | +0.7% | 14/36 |

Grass tufts (`da337ccf:shaders/grass_tuft.vert`) already use five opaque
triangles. An instanced list of signed byte offsets skipped the corners
of the 40 × 40 grid, keeping 1,185 candidate cells instead of 1,600.
The disk used the 18 m radius with 1.1 m of leeway per axis for jitter
and snapping. Every sampled color and depth value matched. Reducing
the number of candidates by 26% made no measurable difference to frame time.

[Mapped scrub](../../src/crop_layer.cpp) uses three quads when the eye
is within 35 m of a block's bounds. The trial reused the shrub atlas
outlines for both the [depth and color passes](near-scrub-2026-12-19.md).
This took each bush from six to fourteen triangles with the same draw
count. It added 228,280 vertices and 479,388 indices for 11,414 bushes.
Across the five close views and five wider controls together the saving
was 1.1%. Extending the fit to the single distant card gave no consistent
benefit in the four distant views.

The [crop strips](../../shaders/crop.vert) repeat a texture along each
row. The trial measured transparent margins in 128 bins of each uploaded
side texture, retaining alpha down to 16/255 with extra texel padding.
It kept the opaque middles, followed the original bent triangles at the
roots and tips and left the roofs alone. The fixed outer faces used 24
subdivisions per texture repeat. This removed only 0.09% of the maize
side area, 3.06% for reeds, 3.45% for hedges and 4.09% for sunflowers.
These are geometric estimates before projection and occlusion. The
two maize boundary views took 5.6% and 6.2% longer.
With fixed faces left alone, fitting only the moving rows also failed
to produce a consistent saving.

## Forest shrubs

These are instanced shrubs in the [tree renderer](../../src/tree_renderer.cpp).
The existing `--shrub-outlines` option fits every shrub. A second trial
split the instances at 35 m from the eye to each root and used the fitted
range only for the near group. Full-detail trees kept their default outlines.

| Camera | Baseline | Outlines within 35 m | All shrub outlines |
| --- | ---: | ---: | ---: |
| Old forest, 100 m visibility | 6.564 | 6.487 | 6.467 |
| Same camera, unrestricted | 5.484 | 5.377 | 5.407 |
| East forest | 4.488 | 4.483 | 4.497 |
| West forest | 4.863 | 4.867 | 4.890 |
| Aerial | 5.847 | 5.868 | 5.876 |
| Street | 2.918 | 2.921 | 2.916 |

Both alternatives beat the baseline in all twelve old-forest
pairs, saving 1.5% with the cutoff and 1.4% without it. The two other
interiors averaged 4.676 ms with current geometry and 4.675 ms with the
cutoff. In the east forest the cutoff held the triangle count to 43,536
versus 54,752 for all shrub outlines. Splitting the group also raised
the camera draw count from 18 to 20. The results favor keeping the
existing option for dense shrub views.

With wind enabled on the two old-forest walks the baseline
averaged 5.957 ms. The cutoff saved 0.6% (5.923 ms, 11/12 faster pairs)
and fitting all shrubs saved 0.4% (5.931 ms, 9/12 faster pairs).

## Distant trees

The [billboard selector](../../src/tree_billboard.cpp) picks a single
side or top card beyond 100 m. The first experiment reused the existing
cropped rectangle or polygon for both orientations. The five ground-level
views averaged 3.513 ms with the current geometry, 3.516 ms with rectangles
and 3.546 ms with polygons. The aerial view was the exception.

| Camera | Baseline | Rectangle | Polygon |
| --- | ---: | ---: | ---: |
| East forest | 4.557 | 4.541 | 4.565 |
| West forest | 4.888 | 4.888 | 4.966 |
| Clearing | 2.954 | 2.966 | 2.984 |
| Street | 2.927 | 2.961 | 2.933 |
| Pines | 2.238 | 2.225 | 2.282 |
| Aerial | 5.755 | 5.489 | 5.429 |

In the aerial view the rectangle saved 4.6% at 7,232 triangles. The
polygon saved 5.7% at 12,962 triangles. Each won all six paired rounds
against the original single-card geometry.

A second experiment changed **only top-facing cards**. The cameras
moved east with wind enabled. Each alternative finished faster in all
18 pairs against the original geometry.

| Moving camera | Baseline | Rectangle | Polygon |
| --- | ---: | ---: | ---: |
| Above east forest | 5.971 | 5.630 | 5.643 |
| Above west forest | 6.550 | 6.346 | 6.284 |
| Above the pine cluster | 1.427 | 1.348 | 1.333 |
| Mean | 4.649 | 4.441 (−4.5%) | 4.420 (−4.9%) |

The rectangle retains two triangles per top card. On the east pass
it kept the first recorded geometry count at 7,110 triangles. The
polygon raised that count to 12,246. Across the three passes the
extra saving from polygons was only 0.021 ms per frame.

## Measurement

These are local experiments against `da337ccf` on an AMD Radeon 660M,
Mesa 24.2.8, OpenGL 3.3 core and GLSL 330, using a Release build.
The experimental executable reused [the map harness](../../tests/benchmark_render_wins.cpp)
and alternated the two variants within each round. The three-way tests
used all six orders once. All variants used the default
[full-detail tree outlines](forest-card-outlines-2026-12-20.md) and fast
daylight scrub. The trials used local copies of the renderer files and
the harness. The stock `--compare-scrub-near` switch compares shaders
and cannot reproduce these geometry variants on its own.

The map trials covered 60,960 timed frames. Each block had 60 warmup
frames, an untimed GPU fence and 80 timed frames including a final fence.
Each camera contributes the median of six block means. Group averages
give the cameras equal weight. The moving camera traveled east at
4 m/s from frame zero on a 60 Hz
timeline. The measured section covered roughly 5.3 m after a 4 m lead-in.
The runs exclude presentation, simulation, audio and player updates.

The Gödöllő map included the optional plant layer, water, sky, building
appearance, adaptive terrain and scenery, terrain horizon, sun receiver
culling, world shading cache and 1 km distant cache. Ground fog, the
stationary vegetation cache and distant scrub clumps were off.
Camera sets came from [outdoor](../../tests/outdoor_views.txt),
[close scrub](../../tests/scrub_near_views.txt), [plant cover](../../tests/cover_views.txt),
[distant scrub](../../tests/scrub_views.txt) and [field](../../tests/crop_views.txt)
views, with the [pine camera and derived old forest](forest-card-outlines-2026-12-20.md#reproduce).

## Capture checks and control

The harness made 264 full color and depth comparisons after timing at
frames 0 and 3, plus frames 20 through 120 in steps of 20 for moving views. The
previews showed no obvious gaps. Changing the triangulation changed
depth and some texel choices. The counts below give the largest number
of pixels in any sampled frame with an RGB channel change of at least
16 on the 0–255 scale, out of 2,073,600 pixels.

| Trial | Maximum pixels | Share |
| --- | ---: | ---: |
| Grass | 0 | 0% |
| Close mapped scrub | 10,767 | 0.52% |
| Field rows and outer faces | 21,642 | 1.04% |
| Forest shrubs within 35 m, moving with wind | 936 | 0.045% |
| Top rectangles, moving with wind | 204 | 0.010% |
| Top polygons, moving with wind | 629 | 0.030% |

The separate [open 100,000-zombie control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
used the stock renderer at 1280 × 720 on OpenGL 3.3. It took 5.032 ms
per completed frame across six rounds of 64 frames, with all actors at
the lowest mesh level in ten draws. This scene contains no vegetation.

## Integrated renderer

The [shared geometry selector](../../src/tree_card_split.hpp) uses the
existing rectangle for top billboards in both fitted modes. Side
billboards retain the trunk split. The original and split comparison
modes still use the uncropped top card. The same choice supplies the
OpenGL 3.3 draw and the optional OpenGL 4.3 indirect command.

The rebuilt renderer matched all three saved aerial rectangle captures
byte for byte and reproduced their geometry counts. A separate fixed
aerial run with the stock benchmark used full-resolution terrain and
wind. There were 1,275 top cards, 2,156 total instances, five camera
draws and 7,254 triangles in every mode. The default finished faster
than the split mode in all six rounds, from 6.771 to 6.605 ms (−2.4%).
The two fitted modes produced identical captures here. The rebuilt
100,000-zombie control measured 5.088 ms per frame in ten draws.

### CPU and GPU tree selection

The [OpenGL 4.3 benchmark](gpu-scenery-2026-12-20.md) can also use
compute shaders to select trees. With geometry held at the new default,
the GPU path saved 7.6% across two forest interiors. It took 3.7% longer
in the street view. Both paths ran in the same OpenGL 4.3 context at
1280 × 720, with six rounds of 64 frames and no wind. This comparison
measures the cost of selection and submission with each path.

| Camera | CPU selection (ms) | GPU selection (ms) | GPU faster |
| --- | ---: | ---: | ---: |
| East forest | 3.046 | 2.860 | 6/6 |
| West forest | 3.185 | 2.896 | 6/6 |
| Street | 2.005 | 2.078 | 1/6 |

Color and depth matched exactly for all 18 CPU/GPU sample pairs here
and for 195 more during windy turns in the aerial, clearing, old-forest
and town views. The turns exercised up to 1,348 top billboards in a
single view.

### Repeat the integrated checks

The [outdoor benchmark](../BENCHMARKS.md) describes the map inputs.

```bash
cmake --build build --target benchmark_render_wins benchmark_zombie_crowd -j4
mkdir -p build/benchmarks
run=$(mktemp -d build/benchmarks/top-card-XXXXXXXX)
map=(output/godollo.glb output/trees.instances.json output/osm/forest_patches.json)
options=(--compare-tree-cards --throughput --distant-cache --building-appearance --world-shading-cache)
MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 \
  ./build/benchmark_render_wins "${map[@]}" tests/outdoor_views.txt shaders \
  "$run/aerial" 6 80 trial-aerial "${options[@]}" --1080p --tree-wind --water
MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 \
  ./build/benchmark_zombie_crowd assets/zombies/models "$run/crowd"
sed -n '1,2p;9p' tests/outdoor_views.txt > "$run/typical.txt"
MESA_GL_VERSION_OVERRIDE=4.3 MESA_GLSL_VERSION_OVERRIDE=430 \
  ./build/benchmark_render_wins "${map[@]}" "$run/typical.txt" shaders \
  "$run/selection" 6 64 trial- "${options[@]}" --gpu-trees
sed -n '3,4p' tests/outdoor_views.txt > "$run/coverage.txt"
MESA_GL_VERSION_OVERRIDE=4.3 MESA_GLSL_VERSION_OVERRIDE=430 \
  ./build/benchmark_render_wins "${map[@]}" "$run/coverage.txt" shaders \
  "$run/turns" 1 16 all "${options[@]}" --gpu-trees --turn --tree-wind --water
```
