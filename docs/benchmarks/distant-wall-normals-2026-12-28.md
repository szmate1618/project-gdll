# Distant wall lighting, 2026-12-28

The simplified building shell shares vertices between adjacent facades
and the underside. Where the source has no normals, averaging the faces
darkens the lower wall and reveals the diagonal of each rectangle.
[Wall mesh preparation](../../src/building_batch.cpp) now splits the
render vertices at changes in face direction. It preserves the mesh
used for collision, floorplans and visibility. The same calculation
applies to merged cells and [individual uploads](../../src/renderer_meshes.cpp).

## Compact wall buffers

The shading fix alone added 31.70 MiB of static buffer data in Gödöllő.
The compact implementation recovers 31.48 MiB (99.3%). The net increase
over the original renderer is 0.22 MiB. The tradeoff was about 0.41 s
of additional startup time relative to the shading fix alone. Changes
in mean walking throughput were within 0.5% on the test machine.

[Foundation coverage](../../src/foundation_cover.cpp) lets buried underside
triangles share a normal without merging their geometry. The test clips
each triangle to the terrain and requires at least 2 cm of clearance
everywhere. Uncertain cases retain the exact face normals. This is
conservative near shorelines. Triangle positions, counts and order stay the same.

The [solid upload](../../src/building_vertex_buffer.cpp) removes repeated
zero UVs, stores exact byte colors and shares full-precision normals by
their bit patterns. A 20-byte vertex holds a 32-bit index into a scene-wide
RGB32F texture buffer. The [vertex shader](../../shaders/basic.vert)
reads the normal before applying the existing normal matrix. The shadow
pass skips that read. The loader discards the CPU dictionary after upload.
The separate [CPU normal storage](../../src/building_geometry.cpp) for
detailed walls remains unchanged.

On contexts without the [three-component texture buffer format](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_texture_buffer_object_rgb32.txt)
the solid layout uses 28 bytes with an inline float normal. The same
fallback applies to the first upload page that would exceed the driver
limit or the exact float index range, and to all subsequent pages.
Earlier pages keep their valid indices. Other layouts still handle
nonzero UVs and colors that cannot round-trip through bytes.

### Memory and loading

The following arrows compare corrected walls with the compact implementation.
Static buffer totals include the normal table and both individual and merged
geometry. They exclude driver allocation overhead, render targets, unrelated
textures and temporary CPU memory. Index bytes and triangle counts matched.

| Map | Batched wall vertices | Normal table | Static buffers saved | Net over original | Batch build (ms) | Launch to walk (s) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Máriabesnyő | 10,966 → 9,240 | 75,780 B | 0.550 MiB | +0.012 MiB | 0.34 → 1.11 | 3.32 → 3.52 |
| Gödöllő | 616,189 → 517,429 | 4,440,336 B | 31.479 MiB | +0.219 MiB | 31.73 → 66.77 | 8.79 → 9.20 |

The town saved 18,456,820 bytes in individual meshes and 18,991,916
in merged pages. Subtract the 370,028 normals at 12 bytes each for
33,008,400 bytes saved. The original lighting correction added
33,238,032 bytes. Batch time is the median of the two per-launch
medians for five builds each. Launch time is the median of four
fixed-step walks per build and map across both AO settings. It includes
asset reads, shader setup and other startup costs.

### Compact buffer measurements

