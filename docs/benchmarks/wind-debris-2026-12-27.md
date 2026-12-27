# First wind gust on Radeon 660M

The [opening weather front](../../src/weather.cpp) starts after six
seconds. Wind starts 4% of the way through its 214-second duration, at
14.56 simulated seconds. The first 60 Hz frame after that is **874**.
The last shot of the [combat replay](combat-hitches-2026-12-26.md) was
on frame 787. The same spike appeared on walks without gunfire.

## Final game results

Submitting one invisible debris path during loading removed the repeatable
first-gust stall. The earlier **16% slowdown did not reproduce** even with
the original prototype. Background load is a possible explanation, but
there were no process or clock measurements for those initial runs.

The final build also prefetches inputs for moving actors after a separate
slowdown in the open crowd test. Four pairs used the same seeded combat
walk on the crowded street at noon, with 100 zombies, eight dogs, 12 shots,
default weather, 1280 × 720, audio off and a fixed 60 Hz simulation.
Each launch had 768 timed frames, with instant replay off and asynchronous
frame profiling on. The timing runs omit the benchmark image checks.
For each peak, take the maximum over frames 874–877 per launch, then
average the maxima. CPU and asynchronous GPU times overlap.

| Metric in milliseconds unless noted | 718ed800 | Final |
|---|---:|---:|
| Completed time per frame | 4.621 | 4.612 |
| Peak GPU interval at the first gust | 22.20 | 7.63 |
| Peak CPU time at the first gust, including presentation | 17.79 | 11.45 |
| CPU spent starting GPU timers on frame 875 | 11.34 | 0.05 |
| Simulation / preparation / CPU rendering | 2.458 / 0.062 / 2.028 | 2.468 / 0.047 / 2.026 |
| CPU work / presentation | 4.550 / 0.062 | 4.542 / 0.060 |
| CPU including presentation, p95 / p99 | 9.32 / 11.68 | 9.29 / 11.49 |
| GPU mean / p95 / p99 | 3.84 / 7.45 / 11.10 | 3.80 / 7.29 / 10.08 |
| GPU intervals above 16.67 ms | 6 / 3,072 | 0 / 3,072 |
| CPU frames above 16.67 ms | 4 / 3,072 | 1 / 3,072 |

Every control launch exceeded 16.67 ms on the GPU at the gust. All four
updated launches stayed within budget on both CPU and GPU there. The
single remaining long CPU frame took 18.69 ms on frame 840, a benchmark
completion boundary. Paired changes in completed time ranged from −2.9%
to +4.9%, with an approximate 95% paired t interval of −0.26 to +0.24 ms
for the mean difference. The data support a smaller hitch and leave
small changes in throughput unresolved. CPU activity outside the game
averaged 1.30 logical CPUs in both groups.

With CSV profiling off and instant replay recording through H.264 VA-API,
two further pairs averaged 5.030 → 4.723 ms per completed frame.
Peak graphics submission time at the gust fell from 13.09 to 4.18 ms
and from 23.05 to 5.87 ms. Both CPU and GPU clocks were higher during
the updated runs, so the average frame time improvement is uncertain.
With both profiling and recording off, two pairs averaged 4.753 →
4.605 ms per completed frame. The peak from preparation through
submission fell from 15.11 to 8.28 ms. All eight final combat pairs
matched in shots, ragdoll counts, block endpoints, travel, visibility
and cache counts.

All 20 fixed map views matched in geometry counts and pixels. With
the final build, completed frame time averaged 2.680 → 2.674 ms overall,
2.666 → 2.669 ms during daylight and 2.700 → 2.683 ms at night. This
single pair checks for large changes.

## Wind draw alone

To isolate the wind change, we left the crowd renderer at `718ed800`.
The table covers eight alternating pairs of fresh processes on the same
route with the same settings. The HUD, weather and normal GPU timer stayed
enabled. Shots, ragdoll counts, block endpoints, travel, visibility and
cache counts matched in all 20 pairs across the three configurations.

