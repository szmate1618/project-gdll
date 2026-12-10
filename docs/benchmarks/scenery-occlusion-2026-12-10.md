# Foreground occlusion of distant scenery on Radeon 660M

The five stages together reduced 95th-percentile GPU time by 33.4% at
250 m and 30.6% at 500 m. Completed game frames averaged 2.4% faster at
250 m and 2.6% slower at 500 m. The feature remains opt-in. Wall coverage
alone accounted for almost all the reduction in draw calls on this street.

## Street walk

The [six-order walk](../BENCHMARKS.md#occlusion-of-the-cached-background)
used the local Gödöllő map, a Ryzen 5 7535HS, Radeon 660M, Mesa 24.2.8 and
a GCC 14.2 Release build. The standalone game loop loaded copies of the
multiplayer graphics settings at 250 m and viewer graphics settings at
500 m. Both rendered at 960×540 with a 1920×1200 HUD, disabled shadows
and highest detail skipped. The normal terrain horizon, adaptive refresh,
HUD clipping and early crowd passes remained enabled.

Each profile ran six 3,000-frame launches. The walking controller started
at X −526.465, Z 296.095, facing −90° and turning ±24° in daylight.
The route included 100 outdoor zombies, 1,000 cars and 1,152 birds. Average
visible zombie count was 35.6. The clock advanced at 60 Hz with ordinary
simulation, collision, physics and HUD work. Audio, network sessions and
display swap were excluded. The initial 120 frames and 24 warm-up frames
per block were untimed. Each stage visited the same 24 intervals of 96
frames, giving 2,304 timed frames and 552 refreshes per stage per profile.
Camera positions, travel and visible zombie counts matched across stages.

Each row adds one stage to the previous row. Wins compare the completed
game block with the control in the same interval. Game time includes a
GPU completion boundary. GPU timings are asynchronous and overlap the CPU.
GPU p95 is over all timed frames. Calls are per distant cache refresh.

| Distance | Last stage included | Game ms | Wins / 24 | CPU render ms | GPU ms | GPU p95 ms | Calls |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 250 m | Control | 4.465 | — | 1.635 | 2.755 | 6.284 | 437.3 |
| 250 m | Wall panels | 4.391 | 12 | 1.629 | 2.428 | 4.066 | 148.6 |
| 250 m | Coplanar merging | 4.361 | 14 | 1.617 | 2.501 | 4.310 | 148.2 |
| 250 m | Roof and terrain triangles | 4.484 | 9 | 1.663 | 2.406 | 4.102 | 148.2 |
| 250 m | BVH pruning | 4.443 | 12 | 1.640 | 2.475 | 4.113 | 148.2 |
| 250 m | Adaptive bypass | 4.356 | 16 | 1.591 | 2.433 | 4.187 | 148.2 |
| 500 m | Control | 4.471 | — | 1.684 | 2.774 | 6.188 | 426.3 |
| 500 m | Wall panels | 4.597 | 7 | 1.749 | 2.421 | 4.042 | 141.4 |
| 500 m | Coplanar merging | 4.672 | 9 | 1.791 | 2.569 | 4.376 | 141.1 |
| 500 m | Roof and terrain triangles | 4.512 | 10 | 1.718 | 2.489 | 4.183 | 141.1 |
| 500 m | BVH pruning | 4.513 | 11 | 1.705 | 2.481 | 4.134 | 141.1 |
| 500 m | Adaptive bypass | 4.589 | 8 | 1.735 | 2.536 | 4.292 | 141.1 |

Wall merging increased mean fully covered tiles from 2,704 to 3,232 at
250 m and from 2,633 to 3,140 at 500 m. Roof and ground triangles increased
coverage to 4,800 and 4,644 tiles out of 32,400. The additional tiles
rarely enclosed an entire extra draw range. BVH pruning removed an average
of 16.1 and 15.8 nodes per refresh before selection and sorting. The
adaptive bypass never triggered on the crowded walk, so timing differences
between its row and the BVH row give a sense of run-to-run variation.

The complete algorithm won 20 of 24 paired GPU intervals at 250 m and 19
at 500 m. Median paired game savings were +0.160 and −0.207 ms. The route
covers a small area and the initial neighborhood extraction was warmed up.
These measurements do not establish the cost of streaming new neighborhoods
while driving, or predict performance on other hardware.

## Correctness and controls

For each profile and stage, all 48 sampled pre-HUD color and depth hashes
matched the corresponding control. That gives 480 paired checks across
the two profiles and five stages. Final presented images including the HUD
differed by at most two levels per 8-bit channel. The comparisons sample
frames and do not rule out all transient artifacts.

The separate map comparison used 20 camera cases at each distance, fixed
and turning, including forest interiors, the old-forest 100 m cutoff,
a clearing, an aerial view, streets and night views. All 160 sampled
color/depth comparisons matched, covering the start and third subsequent
frame of each test. Restricted views can bypass the cache altogether.
The map harness read the 500 m legacy graphics file through a temporary
settings wrapper with the same graphics values.

The standard 1280×720 open-field control averaged 12.656 ms per completed
frame across six rounds. All 100,000 actors, ten draws and six million
triangles were retained. Its screenshot hash matched the previous
crowded-street control. This synthetic field has no distant town to cull.

## Scalar fallback

Separate continuous 1,080-frame walks using `--scenery-occlusion` and
`--scalar-scenery-occlusion` exercised automatic AVX2 selection and forced
scalar projection on the same CPU. At both distances, all eight blocks
agreed on camera and actor state, covered tiles, pruned nodes, rejected
ranges and draw calls. All 32 color/depth sample pairs matched. Each path
refreshed 184 times per profile. Only the vector projection function contained
YMM instructions in the Release projection object.

The single AVX2 and scalar launches averaged 4.789 and 3.985 ms per frame
at 250 m and 4.513 and 4.147 ms at 500 m. These were sequential correctness
runs with substantial whole-game variability. They do not isolate the cost
of the projection function or establish a preferred instruction set.

## Open-area bypass

A second walk started at X 2991.82, Z −507.753, yaw −135° in the clearing.
With the adaptive stage enabled, the culler bypassed every timed refresh
(184 per distance). The enabled and disabled runs submitted identical
cache draw counts and matched all 32 sampled color/depth pairs. The
single off/on launches averaged 5.081/4.816 ms at 250 m and 5.188/4.874 ms
at 500 m. Use these as checks of activation and output. The bypass did
not remove geometry in this view.
