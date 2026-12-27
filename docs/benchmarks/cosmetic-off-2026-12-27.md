# Cosmetic Details Off, 2026-12-27

On the clear street walk, the specialized Off shaders reduced completed
frame time by **3.5%** both with ambient occlusion (AO) enabled and with
it disabled. Off looked identical in all 32 camera and AO combinations.
The [vertex](../../shaders/basic.vert) and [fragment](../../shaders/basic.frag)
shaders omit optional wall, ground and vehicle surface work. Base paint,
eave shading, glass, damage, lighting and water remain.

## During play

Both builds used Cosmetic Details Off. Arrows run from the earlier
runtime checks to the specialized shaders. The two street routes ran at
1920×1080. The open field is a separate 1280×720 rendering stress test.
FPS is the reciprocal of mean completed frame time. GPU percentiles in
milliseconds exclude missing samples.

| Scene | AO | Old ms | New ms | Change in time | FPS | GPU p95 | GPU p99 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Street walk | Off | 6.648 | 6.418 | -3.5% | 150.4 → 155.8 | 9.40 → 9.19 | 10.37 → 10.08 |
| Street walk | On | 8.948 | 8.635 | -3.5% | 111.8 → 115.8 | 12.13 → 11.82 | 12.79 → 12.42 |
| 100 active zombies | Off | 6.532 | 6.381 | -2.3% | 153.1 → 156.7 | 9.41 → 9.20 | 14.18 → 14.83 |
| 100 active zombies | On | 8.628 | 8.471 | -1.8% | 115.9 → 118.1 | 11.85 → 11.57 | 12.68 → 13.28 |
| Open field, 100,000 visible | Off | 6.150 | 6.146 | -0.1% | 162.6 → 162.7 | 5.73 → 5.66 | 6.02 → 6.14 |
| Open field, 100,000 visible | On | 6.251 | 6.034 | -3.5% | 160.0 → 165.7 | 5.99 → 5.93 | 6.34 → 6.84 |

All paired walks were faster on average. Crowded GPU p99 rose by
0.65 ms with AO off and 0.60 ms with AO on. A few spikes near frames
156 and 268 occurred in both builds. The results support an improvement
in average frame time, with no clear improvement in crowd stutter.
In the open field the two pairs disagreed on which build was faster at
each AO setting. The apparent gain with AO on is inconclusive.

## When shaders compile

A separate instrumented viewer repeated the 600-frame crowded walk
at each AO setting. Linker wrappers logged calls to `glCompileShader`
and `glLinkProgram` by [frame number](../../src/frame_profile.cpp).
With AO off, 59 programs linked before rendering the first gameplay
frame. With AO on, 61 linked. Another four linked on the first frame in
both runs. The AO-on call stacks identified the distant scenery cache,
flashlight dust and two HUD backdrop programs. Frames 2–600 had **zero
explicit shader compiles or links**. The spikes at 156 and 268 persisted.
This trace cannot rule out work deferred internally by the driver.

The first viewer frame still incurs substantial startup work. Across the
ordinary timed launches with both AO settings, CPU work on frame one of
the clear walk fell from 1,267–1,307 ms to 73–103 ms. With active zombies
it fell from 2,285–2,364 ms to 793–831 ms. These are first-frame costs
after setup. They exclude loading and cannot establish a change in total
time to enter the game.

## First use

These are historical measurements of the initial Off implementation.
The [subsequent streetlight comparison](streetlights-2026-12-27.md)
measures the effect of preparing the lamp programs during scene loading.

The [scene setup](../../src/graphics_settings.cpp) in the viewer and the
multiplayer client draws the starting view at 128×72 with Off and Low.
Low uses the detailed program set without building the nearby ground field.
These draws use real geometry, textures and vehicle instances. The
simulation stays paused and the draws stay hidden. They run once per
scene load.

The first-use test placed a Corolla under a streetlight in Gödöllő and
started in daylight with Full detail. A small local harness counted OpenGL
compile and link calls and waited for the GPU at each measurement boundary.
It used a separate empty Mesa shader cache, then launched again with that
cache. AO and distant scenery were disabled for this test. Each step ran
25 frames. These are single observations of the **first** frame in each
step, including driver work, at 1920×1080.

| Event | Empty cache, ms | Reused cache, ms | New program links |
| --- | ---: | ---: | ---: |
| First Full → Off frame with only precompiled programs | 334.5 | 320.0 | 0 |
| First Full → Off frame with the loading draws | 7.2 | 9.7 | 0 |
| Low → Off after using Off once | 9.7 | 7.1 | 0 |
| First selection of Cached, settings call only | 248.7 | 40.7 | 4 |
| First frame after selecting Cached | 44.6 | 25.0 | 0 |
| Cached → Off frame | 9.5 | 7.1 | 0 |
| First night frame near a working streetlight, Off | 341.0 | 183.6 | 2 |
| First night switch to Full under the same lamp | 416.7 | 166.9 | 1 |
| Return to Off under the lamp | 7.4 | 4.9 | 0 |

