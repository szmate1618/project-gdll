# Daylight tree shading, 2026-12-27

With Cosmetic detail Off, the forest walk took **0.45–0.51 ms less per
frame** than `aa8e3000` on a Radeon 660M. The gain held in both launch
orders at each setting. With 3072 sun shadows and ambient occlusion (AO)
on, completed throughput rose from 98.2 to 102.9 FPS. These measurements
apply to clear daylight. Low, Cached and Full still use their original
tree lighting.

The [renderer](../../src/tree_renderer.cpp) builds an extra indexed colour
program at load time for textured tree masks with a fixed cutoff. It
specializes the [fragment shader](../../shaders/basic.frag) for clear air,
ground fog beginning at the eye and a limited set of lights. The local
flashlight, its shadow, canopy shade, colour grading and haze remain active.
Depth passes, shadow resolution and the objects casting shadows are unchanged.

A first version fell back whenever any vehicle lights were present.
On foot, the viewer kept the first parked car's lights active even
3.2 km from the forest camera. The final shader keeps one headlight
pair, including its short spill. Additional lights or incompatible
weather and fog select the existing programs for the frame. The
[viewer guide](../VIEWER.md) describes the conditions.

## Forest walk at 1920×1080

Each cell compares two launches of each build, alternating which ran first.
Each launch had 120 settling frames and four blocks of 24 warm-up and 96
timed frames. FPS is 1,000 divided by mean completed milliseconds per frame,
including the GPU drain. The paired changes compare each launch with its
adjacent control. Only the final implementation is included.

| Shadow size | AO | ms/frame | FPS | FPS change | Paired changes |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1024 | Off | 6.334 → 5.829 | 157.9 → 171.5 | +8.7% | +9.1%, +8.2% |
| 1024 | On | 8.961 → 8.508 | 111.6 → 117.5 | +5.3% | +5.4%, +5.3% |
| 3072 | Off | 7.555 → 7.070 | 132.4 → 141.4 | +6.9% | +6.9%, +6.9% |
| 3072 | On | 10.188 → 9.716 | 98.2 → 102.9 | +4.9% | +4.0%, +5.7% |

The GPU p99 fell at all four settings. At 3072 with AO on, CPU work
exceeded 16.67 ms on 21 of 768 measured frames before and 8 afterward.
No returned GPU sample crossed that threshold. The median time from
process launch to the fixed-step loop over eight launches was 8.56 s
before and 8.59 s afterward. The ranges overlapped (8.40–9.11 s and
8.43–9.81 s). Driver caches were left intact.

## Nine fixed cameras at 1920×1080

These tests isolate rendering. Each camera contributes 64 frames per
build and setting, in two rounds within one launch. Throughput rose by
4.0–5.6% across these views. The largest saving was the aerial forest,
1.30–1.64 ms per frame. The residential lane saved 0.06–0.20 ms. Small
swings around zero on views dominated by buildings are inconclusive.

