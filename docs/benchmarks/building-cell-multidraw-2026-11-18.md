# Combining building draws across cells

The reference was `08d44d4`, which already batched fixed building exteriors
and distant walls within 128 m cells. Both Release builds ran on the same
AC-powered Radeon 660M with Mesa 24.2.8, using the same map, vegetation,
shaders and cameras.

The prototype packs those cell meshes into shared vertex and index buffers.
Visibility and wall detail selection still operate on each cell. Consecutive
visible ranges with compatible material state share a GPU submission in
source order. Opaque solid colors use the existing vertex color attribute.
These changes also reduce vertex-array binds and repeated transform uploads.

## Completed in-game frames at the shop entrance

The standalone game ran at fixed 60 Hz simulation steps, facing the shop at
world X/Z (−777.2, 758.2), yaw −135°, pitch 0°. The HUD, physics, scenery
and one distant idle zombie were active. It was clear noon with audio disabled.
Hidden mode skips the display swap. A clock on the viewer's end-of-frame
flush waited for GPU completion at each block boundary. Per-frame profiling
was off. The tables use total elapsed time divided by completed frames, in
milliseconds.

For the closest comparison, one running game kept both versions of the cell
geometry resident. It warmed each drawing path for 60 frames, then alternated
the original and prototype paths in blocks of 192 frames. A second launch
reversed the order, giving each path the same simulation frames. All eight
paired blocks per preset favored the prototype, and the final captures matched.

| Preset | Town color draws | Frames per path | Original path | Prototype | Mean saving | Median paired saving |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1280×720, default shadows, cache off | 1,241 → 917 | 1,536 | 3.411 | 3.200 | 0.211 (6.2%) | 0.188 |
| Saved 960×540, shadows off, 500 m cache | 61 → 51 | 1,536 | 2.438 | 2.332 | 0.107 (4.4%) | 0.047 |

Individual paired savings ranged from 0.11 to 0.38 ms at 720p. At the saved
settings, seven pairs saved 0.02–0.08 ms and one saved 0.53 ms.

### Separate executable launches

The frozen reference and prototype executables each warmed up for 60 frames
and timed four blocks of 240 frames per launch.

| Preset | Town color draws | Frames per build | Reference | Prototype | Time saved |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1280×720, default shadows, cache off | 1,241 → 917 | 1,920 | 4.825 | 3.620 | 1.205 (25.0%) |
| Saved 960×540, shadows off, 500 m cache | 61 → 51 | 3,840 | 3.102 | 2.729 | 0.373 (12.0%) |

Both 720p launch pairs improved. The two reference launches averaged 4.71
and 4.93 ms, and the prototype launches averaged 3.71 and 3.53 ms. The
saved preset's average varied with the run. The first launch sequence saved
0.86 ms (3.57 → 2.71). Reversing the sequence cost 0.12 ms (2.63 → 2.75).
Both builds reported 7,200 visible town sources at both settings. The saved
preset also skips the highest detail level and renders the GUI at 1920×1200.

Separate 480-frame launches collected 840 profiled frames per build and
preset after warmup. At 720p, median CPU render time fell from 3.51 to 2.39 ms,
median GPU time from 3.99 to 3.06 ms, and GPU p95 from 6.07 to 4.73 ms.
At the saved settings, median GPU time was 2.04 ms in both builds, while GPU
p95 fell from 6.34 to 4.45 ms. The cache refreshes every fourth fixed step.
The median GPU time for those 210 frames per build fell from 4.46 to 3.19 ms.
The other three frame positions had medians between 2.02 and 2.03 ms in both.

## Completed town render frames

The 1280×720 map benchmark warmed up for 60 frames per round, flushed each
render and waited for the GPU at the end of each timed block. Each table entry
is the median of six 256-frame block averages from two launches per build.
The launch order was reference/prototype/prototype/reference with the cache
off and the reverse order with the 1 km cache on. Simulation, HUD and display
presentation are outside this benchmark. All times are milliseconds per frame.

| Town view | Cache off, reference → prototype | Time saved | 1 km cache, reference → prototype | Time saved |
| --- | ---: | ---: | ---: | ---: |
| Daytime | 3.570 → 3.081 | 0.489 | 2.753 → 2.755 | −0.002 |
| Night, flashlight off | 3.153 → 2.569 | 0.584 | 2.243 → 2.220 | 0.023 |
| Night, flashlight on | 3.177 → 2.857 | 0.320 | 2.561 → 2.469 | 0.092 |
| Night, driving with shadows | 3.393 → 3.334 | 0.059 | 3.018 → 2.912 | 0.106 |

