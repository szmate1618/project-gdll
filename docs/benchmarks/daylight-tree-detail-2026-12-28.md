# Clear daylight trees with Cached and Full detail, 2026-12-28

The new tree shaders saved **0.67 ms to 0.76 ms per frame** on
the Gödöllő forest walk with a Radeon 660M. Throughput rose by 7.3% to
11.8% across the eight 1080p settings. Both launch orders improved at
every setting. The gains were largest where overlapping tree cards
filled much of the screen.

The [tree renderer](../../src/tree_renderer.cpp) builds separate Cached
and Full programs for clear daylight at scene load. Each gives the compiler
a constant detail level in the [same fragment shader](../../shaders/basic.frag).
Cached still uses a constant offset for the sunlit part of a crown.
Full varies that offset by world position. Both keep the coarse texture read,
fine branch contrast, warm highlights and cool shade. Alpha tests, geometry,
depth passes, shadow casters and draw order are unchanged.

The [existing Off program and lighting restrictions](daylight-trees-2026-12-27.md)
still apply. Low uses the general program. An unsupported tree mask, weather
change or additional light can also select the general program for a frame.
The viewer and multiplayer client use the same renderer.

## Forest walk at 1920×1080

Both builds start at `d21372c6`. The second includes only this tree
shader change. Arrows run from the control to the optimized version.
Each row combines two pairs of launches, reversing the build order on the
repeat. Each build contributes 768 timed frames per setting. The Sun
column gives the shadow map width in pixels. AO off uses Baked Only
and AO on uses Full ambient occlusion.
Completed time includes the GPU wait at the end of each timed block.
FPS is 1,000 divided by mean completed milliseconds per frame.

| Detail | Sun | AO | ms/frame | FPS | Change | Paired changes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Cached | 1024 | Off | 6.779 → 6.066 | 147.5 → 164.9 | +11.8% | +12.4%, +11.1% |
| Cached | 1024 | On | 8.754 → 8.085 | 114.2 → 123.7 | +8.3% | +9.0%, +7.6% |
| Cached | 3072 | Off | 8.106 → 7.371 | 123.4 → 135.7 | +10.0% | +8.6%, +11.3% |
| Cached | 3072 | On | 10.101 → 9.357 | 99.0 → 106.9 | +7.9% | +8.8%, +7.1% |
| Full | 1024 | Off | 6.917 → 6.197 | 144.6 → 161.4 | +11.6% | +10.5%, +12.7% |
| Full | 1024 | On | 9.002 → 8.247 | 111.1 → 121.3 | +9.2% | +8.5%, +9.8% |
| Full | 3072 | Off | 8.363 → 7.632 | 119.6 → 131.0 | +9.6% | +8.9%, +10.3% |
| Full | 3072 | On | 10.257 → 9.555 | 97.5 → 104.7 | +7.3% | +8.3%, +6.4% |

The median time from launch to the fixed-step loop was 8.73 s before
and 9.07 s after. This includes all map and asset loading. The driver
caches were warm, and the measurements do not isolate shader linking.
A one-second process check detected a background compiler during 9 of
32 launches. Simultaneous CPU activity can affect this integrated GPU.
Treat small differences and individual peaks cautiously.

A separate repeat of Full with 3072 shadows after compilation finished
gave 117.6 → 132.1 FPS (+12.3%) with AO off and 96.5 → 104.0 FPS (+7.8%)
with AO on. The monitor saw no compiler activity during these four
launches. They are excluded from the balanced comparison above.

### Frame timings

In 6,144 timed frames per build, the number with more than 16.67 ms
of CPU work fell from 270 to 166. GPU samples above that threshold
fell from 4 of 6,061 to 1 of 6,067. The benchmark does not measure
displayed stutters.

All times are in milliseconds. Simulation, preparation and rendering are
CPU means. CPU work includes driver waits, excluding presentation. The
hidden viewer flushes without swapping. Its presentation column includes
the explicit wait at each block end. CPU and asynchronous GPU times
overlap. The GPU timer skips a sample when its queue is full.

