# Terrain horizon with distant scenery, 2026-12-10

The strongest result was in the forest. The optimized cache reduced
gameplay frame time there by **4.5% at 250 m** and **2.3% at 500 m**.
In a separate rendering test, it improved all 16 fixed forest rounds.
Walking in the clearing also improved at both distances, though the
static view was less consistent. The crowded street showed no reliable
gain. The optimization is enabled with terrain horizon culling in the
viewer and graphical client. It leaves saved graphics preferences intact.

## First-person gameplay

The table shows mean completed milliseconds per frame. Positive savings
mean less time with the optimization enabled. The last two columns show
mean building batches rejected by terrain and total draw calls per cache
refresh. Several batches can share one call.

| Cache | Route | Original cache | Optimized cache | Saved | Faster intervals | Rejected batches | Capture calls |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 250 m | Forest | 4.317 | 4.123 | +4.5% | 7/8 | 902 | 928 → 684 |
| 250 m | Clearing | 2.870 | 2.769 | +3.5% | 8/8 | 341 | 628 → 525 |
| 250 m | Street | 4.392 | 4.467 | -1.7% | 8/16 | 50 | 457 → 436 |
| 500 m | Forest | 4.180 | 4.085 | +2.3% | 6/8 | 934 | 916 → 664 |
| 500 m | Clearing | 2.959 | 2.767 | +6.5% | 7/8 | 370 | 614 → 521 |
| 500 m | Street | 4.538 | 5.054 | -11.4% | 5/16 | 28 | 439 → 426 |

All 128 matched scene samples agreed exactly in color and depth before
overlays, including refresh and reuse frames. The paired runs also matched
in travel, end positions, visible zombie counts and foreground town calls
for all 64 intervals. The largest channel difference in the final
HUD-composited images was 2 out of 255. The ten focused tests covered the ridge proof,
cache boundary movement, all three depth conventions and existing
building, tree, forest, shadow, occlusion, terrain and presentation paths.

### Street variability

The 250 m street was 2.0% and 1.4% slower in the two pairs. The 500 m
street swung from 2.8% faster to 24.7% slower. All eight intervals in
the last optimized launch were slow despite identical rejection and
draw counts to the first optimized launch. The table retains both pairs.

To reduce the effect of changes between launches, I made a separate
instrumented copy of the viewer entry point and linked it with the same
Release libraries. In each measured block it used four 24-frame intervals
in off/on/on/off order, reversing the sequence every block. A second launch
inverted every setting so each simulation interval ran once in each mode.
Each interval included six refreshes and ended with GPU completion.
These extra fences make this a separate diagnostic.

| Cache | Alternating off (ms) | Alternating on (ms) | Saved | Faster blocks |
| --- | ---: | ---: | ---: | ---: |
| 250 m | 4.779 | 4.574 | 4.3% | 5/8 |
| 500 m | 4.957 | 4.926 | 0.6% | 4/8 |

All 32 additional paired pre-overlay samples matched. The 24.7% slowdown
did not repeat. The cause of the difference between launches is unknown.
The street results are too variable to predict a speedup there.

## Which step helped?

