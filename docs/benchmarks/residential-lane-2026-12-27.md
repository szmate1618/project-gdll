# Residential lane and first furniture draw, 2026-12-27

On the Radeon 660M the residential walk with ambient occlusion (AO) on
fell from 15.84 to 10.92 ms per frame. Saving 4.92 ms is a 31% reduction in
frame time. Since FPS is the reciprocal of frame time, that means 45%
more frames per second. How much this helps elsewhere depends on the
number and size of overlapping buildings.

## Changes and independent probes

- [Wall depth](../../src/building_renderer.cpp) draws opaque, individually
  submitted facades within 20 m of the eye into the live depth buffer.
  The distance uses the nearest point of each bounding box. The GPU can
  reject hidden layers before running the expensive material and lighting
  shader. The colour draws retain source order. The [vertex shader](../../shaders/basic.vert)
  uses identical camera projection arithmetic in both passes. A small depth
  bias away from the viewer leaves ties to the original colour draws.
  Batched shells, masked and blended materials, night, interior occlusion,
  the atlas and experimental rendering paths keep their existing draws.
- [Interior loading](../../src/renderer_warmup.cpp) exercises the transition
  from an ordinary solid mesh to an instanced prop on the general program.
  Both applications reuse the existing 128×72 loading views for Off and the
  shared higher-detail program. A real item box supplies the mesh and
  instance buffer. No items are added to the world. The usual simulation
  still decides when to furnish and which items to place.

In an earlier coverage probe on this lane the buildings that passed the
depth test covered 1.07 screen areas in the first block and 1.82 in the second.
Depth tests alone allow the renderer to shade a distant house and then
cover it up with a nearer one a moment later in the same frame.

Separate instrumented trials with AO on isolated the depth change. The
second block took 10.20 ms of GPU building work in the control. Drawing
all the building geometry again for depth cost 0.45 ms plus 3.89 ms for colour, with
148 extra submissions per frame. Limiting depth to nearby facades cost
0.24 ms plus 3.88 ms with about four extra draws. The standalone depth
trial still showed a 43 ms driver wait at the first furnished interior.

The first furniture colour draw followed activation of 28 items at
profile frame 281. Delaying just the colour draw delayed the wait.
Warming only the instanced cube, only the ordinary mesh, or just setting
the material uniforms still left a 41–44 ms wait. The two draws in
sequence removed that wait in the loading probe. It usually surfaced in
a GL query availability check while the CPU was waiting on queued work.
The driver’s internal work was not visible. The application issued no shader compile
or link calls during the traced walk.

## Results at 1920×1080

All comparisons show the Release build of `97b17e13` followed by the new build.
Both use Cached cosmetic detail and 3072 sun shadows. FPS is computed
from mean completed frame time. Each pair compares separate processes
and the second pair reverses launch order.

| Scene | AO | ms/frame | FPS | Change | Paired FPS changes |
| --- | --- | ---: | ---: | ---: | ---: |
| Residential lane | Off | 13.226 → 8.335 | 75.6 → 120.0 | +58.7% | +59.0%, +58.4% |
| Residential lane | On | 15.840 → 10.920 | 63.1 → 91.6 | +45.1% | +46.9%, +43.2% |
| Twelve fixed views | Off | 9.760 → 9.463 | 102.5 → 105.7 | +3.1% | +2.2%, +4.0% |
| Twelve fixed views | On | 11.781 → 11.473 | 84.9 → 87.2 | +2.7% | +3.1%, +2.3% |
| Forest walk | Off | 8.695 → 8.694 | 115.0 → 115.0 | +0.0% | +1.1%, -1.0% |
| Forest walk | On | 11.235 → 11.226 | 89.0 → 89.1 | +0.1% | -0.4%, +0.6% |
| Street with 100 zombies | Off | 7.787 → 6.441 | 128.4 → 155.3 | +20.9% | +20.9%, +20.9% |
| Street with 100 zombies | On | 10.110 → 8.838 | 98.9 → 113.1 | +14.4% | +14.9%, +13.9% |
| 100k idle | Off | 4.991 → 5.024 | 200.3 → 199.0 | -0.6% | -0.2%, -1.1% |
| 100k idle | On | 5.150 → 5.244 | 194.2 → 190.7 | -1.8% | -2.2%, -1.4% |
| 100k moving | Off | 20.625 → 20.678 | 48.5 → 48.4 | -0.3% | -0.4%, -0.1% |
| 100k moving | On | 20.715 → 20.714 | 48.3 → 48.3 | +0.0% | -0.4%, +0.4% |

Across the full lane trace with AO on, building rendering alone saved
4.73 ms per frame. The forest route had no extra wall submissions and
its performance was effectively unchanged. The open field contains no
houses. Its idle runs were slightly slower and the moving case remained
CPU limited, with all CPU samples above 16.67 ms on both builds.

## Long frames