These paired Release builds used the same worktree at `01ee2adc` with
the initial wall correction and the newer vehicle lighting.
Only the compact upload, normal lookup and terrain check differed.
The later check for RGB32F support affects initialization on legacy
contexts. The normal layout on this OpenGL 4.6 system stayed the same.
Use the hardware, map snapshots, cameras and commands under
[How to reproduce](#how-to-reproduce). For this comparison use two
pairs per walk and AO setting (768 timed frames per build), one pair
per fixed camera set and AO setting, and six pairs for the open crowd.
Launches alternate order. Views use 1920×1080 with Cached detail
and 3072 shadows. The separate crowd control uses 1280×720.

| Case | AO | ms/frame | FPS | Change | Changes by pair |
| --- | ---: | ---: | ---: | ---: | ---: |
| Field walk | Off | 4.639 → 4.661 | 215.6 → 214.6 | -0.5% | -0.7%, -0.3% |
| Field walk | On | 5.437 → 5.453 | 183.9 → 183.4 | -0.3% | -1.1%, +0.5% |
| Town walk | Off | 4.993 → 5.000 | 200.3 → 200.0 | -0.1% | +0.1%, -0.3% |
| Town walk | On | 7.981 → 7.996 | 125.3 → 125.1 | -0.2% | -0.6%, +0.2% |
| Field views | Off | 4.908 → 4.915 | 203.8 → 203.4 | -0.2% | -0.2% |
| Field views | On | 5.609 → 5.523 | 178.3 → 181.1 | +1.6% | +1.6% |
| Town views | Off | 8.026 → 8.008 | 124.6 → 124.9 | +0.2% | +0.2% |
| Town views | On | 10.309 → 10.290 | 97.0 → 97.2 | +0.2% | +0.2% |
| Open crowd | Default | 4.982 → 5.003 | 200.7 → 199.9 | -0.4% | +3.8%, +0.6%, -3.3%, -2.6% |

Stage and tail times are in milliseconds. CPU work includes driver waits.
The [timing definitions](#timing-detail) below apply to both comparisons.

| Case | AO | Simulation | Preparation | Render | Presentation | CPU p95 | CPU p99 | GPU mean | GPU p95 | GPU p99 | GPU samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Field walk | Off | 0.59 → 0.57 | 2.13 → 2.21 | 1.10 → 1.06 | 0.81 → 0.81 | 8.13 → 8.56 | 12.32 → 12.50 | 4.46 → 4.46 | 5.29 → 5.16 | 8.65 → 8.72 | 694 → 695 |
| Field walk | On | 0.59 → 0.59 | 3.07 → 3.02 | 1.11 → 1.16 | 0.65 → 0.66 | 8.91 → 8.97 | 11.17 → 10.84 | 5.27 → 5.27 | 8.43 → 8.30 | 9.48 → 9.55 | 768 → 768 |
| Town walk | Off | 0.63 → 0.60 | 1.95 → 2.08 | 1.64 → 1.53 | 0.76 → 0.76 | 8.83 → 8.96 | 10.53 → 10.76 | 4.81 → 4.80 | 6.86 → 6.75 | 9.00 → 8.78 | 756 → 764 |
| Town walk | On | 0.59 → 0.60 | 4.56 → 4.56 | 1.58 → 1.59 | 1.22 → 1.24 | 14.44 → 15.03 | 18.52 → 17.47 | 7.77 → 7.83 | 9.91 → 10.27 | 11.90 → 12.32 | 759 → 766 |
| Field views | Off | 0.00 → 0.00 | 0.00 → 0.00 | 0.18 → 0.17 | 0.00 → 0.00 | 0.41 → 0.33 | 0.65 → 0.53 | 4.18 → 4.16 | 4.61 → 4.58 | 4.96 → 4.92 | 480 → 480 |
| Field views | On | 0.00 → 0.00 | 0.00 → 0.00 | 0.37 → 0.27 | 0.00 → 0.00 | 0.65 → 0.55 | 2.91 → 0.80 | 4.82 → 4.77 | 5.22 → 5.16 | 5.85 → 5.59 | 480 → 480 |
| Town views | Off | 0.00 → 0.00 | 0.00 → 0.00 | 1.10 → 1.07 | 0.00 → 0.00 | 2.04 → 2.00 | 2.65 → 2.48 | 7.12 → 7.08 | 11.70 → 11.63 | 12.00 → 11.98 | 960 → 960 |
| Town views | On | 0.00 → 0.00 | 0.00 → 0.00 | 1.37 → 1.34 | 0.00 → 0.00 | 2.95 → 2.73 | 3.92 → 3.39 | 9.37 → 9.35 | 12.56 → 12.57 | 12.99 → 12.96 | 960 → 960 |
| Open crowd | Default | 0.00 → 0.00 | 0.00 → 0.00 | 4.70 → 4.71 | 0.00 → 0.00 | 5.53 → 5.58 | 7.80 → 8.20 | 3.13 → 3.16 | 4.35 → 4.39 | 4.64 → 4.84 | 1536 → 1536 |

The open crowd drew all 100,000 actors in ten calls and six million
triangles per frame. The table includes the four pairs without observed
compilation, three starting with the control. Pairs 2 and 4 overlapped
compiler activity and showed apparent gains of 19.3% and 10.6%.
Both were excluded. The clean pairs varied in both directions. This
scene contains no buildings and provides a check on timing variability.

For each of the four walks the number of CPU frames of at least
16.67 ms was unchanged. Out of 768 frames in each setting there were
two in the AO-off field walk, 14 in town with AO on, and zero on the
other two routes. The town AO-on peak changed from 26.20 to 20.27 ms.
No valid walk GPU sample reached 16.67 ms. Frame delivery to the
display and live multiplayer were outside this test.

### Image and fallback checks

All 30 paired 1080p captures matched byte for byte in color and depth.
The sixteen walks matched on route, visibility, cache counts and sampled
color and depth before the HUD. Final screenshots varied around HUD
elements, including within repeat runs of the same build. The reconstructed
wheat-field photo, fog variant and near view also matched at 3840×2160
with wall batching enabled and disabled. The distant facade remained
evenly lit.

The first 4K comparison paired different driver cache states. It differed
by 29 to 79 pixels per view and had different depth hashes. Giving each
build a fresh `MESA_SHADER_CACHE_DIR` then reusing it for a second launch
reproduced both depth signatures in both builds. Color and depth matched
for every cold-to-cold and warm-to-warm comparison. The underlying cause
of the cold versus warm difference remains undetermined.

The same three 4K comparisons passed with
`MESA_GL_VERSION_OVERRIDE=3.3` and
`MESA_EXTENSION_OVERRIDE=-GL_ARB_texture_buffer_object_rgb32` on the same
GPU. Separate AO-off runs confirmed a zero-byte normal table and identical
output in all 15 fixed 1080p views. The 28-byte fallback saved 24.43 MiB
in town and 0.427 MiB in the field relative to the uncompressed correction.
This emulates feature availability. Physical legacy hardware was not
tested. The renderer test also forces
table exhaustion during a page upload and checks that earlier normals
survive unchanged.

The measurements below describe the first lighting correction before
compact buffers were enabled. They provide the original geometry and
memory baseline. Compare times within each experiment because the two
experiments used different vehicle lighting.

## Initial wall correction

The maps used 1920×1080 with Cached detail and 3072 sun shadows. Arrows
go from the previous renderer to the corrected renderer before compaction.
FPS is 1,000 divided by the mean completed frame time, including GPU drains at block
boundaries. Alternating the launch order gave four pairs for the
field walk and two for the town walk. That gives 1,536 and 768 timed
frames per build per AO setting respectively.

| Case | AO | ms/frame | FPS | Change | Changes by pair |
| --- | ---: | ---: | ---: | ---: | ---: |
| Wheat field walk | Off | 4.675 → 4.666 | 213.9 → 214.3 | +0.2% | -0.5%, +0.3%, -0.5%, +1.5% |
| Wheat field walk | On | 5.483 → 5.496 | 182.4 → 181.9 | -0.2% | -0.4%, -0.5%, -0.1%, +0.1% |
| Gödöllő walk | Off | 5.029 → 5.120 | 198.8 → 195.3 | -1.8% | -2.7%, -0.8% |
| Gödöllő walk | On | 8.007 → 8.060 | 124.9 → 124.1 | -0.7% | -0.3%, -1.0% |
| Wheat field cameras | Off | 4.914 → 4.923 | 203.5 → 203.1 | -0.2% | +0.8%, -1.1% |
| Wheat field cameras | On | 5.571 → 5.560 | 179.5 → 179.8 | +0.2% | +0.8%, -0.4% |
| Gödöllő cameras | Off | 7.977 → 8.052 | 125.4 → 124.2 | -0.9% | -0.9% |
| Gödöllő cameras | On | 10.317 → 10.396 | 96.9 → 96.2 | -0.8% | -0.8% |
| Open crowd | Default | 5.035 → 5.138 | 198.6 → 194.6 | -2.0% | -4.2%, +0.3% |

The field results varied in both directions. At the reconstructed photo camera
the change was +0.049 ms with AO off and −0.040 ms with AO on. In town
the correction had a small, consistent cost across both walks and the
fixed views. The largest mean walk difference was +0.091 ms with AO off.
The extra vertices give each face its own lighting direction. The draw
count and the number of submitted triangles stayed the same.

Two field control launches overlapped background compilation briefly,
one per AO setting. Keeping only pairs without observed compilation
changes the mean field walk differences from −0.009 to −0.020 ms with
AO off and from +0.013 to +0.010 ms with AO on. The table retains all
walk pairs.

Each walk has 120 settling frames per launch. The fixed cameras disable
distant caching and simulation. The ten town views have a single pair of
launches. Each camera contributes 96 timed frames per build per launch.
The five field views use two pairs with alternating launch order. An
earlier field pass overlapped a background build in the AO-off run
(+8.6% FPS). Both settings were repeated and the table uses the repeats.
The earlier AO-on result was +0.9%.

The 1280×720 control drew 100,000 idle zombies using ten draws and six
million triangles in every frame. There are no building walls in this
scene. Its variation gives context for small changes in the map tests.

## Timing detail

Times are milliseconds. Simulation, preparation and rendering are CPU
means. CPU work includes driver waits. Presentation includes the flush
and any end-of-block wait in the hidden viewer. No frame is swapped to
a display. CPU and asynchronous GPU times overlap. The camera and crowd
harnesses measure completed blocks separately from render submission.
GPU statistics use available timer samples. Frame 165 of the fourth
corrected AO-off field walk produced an impossible GPU interval of
1.84 × 10¹³ ms. Exclude only that interval from GPU statistics. The
CPU sample and the independent completed block time are included.

| Case | AO | Simulation | Preparation | Render | Presentation | CPU p95 | CPU p99 | GPU mean | GPU p95 | GPU p99 | GPU samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Wheat field walk | Off | 0.59 → 0.59 | 2.12 → 2.10 | 1.13 → 1.15 | 0.81 → 0.80 | 8.33 → 8.09 | 13.69 → 12.35 | 4.48 → 4.45 | 5.29 → 5.11 | 8.70 → 8.68 | 1400 → 1406 |
| Wheat field walk | On | 0.62 → 0.60 | 2.93 → 3.01 | 1.25 → 1.21 | 0.67 → 0.66 | 9.03 → 9.07 | 10.83 → 11.78 | 5.30 → 5.32 | 8.52 → 8.61 | 9.62 → 9.69 | 1536 → 1536 |
| Gödöllő walk | Off | 0.67 → 0.69 | 1.84 → 1.77 | 1.74 → 1.87 | 0.76 → 0.76 | 8.72 → 8.69 | 12.10 → 11.21 | 4.78 → 4.92 | 6.80 → 6.94 | 8.96 → 9.48 | 756 → 757 |
| Gödöllő walk | On | 0.61 → 0.61 | 4.45 → 4.56 | 1.70 → 1.63 | 1.23 → 1.23 | 15.03 → 14.46 | 18.50 → 17.58 | 7.79 → 7.87 | 9.91 → 10.00 | 12.76 → 12.09 | 757 → 762 |
| Wheat field cameras | Off | 0.00 → 0.00 | 0.00 → 0.00 | 0.19 → 0.19 | 0.00 → 0.00 | 0.39 → 0.44 | 0.65 → 0.68 | 4.15 → 4.17 | 4.59 → 4.62 | 4.97 → 5.17 | 960 → 960 |
| Wheat field cameras | On | 0.00 → 0.00 | 0.00 → 0.00 | 0.29 → 0.29 | 0.00 → 0.00 | 0.59 → 0.56 | 0.89 → 0.79 | 4.78 → 4.76 | 5.19 → 5.20 | 5.51 → 5.60 | 960 → 960 |
| Gödöllő cameras | Off | 0.00 → 0.00 | 0.00 → 0.00 | 1.09 → 1.05 | 0.00 → 0.00 | 1.98 → 1.93 | 2.65 → 2.36 | 7.02 → 7.12 | 11.80 → 11.76 | 12.01 → 12.00 | 960 → 960 |
| Gödöllő cameras | On | 0.00 → 0.00 | 0.00 → 0.00 | 1.14 → 1.15 | 0.00 → 0.00 | 2.09 → 2.10 | 2.90 → 2.96 | 9.33 → 9.38 | 12.50 → 12.51 | 12.76 → 12.88 | 960 → 960 |
| Open crowd | Default | 0.00 → 0.00 | 0.00 → 0.00 | 4.74 → 4.85 | 0.00 → 0.00 | 5.45 → 6.93 | 7.79 → 8.76 | 3.14 → 3.21 | 4.38 → 4.40 | 4.66 → 4.78 | 768 → 768 |

### Long frames during the walks

CPU work includes driver waits during preparation and submission.
The threshold below is one 60 Hz interval. No measured walk GPU
sample reached that threshold. The viewer runs with presentation to
the display disabled, so these counts cannot establish visible hitches.

| Route | AO | CPU ≥ 16.67 ms | Peak CPU (ms) |
| --- | ---: | ---: | ---: |
| Wheat field walk | Off | 2 → 6 | 23.96 → 19.64 |
| Wheat field walk | On | 0 → 0 | 12.94 → 14.32 |
| Gödöllő walk | Off | 1 → 1 | 20.04 → 27.60 |
| Gödöllő walk | On | 20 → 11 | 23.81 → 22.30 |

Five of the six long CPU frames in the corrected AO-off field walk
came from the first two launches, primarily in preparation. The two
extra pairs gave two such frames before the change and one after it.
They do not establish a repeatable increase. The highest peak in town
with AO off occurred on frame 317 in the first pair for both builds.

## Loading and geometry

| Map | Wall batches | Wall triangles | Batched vertices | Extra static buffers (MiB) | Build batches (ms) | Launch to walk (s) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Máriabesnyő | 37 | 5,443 | 3,852 → 10,966 | +0.56 | 0.11 → 0.35 | 3.34 → 3.32 |
| Gödöllő | 1,093 | 300,061 | 212,732 → 616,189 | +31.70 | 10.50 → 29.33 | 8.57 → 8.75 |

These are map totals, including offscreen geometry. Buffer changes
include both individual and batched vertices. Index buffer sizes were
unchanged. The extra data resides in GPU buffers for the loaded map.
The temporary corner lists are reused during loading and then released.
Batch time covers one construction of the merged walls. Startup is the
median per build across both AO settings, including asset loads.
There were eight field launches and four town launches per build.
Launch times include other sources of variation beyond wall preparation.

## Visual checks

The reference was the experimental correction to the shell of
`building_way_308435775_0_walls` and the surrounding buildings at
Máriabesnyő. With AO enabled at 3840×2160, the wheat photo, its
ground-fog variant and the near view all matched the earlier preview
byte for byte. Disabling wall batching gave the same images.
The near view kept the detailed facade. A pixel comparison also
showed small changes within several ground-floor windows and the
expected lighting change on buildings beyond the switch distance.

The sampled depths, camera routes, triangle counts and draw counts
matched. Within each build the walk colour checksums repeated except
at frame 123 of the AO-on field walk. That sample varied in both
builds during the untimed lead-in. Its depth was identical throughout.
The timed blocks refreshed the distant cache 32 times per launch. The
[geometry test](../../tests/test_building_appearance.cpp) checks
coplanar reuse, seams and the unchanged source. The
[renderer test](../../tests/test_building_renderer.cpp) checks the
light across a flat wall and compares the two draw paths.

The throughput tests cover this Linux viewer and GPU. The multiplayer
client shares the renderer and was built separately. Live multiplayer
frame pacing, peak memory and other devices were outside the test.

## How to reproduce

The initial experiment used isolated Linux Release builds with GCC 14.2, `-O3 -DNDEBUG`,
a Ryzen 5 7535HS in performance mode and an integrated Radeon 660M
running Mesa 24.2.8. The control used the renderer from `fc13ad44`.
Both builds used the same local game code, offline assets and original
headlight shaders. The only source differences between the builds
were in `model.hpp`, `building_appearance.cpp`, `building_batch.hpp/.cpp`
and `renderer_meshes.cpp`. Use matching headers for each build and
rebuild all consumers of the model. The two GLB fingerprints started
with `6305947a3bf9` (Máriabesnyő) and `b84d6b2f5796` (Gödöllő).

### Gameplay

Use the [fixed-step walk](../BENCHMARKS.md#first-person-gameplay-walk)
with a separate application directory per build and a fresh output
directory per run. Set `ao` to `baked-only` for Off or `full` for On.
The viewer uses the 1,000 m predictive distant cache and object shadows.
Warm each map and build once with 240 frames and AO on, leaving driver
caches intact. Run the command below four times in the field and twice
in town per build and AO setting. Alternate the build order each time.

```bash
mkdir -p "$out"
"$viewer" "$map" --shader-dir "$shaders" --hidden --fixed-step --frames 600 \
  --windowed --resolution 1920x1080 --cosmetic-detail cached \
  --ambient-occlusion "$ao" --sun-shadow-resolution 3072 \
  --time-of-day 12 --day-length 0 --no-audio --scrub-clumps --no-zombies \
  --spawn "$x" "$z" --benchmark-walk "$yaw" \
  --doodad-save "$out/doodads.json" --window-save "$out/windows.sav" \
  --frame-profile "$out/frames.csv" --screenshot "$out/last.ppm"
```

| Map | X (m) | Z (m) | Yaw (degrees) |
| --- | ---: | ---: | ---: |
| `output/mariabesnyo/mariabesnyo.glb` | -292 | 1507 | -85 |
| `output/godollo.glb` | -526.465 | 296.095 | -90 |

Each launch includes 120 settling frames and four blocks of 24 lead-in
and 96 timed frames. Use all four `WALK_BLOCK` times. Keep one-based
profiler frames 145–240, 265–360, 385–480 and 505–600. Check both
`WALK_SAMPLE` depths per block, route positions, travel, visibility and
cache counts. Record elapsed startup at the fixed-step log message.

### Fixed cameras and open field

Use the [daylight tree camera procedure](daylight-tree-detail-2026-12-28.md#fixed-views-and-stress-cases)
with Cached detail, 3072 sun shadows and adaptive terrain. Disable
distant caching for these views. Use two rounds of 48 timed frames
per camera with 18 and 10 warmup frames respectively. Read back outside the timed
interval. Use the same nine Gödöllő cameras, adding the
[palace camera](outdoor-light-2026-12-27.md#fixed-views-and-stress-cases)
last. For Máriabesnyő use the five positions below. Y is eye height
above the ground. All views face −85.25°.

| View | X (m) | Z (m) | Y (m) | Pitch (degrees) | Hour | Clouds |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Wheat photo | -292 | 1507 | 2.03 | -7.3 | 12 | 0 |
| Near | -292 | 1460 | 2.03 | -7.3 | 12 | 0 |
| Transition | -292 | 1471 | 2.03 | -7.3 | 12 | 0 |
| Elevated | -292 | 1507 | 36 | -14 | 12 | 0.75 |
| Evening | -292 | 1507 | 2.03 | -7.3 | 17.45 | 0 |

For loading diagnostics, count static array and element buffer bytes in
`glBufferData` during renderer construction. Read `sceneBufferSizes()`
outside frame timing. Build wall batches five times against the same
visibility index, timing construction only. Record the median and the
batch, vertex and index counts. Use the
[standard crowd harness](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
for two pairs of launches in opposite orders, each with six rounds of
64 frames at 1280×720.
