# Skipping visibility checks for cached scenery

The current cache can skip more CPU work without acquiring an atlas.
The strongest simple change was to restrict terrain and road searches
to the area around the **last capture**. The atlas can skip more because
it tracks exactly which groups have usable images.

## Gameplay result

The 540p walk saved **0.077 ms per frame with the current cache** and
**0.141 ms with the fixed atlas**. Each pair isolates the cost of
finding live objects. The atlas itself still approximates the view and
has the [image quality tradeoffs](atlas-hierarchy-2026-12-12.md#movement-and-image-quality)
measured separately.

| Cache | Game ms, before → after | CPU render ms | GPU p95 ms | Time saved | Faster blocks |
|---|---:|---:|---:|---:|---:|
| Current | 3.662 → 3.585 | 1.243 → 1.164 | 4.310 → 4.027 | 2.10% | 17/24 |
| Fixed 512 m atlas | 3.357 → 3.215 | 0.959 → 0.778 | 3.552 → 3.498 | 4.21% | 21/24 |
| Fixed atlas with AVX2 | 3.327 → 3.198 | 0.907 → 0.767 | 3.524 → 3.478 | 3.88% | 21/24 |

With the atlas filtering in place, adding AVX2 saved another 0.54% on
average and won 14 of 24 blocks. The benefits overlap because fewer
objects reach the vectorized part of the query. The fastest combination
took 10.8% less time than the improved current cache on this route.

I would take the simple terrain changes first. They fit the existing
renderer and require no new GPU textures. For a future atlas I would
include the visibility change from the outset. Neither version reliably
reduced completed frame times in the GPU-heavy tests below.

## What changed in each experiment

The current renderer already limits tree queries and drops distant
building batches during reuse. The experiment adds three shortcuts.

1. Recheck the last distant terrain chunk against the current view,
   distance and forest range. If it still qualifies, it proves that the
   view needs a cache pass. Otherwise search the index as usual.
2. When capture and live rendering share the same unrestricted camera
   list, collect the nearby chunks during capture. Use that list only
   for the second pass of the same frame.
3. During reuse, query chunks inside the horizontal capture radius,
   then keep the existing three-dimensional test. A chunk crossing
   the boundary stays live. Clipped forest views keep their ordinary
   path. The optional foreground occlusion path keeps its cube query.

The atlas needs a different rule. A distant group can lack an image
after a turn, an eviction or a missed refresh. Once the atlas chooses
which images to draw, mark the remaining visible groups as live. The
prototype maps each owner to bits in the leaves of the existing visibility
trees. A group changing state updates just its bits and ancestor counts.
A zero count skips the whole branch. Mixed leaves return the surviving
IDs in original order, preserving depth ties and tree ordering.

Unowned sources remain eligible. Only batches with compatible bounds
and detail rules use the shortcut. Forest detail and shadow queries
remain independent. In the hierarchy, an active parent accounts for
its descendants. Both atlas paths use the tile-edge clamp from the
[previous experiment](atlas-hierarchy-2026-12-12.md#checks-and-limitations).

## Renderer timings

Each pair uses the same camera and rendering policy before and after
the visibility change. The street camera walks at 1.5 m/s and turns
at 40°/s. The longer path crosses groups while sweeping through 110°.
Visibility is CPU time in the instrumented spatial index queries.
It excludes atlas scheduling and the final filtering and drawing.
Completed time includes waiting for the GPU at the end of each block.

| View | Cache | Visibility µs | Completed ms |
|---|---|---:|---:|
| 540p street | Current | 171.5 → 123.4 | 1.072 → 1.083 |
| 540p street | Current with AVX2 | 114.6 → 83.3 | 1.067 → 1.073 |
| 540p street | Fixed atlas | 174.9 → 63.5 | 0.987 → 0.982 |
| 540p street | Fixed atlas with AVX2 | 112.4 → 56.0 | 0.982 → 0.987 |
| 540p long path | Current | 140.8 → 98.1 | 0.595 → 0.596 |
| 540p long path | Fixed atlas | 151.1 → 62.3 | 0.624 → 0.629 |
| 540p long path | Hierarchy with AVX2 | 96.7 → 52.6 | 0.594 → 0.593 |
| 1080p street | Current | 272.3 → 224.4 | 6.722 → 6.713 |
| 1080p street | Fixed atlas | 260.0 → 162.5 | 6.447 → 6.391 |
| 1080p forward | Current | 230.8 → 190.0 | 3.580 → 3.629 |
| 1080p forward | Fixed atlas | 246.7 → 165.4 | 3.764 → 3.778 |

For the current cache at 540p, limiting the chunk query alone took
139 µs. Reusing the same-frame selection alone took 157 µs. Rechecking
the last distant chunk alone took 162 µs. An extra building subtree
test took 173 µs versus 172 µs for the original. Checking for mixed
ownership and expanding walls consumed its savings. I left that
test out of the three-shortcut version.

For the 512 m atlas, mapped trees alone reduced query time to 121 µs,
terrain and road chunks alone to 145 µs and buildings alone to 159 µs.
With all filters, the mean number of individual bounds tested fell
from 4,388 to 675. The indexes emitted 658 IDs instead of 15,669,
including intermediate query results. These counts describe CPU work.
The renderer submitted the same geometry and refreshed the same tiles.

## Verification and scope

- The six 3,000-frame launches used fixed-step walking, 100 actors and
  six rotated treatments. Each treatment saw all 24 blocks of the same
  route, with 24 warm-up and 96 measured frames per block. Poses,
  distances and visible actor counts agreed. All 96 paired gameplay
  color and depth samples matched. The current cache refreshed 553
  times in both modes. The fixed atlas updated 475 tiles in each mode.
- The atlas lazily builds per-index owner lists and masks. The logged
  data structures used about 541–562 KiB for the fixed atlas on this
  walk. This estimate excludes allocator overhead and the original
  scene and atlas data. Timing excludes first-use setup after warm-up.
- Untimed checks compared each accelerated query with the original
  ordered IDs after filtering. The current cache also checked the exact
  live chunk list. Across all map comparisons, 11,040 paired color
  frame hashes agreed with the respective original modes, including
  cold starts. All 60 paired final image files matched byte for byte.
  The checks compare each cache against itself with the change disabled.
- The 100,000-actor control submitted six million triangles in ten
  draws and matched the reference screenshot. Six alternating rounds
  averaged 9.45 ms for current, 9.54 ms for improved current and
  9.69 ms for the filtered AVX2 atlas. This open field has no distant
  scenery to reuse. There was no speedup in this control.

Tests ran on revision `5326f7d` using a Ryzen 5 7535HS, integrated
Radeon 660M and Mesa 24.2.8. The water-enabled map used reversed FP32
depth at noon. The 540p renderer runs used a 250 m cutoff, no shadows
or ambient occlusion and skipped the highest detail. The 1080p runs
used a 1 km cutoff, object shadows, ambient occlusion and full detail.
The short comparisons used four rounds of 120 frames at 540p and
three of 96 at 1080p. The long test used three rounds of 600 and
covered live fallbacks and hierarchy changes. Extra single rounds
covered forest, clearing, aerial, overview and shoreline cameras.

These measurements predate integration. The local directory
`build/benchmarks/atlas-visibility-Xal6uu8H/` contains the separate
`current-cache.patch`, the overlays and instructions in
`experiment-source.zip`, and the CSVs in `measurements.zip`.
The patch has no atlas or SIMD requirement. See the [current settings](../DISTANT_SCENE_CACHE.md) for the integrated version.

## Integrated renderer check

The integrated viewer ran the same 3,000-frame fixed-step walk at frozen
noon with 100 nearby actors, water enabled and audio off. It used the
960×540 profile above, a 250 m cutoff and automatic AVX2 dispatch.
Each launch measured 24 blocks of 96 frames. The atlas ran first in
the first pair and second in the repeat. The repeat includes the final
weather invalidation and tile allocation changes. The 48 sampled color
and depth pairs matched across launches of each mode.

| Launch order | Single image, ms/frame | Atlas, ms/frame | Lower atlas frame time |
|---|---:|---:|---:|
| Atlas first | 3.544 | 3.239 | 8.6% |
| Single image first | 3.577 | 3.353 | 6.3% |

The atlas won 23 of 24 blocks in each pair. The single image refreshed
on 552 of 2,304 measured frames. The atlas updated at least one group
on 153 frames. A single frame can update multiple tiles.
The two pairs cover one route on one integrated GPU. They do not measure
the gain from SIMD alone or predict performance at the default 1 km cutoff.

The [map benchmark](../BENCHMARKS.md#experimental-distant-scenery-cache)
with final arguments `1 96 overview atlas` used 1280×720 and the 1 km
cutoff. In the stationary view all 88 visible groups reused their tiles
after warmup. The walk-turn and fast-turn views averaged 0.6 and 2.5
updates per frame. In the final images, 0.57%, 1.24% and 0.67% of pixels,
respectively, differed from direct rendering by over 32 in any 8-bit RGB
channel. These snapshots cannot measure temporal shimmer.

The open-area control drew 100,000 actors in 10 calls and 6 million
triangles in each round. The cache stayed inactive and the screenshot
matched the prior control. The local runs are under `integrated/` in
the experiment directory.
