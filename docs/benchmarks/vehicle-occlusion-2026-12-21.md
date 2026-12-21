# How much could occlusion culling save on parked cars?

Skipping hidden cars removed 95% of vehicle draws on Gray–Scott Corridors
and 94% on the parked-car walk. Alternating the two modes during each
walk saved 0.120 ms per frame on Gray–Scott and just 0.012 ms on the
parked-car walk. Neither figure includes the cost of deciding which
cars to skip. The production renderer is unchanged.

## What the camera could skip

The [vehicle renderer](../../src/vehicle_renderer.cpp) already rejects cars
by distance and camera frustum. A temporary Release viewer based on
`1c78683e` tested each remaining car against the scene depth at the start
of the forward vehicle pass. Each `GL_SAMPLES_PASSED` query covered one
car's actual meshes, including wheels and glass, with color and depth
writes disabled. All cars saw the same depth. A car hidden by another
car could still pass.

The viewer then drew the original batches. Separate timing runs loaded
the results by frame and vehicle ID before the walk. The replay skipped
a car's mesh and glass submissions only when the query returned zero.
This gives an optimistic estimate because a live culler would have to
find the hidden cars. Both modes kept the same visibility queries, wheel
detail updates, contact patches, reflections, smoke and independent
[shadow passes](../../src/renderer_shadows.cpp).

Counts below are per measured frame. Draws include glass and exclude
the separate patch pass. A single instanced draw can contain several cars.

| Walk | Candidate cars | Cars kept | Vehicle draws before → after | Triangles before → after | Frames with no passing cars |
|---|---:|---:|---:|---:|---:|
| Gray–Scott Corridors | 6.94 | 0.24 | 37.51 → 1.84 | 2,951 → 183 | 731/960 |
| Parked cars | 10.53 | 1.35 | 55.03 → 3.44 | 7,308 → 1,382 | 474/960 |

On Gray–Scott just 232 of 6,660 tests passed, with 534 samples in
total. The most any single car contributed to its query was eight
samples. The parked-car walk had 1,293 passing tests out of 10,113,
with 8.41 million passing samples. These counts can include overlapping
parts of a car and pixels covered by later draws.

## Timing

The same executable ran both modes. In the first comparison, each walk
either submitted the normal batches (A) or used the recorded visibility
results (B). The second pair reversed the order. The Gray–Scott result
looked promising, but even simulation time dropped by 0.077 ms between
launches. The [CPU and GPU share resources on this machine](cpu-gpu-overlap-2026-10-22.txt).

To reduce the influence of launch-to-launch variation, four more runs
per route switched modes at block boundaries. One walk used ABBA ABBA AB
and its partner used BAAB BAAB BA. The second pair reversed the launch
order. This gave each mode two measurements at every point on the route.
The first 24 frames after each switch were outside the timed interval.

| Walk and schedule | Completed ms before → after | Mean GPU ms before → after | Vehicle submission µs before → after | Faster blocks |
|---|---:|---:|---:|---:|
| Gray–Scott, separate walks | 4.515 → 4.282 | 3.177 → 3.054 | 13.8 → 4.1 | 18/20 |
| Gray–Scott, alternating blocks | 4.520 → 4.400 | 3.169 → 3.088 | 13.5 → 4.1 | 17/20 |
| Parked cars, separate walks | 2.979 → 2.985 | 2.929 → 2.936 | 14.9 → 5.4 | 8/20 |
| Parked cars, alternating blocks | 2.978 → 2.966 | 2.929 → 2.917 | 15.7 → 5.2 | 14/20 |

The two alternating comparisons on Gray–Scott saved 2.9% and 2.4%.
The corresponding savings on the parked-car walk were 0.3% and 0.5%.
The sign changed between schedules on that walk. There is little
headroom for a dedicated visibility pass there.

### Cost of the hidden draws alone

At four poses per block, a separate diagnostic repeatedly submitted
only cars with zero passing samples against the original scene depth.
The control walked the same list and skipped all camera meshes. Each
pose used four batches in ABBA or BAAB order, alternating between poses.
Each batch warmed up four times, waited for the GPU, then timed 80
repetitions including a final GPU drain.

| Walk | Hidden draws per pose | Submit hidden cars | Skip them | Difference |
|---|---:|---:|---:|---:|
| Gray–Scott | 35.30 | 30.1 µs | 1.1 µs | 29.0 µs |
| Parked cars | 51.65 | 45.0 µs | 1.1 µs | 43.9 µs |

These are steady-state costs at 40 fixed poses per route. They cannot
explain the full 120 µs difference in Gray–Scott frame time. Timing
around the submission code itself accounted for only about 10 µs.
Other CPU work, driver scheduling and overlap with the GPU could also
affect the end-to-end result. A practical culler would need its own
full-walk comparison.

## Visibility checks

Separate verification runs compared the scene RGBA and depth hashes
before the HUD on all 1,320 frames of each route. The normal draws,
the repeated hidden draws followed by normal draws, and the replay
using this frame's results agreed on all 2,640 frames. The timed walks
also agreed on the 20 standard color and depth samples per launch,
camera path, vehicle candidates and detail levels, visible zombie
counts, terrain and cache counters. None of the per-car queries or
extra image readbacks ran inside the timing blocks.

### Can the renderer reuse the previous frame?

Two more runs skipped a car whenever it had zero passing samples on the
previous frame. Cars without a previous result stayed visible. This
changed both color and depth on **141/960 measured frames** on Gray–Scott
and **30/960** on the parked-car walk. On Gray–Scott each newly exposed
car had at most four passing samples, so a hash change could be tiny.
On the parked-car walk one car went from zero to 3,512 passing samples
at frame 318, yet the final scene still matched on that frame. A query
can count samples that another draw will cover.

Checking the recordings for four consecutive zero results still found
passing cars that would be skipped on 52 and 27 frames respectively.
Use history to prioritize tests. A safe rejection also needs evidence
that something closer covers the whole car from the current viewpoint.

## Setup

Both [fixed-step walks](../BENCHMARKS.md#first-person-gameplay-walk) ran
on the Radeon 660M with Mesa 24.2.8 at 1280 × 720, hidden and windowed,
with ambient occlusion, all shadow casters, a 1 km distant cache, 1,000
parked vehicles and separate saves. Each run used
`--fixed-step --frames 1320 --day-length 0` with a 1/60 s simulation step.
After 120 settling frames, each of ten blocks had 24 warmup and 96
measured frames.
Completed frame times include simulation and a GPU drain at the end of
each block. Vehicle submission times measure elapsed CPU time from
clearing the camera batches through issuing glass draws.

- [Gray–Scott Corridors](../../scenarios/gray-scott-corridors/scenario.toml)
  used `--spawn -700 300 --benchmark-walk -142.5 --time-of-day 13` and
  OpenAL's null output. The player moved 30.95 m during the measured
  frames with 115 visible zombies on average.
- The parked-car walk used `--spawn -766.7 64.9 --benchmark-walk 151`
  with `--time-of-day 12 --no-audio --zombie-count 100 --zombie-radius 150`.
  The crowd limited travel to 1.57 m with 53 visible zombies on average.