The initial Full → Off settings call itself took under 0.1 ms in both
launches. Compiling and linking the shaders during setup still left
expensive first draws. A trial using a single triangle also left that
cost. With the actual starting view, the two loading draws and the car
upload together took 0.86–0.88 s. That total includes work previously
done on the first frame. The first regular Full frame still took 68–70 ms.

The warm-up covers what the starting camera sees. A separate trial
warming a different street left a 223 ms first Off frame at the car.
Neither unseen geometry nor a different driver is guaranteed the same
improvement. The [world shading cache](../../src/world_shading.cpp)
still creates programs when enabled. The [streetlight renderer](../../src/streetlight_renderer.cpp)
loads at dusk and creates the shader for streetlit vehicles on first
use of each material set. These events can still cause a visible pause.
The times above include all work at each step. The OpenGL call counts
alone cannot tell how much of a pause was spent compiling shaders.

## Fixed cameras

Each row averages the camera means in that group. The last column gives
the change in mean GPU time in milliseconds. Close walls and parked cars
benefited most with AO disabled. The four outdoor controls averaged
0.085 ms slower with AO enabled. The improvement across all 16 views
held in each paired round with both AO settings.

| Views | AO | Old ms | New ms | Change in time | GPU change, ms |
| --- | --- | ---: | ---: | ---: | ---: |
| roads | Off | 7.200 | 6.948 | -3.5% | -0.112 |
| close walls | Off | 7.853 | 7.186 | -8.5% | -0.429 |
| cars | Off | 8.196 | 7.637 | -6.8% | -0.301 |
| town | Off | 6.027 | 5.947 | -1.3% | -0.106 |
| outdoors | Off | 9.602 | 9.414 | -2.0% | -0.056 |
| all | Off | 8.025 | 7.656 | -4.6% | -0.204 |
| roads | On | 9.523 | 9.208 | -3.3% | -0.250 |
| close walls | On | 10.466 | 10.147 | -3.1% | -0.246 |
| cars | On | 10.820 | 10.593 | -2.1% | -0.313 |
| town | On | 7.990 | 7.884 | -1.3% | -0.060 |
| outdoors | On | 11.338 | 11.423 | +0.8% | +0.091 |
| all | On | 10.286 | 10.118 | -1.6% | -0.156 |

## Frame timing detail

Each route had four pairs of launches with AO off and two with
AO on. The field had two pairs for each AO setting. Each launch provided
384 timed frames. The table shows mean stage times in milliseconds, the
99th percentile of total CPU work, the number of GPU samples over
16.67 ms and the range of paired changes in completed time. Presentation
includes profiling and the hidden viewer flush. CPU preparation can
include waits for the GPU. These intervals overlap.

| Scene | AO | Simulation | Preparation | CPU render | Presentation | GPU | CPU p99 | GPU over 16.67 ms | Paired change, ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Clear | Off | 0.61 → 0.66 | 3.14 → 2.77 | 1.87 → 1.99 | 1.00 → 0.98 | 6.30 → 6.06 | 15.22 → 13.68 | 0 → 0 | -0.30 to -0.14 |
| Clear | On | 0.65 → 0.62 | 5.07 → 4.94 | 2.17 → 2.06 | 0.99 → 0.96 | 8.62 → 8.26 | 18.03 → 15.53 | 0 → 0 | -0.32 to -0.31 |
| Crowded | Off | 1.93 → 1.95 | 1.34 → 1.24 | 2.35 → 2.28 | 0.91 → 0.88 | 6.11 → 5.97 | 29.93 → 29.53 | 13 → 14 | -0.30 to -0.06 |
| Crowded | On | 1.93 → 1.90 | 3.31 → 3.28 | 2.42 → 2.37 | 0.92 → 0.91 | 8.27 → 8.10 | 32.97 → 32.98 | 5 → 5 | -0.22 to -0.09 |
| Open field | Off | 0.00 → 0.00 | 0.00 → 0.00 | 5.76 → 5.79 | 0.00 → 0.00 | 3.92 → 3.89 | 11.69 → 11.91 | 0 → 0 | -0.16 to +0.15 |
| Open field | On | 0.00 → 0.00 | 0.00 → 0.00 | 5.81 → 5.58 | 0.00 → 0.00 | 4.03 → 4.06 | 11.64 → 11.14 | 0 → 0 | -0.48 to +0.04 |

