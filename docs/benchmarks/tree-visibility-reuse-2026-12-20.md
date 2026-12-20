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

## Reusing branches as the camera moves

The [camera query](../../src/tree_frustum_cache.cpp) shares one ordered
array of global tree IDs per visited patch between foreground frames and
full captures. Each branch of the bounding volume hierarchy stores how
much more camera movement its last classification allows. The renderer
can skip the branch, copy its entire ID range or descend to its children.
For a leaf touching one edge it tests each tree against just that plane.
Leaves touching several boundaries use the ordinary visibility tests.
There is no GPU readback.

The movement coordinate uses a fixed local origin near the camera. For each
normalized plane, measure the change in its normal and the change in its
signed distance at that origin. The largest normal change or offset change
divided by 40 m gives the step. At a point within `r` metres of the origin,
the change in plane distance is at most `step × (40 m + r)`. Summing the
steps also bounds motion that reverses direction. Each branch divides its
clearance by that same length to get its own expiry. The second-smallest
clearance limits how long the single-plane shortcut is safe.

Range changes accumulate separately in metres. A full capture can omit
the range without throwing away the foreground work. The far clip plane
can jitter numerically. A sphere around the origin stays exempt only while
the current plane clears it. Outside the sphere the actual plane still
applies. Moving the origin resets all limits. Shadow views, explicit
old-forest range clipping, the scenery atlas and the GPU comparison keep
their own selection paths.

### Comparing the CPU queries

An offline harness replayed the recorded projection, eye, detailed patches
and range through the original query with its plane hints and through each
trial. Two layers cached the interior and retested the edges. A third
layer reclassified a middle band more frequently than the interior. Six
margin combinations helped by another 0–7% on foreground queries. The
two-layer approach alone slowed full captures during turns, so the final
implementation uses continuous per-branch limits for both queries.

| Route | Original foreground | Two layers | Three layers | Per branch, foreground | Per branch, full capture |
|---|---:|---:|---:|---:|---:|
| Forest | 28.00 µs | 21.50 µs | 19.94 µs | 16.59 µs | 55.64 → 38.06 µs |
| Street | 12.74 µs | 9.94 µs | 9.33 µs | 8.07 µs | 28.64 → 20.78 µs |
| Gray–Scott Corridors | 12.09 µs | 9.43 µs | 9.05 µs | 7.22 µs | 20.71 → 15.66 µs |

Fixed-layer prototypes ran only the bounded queries, in separate runs.
The three-layer column uses the same 0.18 and 0.02 normal-change limits
for every route. The original and final columns use the actual interleaved
query sequence and median mean time across 13 timed replays in alternating
order. All 3,960 walking queries and 1,330 fixed-camera queries matched the
reference tree IDs, order and patch counts.
An additional 36,000 randomized comparisons on these three sets of tree
bounds also matched. They included camera cuts, reversed clip planes,
changing field of view, small camera movements and range changes.

| All queries on each walk | Mean before → after | Branches classified per query | Time saved |
|---|---:|---:|---:|
| Forest | 34.77 → 21.53 µs | 331 → 53 | 38.1% |
| Street | 16.35 → 11.00 µs | 205 → 33 | 32.7% |
| Gray–Scott Corridors | 13.97 → 9.09 µs | 180 → 25 | 34.9% |

These are CPU selection times. Savings of 5–13 µs leave little room for a
visible change in overall frame time. More individual boxes sometimes
reach the leaf tests, but many need just one plane or the distance test.
The additional storage on this 64-bit build is eight bytes per tree and
24 bytes per branch in patches visited by this camera, plus vector storage.

## Drawing nearby leaves into depth at night

The [streamed tree path](../../src/tree_renderer.cpp) uses the last eligible
frame's count of full-detail trees within 64 m per asset as a budget. It
draws up to that many full-detail instances from the front of the current
depth-ordered list through the current wind and alpha mask. It still submits
every selected tree for color. The depth test saves work where a nearer leaf
covers a more expensive fragment. The existing daylight prepass is unchanged.

Full daylight already had a shader specialized for tree IDs and a dedicated
depth shader. The [earlier 1080p trial](gameplay-rendering-2026-12-19.md#five-experiments)
saved 12.3% on the forest walk when that pass was introduced. Twilight,
night and transient local lights use the more general shader with streamed
transforms. It can stop just after the alpha test for a cheap depth draw.
The same density checks apply to both CPU paths, with at least 2,048 visible
trees and 32 full-detail roots within 80 m.

A prototype isolated this pass in eight ABBA BAAB rounds per view, with
60 warmup frames, 96 measured frames and a GPU drain. Both variants used
the same experimental CPU selection, building appearance and tree shader
with wind support. All 16 starting RGB and depth comparisons matched.

| Night cameras | Mean of per-view medians before → after | Time saved |
|---|---:|---:|
| Forest, distant and world shading caches | 4.928 → 3.517 ms | 28.6% |
| Forest, neither cache | 5.331 → 4.064 ms | 23.8% |
| Town, both caches | 2.656 → 2.661 ms | −0.2% |
| Town, neither cache | 2.904 → 2.876 ms | 1.0% |

Each group uses four lighting configurations in one place. All 16 paired
forest comparisons in each cache mode were faster. The extra draws are
intentional. The standard cached forest night pose went from 9 to 16 tree
calls and 21,664 to 23,950 submitted tree triangles.

## Combined gameplay results

The Release viewer ran against the original renderer at `5b448cd4` on
the same Radeon at 1280 × 720. The [gameplay walk](../BENCHMARKS.md#first-person-gameplay-walk)
used separate save files, default graphics, no audio, a fixed hour and
1,320 steps. Each of ten blocks timed 96 frames between GPU drains.
The table averages completed frame times. The main forest route above
ran twice per version in opposite orders, at noon and midnight. The
other two cases ran once per version at midnight. The western forest
started at (−2715.12, 2366.71, −105°). Distances count timed frames only.

| Route | Travel | Before → after | Faster blocks |
|---|---:|---:|---:|
| Forest, 100 zombies, noon | 3.16 m | 3.934 → 3.861 ms | 10/20 |
| Forest, 100 zombies, midnight | 3.16 m | 5.278 → 4.217 ms | 20/20 |
| Forest, no zombies, midnight | 38.44 m | 5.215 → 3.934 ms | 10/10 |
| Western forest, 100 zombies, midnight | 1.47 m | 4.980 → 3.916 ms | 10/10 |

Night frame time fell by 20.1–24.6%. At noon one launch pair improved
by 6.4% and the other slowed by 3.1%. There is no clear daytime change.
All 120 sampled pre-HUD color and depth pairs matched. The 20 standard
outdoor RGB captures also matched, including both old-forest ranges.

The open 100,000-zombie control had identical pixels, ten actor draws and
six million actor triangles. Its six-round medians were 4.913 and 5.022 ms
in a single pair of launches. That scene has no trees. The spread in this
control is another reason to treat small frame-time differences cautiously.
