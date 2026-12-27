# First nearby crowd depth pass on Radeon 660M

The [wind investigation](wind-debris-2026-12-27.md) found two earlier
pauses without gunfire. The same change fixed both. On the first
scene target the renderer now submits one mesh with the opaque crowd
program and color writes disabled. The game still uses the same depth
and color passes, actor selection, shading and asynchronous GPU timers.

## What stalled

When three eligible zombies get close enough, [drawCrowdDepth](../../src/zombie_renderer.cpp)
writes their depth ahead of the color pass to reduce overdraw. The
first such group appeared on street frame 463 and forest frame 237.
The game had already drawn zombies in color with that program. The
driver appeared to defer work for the depth-only configuration.

In the profiled walks the CPU usually waited at the first GPU query
poll on the following frame. Turning off CSV profiling moved the wait
to the ordinary GPU timer, which took 27.34 ms on street frame 464
and 25.03 ms on forest frame 238. With instant replay recording, the
wait could occur while submitting the overlay a frame earlier.

Three diagnostic comparisons isolated the cause.

* Waiting for the GPU after each draw on selected frames attributed
  26.73 ms on the street and 26.71 ms in the forest to the first
  depth-only actor mesh. These forced waits were only in a diagnostic
  executable. They distort frame times and are excluded from the results.
* Skipping the first six eligible depth passes left the color passes
  intact. The long query polls moved by exactly six frames to 470 and
  244. The original frames still refreshed distant scenery.
* A loading draw with color writes enabled left 28.33 and 26.42 ms waits.
  Disabling the color writes for that draw removed both stalls.

[Combat preparation](../../src/zombie_wound_renderer.cpp) now uses the
existing one-pixel viewport and one real mesh with a temporary instance.
It restores the scene attachment's color mask and skips this draw for the
standard and triangle-ID renderers. Both [viewer](../../src/main.cpp) and
[multiplayer](../../multiplayer/client/session.cpp) configure opaque crowd
shading before their first target. We measured the OpenGL viewer.

## Profiled walks

Four alternating pairs per route compared the change against `b1cc603a`.
Each pair used fresh processes and identical fixed-step input. CPU frame
time includes presentation. The peak is the maximum over street frames
462–465 or forest frames 236–239 in each run, averaged over runs. Frame
numbers start at one. CPU and asynchronous GPU times overlap.

| Milliseconds, before → after | Street | Forest |
|---|---:|---:|
| Peak CPU frame near the first depth pass | 34.51 → 4.27 | 33.88 → 5.58 |
| CPU spent starting GPU timers on the next frame | 29.17 → 0.10 | 27.39 → 0.04 |
| Peak GPU interval in the same window | 6.42 → 4.13 | 23.47 → 5.46 |
| Completed time per frame | 2.800 → 2.776 | 3.385 → 3.243 |
| CPU simulation | 0.846 → 0.854 | 1.206 → 1.188 |
| CPU preparation | 0.119 → 0.092 | 0.075 → 0.040 |
| CPU rendering | 1.533 → 1.526 | 2.047 → 1.946 |
| CPU work | 2.499 → 2.473 | 3.330 → 3.176 |
| CPU work p95 / p99 | 3.95 / 4.96 → 4.02 / 5.21 | 6.05 / 6.96 → 5.76 / 6.56 |
| Presentation, including block waits | 0.285 → 0.295 | 0.046 → 0.059 |
| GPU mean | 2.594 → 2.578 | 3.125 → 2.971 |
| GPU p95 / p99 | 3.61 / 6.63 → 3.59 / 6.61 | 6.61 / 8.34 → 5.85 / 7.91 |
| Initial scene target allocation | 245.9 → 277.4 | 250.9 → 281.1 |
| Start to first submitted frame | 9,607 → 9,617 | 9,621 → 9,656 |