| Detail | Sun | AO | Simulation | Preparation | Render | Presentation | CPU p95 | CPU p99 | GPU mean | GPU p95 | GPU p99 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Cached | 1024 | Off | 0.93 → 1.00 | 2.74 → 2.05 | 2.11 → 2.17 | 0.98 → 0.83 | 12.79 → 11.14 | 17.36 → 15.19 | 6.57 → 5.82 | 9.91 → 8.58 | 12.44 → 9.89 |
| Cached | 1024 | On | 0.91 → 0.94 | 4.35 → 3.79 | 2.15 → 2.17 | 1.30 → 1.17 | 16.27 → 14.57 | 23.38 → 19.29 | 8.53 → 7.84 | 11.69 → 10.60 | 14.39 → 11.83 |
| Cached | 3072 | Off | 0.96 → 0.97 | 3.66 → 3.03 | 2.26 → 2.26 | 1.20 → 1.09 | 14.01 → 13.34 | 19.28 → 18.00 | 7.91 → 7.15 | 11.26 → 10.24 | 13.37 → 11.30 |
| Cached | 3072 | On | 0.98 → 0.93 | 5.21 → 4.82 | 2.38 → 2.21 | 1.49 → 1.38 | 18.73 → 16.99 | 24.64 → 22.53 | 9.87 → 9.08 | 13.11 → 11.72 | 14.02 → 13.20 |
| Full | 1024 | Off | 0.99 → 0.93 | 2.72 → 2.30 | 2.21 → 2.07 | 0.97 → 0.88 | 12.98 → 11.41 | 16.64 → 15.09 | 6.68 → 5.96 | 9.89 → 8.96 | 13.02 → 10.16 |
| Full | 1024 | On | 1.00 → 1.11 | 4.28 → 3.35 | 2.40 → 2.57 | 1.29 → 1.18 | 16.52 → 14.94 | 22.21 → 20.57 | 8.73 → 8.00 | 12.00 → 10.80 | 13.24 → 12.01 |
| Full | 3072 | Off | 1.16 → 1.19 | 3.24 → 2.61 | 2.69 → 2.70 | 1.23 → 1.09 | 14.67 → 13.57 | 19.93 → 18.47 | 8.09 → 7.41 | 11.45 → 10.65 | 12.78 → 11.65 |
| Full | 3072 | On | 1.14 → 1.16 | 4.72 → 4.08 | 2.89 → 2.89 | 1.47 → 1.40 | 18.23 → 17.45 | 23.32 → 22.89 | 10.04 → 9.35 | 13.50 → 12.55 | 14.22 → 13.44 |

| Detail | Sun | AO | CPU >16.67 ms | GPU >16.67 ms | GPU samples of 768 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cached | 1024 | Off | 10 → 3 | 0 → 0 | 752 → 759 |
| Cached | 1024 | On | 34 → 13 | 0 → 0 | 754 → 759 |
| Cached | 3072 | Off | 20 → 15 | 0 → 0 | 759 → 757 |
| Cached | 3072 | On | 77 → 40 | 2 → 1 | 756 → 757 |
| Full | 1024 | Off | 7 → 2 | 0 → 0 | 760 → 756 |
| Full | 1024 | On | 34 → 26 | 1 → 0 | 760 → 760 |
| Full | 3072 | Off | 22 → 16 | 0 → 0 | 761 → 763 |
| Full | 3072 | On | 66 → 51 | 1 → 0 | 759 → 756 |

## Nine fixed cameras at 1920×1080

One launch per build and setting includes two rounds per camera. These are
rendering measurements with the distant cache disabled. The renderer used
the new program for each measured camera. Looking down on the forest
saved 2.06–2.60 ms per frame. The residential lane saved up to 0.39 ms.
In one setting it was 0.01 ms slower. The two park views showed small
changes in both directions.