| Shadow size | AO | ms/frame | FPS | FPS change | Round range (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1024 | Off | 5.672 → 5.398 | 176.3 → 185.3 | +5.1% | 5.63–5.72 → 5.35–5.44 |
| 1024 | On | 7.800 → 7.489 | 128.2 → 133.5 | +4.1% | 7.76–7.84 → 7.47–7.51 |
| 3072 | Off | 6.395 → 6.057 | 156.4 → 165.1 | +5.6% | 6.34–6.45 → 6.03–6.08 |
| 3072 | On | 8.540 → 8.213 | 117.1 → 121.8 | +4.0% | 8.54–8.54 → 8.19–8.24 |

Mean completed milliseconds per frame follow in the same order.

| Camera | 1024 AO off | 1024 AO on | 3072 AO off | 3072 AO on |
| --- | ---: | ---: | ---: | ---: |
| r22 | 4.82 → 4.82 | 7.41 → 7.37 | 5.52 → 5.46 | 8.01 → 8.04 |
| old100 | 5.76 → 5.44 | 8.42 → 8.13 | 7.24 → 6.94 | 9.87 → 9.64 |
| forest | 5.51 → 5.16 | 8.20 → 7.82 | 6.75 → 6.45 | 9.64 → 9.15 |
| clearing | 5.37 → 4.99 | 6.86 → 6.64 | 6.03 → 5.75 | 7.73 → 7.39 |
| aerial | 11.17 → 9.87 | 11.71 → 10.29 | 11.41 → 9.77 | 11.82 → 10.40 |
| facade | 3.85 → 3.88 | 5.60 → 5.52 | 4.20 → 4.18 | 5.93 → 5.79 |
| town | 4.64 → 4.58 | 7.07 → 6.92 | 5.09 → 5.01 | 7.51 → 7.40 |
| park4 | 5.05 → 5.01 | 7.41 → 7.38 | 5.74 → 5.59 | 8.19 → 8.15 |
| lane | 4.88 → 4.83 | 7.50 → 7.33 | 5.56 → 5.36 | 8.16 → 7.96 |

## Treeless control

The [open field](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submits 100,000 idle zombies, ten draws and six million camera triangles.
The shader under test has no work here. Each launch uses six rounds of
64 frames. The 1080p case pairs two launches per build in opposite orders.
The standard 720p case uses one launch per build. Both exercise rendering
and the idle update without pursuit AI. Animation advances at 60 Hz.

### 1920×1080

| Shadow size | AO | ms/frame | FPS | FPS change | Paired changes |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1024 | Off | 5.019 → 4.937 | 199.2 → 202.6 | +1.7% | -0.2%, +3.5% |
| 1024 | On | 5.227 → 5.158 | 191.3 → 193.9 | +1.3% | +0.5%, +2.1% |
| 3072 | Off | 5.027 → 4.983 | 198.9 → 200.7 | +0.9% | -2.6%, +4.5% |
| 3072 | On | 5.160 → 5.214 | 193.8 → 191.8 | -1.0% | -1.1%, -0.9% |

### Standard 1280×720

| Shadow size | AO | ms/frame | FPS | FPS change | Round range (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1024 | Off | 5.118 → 5.053 | 195.4 → 197.9 | +1.3% | 4.70–5.38 → 4.86–5.24 |
| 1024 | On | 5.028 → 5.033 | 198.9 → 198.7 | -0.1% | 4.78–5.26 → 4.92–5.25 |
| 3072 | Off | 4.753 → 4.785 | 210.4 → 209.0 | -0.7% | 4.65–4.80 → 4.69–4.87 |
| 3072 | On | 4.998 → 5.127 | 200.1 → 195.0 | -2.5% | 4.89–5.17 → 4.92–5.37 |

At 1080p with 3072 shadows and AO off the initial −2.6% became +4.5%
with launch order reversed. With AO on at 3072, both pairs ran slightly
slower, by 0.054 ms per frame on average. These runs show small mixed
effects in the treeless control. They do not establish the cause of the
1.0% loss in that setting. The 12 paired crowd captures matched exactly.

## Image and workload checks

Both builds used the same map, four prepared tree and shrub assets, forest
textures and camera paths. The walks covered 15.39 m during timed blocks,
with 32 distant-cache refreshes. The last view contained 4,097 of 181,384
tree instances in 25 draws. Positions, sun caster counts, terrain modes,
cache schedules, and all 64 paired pre-HUD depth hashes matched. The
fixed-camera geometry and draw counts matched, and the new colour program
was selected at all nine cameras at both shadow sizes with AO off and on.
It also ran on all 2,400 frames of the four instrumented forest replays.

Across 36 fixed-camera image pairs, 20 were byte-identical. The other
16 differed at 44 pixels combined, with at most five changed pixels in
one 1920×1080 frame. The final forest screenshots matched exactly
with AO on. With AO off, one channel of one pixel changed in each
final screenshot.

For the intermediate walk frames, a separate untimed replay saved the
eight pre-HUD reads at each of the four settings. Their hashes reproduced
the timed runs. The 32 paired images differed at 28 pixels combined,
with at most 2 changed pixels in a single frame. The maximum difference
in any of these comparisons was one 8-bit step per channel. This is
consistent with rounding when the driver folds shader constants.
The measurements cover the sampled views and GPU only.

The [canopy renderer test](../../tests/test_tree_canopy_renderer.cpp)
forces the general shader with a second flashlight aimed away from the
leaves. It checks full-frame depth equality and RGB agreement to one
8-bit step with the local flashlight off and on. It also checks a
headlight shining onto a tree from behind the camera, adding a second
vehicle, changing the detail setting, muzzle and explosion lights, night,
clouds, overcast, rain, fog profiles and unsupported materials.

## Timing detail

Times are in milliseconds. Simulation, preparation, rendering, presentation
and GPU times are means. CPU percentiles cover frame work, excluding
presentation. The CPU and GPU intervals overlap. The last two columns
show counts of samples above the 60 Hz budget and the number of GPU
timestamps returned. Unavailable asynchronous GPU results are omitted
from GPU statistics. All timed frames contribute to completed throughput.

### Forest walk

| Sun | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU / GPU >16.67 | GPU samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1024 | Off | Before | 0.90 | 2.54 | 1.94 | 0.93 | 10.92 / 14.04 | 6.00 | 8.66 / 11.25 | 0 / 0 | 756 |
| 1024 | Off | After | 0.92 | 2.10 | 1.96 | 0.84 | 9.90 / 13.07 | 5.58 | 8.39 / 10.50 | 0 / 0 | 759 |
| 1024 | On | Before | 0.90 | 5.08 | 1.95 | 0.98 | 13.97 / 17.30 | 8.62 | 11.50 / 13.91 | 9 / 0 | 768 |
| 1024 | On | After | 0.89 | 4.77 | 1.92 | 0.92 | 13.38 / 15.93 | 8.15 | 10.97 / 13.29 | 5 / 0 | 768 |
| 3072 | Off | Before | 0.93 | 3.41 | 2.09 | 1.10 | 13.92 / 18.02 | 7.21 | 9.99 / 12.09 | 13 / 0 | 754 |
| 3072 | Off | After | 0.96 | 2.98 | 2.08 | 1.03 | 12.24 / 16.40 | 6.73 | 9.54 / 11.85 | 6 / 0 | 754 |
| 3072 | On | Before | 0.92 | 6.03 | 2.05 | 1.13 | 15.57 / 17.59 | 9.81 | 12.62 / 15.13 | 21 / 0 | 768 |
| 3072 | On | After | 0.92 | 5.74 | 2.00 | 1.04 | 14.90 / 16.95 | 9.35 | 12.14 / 14.52 | 8 / 0 | 768 |

### Fixed cameras

| Sun | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU / GPU >16.67 | GPU samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1024 | Off | Before | 0.00 | 0.00 | 0.89 | 0.00 | 1.72 / 2.12 | 4.98 | 9.80 / 9.88 | 0 / 0 | 576 |
| 1024 | Off | After | 0.00 | 0.00 | 0.93 | 0.00 | 1.77 / 2.23 | 4.68 | 8.56 / 8.73 | 0 / 0 | 576 |
| 1024 | On | Before | 0.00 | 0.00 | 0.96 | 0.00 | 1.89 / 2.40 | 6.83 | 10.25 / 10.45 | 0 / 0 | 576 |
| 1024 | On | After | 0.00 | 0.00 | 1.04 | 0.00 | 2.00 / 2.58 | 6.58 | 9.01 / 10.34 | 0 / 0 | 576 |
| 3072 | Off | Before | 0.00 | 0.00 | 0.97 | 0.00 | 1.86 / 2.27 | 5.61 | 9.82 / 10.11 | 0 / 0 | 576 |
| 3072 | Off | After | 0.00 | 0.00 | 0.99 | 0.00 | 2.18 / 3.06 | 5.30 | 8.52 / 8.66 | 0 / 0 | 576 |
| 3072 | On | Before | 0.00 | 0.00 | 1.04 | 0.00 | 1.90 / 2.52 | 7.45 | 10.30 / 10.63 | 0 / 0 | 576 |
| 3072 | On | After | 0.00 | 0.00 | 0.99 | 0.00 | 1.96 / 2.47 | 7.24 | 9.04 / 10.89 | 0 / 0 | 576 |

### Open field at 1920×1080

| Sun | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU / GPU >16.67 | GPU samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1024 | Off | Before | 0.00 | 0.00 | 4.72 | 0.00 | 5.58 / 7.64 | 3.26 | 4.54 / 4.76 | 0 / 0 | 768 |
| 1024 | Off | After | 0.00 | 0.00 | 4.64 | 0.00 | 5.79 / 8.24 | 3.30 | 4.55 / 4.79 | 0 / 0 | 768 |
| 1024 | On | Before | 0.00 | 0.00 | 4.88 | 0.00 | 7.91 / 8.96 | 3.68 | 4.92 / 5.29 | 0 / 0 | 768 |
| 1024 | On | After | 0.00 | 0.00 | 4.79 | 0.00 | 6.20 / 8.58 | 3.53 | 4.90 / 5.12 | 0 / 0 | 768 |
| 3072 | Off | Before | 0.00 | 0.00 | 4.73 | 0.00 | 5.58 / 7.67 | 3.26 | 4.57 / 4.75 | 0 / 0 | 768 |
| 3072 | Off | After | 0.00 | 0.00 | 4.71 | 0.00 | 6.95 / 8.48 | 3.37 | 4.57 / 4.98 | 0 / 0 | 768 |
| 3072 | On | Before | 0.00 | 0.00 | 4.80 | 0.00 | 7.71 / 9.19 | 3.57 | 4.93 / 5.23 | 0 / 0 | 768 |
| 3072 | On | After | 0.00 | 0.00 | 4.84 | 0.00 | 7.06 / 8.53 | 3.59 | 4.90 / 5.11 | 0 / 0 | 768 |

### Open field at 1280×720

| Sun | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU / GPU >16.67 | GPU samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1024 | Off | Before | 0.00 | 0.00 | 4.81 | 0.00 | 5.45 / 5.84 | 3.15 | 4.29 / 4.46 | 0 / 0 | 384 |
| 1024 | Off | After | 0.00 | 0.00 | 4.74 | 0.00 | 5.39 / 5.71 | 3.10 | 4.32 / 4.58 | 0 / 0 | 384 |
| 1024 | On | Before | 0.00 | 0.00 | 4.67 | 0.00 | 5.50 / 7.56 | 3.23 | 4.46 / 4.77 | 0 / 0 | 384 |
| 1024 | On | After | 0.00 | 0.00 | 4.67 | 0.00 | 6.32 / 8.06 | 3.29 | 4.52 / 4.77 | 0 / 0 | 384 |
| 3072 | Off | Before | 0.00 | 0.00 | 4.49 | 0.00 | 5.32 / 7.62 | 3.16 | 4.43 / 4.72 | 0 / 0 | 384 |
| 3072 | Off | After | 0.00 | 0.00 | 4.49 | 0.00 | 5.26 / 7.63 | 3.12 | 4.32 / 5.87 | 0 / 0 | 384 |
| 3072 | On | Before | 0.00 | 0.00 | 4.63 | 0.00 | 6.94 / 8.38 | 3.38 | 4.58 / 4.86 | 0 / 0 | 384 |
| 3072 | On | After | 0.00 | 0.00 | 4.75 | 0.00 | 5.58 / 8.42 | 3.28 | 4.50 / 4.79 | 0 / 0 | 384 |

## Repeating the comparison

Use separate Release builds and shader directories for `aa8e3000` and
the revision containing this report. These runs used GCC 14.2,
`-O3 -DNDEBUG`, a Ryzen 5 7535HS on AC power in performance mode,
a Radeon 660M and Mesa 24.2.8 with OpenGL 4.6. Runs were serial.
Keep all prepared town data, vehicles, foliage, water and crops identical.

For each build, copy the viewer into a fresh application directory
and put [the graphics settings](foliage-detail-2026-12-27.md#gameplay-and-open-field)
in `userdata/settings.toml` beside it. Use `cosmetic_detail = "off"`,
`shadow_casters = "objects"`, 1,000 m distant scenery, prediction on,
no atlas, full meshes, a queue limit of zero and `ambient_occlusion`
set to `false` or `true`. Use each build's shader directory. From the
checkout, set `viewer`, `shaders`, `size` (1024 or 3072), and a unique
output directory `out` for each launch.

```bash
mkdir -p "$out"
"$viewer" output/godollo.glb --shader-dir "$shaders" \
  --cosmetic-detail off --sun-shadow-resolution "$size" \
  --hidden --fixed-step --frames 600 --windowed --resolution 1920x1080 \
  --time-of-day 12 --day-length 0 --no-audio --scrub-clumps --clouds \
  --spawn 2354.35 -1250.22 --benchmark-walk 180 --no-zombies \
  --doodad-save "$out/doodads.json" --window-save "$out/windows.sav" \
  --screenshot "$out/last.ppm" --frame-profile "$out/frames.csv"
```

Average the four `WALK_BLOCK` times. In the one-based frame CSV, include
frames 145–240, 265–360, 385–480 and 505–600. The [walk](../../src/gameplay_walk.hpp)
advances 1/60 s per frame. Verify `WALK_SAMPLE` hashes and `WALK_CACHE`
counts before comparing timings.

Follow the [fixed-camera procedure](outdoor-light-2026-12-27.md#fixed-views-and-stress-cases)
with Off, sun receiver culling enabled, nearest tree filtering, adaptive
terrain, no distant cache and no flashlight. Use the first seven cameras
listed there, then `park4` and `lane`. Keep the parked car loaded. For
`lane` use pitch −7° and cloud strength 0.75. Render at 1920×1080 with
18 and 10 warm-up frames followed by 32 timed frames in each round.
Read RGB at animation frame two after the first timed round.

Use a separate copy of [the crowd benchmark](../../tests/benchmark_zombie_crowd.cpp)
for each resolution. Set `width` and `height` accordingly, call
`renderer.setCosmeticDetail(viewer::CosmeticDetail::Off, scene)` and
`renderer.setAmbientOcclusion(ao)` after construction, and supply
`--shadow-resolution 1024` or `--shadow-resolution 3072`. Use the
matching shaders, with the distant cache and world shading cache off.
The walks, fixed views and standard field used pre-change Release
executables saved before editing. For the 1080p field and the additional
untimed pixel readbacks, both versions used the same rebuilt headers.
The control used the original `renderer.cpp` and `tree_renderer.cpp`
from `aa8e3000` in an isolated source directory, with the original GLSL.
The variant used the updated renderer. The readbacks are separate from
the measured launches.