| Profiled run, milliseconds | 718ed800 | One startup path |
|---|---:|---:|
| Completed time per frame | 4.567 | 4.569 |
| Frame 874 GPU interval, mean | 27.93 | 6.97 |
| Mean of the peak GPU intervals over frames 874–877 | 27.93 | 9.21 |
| Mean of the peak CPU times over frames 874–877 | 17.04 | 10.56 |
| CPU on frame 875, including presentation | 17.04 | 4.31 |
| CPU spent starting the two GPU timers on frame 875 | 11.96 | 0.03 |
| Simulation / preparation / CPU rendering | 2.419 / 0.062 / 2.016 | 2.447 / 0.047 / 2.001 |
| CPU work / presentation | 4.498 / 0.058 | 4.496 / 0.062 |
| CPU including presentation, p95 / p99 | 9.21 / 11.44 | 9.23 / 11.27 |
| GPU mean / p95 / p99 | 3.82 / 7.37 / 10.77 | 3.80 / 7.42 / 10.47 |
| Worst GPU interval | 38.52 | 14.59 |
| GPU intervals above 16.67 ms | 9 / 6,144 | 0 / 6,144 |
| CPU frames above 16.67 ms | 4 / 6,144 | 3 / 6,144 |

All eight control launches exceeded the 16.67 ms GPU budget on frame
874. All eight trials stayed below that budget on both CPU and GPU over
frames 874–877. The three remaining long CPU frames in the trial fell
on frames 840 or 960. The benchmark waited 13.95–15.15 ms for the GPU
at those block boundaries. The slowest of these took 19.08 ms in total.

There was no consistent change in throughput. In four pairs the change
was faster and in four it was slower. Paired changes ranged from −10.7%
to +18.8%. Even the unchanged build ranged from 3.95 to 4.93 ms per
frame. Sampling clocks about every 160 ms during the walk showed lower
GPU clocks in slower launches. On the unchanged build, the fastest run
averaged 1,838 MHz and the slowest averaged 1,399 MHz. Sampling clocks
does not establish the cause of the variation.

The work moves to startup. In the profiled pairs, first scene allocation
averaged 249 versus 244 ms and time from entry through the first submitted
frame averaged 9.96 versus 9.94 seconds. The variation in startup time
was too large to measure the cost of the additional draw precisely.

### With CSV profiling off

These independent runs retained the in-game GPU timer. With instant
replay enabled, the encoder was H.264 VA-API. Its sampling schedule
depends on wall time. The wait sometimes occurred while preparing the
overlay on frame 874 and sometimes at the start of rendering frame 875.
To cover either location, the peak below spans the start of graphics
preparation through submission, including the overlay and flush, and
excludes simulation. Take the peak across frames 874–877 in each run,
then average the peaks.

| Instant replay | Pairs | Completed ms before → after | Peak graphics submission ms before → after |
|---|---:|---:|---:|
| Off | 8 | 4.476 → 4.421 | 14.37 → 6.50 |
| On | 4 | 5.118 → 5.095 | 20.10 → 5.35 |

The peak decreased in every pair. With replay off, the average wait at
the GPU timers on frame 875 fell from 11.95 to 0.02 ms. With replay on,
the longest submission in the gust window fell from 23.37 to 8.60 ms.
Completed time varied in both directions. The paired differences ranged
from −10.5% to +8.2% with replay off and −2.6% to +4.5% with replay on.
The measurements support a hitch fix. They do not resolve a small
change in sustained frame rate.

Sampled CPU time outside the game was similar between builds. With
replay off it averaged 1.30 versus 1.31 logical CPUs, and with replay
on it averaged 1.36 for both. These are approximate differences between
system activity and game process time from Linux process accounting.
They include other applications and system work.

## What blocked

Delaying the onset of debris draws by one second moved the long GPU
interval from frame 874 to 934. Frame 874 still refreshed distant scenery
and took 3.29 ms on the GPU. Frame 934 took 31.69 ms. The CPU waited
11.93 ms in `FrameProfile::beginGpu` on frame 935. Without CSV profiling,
the ordinary `GpuTimer::begin` took 10.14 ms on frame 875 with the default
weather timing. Both ask about previous queries. These CPU and GPU
intervals overlap. Individual GPU timestamps include driver stalls.

