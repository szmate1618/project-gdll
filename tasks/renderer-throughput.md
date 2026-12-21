# Renderer design for everyday play

Optimize completed frame time and slow frames on actual play routes. Report
each route separately until we know how players divide their time. Keep
[100,000 visible zombies](../docs/BENCHMARKS.md#required-case-zombies-open-100k-v1)
as a separate capacity and regression test. Give it zero weight in a
gameplay average.

The OpenGL viewer and multiplayer client now use
[turn prediction](../docs/DISTANT_SCENE_CACHE.md#predicting-turns) by default
with the adaptive single image. The [GPU queue limit](../docs/VIEWER.md#settings)
is a separate choice and defaults to driver scheduling. The draw-data
changes below remain proposals.

## What to keep on the GPU

Borrow the idea of giving a draw a small record pointing at persistent data
from Sebastian Aaltonen’s [No Graphics API](https://www.sebastianaaltonen.com/blog/no-graphics-api/).
Use indices into existing OpenGL 3.3 buffers in place of GPU pointers.
Our [submission tests](../docs/benchmarks/draw-submission-2026-12-20.md)
found almost no benefit from changing how the same work was submitted
on a turning street or forest camera. Prioritize work we can skip.

1. **At load or stream-in**, keep mesh pages, material ranges and instance
   transforms resident. Reuse [building ranges](../src/building_draw_buffer.hpp)
   and [ground chunks](../src/renderer_chunks.cpp). Store stable source
   IDs and conservative bounds in the CPU spatial indexes. Invalidate
   references on stream-out and wait for GPU completion before recycling storage.
2. **Each frame**, update changed records and view constants. Select visible
   IDs separately for the camera, sun and any distant capture. Submit
   compatible adjacent ranges in their existing order. Keep the CPU
   selector as the baseline given the [tree retest](../docs/benchmarks/tree-shadow-shader-2026-12-20.md#opengl-43-retest).
   Measure selection and upload costs before changing another pass.
3. **On a distant refresh**, draw only eligible static or masked scenery
   beyond the current cache split. On reuse, skip that work. Keep nearby
   terrain and foliage, actors, vehicles, doors, effects, shadows and the
   HUD on their existing schedules. Gameplay and collision never consume
   cached visibility.

## First experiment on the existing renderer

The [1080p walks](../docs/benchmarks/gameplay-rendering-2026-12-19.md#final-gameplay-results)
on a Radeon 660M included eight placed zombies. They sample light outdoor
play. They predate later tree changes. Each route has 1,152 timed frames.

| Route | Completed mean (ms) | Refresh frames | Mean GPU ms, reuse → refresh | Refreshes in slowest 58 GPU frames |
| --- | ---: | ---: | ---: | ---: |
| Street | 4.156 | 300 | 3.51 → 5.00 | 43 |
| Clearing | 4.425 | 303 | 3.81 → 5.38 | 47 |
| Forest | 6.018 | 300 | 5.17 → 7.19 | 58 |

Join the saved final-run refresh flags to frame profiles by frame number
(`145 + 120 × block + offset`, both indices zero-based). Check each block
against its `WALK_CACHE` count. Two clearing GPU timings were missing.
Of 3,456 frames, 903 refreshed. Refreshes accounted for 148 of the 174
slowest GPU samples taken across the three routes. Camera motion can
increase both costs. Only paired runs can establish the time saved.

During sustained turns, aim just the [distant image](../src/distant_scene_cache.cpp)
slightly into the turn. Use the actual eye and current input for gameplay.
Preserve focal length in pixels. The [earlier wide trial](../docs/benchmarks/gameplay-rendering-2026-12-19.md#five-experiments)
saved 3.8–4.3% of mean frame time on two routes but raised CPU p95.
Test a smaller image against both centered sizes to isolate the prediction.

| Rotation only, fixed eye | Refreshes per 1,152 frames | Pixels per capture vs screen |
| --- | ---: | ---: |
| Existing adaptive policy, 1920 × 1080 | 300 | 1.00× |
| Centered, 2400 × 1296 | 96 | 1.50× |
| Centered, 2160 × 1188 | 138 | 1.2375× |
| Aimed into the turn, 2160 × 1188 | 96 | 1.2375× |

These are geometric counts from replaying [walk angles](../src/gameplay_walk.hpp)
at 60 steps/s with a 60° vertical field of view. There was no rendering
or translation. The baseline model reproduced all 300 refresh positions
on each of the street and forest walks but only 247 of 303 in the clearing.
Treat 96 as a result for this rotation pattern alone.

Advance capture yaw and pitch by five times the last angular step
(83 ms of motion at this rate), halving the lead until all four current corners fit.
Use the [wide trial’s coverage rule](../docs/benchmarks/scenery-layers-2026-12-12.md#renderer-comparison)
with a half-texel inset and a 200 ms age limit. At rest all four cases
needed 96 refreshes. Use the original size at rest and on abrupt changes.

In the game, recheck coverage using the actual camera every frame and
bound travel as in the wide trial. Refresh immediately on a miss. Keep
[near and far ownership](../docs/DISTANT_SCENE_CACHE.md#single-image)
anchored at the last capture eye. Use the capture projection for both
culling and drawing the far view. The [live camera list](../src/renderer_distant.cpp)
alone can omit the extra margin. Include the extra query in timings.
Keep scopes live and bypass prediction for restricted views. Allocate
one target with a valid subrectangle to avoid resizing on turns.

## What the prototype showed

The Radeon 660M prototype used [fixed-step 1080p walks](../docs/BENCHMARKS.md#first-person-gameplay-walk)
with eight zombies placed [ahead of the player](../docs/benchmarks/gameplay-rendering-2026-12-19.md#repeating-the-checks).
Paired runs alternated prediction on and off in opposite orders.
With driver scheduling, each route covered 1,152 timed
frames per setting. The table shows completed frame time and the 99th
percentile of CPU work, both in milliseconds.

| Route | Mean, ordinary → predictive | FPS gain | CPU p99, ordinary → predictive |
| --- | ---: | ---: | ---: |
| Street | 3.943 → 3.704 | 6.46% | 9.34 → 8.44 |
| Forest | 5.465 → 5.157 | 5.99% | 12.29 → 13.15 |
| Clearing | 4.137 → 3.910 | 5.81% | 9.84 → 11.40 |

With prediction on, a separate three-frame queue trial reduced CPU p99 to
10.85 ms in the forest and 9.38 ms in the clearing. Street p99 rose to
8.76 ms. Mean throughput fell on all three routes. Queue costs vary with
driver and machine load. The [queue limit](../src/gpu_frame_queue.cpp)
therefore remains optional. Hidden walks do not measure display latency.

The [forest replay](../docs/benchmarks/gpu-queue-2026-12-21.md) measured
a 9.0% throughput cost on the original executable, up from 1.4% in the
first comparison. The main and snapshot fence implementations performed
similarly when tested on the same route.

## How to decide

* Rerun [fixed-step walks](../docs/BENCHMARKS.md#first-person-gameplay-walk)
  on the current build. Alternate control and trial runs with identical
  paths, actors, weather, shadows and resolution. Include combat, driving,
  quick reversals, indoor transitions and night. Record visible and moving
  actor counts separately from the total population.
* A proposed **5% throughput gain** requires saving one twenty-first of
  baseline completed time, about 0.20–0.29 ms/frame on the old walks.
  If the forest actually drops from 300 to 96 refreshes and all gains
  come from skipping them, each avoided refresh must save 1.62 ms on
  average after paying for the remaining larger captures and extra queries.
* Compare paired block means, per-frame p95/p99 and missed display
  deadlines. Keep CPU work, asynchronous GPU timings and presentation
  separate. Reject repeatable slow-frame regressions even if the mean wins.
* Check color against a live reference through turns and sideways motion.
  Inspect edges, foliage, lighting changes and the near/far seam. Require
  unchanged foreground depth and actor visibility. Benchmark any change
  to draw records separately before considering a [Vulkan port](vulkan-renderer.md).