Each lane run measured four blocks of 96 frames after warm-up. The
slowest block improved from 15.12 to 8.78 ms with AO off and from 17.86
to 11.48 ms with it on. The two runs contributed 768 measured frames
for each build and AO setting. CPU work above 25 ms fell from 19 to
zero with AO off and 44 to zero with AO on. All 1,536 measured GPU
samples in the new build fit within 16.67 ms.

| AO | Launch | CPU work on frames 281 and 282 before, ms | After, ms |
| --- | ---: | ---: | ---: |
| Off | 1 | 21.43, 57.32 | 10.58, 10.88 |
| Off | 2 | 18.69, 57.97 | 10.82, 11.97 |
| On | 1 | 30.91, 5.41 | 20.63, 12.58 |
| On | 2 | 30.15, 50.83 | 17.53, 13.17 |

Timer collection can also block between profiled frames, so a single
frame number can miss a wait. The completed block clock includes these
gaps. CPU work includes waits inside the measured interval and overlaps
GPU work. Do not add CPU and GPU times. These hidden-window runs
exclude display swap and VSync.

A separate trace on each build and AO setting placed GPU timestamp
queries around the render passes. Wall time and main-thread CPU time
were recorded separately, along with slow GL calls. These probes are
diagnostic and excluded from the throughput table.

| GPU time on the lane, ms | AO off | AO on |
| --- | ---: | ---: |
| Buildings, whole route | 8.18 → 3.56 | 8.17 → 3.44 |
| Buildings, second block | 10.35 → 4.17 | 10.17 → 4.02 |
| Trees, second block | 1.15 → 1.15 | 1.10 → 1.10 |
| Ambient occlusion, second block | Disabled | 2.56 → 2.59 |

The control traces recorded a 42.6 ms wait with AO off and 44.5 ms
with it on at frame 282. Both waits disappeared. The first furnishing
step itself still took 4.4–4.7 ms. Frame 319 remained slow, taking
22.6 ms with AO off and 20.5 ms with AO on. In the latter trace, the
main thread executed for 6.4 ms, waited 3.5 ms in a timer query and
10.5 ms in a GL state query. The GPU measured 11.0 ms for that frame.
There was no distant scenery refresh or material page fill on that frame.
The wait appeared at a different call with AO off. These timings locate
the wait but do not identify a specific driver operation.

Time to the gameplay loop averaged 8.22 → 8.30 seconds with AO off and
8.35 → 8.45 seconds with it on, with warm driver caches. These averages
include the entire loading process. The first untimed frame of the new
build still took 97–104 ms of CPU work.

## Frame-time distribution

Values are milliseconds. The last column counts individual CPU and GPU
samples above the 60 FPS budget. Each fixed-view row covers 1,248 frames,
and each other row covers 768.

| Scene | AO | Build | CPU p95 / p99 | CPU max | GPU p95 / p99 | GPU max | CPU / GPU over 16.67 ms |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| Residential lane | Off | Control | 21.90 / 28.38 | 57.97 | 16.53 / 17.95 | 19.00 | 95 / 36 |
| Residential lane | Off | Trial | 13.64 / 16.64 | 23.22 | 10.94 / 11.96 | 12.95 | 7 / 0 |
| Residential lane | On | Control | 25.67 / 31.36 | 50.83 | 19.61 / 21.05 | 24.48 | 272 / 231 |
| Residential lane | On | Trial | 16.18 / 19.62 | 21.02 | 13.79 / 14.60 | 15.52 | 33 / 0 |
| Twelve fixed views | Off | Control | 2.35 / 2.90 | 3.74 | 13.83 / 14.18 | 14.87 | 0 / 0 |
| Twelve fixed views | Off | Trial | 2.48 / 3.22 | 4.33 | 13.75 / 14.06 | 16.70 | 0 / 1 |
| Twelve fixed views | On | Control | 2.29 / 2.88 | 4.72 | 14.26 / 14.71 | 16.80 | 0 / 1 |
| Twelve fixed views | On | Trial | 2.61 / 3.21 | 4.97 | 14.27 / 14.75 | 18.03 | 0 / 5 |
| Forest walk | Off | Control | 14.89 / 20.54 | 24.85 | 11.27 / 13.97 | 15.10 | 24 / 0 |
| Forest walk | Off | Trial | 15.49 / 19.74 | 26.94 | 11.28 / 14.17 | 15.32 | 26 / 0 |
| Forest walk | On | Control | 17.73 / 21.10 | 24.53 | 13.82 / 17.00 | 18.83 | 52 / 8 |
| Forest walk | On | Trial | 17.13 / 21.05 | 24.42 | 13.80 / 16.53 | 17.72 | 50 / 4 |
| Street with 100 zombies | Off | Control | 12.63 / 16.65 | 21.60 | 10.43 / 11.60 | 12.61 | 7 / 0 |
| Street with 100 zombies | Off | Trial | 10.21 / 13.89 | 21.90 | 9.02 / 9.96 | 10.90 | 2 / 0 |
| Street with 100 zombies | On | Control | 16.36 / 20.28 | 21.86 | 13.05 / 13.67 | 14.51 | 31 / 0 |
| Street with 100 zombies | On | Trial | 14.80 / 16.84 | 20.97 | 11.56 / 12.52 | 13.33 | 11 / 0 |
| 100k idle | Off | Control | 7.19 / 8.48 | 10.52 | 4.61 / 4.82 | 7.28 | 0 / 0 |
| 100k idle | Off | Trial | 6.82 / 8.48 | 9.85 | 4.59 / 4.82 | 5.81 | 0 / 0 |
| 100k idle | On | Control | 5.58 / 8.29 | 11.00 | 4.93 / 5.03 | 7.82 | 0 / 0 |
| 100k idle | On | Trial | 5.92 / 8.48 | 9.36 | 4.96 / 5.27 | 7.96 | 0 / 0 |
| 100k moving | Off | Control | 21.11 / 22.79 | 24.51 | 7.73 / 8.97 | 12.20 | 768 / 0 |
| 100k moving | Off | Trial | 21.20 / 22.01 | 25.74 | 7.76 / 8.83 | 14.99 | 768 / 0 |
| 100k moving | On | Control | 21.22 / 21.89 | 23.29 | 8.63 / 10.16 | 20.88 | 768 / 1 |
| 100k moving | On | Trial | 21.17 / 21.67 | 25.73 | 8.64 / 9.66 | 12.10 | 768 / 0 |

