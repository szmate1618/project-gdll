# Scenery group sizes and SIMD visibility

**SIMD works independently of the atlas.** On the street turn, processing
eight bounding boxes together saved 50–87 microseconds of CPU visibility
work per frame. The benefit remained with caching disabled. The change in
completed frame time was much smaller and went in both directions.
In the full gameplay walk the current cache gained **1.4%** with AVX2.
The [next experiment](cached-visibility-2026-12-12.md) skips redundant
visibility checks for cached geometry with each renderer.

**A hierarchy helps most when a large group straddles the live area.**
In the 540p forward run it reduced mean frame time by 15% relative to
fixed 512 m groups. The current cache still finished that path faster.
The hierarchy also changed which details survived motion. These were
experiments outside the game at revision `5326f7d`. The [in-game atlas](../DISTANT_SCENE_CACHE.md#texture-atlas) uses fixed groups.

## Gameplay result

The 960×540 walk used the 250 m cutoff and 100 actors. Six launches
rotated all six combinations through the same 24 blocks. Each mode
rendered 2,304 timed frames after warm-up. Poses, distance traveled and
visible actor counts agreed in every block. The player moved only
7.28 m during the timed intervals. Nearby buildings obscured much of
the skyline, so this is a useful CPU test and a poor test of distant
image quality.

| Scenery | Game ms, scalar → AVX2 | CPU render ms, scalar → AVX2 | Time saved | Faster blocks |
|---|---:|---:|---:|---:|
| Current cache | 3.736 → 3.685 | 1.297 → 1.240 | 1.38% | 20/24 |
| Fixed 512 m | 3.425 → 3.344 | 1.017 → 0.940 | 2.37% | 20/24 |
| Hierarchy | 3.430 → 3.378 | 1.019 → 0.961 | 1.51% | 19/24 |

Fixed groups with AVX2 had the lowest mean. The hierarchy won 12 of
24 blocks against fixed groups with either CPU path. It needed 509
tile updates against 475 for fixed groups. Neither ran out of space.
I would evaluate SIMD independently for the current renderer and keep
the hierarchy experimental until its forward-motion artifacts improve.

## What SIMD accelerates

The shared [visibility index](../../src/visibility.cpp) groups objects in
a tree. A camera can accept or reject a whole branch in one test. Near
the edges of the view it may have to check the individual objects in a
leaf. The experiment uses AVX2 for eight such checks at a time, keeping
the same bounds, 1 cm tolerance, optional horizontal range and output
order. It gathers the existing bounds by object ID and handles leftovers
with scalar code. Fully classified branches and region queries retain
their original paths.

The code depends only on the visibility API. It can run with any of the
three renderers below. Refresh scheduling, drawing into textures and
reading pixels back from the atlas are separate work.

| Street turn | Scenery | Visibility µs, scalar → AVX2 | Completed ms, scalar → AVX2 |
|---|---|---:|---:|
| 540p | Cache off | 165.1 → 92.5 | 1.470 → 1.454 |
| 540p | Current cache | 166.5 → 116.2 | 1.076 → 1.075 |
| 540p | Hierarchy | 167.9 → 107.3 | 0.982 → 0.989 |
| 1080p | Cache off | 234.4 → 147.2 | 6.833 → 6.851 |
| 1080p | Current cache | 271.6 → 192.5 | 6.698 → 6.683 |
| 1080p | Hierarchy | 248.9 → 171.7 | 6.371 → 6.395 |

Visibility time includes the rest of the instrumented index queries.
It overlaps GPU work and cannot simply be subtracted from the frame.
The 540p hierarchy spent about 20 µs choosing and committing atlas
groups, versus 168 µs in shared visibility queries. Vectorizing only
the atlas selection loop would have little room to help on this route.

A separate trial skipped planes that already contained an entire leaf
on coherent camera queries. With the current cache at 540p this took
148 µs alone and 111 µs together with AVX2. I would keep the two
changes separate. An engine implementation would need portable scalar
dispatch, an x86 AVX2 and POPCNT check and tests for plane hints and
boundary cases. The benchmark requires those instructions for SIMD runs.

## How to choose group sizes

Use the [compact atlas](runtime-impostors-2026-12-12.md#compact-screen-space-prototype)
with one color and depth image per selected group. Build parent groups
from the same 128 m source cells so each building batch, terrain chunk or
mapped tree has one owner. Keep forest volumes separate. A visible branch
draws its parent or its selected children. If a usable tile is missing,
draw that group's geometry live. This avoids drawing parent and child
images over each other.

I tested groups from 128 m to 2,048 m. For the main comparison I chose
256, 512 and 1,024 m. The rules are as follows.

1. Split a group if its nearest point is inside the live or detail
   distance. This lets distant children use the cache while the nearest
   children stay live.
2. Also split when the approximate width exceeds 240 pixels. Estimate
   it as focal length in pixels times cell width divided by distance to
   the nearest point of the bounds. Rejoin below 192 pixels to avoid
   flipping sizes when the camera moves slightly.
3. Stop at 256 m. Retain the previous refresh policy of 6 pixels of
   estimated error before depth correction, 8° of viewing direction
   change, up to 8 updates and a soft 131,072 texel budget per frame.
   The same 16 MiB atlas and 4 MiB scratch space serve all levels.
   This counts GPU textures only. The prototype duplicates source lists
   for parent nodes on the CPU.

## Movement and image quality

These are separate scalar runs. Times are mean completed milliseconds
per frame. The last column gives the percentage of screen pixels where
any RGB channel differed from live rendering by more than 32 out of 255.
Lower is better. The clear skyline exposes errors that street buildings
can hide.

| Skyline motion | Current cache | Fixed 512 m | Hierarchy | Large differences, fixed → hierarchy |
|---|---:|---:|---:|---:|
| 540p stationary | 0.660 | 0.631 | 0.642 | 1.43% → 0.61% |
| 540p walking and turning | 0.748 | 0.678 | 0.644 | 2.12% → 2.04% |
| 540p sideways at 24 m/s | 0.640 | 0.627 | 0.643 | 1.80% → 1.34% |
| 540p forward at 26 m/s | 0.629 | 0.794 | 0.674 | 1.97% → 2.36% |
| 540p turning at 180°/s | 0.917 | 0.712 | 0.701 | 0.78% → 1.06% |
| 1080p walking and turning | 3.317 | 3.190 | 3.089 | 0.44% → 0.48% |
| 1080p sideways at 24 m/s | 3.458 | 3.615 | 3.507 | 0.29% → 0.31% |
| 1080p forward at 26 m/s | 3.536 | 3.684 | 3.519 | 0.47% → 0.59% |
| 1080p turning at 180°/s | 3.958 | 3.365 | 3.381 | 0.17% → 0.18% |

During forward travel at 540p, live town draw calls fell from 56 to 31
per frame while tile updates rose from 0.58 to 0.72. Splitting only
near the live boundary down to 128 m gave almost the same time (0.673 ms)
but more large differences (2.47%). At 1080p the hierarchy improved the
mean while GPU p95 rose from 6.05 to 6.67 ms.

In a longer 540p stress test the camera moved 48 m/s sideways and 12 m/s
forward while turning through a 110° arc. Over 600 measured frames the
hierarchy changed split decisions four times, redrew 1,232 tiles and
needed six live group fallbacks. Fixed groups redrew 975 tiles and needed
33 fallbacks. Average frame times were 0.595 ms for the current cache,
0.613 ms for fixed groups and 0.579 ms for the hierarchy. Large differences
were 3.26%, 1.76% and 1.81% respectively.

## Checks and limitations

The visibility tests passed with the original code, plane skipping,
AVX2 and both together, compiled independently of the renderer. In
untimed map replays every optimized leaf was also checked for the exact
visible IDs in scalar order. The hierarchy checked that every visible
leaf had one owner, with no gaps or duplicate groups. The short SIMD
runs matched all 54 final image pairs byte for byte. All 96 paired
gameplay samples had identical color and depth hashes.

The long run exposed a tile-edge sampling bug in the experimental shader.
One warm-up comparison differed by one in the count of pixels above the
error threshold. Filling unused atlas space with magenta instead of black
changed 78 of 624 frame hashes on **both** CPU paths. Clamping the first
texture read to the tile's half-texel inset, as for the second read,
eliminated every mismatch. Use that clamp for further experiments.
The tables above use the original shader. A repeat of the long test
with the fix took 0.603 ms for current, 0.626 ms for fixed and 0.587 ms
for hierarchy. The large-error percentages were unchanged to two decimals.

The [100,000-actor control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
retained six million triangles, ten draws and identical screenshots.
Separate stock and experimental launches averaged 9.28 and 10.21 ms.
Alternating the modes inside one executable for six rounds gave 9.53 ms
for current, 9.55 ms for current with AVX2 and 9.57 ms for hierarchy
with AVX2. The open field had no cached scenery and no eight-object
packets. The separate-launch difference cannot be attributed to SIMD.

## Reproduction

One Ryzen 5 7535HS with integrated Radeon 660M, Mesa 24.2.8, reversed
FP32 depth and the water-enabled town map. Camera motion advances at
60 Hz. Both profiles used 24 warm-up frames per block. The 540p tests
used a 250 m cutoff, no shadows or ambient occlusion and skipped the
highest detail. The 1080p renderer tests used a 1 km cutoff, object
shadows, ambient occlusion and full detail. The different profiles
prevent isolating resolution as a variable.

Group sizes used four rounds of 120 frames at 540p. SIMD used five.
Both used three rounds of 96 at 1080p. The long test used three rounds
of 600. Timings include a final GPU completion wait. GPU percentiles
use timestamp queries. Image comparisons used separate replays of the
same poses after warm-up. The 1080p runs exclude gameplay simulation.

Local files are under `build/benchmarks/atlas-tree-4QXoa5nq/` outside
version control. Open `compare.html` for the same-pose slider.
`experiment-source.zip` contains the benchmark overlays and instructions.
`measurements.zip` contains the timing and image error data.