The initial allocation cost increased by about 31 ms. Completed time
varied by −2.2% to +1.3% on the street and −8.2% to +0.1% in the forest.
Eliminating a single 29 ms pause in 768 frames can explain about
0.038 ms per frame. The larger average forest difference includes other
variation. Seven GPU samples were missing from the street control and
were excluded from GPU statistics. All other profiles were complete.

CPU work exceeded 16.67 ms on four of 3,072 timed frames per route in
the control and zero after the change. Including presentation, the
street counts were 27 → 26 and forest counts 4 → 4. All remaining
misses coincided with the benchmark's end-of-block completion waits.
The slowest CPU frames elsewhere in the updated runs were 12.94 ms on
the street and 11.19 ms in the forest.

## Continuous gameplay with instant replay

Two more alternating pairs per route retained the usual GPU timer and
enabled [instant replay](../REPLAY.md) with H.264 VA-API encoding.
These launches disabled CSV profiling, benchmark image reads and all
intermediate benchmark completion waits. CPU intervals span successive
loop starts. Completed averages include the cost of draining the GPU
at the end. Each run covered 960 consecutive frames after settling.

| Milliseconds unless noted | Street, before → after | Forest, before → after |
|---|---:|---:|
| Peak near the first depth pass | 31.40 → 4.52 | 31.97 → 6.11 |
| Completed time per frame | 2.867 → 2.818 | 3.481 → 3.486 |
| CPU frame p95 / p99 | 4.60 / 6.80 → 4.46 / 6.17 | 6.27 / 7.17 → 6.27 / 7.09 |
| Worst CPU frame | 32.58 → 15.54 | 32.17 → 7.82 |
| Frames above 16.67 ms | 2 → 0 of 1,920 | 2 → 0 of 1,920 |

The old build exceeded the budget once per launch, always on one of
the two frames around the first depth pass. The updated build stayed
within budget on both walks. The street mean fell 0.049 ms and the
forest mean rose 0.006 ms. Two pairs provide little precision for
changes that small. An earlier street spike remains. The two updated
runs reached 15.54 ms on frame 317 and 13.54 ms on frame 318. These
hidden-window timings exclude display swap and VSync.

## Gameplay and image checks

The walking routes used eight zombies in a 150 m radius at noon, no
gunfire, a fixed 60 Hz simulation and the default weather. The player
traveled 26.71 m in the timed blocks on the street and 2.44 m in the
forest, where nearby actors constrained movement. Camera endpoints,
travel, actor counts and distant cache counts matched in all 12
timing pairs. Street town draws differed by two or three draws over
one 96-frame block in the profiled series. Counts also varied between
launches of the control.

The regular viewer with benchmark image checks enabled confirmed the
peak reduction in a separate pair per route. The street peak went from
32.48 to 4.30 ms and the forest peak from 33.07 to 5.24 ms. Completed
time went from 2.952 to 3.004 ms on the street and 3.380 to 3.238 ms in
the forest.

We compared extra captures before the weapon and HUD at frames 1,
235–240, 461–466 and 1080 on each route. All 28 pairs matched exactly
in color and depth. The final screenshots including the HUD matched
in the forest and differed by at most one 8-bit level on the street.
The [startup test](../../tests/test_zombie_renderer.cpp) checks the extra
draw, a partial color mask, the first clear and the first impact.
The [actor test](../../tests/test_actor_eyesight.cpp) checks overlapping
zombies, including depth ties and stained and masked actors.

Among the regular benchmark samples, 32 of 32 depth checks and 31 of
32 color checks matched. Only street frame 844 had a different color
hash. Both hashes occurred in earlier launches of the same control
binary before this change. In a separate check, a wrapper copied the
existing RGBA read on that frame to disk. Both repeat pairs matched
byte for byte, so we could not quantify the original pixel difference.
Their street peaks fell from 33.45 to 4.33 and from 32.73 to 4.03 ms.

## Map and crowd controls