| Detail | Sun | AO | ms/frame | FPS | Change | GPU mean | GPU p99 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Cached | 1024 | Off | 8.015 → 7.539 | 124.8 → 132.6 | +6.3% | 7.08 → 6.59 | 14.21 → 12.00 |
| Cached | 1024 | On | 10.344 → 9.822 | 96.7 → 101.8 | +5.3% | 9.31 → 8.79 | 15.21 → 12.91 |
| Cached | 3072 | Off | 8.679 → 8.144 | 115.2 → 122.8 | +6.6% | 7.63 → 7.17 | 14.26 → 12.15 |
| Cached | 3072 | On | 11.031 → 10.522 | 90.7 → 95.0 | +4.8% | 9.96 → 9.44 | 15.13 → 13.48 |
| Full | 1024 | Off | 8.502 → 7.982 | 117.6 → 125.3 | +6.5% | 7.49 → 7.00 | 16.69 → 14.48 |
| Full | 1024 | On | 10.861 → 10.489 | 92.1 → 95.3 | +3.5% | 9.75 → 9.26 | 17.81 → 15.40 |
| Full | 3072 | Off | 9.417 → 8.757 | 106.2 → 114.2 | +7.5% | 8.12 → 7.60 | 17.05 → 14.44 |
| Full | 3072 | On | 11.484 → 11.028 | 87.1 → 90.7 | +4.1% | 10.35 → 9.91 | 17.82 → 15.55 |

Each range spans all eight settings. Negative savings mean slower frames.

| View | FPS change | ms saved |
| --- | ---: | ---: |
| r22 | -1.1% to 1.4% | -0.08 to 0.16 |
| old100 | 2.4% to 8.3% | 0.27 to 0.71 |
| forest | 5.2% to 12.9% | 0.45 to 0.91 |
| clearing | 1.3% to 8.1% | 0.12 to 0.65 |
| aerial | 12.5% to 17.2% | 2.06 to 2.60 |
| facade | 0.3% to 5.6% | 0.02 to 0.32 |
| town | 1.3% to 3.9% | 0.09 to 0.28 |
| park4 | -0.8% to 2.0% | -0.06 to 0.16 |
| lane | -0.1% to 5.1% | -0.01 to 0.39 |

## Treeless control

