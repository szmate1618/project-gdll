# Shop portals and sidewalk visibility on Radeon 660M

This experiment compares two precomputed visibility methods with the game's
default indoor whole-wall culling at `b4f63b8`. The map is Gödöllő, the driver is Mesa
24.2.8, and all timings include completion of the GPU work. The prototypes
live in the benchmark target.

**Verdict.** The indoor graph paid off most when the camera saw outdoors through
two successive openings. It saved 0.44 ms with direct rendering and 0.21 ms
with the saved 250 m cache. Looking straight through one window gave no
consistent improvement. The street bake saved 0.04 ms with direct rendering
and 0.01 ms with the saved settings. That puts a city-wide bake below the
indoor graph in priority on this hardware.
The [follow-up on connected rooms](connected-room-portals-2026-11-18.md) measures
the on-demand policy subsequently enabled in the game.

## Complete game results

| Camera | Scenery | Current ms | Trial ms | Paired saving ms | Faster intervals | Mean town draws, current → trial |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Interior door, second room, exterior window | 720p direct | 4.693 | 4.266 | +0.437 | 10/12 | 1524.1 → 857.5 |
| Interior door, second room, exterior window | 540p, 250 m cache | 3.446 | 3.236 | +0.209 | 11/12 | 62.5 → 41.8 |
| Oblique shop window | 720p direct | 3.920 | 3.509 | +0.502 | 11/12 | 1257.2 → 747.9 |
| Oblique shop window | 540p, 250 m cache | 2.883 | 2.816 | +0.104 | 7/12 | 52.2 → 31.8 |
| Straight shop window | 720p direct | 3.249 | 3.332 | -0.065 | 5/12 | 857.5 → 632.1 |
| Straight shop window | 540p, 250 m cache | 2.394 | 2.398 | -0.004 | 6/12 | 31.8 → 28.1 |
| 12 m sidewalk walk | 720p direct | 3.235 | 3.153 | +0.036 | 9/12 | 1189.3 → 1000.3 |
| 12 m sidewalk walk | 540p, 250 m cache | 2.334 | 2.328 | +0.013 | 8/12 | 48.2 → 41.3 |

For the two-opening view, the middle half of paired savings was 0.16–0.63 ms
without the cache and 0.07–0.30 ms with it. At the oblique window the saved
preset varied more, from a 0.07 ms loss to a 0.14 ms gain over the middle
half. For the street walk with the saved preset that interval ran from a
0.009 ms loss to a 0.037 ms gain.

## What the bake proves

**Shop.** The actual opaque, two-sided masonry and streamed partitions divide
the shop into eight convex cells. For each shared face the baker subtracts
connected opaque sheets and triangulates the remaining openings. Small plane
errors enlarge the openings. Doors in any hinge position and transparent
windows can transmit sight. A 12×8 screen mask travels from the camera cell
through successive openings. Incoming paths are combined at each cell.
A tile can hide exterior scenery only when every route out of the building
is blocked. The camera keeps all scenery up to the farthest building depth.
Close and grazing faces pass rays conservatively. The graph has 36 interfaces
and 204 aperture triangles. Its exterior visibility result applies to town
geometry and vegetation. Furniture, characters and shadow maps follow their
existing render paths.

**Street.** Each of two sidewalk stretches has four adjoining eye cells, each
2 m wide, 4 m long and 0.8 m high. Each cell tests up to 96 triangles or convex
triangle pairs from opaque detailed facades. A complete draw bound has to lie
behind one physical patch and inside its shadow from all eight eye corners.
This certifies every eye position inside the cell, including after a camera
turn. At runtime the renderer looks up hidden batches and individual sources.
A source within a combined draw can be suppressed individually only when
the renderer actually submits it individually.

The dense street cells certified 268–490 of 4,337 camera batches or individual
BVH items and 12,294–15,913 of 79,560 original source bounds. On the second
block those ranges fell to 16–29 items and 561–1,131 sources. Many certified
bounds were already outside the current view. Both bakes use live occluders
throughout the eye region and exclude movable, cutout and transparent
blockers. The shop bake took 0.022 seconds and the eight sidewalk cells took
7.74 seconds together. The combined JSON was 395,331 bytes. The runtime street
masks use about 655 KiB.

