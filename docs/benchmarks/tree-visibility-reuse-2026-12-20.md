# Tree visibility between frames

The Radeon 660M spent substantial time on nearby foliage even when almost
all distant trees could be removed. The strongest opportunity for reuse in
ordinary daytime play was in CPU selection. Reusing an old list of hidden
trees directly would risk losing newly visible trees.

## Walking and turning

These are measurements of the renderer at `5b448cd4` with Mesa 24.2.8,
OpenGL 4.6 and a 1280 × 720 scene. The standalone viewer used the default
1 km distant cache. Each walk ran 1,320 fixed steps. The first 120 settled
the view. Tree IDs include shrubs and exclude the separate distant capture.

| Route | Mean IDs | Also in previous frame | Common to eight frames | Median query between refreshes |
|---|---:|---:|---:|---:|
| Forest | 4,192 | 99.65% | 97.61% | 78 µs |
| Street | 1,204 | 99.51% | 96.57% | 40 µs |
| Gray–Scott Corridors | 1,586 | 99.68% | 97.78% | 47 µs |

The eight-frame column divides the size of the intersection by mean list
size in disjoint blocks. The [gameplay walk](../BENCHMARKS.md) used 100
zombies within 150 m, noon and audio off at the forest (2354.35, −1250.22,
180°) and street (−526.465, 296.095, −90°). Corridors used the scenario
population, 13:00 and the null audio output at (−700, 300, −142.5°).
The crowd impeded movement in the forest. Fast travel and sudden turns
need separate checks.

## What hides the trees

The diagnostic read depth before and after the camera tree pass on 109
frames per route. Each 8 × 8 tile retained its farthest depth including
clear pixels. The projected box of a candidate had to be strictly behind
every touched tile, with a one-pixel guard and a depth margin. Near-plane
ambiguities were retained. This estimates what a current depth test could
reject if all of the occluders had already been drawn.

| Route | Hidden before trees | Hidden after trees | Still hidden next frame |
|---|---:|---:|---:|
| Forest | 28.80% | 89.37% | 99.48% |
| Street | 89.53% | 94.33% | 99.69% |
| Corridors | 54.27% | 81.21% | 98.07% |

The last column uses 96 consecutive-frame pairs per route, restricted to
previously hidden IDs still in the new candidate list. In the forest, 19.5
trees per pair lost the proof on average. Some may still be invisible.
All 60 pre-HUD color and depth checks matched the uninstrumented viewer.

## Fixed poses with the answer available in advance

An experimental binary stored hidden IDs from one complete reference frame
and skipped those IDs when assembling the same camera's tree batches. It
kept visibility queries, sorting, prepass eligibility, shadow casters and
distant captures. Poses and trees were stationary. The timings include
the lookup but exclude generating and updating the list.

| Views | Trees skipped | Tree fragment invocations saved | Completed ms before → after | Faster pairs |
|---|---:|---:|---:|---:|
| Two forest interiors, cached | 90.12% | 0.43% | 3.340 → 3.313 | 7/8 |
| Same two interiors, uncached | 98.12% | 0.93% | 4.500 → 4.120 | 8/8 |
| Four night forest views, cached | 89.40% | 3.83% | 5.026 → 4.835 | 16/16 |
| Five daytime town views, cached | 94.37% | −0.14% | 2.045 → 2.043 | 10/20 |
| All 20 fixed views, cached | 86.09% | 1.75% | 3.197 → 3.159 | 48/80 |

The [map benchmark](../../tests/benchmark_render_wins.cpp) ran with
building appearance and, for cached trials, distant and world shading
caches. It used eight ABBA BAAB blocks with 60 warmup frames and 64
measured frames per block including a final GPU drain. Timing averages
per-view medians. Counts pool all samples in the named group. The complete
set includes both old-forest distance policies. The four night cases vary
lighting in one location. All 22 reference and replay pairs matched in RGB
and camera depth. A live visibility update has to pay for itself within
these small savings.

## Other draw costs

- In the 20 uncached poses, 3,735 balcony railing calls passed zero samples.
  Omitting them allowed adjacent opaque building ranges to share a call.
  Mean frame time fell from 3.724 to 3.675 ms uncached and 3.119 to 3.081 ms
  cached. All 40 RGB and depth checks matched. A moving street view did
  reveal railing pixels, so the diagnostic omission is unsafe for gameplay.
- Ordering tree shadow casters in 4 m bands from the light reduced tree
  shadow fragment invocations by 3.17%. The ten views with tree shadow work
  went from 2.299 to 2.305 ms. Only 19 of 40 pairs got faster.
- The open 100,000-zombie overview used ten actor draws and six million
  actor triangles. Only 11,014 actor samples passed. That view exercises
  geometry throughput with very little pixel overlap.