One pair of the [20 map views](../../tests/outdoor_views.txt) used three
rounds of 48 frames with building appearance, world shading cache and
distant scenery cache. Geometry counts and images matched. Mean completed
frame time was 2.667 → 2.684 ms overall, 2.653 → 2.669 ms during daylight
and 2.689 → 2.708 ms at night. A single pair gives limited precision.

The [open crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
tests use six rounds of 64 frames at 1280 × 720, with all 100,000 actors
submitted in ten draws for six million triangles per frame. The moving
case adds `--moving` to script the transforms and clocks. Neither test
enables the new loading draw.

| Milliseconds, before → after | Idle, two pairs | Moving, four pairs |
|---|---:|---:|
| Completed time per frame | 5.935 → 5.948 | 21.713 → 21.924 |
| CPU work | 5.601 → 5.580 | 21.445 → 21.592 |
| CPU simulation | 0.004 → 0.003 | 5.304 → 5.290 |
| CPU preparation | 0.002 → 0.002 | 5.368 → 5.522 |
| CPU rendering | 5.596 → 5.575 | 10.774 → 10.780 |
| GPU | 3.926 → 4.044 | 8.017 → 8.372 |
| Presentation | 0 → 0 | 0 → 0 |

All crowd images and geometry counts matched. The first two moving
pairs averaged 21.745 → 22.157 ms. Two more pairs with independently
placed, byte-identical copies of each build averaged 21.680 → 21.691 ms.
The first difference did not hold across copies. The mean GPU interval
rose in both sets. This fixture has shown [variation with code placement](crowd-code-pages-2026-12-19.md).
We could not establish a cause for the small difference in completed
time. The actual actor update code was unchanged.

## Reproduction

Use matching Release builds of `b1cc603a` and the change to
`src/zombie_wound_renderer.cpp`. That was the only renderer object that
differed. The test machine used a Ryzen 5 7535HS, integrated Radeon 660M,
Mesa 24.2.8 radeonsi and GCC 14.2 with `-O3 -DNDEBUG`. Use the same
prepared assets as the [combat walk](combat-hitches-2026-12-26.md#reproduction).
Keep normal driver settings, use a fresh process for every walk and
alternate which build goes first. These [viewer commands](../BENCHMARKS.md#first-person-gameplay-walk)
use the regular benchmark entry point with its image checks intact.

```bash
cmake --build build --target godollo_viewer -j4
mkdir -p build/benchmarks
run=$(mktemp -d build/benchmarks/crowd-depth-XXXXXXXX)
cp build/godollo_viewer "$run/"
walk_route() {
  "$run/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 1080 \
    --windowed --resolution 1280x720 --time-of-day 12 --day-length 0 --no-audio \
    --doodad-save "$run/$1.json" --window-save "$run/$1.sav" \
    --screenshot "$run/$1.ppm" --frame-profile "$run/$1.csv" \
    --zombie-count 8 --zombie-radius 150 --spawn "$2" "$3" --benchmark-walk "$4" \
    > "$run/$1.log" 2>&1
}
walk_route street -526.465 296.095 -90
walk_route forest 2354.35 -1250.22 180
```

For the profiled series, omit `walk->sample` in a temporary build of the
viewer entry point. Keep the 60 Hz simulation, 120 settling frames and
eight blocks of 24 warmup and 96 measured frames. Average the eight
`WALK_BLOCK` times. Sort the profile by frame number and add CPU work
and presentation for each peak. Time the first resize, the first submitted
frame and the two GPU timer starts with a monotonic clock. Buffer samples
until the loop finishes. Keep the [benchmark completion waits](../../src/gameplay_walk.hpp)
for these block timings.

For the continuous series omit `--frame-profile`, pass `--replay` and use
the same temporary entry point without the two `glFinish` calls per block.
Drain the GPU once after frame 120 and once after frame 1080. Divide
elapsed time between drains by 960. Use consecutive loop timestamps for
frame percentiles and peaks, excluding the two drains. Ignore the block
times in this case. All timing instrumentation stayed in the benchmark
builds.