## Measurement

The standalone fixed-step game advanced by 1/60 second per frame, with a
furnished shop, loaded outdoor scenery, physics, HUD and one distant idle
zombie. Indoor tests used the standing first-person player. The outdoor test
moved the game camera 12 m along the sidewalk. Each of two launches replayed
the same timeline, with the A/B order reversed. Each launch settled for 120
frames, then warmed each block for 32 frames and measured 96. Reported savings
are medians of the 12 same-interval differences, positive when the prototype
was faster. The individual time columns are medians and can differ slightly
from the paired saving. Display swap and audio were off.

The 960×540 configuration used a copy of the saved graphics settings with a
1920×1200 HUD, 250 m distant scenery, shadow casters off and highest actor
detail skipped. The 1280×720 configuration used direct rendering. The
renderer-only benchmark also exercised a 500 m cache for comparison with
earlier trials. Each renderer route used six balanced orderings and 96 timed
frames per mode per ordering. GPU workloads ran sequentially.


The first cached implementation gathered town draws again after preparing the
far cache. In complete game frames at the saved preset, this cost 0.063 ms at
the shop window and 0.040 ms on the sidewalk, relative to the current renderer
(median paired differences). The final implementation reuses the original
camera list and tests eligible live draws after the near/far split. Far-cache
captures use the original camera list.

## Renderer checks

These measurements isolate the rendered scene at 1280×720. Each entry is the
median paired saving in milliseconds, followed by the number of faster rounds.
The complete game results above include simulation, HUD and frame scheduling.

| Camera | Direct | 500 m cache |
| --- | ---: | ---: |
| Two successive openings | +0.490 (6/6) | +0.107 (6/6) |
| Oblique shop window | +0.411 (6/6) | +0.109 (5/6) |
| Straight shop window | +0.095 (5/6) | +0.028 (6/6) |
| Opening shop door | +0.231 (6/6) | +0.025 (5/6) |
| Crossing the shop threshold | +0.046 (5/6) | -0.017 (1/6) |
| 12 m sidewalk walk | +0.057 (6/6) | -0.012 (2/6) |
| 24 m walk across the bake boundary | +0.032 (6/6) | -0.013 (2/6) |
| Second street block | +0.022 (5/6) | +0.008 (4/6) |

The graph restricted 96 of 96 frames through the two openings in each round.
The open entrance crossing used it on 21 frames, then the player could see
outdoors directly. The 24 m street walk used a baked cell on 57 frames.
On the second street block the mask removed no submitted town draws on the
direct route. Its timing variation gives a control for small differences.

Across 19 routes and both cache configurations, all 608 sampled renderer
comparisons matched byte-for-byte in RGB and exactly in float depth. Sixteen
independently matched full-game checkpoints also had identical scene RGB and
depth. These included the interior doorway and exterior window in the same
line of sight. The native routes also exercised moving doors, the transition
out of the shop, an apartment stair, an aerial view and an open clearing.

In the open-area control all 18 blocks rendered 100,000 zombies, 10 crowd
draws and 6,000,000 crowd triangles. All three screenshots matched. Median
completed times were 11.87 ms for the current renderer, 11.76 ms with the
shop policy and 11.86 ms with the sidewalk policy. The scene has no baked
building or sidewalk.

The map SHA-256 was `b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
The local run directory was `build/benchmarks/visibility-graphs-lN9UjuVh`.
It contains per-round CSVs, full-game fixed-step drivers and scene readbacks.
The renderer and crowd trials can be rerun using the
[benchmark commands](../BENCHMARKS.md#baked-shop-portals-and-sidewalk-visibility).

The Release build succeeded. Both new Python geometry tests passed. CTest
passed 348 of 354 tests. The six failures also appear in the earlier
`exterior-chunks-PpXCkmRe` full suite and its clean-build control. They are
`viewer_acoustics`, `multiplayer_sounds`, `multiplayer_campaign_sessions`,
`multiplayer_game_menu`, `multiplayer_client_weapons` and
`multiplayer_client_display`.