[Weather setup](../../src/renderer_weather.cpp) already links the shaders.
The driver appears to defer additional work until the first instanced
draw. When the [first scene target](../../src/renderer.cpp) is ready, the
[debris renderer](../../src/wind_debris_renderer.cpp) now submits one
path with the usual vertex format, blend state and program. Zero
opacity clips the vertices in the [shader](../../shaders/wind_debris.vert).
The warmup skips the 11 × 11 placement grid, leaves the live instance
count alone and adds no render-loop checks or GPU waits. The first real
gust still places debris at the current camera location.

## Image checks

The synchronous color and depth reads and hashes in
[`GameplayWalk::sample`](../../src/gameplay_walk.hpp) run only during
`--benchmark-walk`, before each timed block. They are absent from ordinary
play. In two pairs with and without sampling, mean CPU time at the 32
sample slots fell from 20.57 to 4.19 ms. The number above 16.67 ms fell
from 23 to zero. The end-of-block completion wait is also specific to
the benchmark and can extend the last frame of the block.

[Instant replay](../REPLAY.md) is a separate feature enabled by default
in interactive OpenGL sessions. It queues [buffered scene captures](../../src/replay/capture.cpp)
with fences. It does not perform the benchmark's depth reads or hashes.

## Why the first two pairs looked slower

The prototype ran the full debris draw with zero opacity once at the
spawn camera. That also gathered ground cells around the spawn. The
original two pairs went from 4.965 to 5.767 ms per completed frame.
Simulation accounted for 0.353 ms of the increase, render submission
for 0.409 ms and presentation for 0.048 ms. Preparation decreased by
0.006 ms. The slowdown was already present before the first gust. CPU
time in those timed frames rose from 4.810 to 5.689 ms.

Four new pairs used the **same prototype executable**, switching only
the early draw. Pair order was reversed for the first two pairs and
then repeated in the original order. Completed time went from 4.708 to
4.526 ms. Individual changes were −6.2%, +1.6%, −0.01% and −10.3%.
The earlier simulation increase also reversed, from 2.513 to 2.421 ms.
All 12 shots, ragdoll counts, block endpoints, travel, visibility and
cache counts matched.

These measurements do not support a repeatable 16% penalty. The original
runs have no per-process load or clock samples. Ten-minute machine totals
cover both members of both pairs. They cannot establish whether a
background workload caused the difference.

## Other workloads with the wind change alone

The standard viewer ran once per build without firing on the lighter
street and forest routes. These launches retained the benchmark checks
and CSV profiler. Both used eight zombies. This single pair per route
checks whether the gust stall also decreased away from combat.

| Route | Completed ms before → after | CPU work | GPU | Presentation | Peak CPU at gust |
|---|---:|---:|---:|---:|---:|
| Street | 2.936 → 2.944 | 2.577 → 2.650 | 2.732 → 2.764 | 0.348 → 0.285 | 25.17 → 4.48 |
| Forest | 3.749 → 3.425 | 3.682 → 3.361 | 3.353 → 3.132 | 0.057 → 0.054 | 18.25 → 6.13 |

All 32 pre-HUD color and depth pairs matched, as did travel and actor
counts. The final street screenshots differed by at most one 8-bit level.
Street draw counts varied by three town draws over one 96-frame
block. Counts in that block also varied between earlier launches of the
unchanged game. The two street profiles missed two and one GPU samples
respectively. Both builds had a separate slow CPU frame before the wind
started on each route. Street frame 464 took 34.9 versus 33.6 ms and
forest frame 238 took 34.1 versus 32.1 ms. The forest GPU interval one
frame earlier was 15.3 versus 27.9 ms. The [follow-up investigation](crowd-depth-2026-12-27.md)
traced both pauses to the first depth-only draw of nearby zombies.

The [20 fixed views](../../tests/outdoor_views.txt) used three rounds of
48 frames with building appearance, world shading and distant scenery
caching. All geometry counts and images matched. Completed time averaged
2.666 → 2.658 ms overall, 2.657 → 2.656 ms in daylight and 2.679 →
2.661 ms at night. These static views and the open crowd below are
controls without active wind debris.

## Open crowd with 100,000 actors

