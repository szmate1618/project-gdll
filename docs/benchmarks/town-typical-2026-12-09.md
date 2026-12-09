# Daytime town rendering with the distant cache off

The control is `9930c5d`, including its vehicle and bird warmup. Both Release
builds ran on an AC-powered Radeon 660M with Mesa 24.2.8 at 1280×720. The
map SHA-256 was `b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
View distance, geometry, nearest vegetation filtering, fog and sun shadows
were unchanged.

## Walking and turning at noon

The [previous walk](town-motion-2026-12-09.md#walking-with-the-game-running)
starts on the street and turns twice while walking forward. It includes
the HUD, simulation, physics, 300 active zombies, 1,000 parked cars and
1,152 birds. Audio is off. We used the same local input override and
command line, with each build's shaders and the cache disabled. Launch
order was candidate, control, control, candidate. Each launch had 120
stationary frames followed by 960 moving frames at a fixed 60 Hz simulation
step. Camera positions sampled every 120 frames matched.

| Timer | Median (ms) | p95 (ms) | p99 (ms) | Max (ms) |
| --- | ---: | ---: | ---: | ---: |
| CPU render | 2.883 → 2.254 | 4.906 → 4.579 | 6.066 → 5.468 | 9.818 → 6.365 |
| CPU work | 4.028 → 3.361 | 7.032 → 6.624 | 8.593 → 7.884 | 11.191 → 9.276 |
| GPU | 3.211 → 2.810 | 7.048 → 6.622 | 9.253 → 8.240 | 13.780 → 12.923 |

These are pooled measurements over 1,920 moving frames per build, with
nearest-rank percentiles. CPU work includes rendering, driver waits,
simulation and preparation. GPU timestamps can include gaps in submission.
The timers overlap and exclude presentation. The three previous hitch
points at frames 164, 181 and 249 took 2.8–7.4 ms of CPU work in the new
build. No moving frame exceeded 16.67 ms on either timer. The first frame
still includes warmup and took 794–849 ms of CPU work before and 743–910 ms
after. Final captures differed from the first control by at most three
RGB levels out of 255. The second control differed by up to two.

Individual launches varied considerably. Median CPU work ranged from 3.72
to 4.80 ms before and 2.83 to 3.81 ms after. For a comparison less sensitive
to changes in system load between launches, we also alternated rendering
paths within a process.

Two additional walks switched paths every 30 frames, reversing the starting
path on the second walk. That gave each path the same 960 moving frame
positions. The local harness used the same switches as the fixed-camera
comparison below. Median CPU work fell from 3.831 to 3.511 ms and median
GPU time from 3.341 to 3.075 ms, about 8% each. Median CPU render time
fell from 2.643 to 2.374 ms. Both render timers were faster in 22 of 32
matched blocks. GPU p99 fell from 7.823 to 7.383 ms, although the single
longest GPU sample rose from 9.833 to 10.301 ms.

## Completed frames at four fixed cameras

| Camera | Before (ms) | After (ms) | Faster blocks out of six |
| --- | ---: | ---: | ---: |
| Street | 2.725 | 2.397 | 5 |
| Shop | 2.368 | 2.267 | 6 |
| Path near buildings | 2.165 | 1.883 | 6 |
| Industrial yard | 2.138 | 2.054 | 6 |

The table gives medians of six block averages using the [four camera
positions](daytime-town-2026-12-09.md#completed-frames-at-four-cameras).
A local variant of `benchmark_render_wins` held both vertex layouts in
memory and switched the town shader, tree submission and vertex arrays in
alternating order each round. Both paths shared the same visibility and
tree metadata. Each block used 24 warmup and 128 measured frames, flushing
each frame and waiting for the GPU at the block boundary. This isolates
map rendering from the HUD, simulation and presentation. All four RGB
capture pairs and primitive counts matched. To compare separate builds,
use the [map benchmark](../BENCHMARKS.md#other-isolated-renderer-comparisons)
with the linked camera file and `6 128 day- --throughput`.

## Map and vegetation in motion

The [motion benchmark](../BENCHMARKS.md#experimental-distant-scenery-cache)
used `4 240 town`, with 32 warmup frames per round and a fixed 60 Hz
timeline. Each row has 960 samples per build. The optional 1 km cache
refreshes at 15 Hz. All six captures and the frame-by-frame draw and
refresh counters matched.

| Motion | Cache | GPU median (ms) | GPU p99 (ms) | GPU max (ms) |
| --- | --- | ---: | ---: | ---: |
| Stationary | Off | 2.420 → 2.093 | 4.213 → 3.942 | 9.373 → 6.296 |
| Walking and turning | Off | 2.329 → 2.160 | 3.540 → 3.403 | 18.094 → 16.796 |
| Fast turn | Off | 2.134 → 1.979 | 3.205 → 2.200 | 4.079 → 2.541 |
| Stationary | On | 1.892 → 1.824 | 3.471 → 2.637 | 6.457 → 6.396 |
| Walking and turning | On | 1.924 → 1.870 | 4.181 → 3.894 | 8.055 → 7.905 |
| Fast turn | On | 1.920 → 1.856 | 4.004 → 2.668 | 6.668 → 4.445 |

These separate map runs omit actors, physics, the HUD and presentation.
While walking and turning, CPU render p99 fell from 3.827 to 3.451 ms
with the cache off and from 4.401 to 3.909 ms with it on. The single
largest CPU render times rose slightly, from 4.659 to 4.762 ms and from
6.363 to 7.165 ms respectively.

## Work and storage

The direct outdoor daylight path uses an opaque shader for the leading
terrain mesh when it needs neither masks nor forest clipping. The daylight
town shader omits interior containment tests outside building shells.
Large town meshes with exactly representable RGBA8 colors use 36 bytes per
vertex instead of 48. Other colors retain float precision.

The street view submits 11,041 trees. Its camera instance upload shrinks
from 883,280 to 44,164 bytes per frame. The tradeoff is a static 14.5 MB
GPU texture buffer for all 181,385 trees and shrubs, plus separate CPU
root positions for billboard selection. Devices with a smaller texture
buffer limit retain the streamed path. Shadow passes, moving foliage and
local lighting also use that path.

## Standard controls

The [map benchmark](../BENCHMARKS.md#other-isolated-renderer-comparisons)
with `2 96 all` produced identical RGB captures and geometry counters for
all 15 views, including the forest interiors, old-forest cutoff, clearing,
aerial, town and night scenes. The standard town view's median GPU time
changed from 2.348 to 2.111 ms. At one forest camera (`osm:-6:-5:0`), GPU
p95 rose from 5.076 to 5.179 ms.

The [open-area crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
retained all 100,000 actors, 10 draws and 6 million triangles each round.
Captures matched. Median GPU time changed from 8.041 to 6.947 ms and
median CPU render time from 12.111 to 9.056 ms. This scene has no town or
vegetation. The difference illustrates the variation between separate
launches on this system and cannot be attributed to the town changes.