The [open field](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submits 100,000 idle zombies in ten draws with six million triangles per frame.
It never uses a tree shader. Each row combines two pairs of launches in
opposite orders, each with six rounds of 64 frames. The standard test
runs at 1280×720. The additional tests use the forest walk resolution.

| Pixels | Detail | Sun | AO | ms/frame | FPS | Change | Paired changes | GPU mean | GPU p99 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1280×720 | Cached | 3072 | Off | 5.381 → 5.280 | 185.8 → 189.4 | +1.9% | -4.7%, +9.0% | 3.05 → 3.17 | 5.01 → 4.88 |
| 1920×1080 | Cached | 1024 | Off | 5.175 → 5.238 | 193.2 → 190.9 | -1.2% | +3.0%, -5.2% | 3.29 → 3.36 | 4.88 → 5.03 |
| 1920×1080 | Cached | 1024 | On | 5.423 → 5.268 | 184.4 → 189.8 | +2.9% | +3.7%, +2.2% | 3.75 → 3.65 | 5.48 → 5.37 |
| 1920×1080 | Cached | 3072 | Off | 5.192 → 5.204 | 192.6 → 192.2 | -0.2% | +1.0%, -1.5% | 3.37 → 3.34 | 5.06 → 4.90 |
| 1920×1080 | Cached | 3072 | On | 5.573 → 5.345 | 179.4 → 187.1 | +4.3% | +10.1%, -1.5% | 3.72 → 3.68 | 5.51 → 5.34 |
| 1920×1080 | Full | 1024 | Off | 5.315 → 5.417 | 188.2 → 184.6 | -1.9% | -2.4%, -1.3% | 3.34 → 3.41 | 5.10 → 5.61 |
| 1920×1080 | Full | 1024 | On | 5.357 → 5.502 | 186.7 → 181.8 | -2.6% | -9.1%, +4.6% | 3.70 → 3.68 | 5.52 → 5.60 |
| 1920×1080 | Full | 3072 | Off | 5.647 → 5.326 | 177.1 → 187.8 | +6.0% | +12.3%, -0.4% | 3.41 → 3.35 | 5.54 → 5.11 |
| 1920×1080 | Full | 3072 | On | 5.451 → 5.823 | 183.5 → 171.7 | -6.4% | -11.8%, -0.1% | 3.70 → 3.83 | 5.35 → 5.97 |

Across all eight 1080p field settings, the mean completed frame took
5.391 → 5.390 ms. Mean GPU time was 3.537 → 3.539 ms. Individual
pairs varied widely. For example, Full at 3072 with AO on fell 11.8%
in the first pair and 0.1% in the repeat. With AO off, a 12.3% gain
became a 0.4% loss. These results show no clear overall change in
the treeless case.

## CPU and GPU timings for the fixed cameras and field

Times are in milliseconds. The fixed cameras only render. The 1080p
field averaged 0.003 ms of CPU animation work and 0.002 ms of instance
preparation in both versions. Neither harness presents frames.
Completed times above include draining GPU work at the end of each
block.

| Case | Detail | Sun | AO | CPU render | CPU p95 | CPU p99 | GPU p95 | GPU samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Cameras | Cached | 1024 | Off | 1.08 → 1.10 | 1.98 → 2.03 | 2.50 → 2.74 | 13.88 → 11.67 | 576 → 576 |
| Cameras | Cached | 1024 | On | 1.11 → 1.08 | 2.15 → 2.02 | 2.98 → 2.69 | 14.81 → 12.56 | 576 → 576 |
| Cameras | Cached | 3072 | Off | 1.18 → 1.20 | 2.26 → 2.28 | 2.97 → 3.07 | 14.00 → 11.85 | 576 → 576 |
| Cameras | Cached | 3072 | On | 1.22 → 1.35 | 2.72 → 2.49 | 3.44 → 2.96 | 14.79 → 12.54 | 576 → 576 |
| Cameras | Full | 1024 | Off | 1.11 → 1.13 | 2.09 → 2.00 | 2.72 → 2.58 | 16.38 → 14.24 | 576 → 576 |
| Cameras | Full | 1024 | On | 1.17 → 1.19 | 2.37 → 2.16 | 3.09 → 2.86 | 17.31 → 15.07 | 576 → 576 |
| Cameras | Full | 3072 | Off | 1.24 → 1.40 | 2.40 → 2.55 | 3.37 → 3.05 | 16.58 → 14.13 | 576 → 576 |
| Cameras | Full | 3072 | On | 1.15 → 1.17 | 2.12 → 2.41 | 2.84 → 3.32 | 17.28 → 15.16 | 576 → 576 |
| Field 720p | Cached | 3072 | Off | 5.08 → 4.98 | 7.31 → 7.54 | 9.69 → 9.28 | 4.36 → 4.35 | 768 → 768 |
| Field 1080p | Cached | 1024 | Off | 4.87 → 4.93 | 6.05 → 8.12 | 8.20 → 9.97 | 4.65 → 4.66 | 768 → 768 |
| Field 1080p | Cached | 1024 | On | 5.10 → 4.95 | 6.48 → 5.79 | 9.89 → 7.86 | 5.21 → 5.12 | 768 → 768 |
| Field 1080p | Cached | 3072 | Off | 4.89 → 4.91 | 8.10 → 6.81 | 9.58 → 8.71 | 4.65 → 4.65 | 768 → 768 |
| Field 1080p | Cached | 3072 | On | 5.24 → 5.05 | 7.68 → 6.03 | 10.79 → 7.21 | 5.22 → 5.14 | 768 → 768 |
| Field 1080p | Full | 1024 | Off | 5.02 → 5.10 | 6.95 → 8.27 | 9.64 → 10.37 | 4.67 → 4.76 | 768 → 768 |
| Field 1080p | Full | 1024 | On | 5.04 → 5.19 | 6.34 → 6.31 | 9.34 → 9.69 | 5.14 → 5.18 | 768 → 768 |
| Field 1080p | Full | 3072 | Off | 5.32 → 5.03 | 8.77 → 7.91 | 11.57 → 10.17 | 4.75 → 4.66 | 768 → 768 |
| Field 1080p | Full | 3072 | On | 5.12 → 5.47 | 6.30 → 9.42 | 9.28 → 11.73 | 5.20 → 5.39 | 768 → 768 |

## Visual and workload checks

| Capture | Pairs | Identical | Changed pixels | Most in one image | Max channel difference (0–255) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Walk before HUD | 64 | 4 | 164 | 5 | 1 |
| Walk with HUD | 8 | 0 | 16 | 2 | 1 |
| Fixed views | 72 | 32 | 100 | 5 | 1 |
| 1080p field | 16 | 16 | 0 | 0 | 0 |
| 720p field | 2 | 2 | 0 | 0 | 0 |

The 144 pairs of map captures differed in 280 of 298,598,400 pixels.
At most five pixels changed in a frame, by at most one 8-bit step per
channel. All sampled map depths matched exactly. All 18 pairs of field
captures matched byte for byte.

Each walk covered 15.39 m during timed blocks and refreshed distant
scenery 32 times. The final frame drew 4,097 of 181,384 trees in 25
instanced calls.
The recorded camera positions, visible geometry, terrain, tree draws and
shadow counts matched for each setting. All eight captures before the HUD
reproduced the corresponding hashes in the repeated runs of the same
build. The instrumented runs checked selection on all 600 frames per
launch, including the settling frames.

The [GPU test](../../tests/test_tree_canopy_renderer.cpp) directs a second
flashlight away from the test card to force the general program with no
extra light hitting the leaves. It compares depth and colour with and
without the local flashlight. It also checks detail changes, disabled
canopy lighting, weather, extra lights and unsupported materials.

## Repeating the comparison

The two isolated Release builds used GCC 14.2 with `-O3 -DNDEBUG`, a Ryzen
5 7535HS with the performance governor, and a Radeon 660M with Mesa 24.2.8.
Both used the same prepared Gödöllő map, textures and other runtime assets.
Use the matching headers, libraries and shaders for each version, including
all consumers of `Renderer`. Run serially. Driver caches were left intact.

### Walk

Use a fresh application directory without saved settings for each build.
Use the default 1,000 m distant cache, prediction on, no atlas, object
shadows, full meshes and a queue limit of zero. Warm each build and
detail level with 240 frames at 3072 and Full AO. For the measured runs,
set `level` to `cached` or `full`, `ao` to `baked-only` or `full`, and `size` to
1024 or 3072. Use a separate output directory per launch.

```bash
mkdir -p "$out"
"$viewer" output/godollo.glb --shader-dir "$shaders" \
  --cosmetic-detail "$level" --ambient-occlusion "$ao" \
  --sun-shadow-resolution "$size" --hidden --fixed-step --frames 600 \
  --windowed --resolution 1920x1080 --time-of-day 12 --day-length 0 \
  --no-audio --scrub-clumps --clouds --spawn 2354.35 -1250.22 \
  --benchmark-walk 180 --no-zombies --doodad-save "$out/doodads.json" \
  --window-save "$out/windows.sav" --frame-profile "$out/frames.csv" \
  --screenshot "$out/last.ppm"
```

The [walk](../../src/gameplay_walk.hpp) uses a fixed 1/60 s simulation step.
Use all four `WALK_BLOCK` times. The profiler frame numbers are one-based.
Keep 145–240, 265–360, 385–480 and 505–600 for the 384 timed frames per
launch. Verify movement, cache statistics and depth hashes before comparing
performance. For the second pair, use identical instrumentation in both
builds. Count `sceneStats().clearDayTrees` once per frame. Keep a copy of
the existing eight RGBA readbacks in memory during the untimed lead-ins,
then save those bytes at shutdown in place of the final screenshot.
Compare the stored bytes against each build's `WALK_SAMPLE` colour hashes.

### Fixed views and stress cases

Follow the [fixed camera procedure](outdoor-light-2026-12-27.md#fixed-views-and-stress-cases).
Use the first seven cameras, then `park4` and `lane`. Keep the parked car
loaded for `park4`. Set the lane pitch to −7° and cloud strength to
0.75. Enable receiver culling, nearest tree filtering and adaptive
terrain. Disable the flashlight and distant cache. Run two rounds with 18 and 10 warm-up
frames respectively, 32 timed frames per round and a final GPU drain.
After the first round, render animation frame two again and read RGB
and depth outside the timed interval.

In a scratch copy of the [crowd benchmark](../../tests/benchmark_zombie_crowd.cpp),
select the corresponding cosmetic detail and AO setting after renderer
construction. Set the size before window creation and use
`--shadow-resolution` for the shadow size. Confirm 100,000 visible
actors, ten draws and six million triangles per measured frame. Keep
the default idle animation. For the standard case, leave the original
resolution, use Cached, disable AO and select 3072 shadows.