## Image and workload checks

Both launch orders matched RGB and floating-point depth in every timed
camera comparison, 48 pairs in all. A separate run covered all four
cosmetic detail levels at both AO settings, using 18 warm-up frames and
one untimed sample block per camera and level. All 96 additional RGB and
depth pairs matched. The test read back animation frame two after each
block. The open field rendered all 100,000 actors, ten draws and six
million triangles in every run. Its captures matched at each AO setting.

The new depth pass added three draws at the fixed residential camera,
two at Road 22 and the parked Corolla, and one in town. It added none
at the other eight cameras. Residential FPS rose by 16.8% with AO off
and 14.4% with it on in that single pose. Turning toward overlapping
houses made the benefit larger in the walk. The palace view measured
1.7% slower with AO off and 0.9% slower with it on.

The lane walk covered 15.39 m in each run, with matching camera
positions, terrain modes, scenery refreshes, sun shadow counts and
all eight pre-HUD colour and depth checks per launch. Mean town draws
rose from about 185 to 189 per frame. In the final post-HUD lane
screenshots the differences were confined to the coordinate panel
beside the minimap, up to 4 of 255 per colour channel. Its adaptive
backdrop uses [presentation time](../../src/gui/hud.cpp) and also
varied slightly between repeated runs of the same build.

Corresponding scene samples matched exactly in both other walks.
The forest walk covered 15.39 m. The 100 zombies limited the street
walk to 1.37 m, so it measured a nearby encounter. Mean town draws
there rose from 156.3 to 158.5. The final street screenshots with the
HUD included varied by at most 1 of 255 per colour channel, also seen
between runs of the same version.

## Repeating the measurements

The test system used GCC 14.2 Release (`-O3 -DNDEBUG`), OpenGL 4.6 and Mesa 24.2.8.
Keep the executable and shaders from each revision together, and
run the two builds serially on the same prepared map. See the
[fixed camera protocol](foliage-detail-2026-12-27.md#fixed-views)
for all twelve camera positions, weather, animation, warm-up and
readback settings. Time Cached alone for two rounds of 26 frames per
camera and launch. The fixed views have no distant cache. Each AO
setting uses two launches of each build.

Use the [gameplay commands and settings](foliage-detail-2026-12-27.md#gameplay-and-open-field)
with `--fixed-step --frames 600`, separate saved settings and a frame
profile. The residential command uses `--spawn -1219.86118 -6.965926
--benchmark-walk -81 --time-of-day 16.2 --day-length 0 --no-zombies`.
Use the one-based profile frame number. Skip frames 1–120 and the
first 24 of each 120-frame block thereafter. Average the four
`WALK_BLOCK` times for completed throughput. Measure time to the loop
separately from gameplay. Keep the 1 km predictive
scenery cache, object shadows and default driver queue.

For the [100,000-zombie case](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
use the same isolated AO switch as the previous comparison. Set the
scene target to 1920×1080 for the table. Use all ten models with six
rounds of 64 frames, with and without `--moving`.

For a separate check at the standard 1280×720 resolution, a single
idle pair took 4.906 → 5.093 ms with AO off and 4.930 → 5.065 ms with
AO on. These were slower by 0.19 and 0.14 ms. No building or furnishing
work runs in this field. Single pairs give limited evidence about the
source of such small differences.