The [open crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
exposed a separate slowdown even though it never drew wind debris.
With just the wind change, two idle pairs averaged 6.117 → 5.968 ms,
but four moving pairs averaged 22.763 → 23.313 ms. CPU preparation
rose from 6.57 to 6.85 ms. The actor renderer object was byte-identical
between builds. Repeating with fresh copies of each executable gave
22.59 → 25.21 ms, with a much wider spread in preparation. This fixture
has [known sensitivity to code placement](crowd-code-pages-2026-12-19.md).
We did not establish the cause of the variation in these launches.

The existing [moving actor loop](../../src/zombie_renderer.cpp) prefetches
the output transform and world bounds 12 updates ahead. The final build
also prefetches the two lines holding the source transform and animation
clock, plus the local pose bounds. In exploratory runs, fetching only
the source or only the bounds took 22.95 and 23.79 ms respectively.
Fetching both took 21.48 ms against 22.97 ms for the control. This is
a separate CPU change. It leaves the draw order and actor data unchanged.

For the final comparison we ran four alternating pairs per workload.
The first two used the same binaries each time. The last two used
independent, byte-identical copies for each launch. Each launch measured
six rounds of 64 frames at 1280 × 720, with 100,000 actors submitted in
ten draws and six million triangles per frame. Metadata and all 12
capture pairs matched. The moving case scripts transforms and animation
clocks without running pursuit AI.

| Milliseconds per frame | Idle, 718ed800 → final | Moving, 718ed800 → final |
|---|---:|---:|
| Completed | 5.950 → 6.021 | 23.033 → 21.514 |
| CPU work | 5.596 → 5.680 | 22.758 → 21.267 |
| CPU preparation | 0.002 → 0.002 | 6.775 → 5.353 |
| CPU rendering | 5.591 → 5.675 | 10.662 → 10.636 |
| CPU simulation | 0.004 → 0.003 | 5.320 → 5.278 |
| GPU | 3.953 → 4.022 | 8.076 → 8.365 |
| Presentation | 0 → 0 | 0 → 0 |

Moving frame time fell by 1.24–1.77 ms in every pair despite a higher
mean GPU interval. Idle frame time rose by 0.071 ms on average, with
pair differences of +0.253, −0.002, −0.014 and +0.048 ms. The idle
workload exercises neither the new prefetch nor the debris draw. The
small difference is inconclusive.

## Reproduction

Compare Release builds of `718ed800` and this change. For the wind-only
variant, keep `src/zombie_renderer.cpp` at `718ed800`. Use the
[seeded gunfire procedure](affine-transforms-2026-12-26.md#reproduction)
and [combat settings](combat-hitches-2026-12-26.md#reproduction). Launch
fresh processes, alternate which build runs first and retain the same
driver and asset caches. The test machine used a Ryzen 5 7535HS, integrated
Radeon 660M, Mesa 24.2.8 radeonsi and GCC 14.2 with `-O3 -DNDEBUG`.
The map and assets are the same as in the combat run.

For timing, omit only the call to `walk->sample` in the temporary replay
entry point. Keep the eight 96-frame timed blocks and the original
completion waits. Average the eight `WALK_BLOCK` times. Use
`--frame-profile FILE` for asynchronous GPU intervals. Index by the
one-based CSV frame number. CPU time is work plus presentation. Measure
each run's maximum over frames 874–877. Also run without the CSV, then
with `--replay` to enable the interactive recorder in a hidden window.
Record wall time around the GPU timers at the start of rendering and
around the work from preparation to presentation. Store samples in memory
until after the loop. The hidden runs exclude display swap and VSync.

For correctness, leave the original image checks on and separately
read color and depth before the weapon and HUD at one-based frames
1, 2, 157, 757, 873, 874, 875, 881, 931, 973, 1021 and 1080. Exclude
those two launches from timing. All 28 frame pairs matched in both
buffers. The final screenshots including the HUD differed by at most
one 8-bit level. The [atmosphere regression](../../tests/test_atmosphere_renderer.cpp)
also checks first allocation, resize, GL state, calm weather, first-gust
geometry, color and depth against a renderer configured after allocation.