The [render-only comparison](../BENCHMARKS.md#cached-terrain-horizon)
runs four modes in one process. It changes the horizon setting on known
refresh and reuse frames and checks the actual refresh schedule. Capture
only tests the terrain crossing during a refresh. Reuse only limits the
building query on the intervening frames. Both is the normal optimized
path. All four columns are mean completed milliseconds per frame.

| Cache | View | Off | Capture only | Reuse only | Both | Saved | Faster rounds |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 250 m | Forest | 2.298 | 2.239 | 2.268 | 2.239 | +2.6% | 8/8 |
| 250 m | Clearing | 1.363 | 1.344 | 1.364 | 1.380 | -1.3% | 4/8 |
| 250 m | Street | 1.101 | 1.100 | 1.110 | 1.097 | +0.4% | 4/8 |
| 250 m | Street turn | 1.063 | 1.059 | 1.066 | 1.053 | +0.9% | 3/4 |
| 500 m | Forest | 2.217 | 2.180 | 2.204 | 2.152 | +2.9% | 8/8 |
| 500 m | Clearing | 1.351 | 1.335 | 1.356 | 1.343 | +0.6% | 7/8 |
| 500 m | Street | 1.075 | 1.080 | 1.083 | 1.079 | -0.4% | 3/8 |
| 500 m | Street turn | 1.032 | 1.024 | 1.033 | 1.027 | +0.5% | 2/4 |

The fixed forest improved in every round at both distances. The ridge test
alone accounted for most of the gain there. The street was close to even
both standing still and turning. The fixed clearing changed direction
between profiles. The larger gain in the walking clearing should be treated
as specific to that run.

The first, fourth and ninth views in the outdoor camera file supplied
the forest, clearing and street. Fixed views ran eight balanced rounds
of 120 measured frames per mode. Street turns ran four rounds of 240
frames over 360°. Each block had 60 warmup frames and a GPU fence at
both ends. All 48 paired checks of a fresh and reused image across the
three nonbaseline modes matched in color and depth. These runs exclude
the player, game simulation, HUD and presentation.

## Method

The Release build used the published Gödöllő map and Radeon 660M
(radeonsi, Mesa 24.2.8). Both saved profiles use a 960×540 scene,
maximized display, no shadow casters, the highest detail level skipped and
ambient occlusion off. The viewer used its legacy graphics file with a
500 m cache. The multiplayer client used its shared settings file with a
250 m cache. I copied both profiles into isolated executable directories
and checked their hashes. Neither original was changed.

The [gameplay walk](../BENCHMARKS.md#first-person-gameplay-walk) used the
[three previous routes and populations](outdoor-gameplay-2026-12-10.md#what-ran)
with no display or resolution overrides. Both profiles ran in the standalone
game for a repeatable comparison. Timing includes physics, AI, player
movement, collision, streaming, rendering, overlays and the 1920×1200 HUD.
It excludes startup, audio playback, display swap and network play.
The sun stayed at noon. Nearby actors limited travel to 3.14 m in the
forest and 4.94 m on the street during timed frames. The clearing covered
30.23 m.

Each launch ran 1,080 frames at a fixed simulation step of 1/60 s. After
120 settling frames, eight blocks each warmed up for 24 frames and measured
96 frames with GPU completion at the boundaries. Each block used the
cache for all 96 frames, including 24 refreshes. The baseline uses
`--no-terrain-horizon`. At 250 m the baseline ran first in the
forest and street, and second in the clearing. At 500 m the order was
reversed. The street also ran a second pair at each distance in the
opposite order. Each pair contributes 768 timed frames per setting.
Intervals within a launch share state, so small differences can reflect
run-to-run variation. Actual refresh frequency relative to display frames
depends on the player's frame rate.

## Why the first version changed

The first prototype tested batches just before drawing them into the
cache. It cut the number of capture calls but left the cost of preparing
the full list on every frame. Across the six route and profile comparisons
its mean frame time ranged from 7.5% slower to 4.0% faster. Those pilot
measurements are separate from the results above.

The revised [cache path](../DISTANT_SCENE_CACHE.md#terrain-horizon)
culls whole building batches during visibility selection. A fresh capture
uses only terrain guaranteed to be in the distant pass. A reused image
allows skipping groups wholly outside the live radius around the capture
position. Both steps happen before sorting. The cache keeps its original
refresh cadence, proxy distance and behavior at exposed screen edges.

## Open-field control

The standard 1280×720 open field ran with `--compare-outdoor --distant-cache 1`.
The field has no eligible distant scenery, so the renderer bypassed the
cache. All 36 timed blocks retained 100,000 visible actors, ten draws
and six million camera triangles. All seven screenshots had the same
SHA-256. Mean time was 14.30 ms with all trials off and 13.87 ms with
the horizon switch alone. This is a regression check. The new cache
path did no work in this scene.