On the clear walk with AO off, 1,519 of 1,536 old and 1,507 of 1,536
new GPU timings were available. All other routes and the open field
provided every GPU sample. Both crowded walks recorded spikes over the
60 FPS budget, including 13 → 14 of 1,536 samples with AO off and
5 → 5 of 768 with AO on. A GPU sample over budget need not correspond
to a dropped display frame.

## Correctness

The saved images matched byte for byte across both builds and repeats
for each fixed camera with each AO setting. The draw counts and camera
positions matched, with no wall or ground cache pages active. Each
gameplay route reproduced all eight pairs of sample hashes, block
positions, travel distances and actor counts. The open field images also
matched. The renderer reported no OpenGL errors. A local single-player
client ran with Off and AO enabled on the same street. Screenshots from
the client, viewer, fixed cameras and field were inspected visually.

The focused OpenGL tests cover the absence of the optional shader inputs,
live switching, car paint and glass, shadows, rain, lamps, water and
buildings. Run them with an accessible GPU after rebuilding the targets.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4 --target godollo_viewer godollo_client \
    test_vehicle_lod_renderer test_terrain_grass_renderer test_shadow_renderer \
    test_rain_renderer test_streetlight_renderer test_vehicle_renderer \
    test_building_renderer test_floorplan_renderer
ctest --test-dir build --output-on-failure \
    -R '^viewer_(vehicle_lod|terrain_grass|shadow|rain|streetlight|vehicle|building|floorplan)_renderer$'
```

## How to repeat the comparison

Use two matching Release builds and their own shaders. Both start from
the same worktree based on `134e6988`, including the then-uncommitted
cosmetic slider, ground and vehicle changes. The control uses the old
runtime Off checks. The trial uses [separate material programs](../../src/material_programs.cpp)
and the two loading draws. The map, lighting, paint choices, other graphics
settings and simulation step are identical. These results measure the
change to Off. Comparisons among quality levels are in the [earlier
surface study](road-edges-2026-12-27.md).

The measurements used a Ryzen 5 7535HS, integrated Radeon 660M, Mesa 24.2.8,
GCC 14.2 with `-O3 -DNDEBUG`, AC power and the performance profile. Both
builds used 3072² shadows. For each workload the launch order was old/new
with AO off, new/old with AO on, then the reverse. The extra AO-off
walks ran new/old and old/new.

For the walks, follow [the route commands](road-edges-2026-12-27.md#repeat-the-routes)
with `cosmetic_detail = "off"` in the isolated settings file and pass
`--cosmetic-detail off` to both builds. Set `ambient_occlusion` to
`false` and `true` in turn. Use a separate output directory per launch.
The hidden 1920×1080 viewer runs 600 frames with a fixed 1/60 s simulation
step, frozen daylight, audio off and 1,000 m distant scenery. After 120
settling frames each of four blocks warms up for 24 frames and times the
next 96. Average the completed milliseconds per frame from `WALK_BLOCK`
before calculating FPS. The clear walk travels 15.39 m during those
blocks. The 100 active zombies block the player after 1.37 m.

The fixed-view and [open crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
checks use local variants of the renderer harnesses. Select
`renderer.setCosmeticDetail(viewer::CosmeticDetail::Off, model)` and
`renderer.setAmbientOcclusion(ao)` before timing. The 1280×720 open field
renders all 100,000 idle zombies in ten draws with six million triangles.
Each launch measures six rounds of 64 frames. The case measures rendering
and idle updates without active pursuit.

The 16 fixed 1920×1080 cameras cover three roads, three nearby walls,
four parked Toyota Corolla views, two other town views, forest interior,
the 100 m old-forest boundary, a clearing and an aerial view. Each launch
measures two rounds of 32 frames per camera with full-resolution terrain.
These camera tests exclude the HUD and gameplay simulation.

To reproduce the first-use test, put the camera 1.55 m above the road at
X 727.7, Z −1303.2, yaw −108° and pitch −9°. Place a 1999 Corolla at
offset (−1.6, −4.4) m in X/Z, rotated 199° around Y. Use 15:00 for the
daylight sequence and midnight for the lamp sequence. Settle each mode
for 25 draws before switching again. In the diagnostic only, use
`glFinish` before and after the settings change and each draw to isolate
the first frame. Run once with an empty `MESA_SHADER_CACHE_DIR` and once
with that same directory. To measure precompilation alone, apply the
startup settings without the two hidden draws.

All completed timings exclude loading, display swap and the switch test.
GPU percentiles use available asynchronous render samples. They measure
GPU work and can overlap submission by the CPU.