In the uncached daytime view, the two reference launches averaged 3.79 and
3.38 ms and the prototype launches averaged 3.09 and 3.06 ms. Both builds
selected 14,304 town sources. Color submissions fell from 1,584 to 1,086
(31.4%). With the cache enabled, foreground town calls fell from 240 to 180.
A cache refresh, every fourth frame here, used 1,355 scenery draws before and
918 after, including vegetation.

## How much the draw command itself saves

Two controls alternated 192-frame blocks in the same OpenGL context, with six
pairs per view and the starting order reversed every round.

The first control kept both versions of the geometry resident and switched
between the reference per-cell buffers, materials and transform uploads and
the complete prototype. Its counts and captures matched the respective
standalone binaries. In daytime town with the cache off, mean completed time
fell from 3.037 to 2.982 ms, a 0.055 ms saving with four of six pairs faster.
With the cache on it was 2.690 → 2.693 ms. In the three uncached night views
the prototype saved 0.111, 0.054 and 0.064 ms on average, respectively, with
all six pairs faster in each. The larger separate-launch differences above
include run-to-run variation.

The second control held the shared buffers, colors, state reuse and selected
index ranges constant. It issued either one `glDrawElements` per selected
range or one `glMultiDrawElements` per compatible run. In uncached daytime
town, combining calls saved a median of 0.018 ms across the six paired
differences. Four pairs favored combining, and the individual differences
ranged from a 0.053 ms cost to a 0.062 ms saving. With the cache on, the
median paired saving was 0.007 ms. Across all eight lighting and cache
combinations the median paired difference ranged from −0.007 to +0.022 ms.
The 498-call reduction alone produced little measurable frame-time change
on this driver.

## Camera motion and other scenery

The standard map diagnostic ran all 13 views, collecting two sets of 96 CPU
and GPU timestamps per view. The moving benchmark ran two 80-frame samples
per case on an identical 60 Hz camera path. These are frame medians. CPU time
to submit rendering and elapsed GPU timestamps can overlap.

| Camera | CPU render, reference → prototype | GPU, reference → prototype | GPU p95, reference → prototype |
| --- | ---: | ---: | ---: |
| Daytime town | 3.49 → 1.93 | 3.44 → 2.79 | 4.75 → 3.32 |
| Walking turn, cache off | 3.98 → 1.81 | 3.96 → 2.86 | 7.65 → 3.47 |
| Walking turn, cache on | 1.68 → 1.26 | 2.28 → 2.25 | 4.46 → 3.95 |
| Fast turn, cache off | 3.46 → 1.66 | 3.36 → 2.75 | 5.34 → 3.18 |
| Fast turn, cache on | 1.83 → 1.30 | 2.41 → 2.30 | 6.79 → 3.70 |
| Open clearing | 3.52 → 2.14 | 3.46 → 3.36 | 4.97 → 3.99 |
| Old forest, 100 m visibility | 0.33 → 0.38 | 5.05 → 5.03 | 5.15 → 5.14 |

## Verification and reproduction

All 47 screenshot pairs from the separate executables matched byte for byte.
They covered the 13 map views, six static and moving town cases, repeated
cache-on and cache-off timings, both in-game shop presets and the crowd
control. The in-process map controls also matched on every lighting/cache
combination.

The open-area control rendered 100,000 zombies in ten actor draws and
6,000,000 actor triangles in every round. Its separate-launch median
completed-frame times were 13.85 and 12.33 ms for the reference and 12.18
and 10.52 ms for the prototype. The fixture has no building cells. Its
launch-to-launch spread illustrates the limits of attributing separate
binary timings to the renderer change.

The full build succeeded. All 38 rendering and visibility regression tests
passed on the native GPU, including the new cross-cell color, gradient and
coplanar draw-order fixture.

The [benchmark guide](../BENCHMARKS.md#other-isolated-renderer-comparisons)
documents the map harness. To reproduce the completed-town case for either
build, run the following with its executable and a fresh output directory.
Add `--distant-cache` for the cached version.

```bash
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json build/forest_perf/billboard-views.txt \
  shaders build/benchmarks/cell-draws-town 3 256 town --throughput
```

The raw CSVs, screenshots, frozen executables, shop scenario, frame clocks
and scripts for the in-process controls are in
`build/benchmarks/building-multidraw-ffYe1ybl/`.
