# CPU cost of selecting and preparing visible zombies

The profiler's **zombie LOD selection** timer covers much more than a
distance test. It includes choosing meshes, sampling animation, publishing
the current camera pose to the simulation, building the camera and shadow
lists, and retiring actors that left the view. The visibility query and
OpenGL draws have separate timers.

The [earlier distance experiment](zombie-pose-publication-lod-2026-10-29.txt)
found little benefit in replacing the distance calculation. In this
investigation, temporarily skipping either pose publication or camera list
construction saved several milliseconds in an isolated 100,000-actor loop.
Both experiments omitted required work. Their savings overlap.

## What changed

The [renderer](../../src/zombie_renderer.cpp) still chooses the mesh, pass
and exact animation sample every frame. For each model and mesh level it
keeps the previous contents of the early and regular camera lists. In
visibility order, it assigns each actor the next slot in the chosen list.
If the same actor kept that slot and its source data is unchanged, only
the animation frame and interpolation flag may need updating. At 100,000
actors, copying every 100-byte record would write 10 MB per frame before
the driver upload.

An actor update, a different list or slot, or leaving the camera invalidates
reuse. Live skeletons and pose transitions always get a fresh record.
Wounded and severed meshes and the two shadow passes retain dedicated
lists. The slot and list ID fit into unused space in the existing 56-byte
selection state. The same instance buffers are still uploaded each frame.

On GCC and Clang the CPU prefetches the displayed pose of the camera
candidate 20 entries ahead. The renderer still compares the shared pose
fields because a second renderer can have changed them. When the sorted
camera ID lists match, it can skip the retirement merge. The common idle
phase wraps with at most one subtraction. Unusual phases use the general
animation sampler. Mesh thresholds, animation rates and simulation
scheduling are unchanged.

## Measurements

Linux Release build on a Ryzen 5 7535HS with integrated Radeon 660M and
Mesa 24.2.8. A is `de70d0c`. B includes the changes above. The
[open-field benchmark](../../tests/benchmark_zombie_crowd.cpp) ran at
1280 × 720 with `--world-shading-cache`, six rounds per launch, 32 warmup
and 64 timed frames per round. Each launch result is the median of the
six round averages. The paired open-field comparison averages two launches
per build in A B B A order.

| Open field, ms per frame | A | B |
| --- | ---: | ---: |
| Completed frame, excluding presentation | 9.440 | 7.120 |
| CPU render | 8.987 | 6.716 |
| GPU elapsed | 5.976 | 5.182 |

Completed frame time fell by 24.6%. Launch medians were 9.310 and 9.569 ms
for A and 6.813 and 7.426 ms for B. CPU and GPU timings overlap. CPU load
can affect GPU timing on [this integrated GPU](cpu-gpu-overlap-2026-10-22.txt).
Both builds submitted all 100,000 actors at LOD3, six million triangles
in ten draws. Captures matched byte for byte.

Separate runs enabled the existing CPU stage timers around the timed
frames, in B A A B order. The selection loop saved 2.18 ms, or 36.1%.
Its two launch medians were 6.112 and 5.993 ms for A, 4.245 and 3.495 ms
for B. The visibility query was essentially unchanged.

| CPU stage, ms per frame | A | B |
| --- | ---: | ---: |
| Zombie visibility query | 1.770 | 1.772 |
| Zombie LOD selection | 6.053 | 3.870 |
| Zombie draws across all passes | 0.825 | 0.807 |

With `--wounded 100`, one launch per build gave 9.321 → 7.134 ms per
completed frame. The 100 wounded actors used their full meshes. Both
builds submitted 6,184,100 triangles in 30 draws and produced matching
captures.

## Limits of record reuse alone

The open-field benchmark advances a shared animation clock. Most actors
keep their source data and position in the list. To measure the other
extreme, a separate build of the harness selected walking and running
clips on alternating IDs and advanced every actor's `walkSeconds` at
60 Hz. It called `markRenderChanged(id, false)` on all 100,000 actors
each step. This forces every camera record to be rebuilt. Positions
remained fixed, with no active AI. Caller edits are included in completed
time. The same six rounds ran in A B B A launch order.

| All 100,000 actors updated, ms per frame | A | B |
| --- | ---: | ---: |
| Completed frame | 17.559 | 17.807 |
| Renderer preparation | 6.256 | 6.606 |
| CPU render | 10.198 | 10.143 |

This case took 1.4% longer overall. The two A launches ranged from 17.155
to 17.963 ms, so the comparison does not establish a consistent change
in frame time. Preparation was slower in both B launches. This led to
the [separate clock update](#separate-animation-clock-updates) below.

The [first-person walks](../BENCHMARKS.md#first-person-gameplay-walk)
used fixed 60 Hz simulation, 1920 × 1080 at noon, the default opaque
crowd shader, world shading cache and 100 actors within a 150 m spawn
radius. The street route used 1,080 frames with
`--spawn -526.465 296.095 --benchmark-walk -90`. The parked cars route
used 720 frames with `--spawn -766.7 64.9 --benchmark-walk 151`.
Each timed block covered 96 frames after 24 warmup frames, following a
120-frame settling period. Each row averages two launches per build.

| Route | Launch order | Mean visible actors | A, ms/frame | B, ms/frame |
| --- | --- | ---: | ---: | ---: |
| Street | A B B A | 34.1 | 4.883 | 4.850 |
| Parked cars | B A A B | 44.4 | 4.835 | 4.922 |

On both routes the faster build changed when the launch order reversed.
These walks show no consistent gain with a few dozen actors visible.
All 52 paired scene color and depth samples matched, as did movement,
visible counts, early triangle counts and cache refresh logs.

## Correctness checks

A separate check outside the timing comparison recomputed the expected
idle pose from `animatedFrame` and the original 5 Hz floor operations
for every actor after each timed frame. All 38,400,000 clip and frame
pairs matched exactly. The six rounds repeat the same 64-frame timeline.

The [renderer regression](../../tests/test_zombie_renderer.cpp) compares
warm camera lists with a full source refresh. It changes animation rates
on the same mesh, moves actors between slots, changes individual source
records, turns the camera away and back, and switches between camera
passes.

## Separate animation clock updates

The follow-up compares B above with C, which also handles clock changes
separately. A clock notification refreshes the selected animation time
and keeps the staged instance and camera slot. The renderer still samples
the clip and publishes the displayed frame. A change to the clip, phase,
appearance, physical pose or transform takes precedence, even if a clock
update follows it before rendering. The notification flags fit in the
existing byte per actor.

The comparison repeated the walk/run stress case from above. The only
harness change in C was to call `markAnimationClockChanged(id)` instead
of `markRenderChanged(id, false)` after setting each actor's
`walkSeconds` to the simulation time. B and C both used camera record
reuse. Two launches per build ran in B C C B order on the same hardware.

| 100,000 changing clocks, ms per frame | B | C |
| --- | ---: | ---: |
| Renderer preparation | 6.504 | 1.418 |
| CPU render | 9.886 | 9.705 |
| Completed frame | 17.471 | 12.215 |

Preparation fell by 78.2% and completed time by 30.1%. The two completed
frame medians were 17.428 and 17.513 ms for B and 12.225 and 12.204 ms
for C. Every frame submitted 100,000 actors at LOD3 in ten draws, six
million triangles. The captures and metadata matched. A separate run
checked that all actors took the clock path and compared the displayed
walk/run clip and frame against `animatedFrame` with the original 5 Hz
sampling policy. All 38,400,000 pairs matched across six repetitions
of the same 64 timed frames.

This case isolates playback. The characters stay in place, and the
benchmark has no active AI. Actors changing position still require
transform and bounds updates.

The [synthetic preparation benchmark](../../tests/benchmark_zombie_render_preparation.cpp)
isolates `Renderer::updateZombies` with varied clock times on 100,000
markers. In B C C B order, averaging the two launch medians over eight
rounds, preparation fell from 4.272 to 1.185 ms for the visible camera
and from 4.333 to 1.180 ms for the hidden camera. All pose checksums and
visible captures matched. The ordinary open-field control already advances
idle animation without individual updates. Its completed frame time was
essentially flat at 6.743 → 6.758 ms.

### How often the shortcut applies

* In the 1,080-frame standalone street walk, zero of 23,983 incremental
  instance updates qualified. Of those updates, 23,812 included bounds
  changes. All 16 paired scene color and depth samples, camera positions,
  draw totals and distant cache logs matched. This route provides no
  evidence for a gameplay speedup from clock separation.
* A controlled replay through the [multiplayer client](../../multiplayer/client/snapshots.cpp)
  sampled 1,024 actors at 60 Hz with 20 Hz motion snapshots. Half stood
  still and half moved at 2 m/s. Over 120 frames after six settling
  frames, all 61,440 stationary updates used the clock path and all
  61,440 moving updates refreshed bounds. This checks classification.
  The proportion of stationary actors in a live session will vary.

## Moving characters

The next comparison starts with C, including camera list reuse and
separate animation clock updates. D adds a transform notification for an
actor that moves or turns while keeping its clip, phase and appearance.
The [renderer](../../src/zombie_renderer.cpp) copies the transform, reads
the current clock, invalidates the previous draw slot and recomputes the
world bounds from the local pose bounds. Cell crossings still update the
visibility index. Existing crossfades keep their own pose bounds.

The layer merges transform and clock notifications. If a clip, appearance,
or other instance change arrives as well, it rebuilds the instance and
updates the bounds. Physical poses, removal and full refreshes use the
existing general update. The multiplayer client checks the predicted
transform after applying asset normalization. Changing a setup or switching
clips also requests the general update.

The [bounds calculation](../../src/zombie_bounds.cpp) uses SSE2 on
supported builds and keeps the scalar implementation elsewhere. It
calculates all three axes together, preserving the addition order of the
original matrix product and half-extents. The renderer and replication
index each use their own local bounds. All six coordinates matched the
original calculation for 100,000 deterministic random affine transforms
on this machine. A regression also checks the eight corners of a box
under reflection, shear and a collapsed axis.

On GCC and Clang the renderer also prefetches the destination instance
and bounds arrays 12 updates ahead when processing a moving actor. The
source IDs usually arrive in order, while the writes jump between model
batches. Prefetching the source records alone slowed an exploratory run.
The new flag fits in the existing update byte per actor.

### Moving crowd benchmark

Run `./build/benchmark_zombie_crowd assets/zombies/models build/benchmarks/moving-100k --moving --world-shading-cache`.
The 60 Hz script advances walk and run clocks on alternating actors,
translates them along X at −1.2 and +2.5 m/s respectively, and rotates
half of each group about Y at one radian per second. Each step uses the
original placement to avoid accumulating error. C calls
`markRenderChanged(id)` and D calls `markTransformChanged(id)`.
Caller time includes driving the transforms and maintaining replication
bounds. The test isolates presentation and leaves AI inactive. It does
not measure crowd physics, navigation or collision resolution.

The comparison used the same six rounds per launch as the open field
above. The two launches per build ran in C D D C order, with exploratory
variants between the first control and the first final build.

| 100,000 moving actors, ms per frame | C | D |
| --- | ---: | ---: |
| Completed frame, excluding presentation | 33.843 | 24.261 |
| Renderer preparation | 17.321 | 8.097 |
| CPU render | 10.694 | 10.846 |
| CPU caller including motion and replication | 5.681 | 5.178 |
| GPU elapsed | 6.898 | 6.892 |

Completed frame time fell by 9.58 ms (28.3%). Renderer preparation fell
by 53.3% and GPU time was essentially unchanged. Completed frame medians
were 33.676 and 34.010 ms for C, 24.285 and 24.237 ms for D. Both builds
submitted all 100,000 actors at LOD3 in ten draws, six million triangles.
The initial and final captures and the run metadata matched byte for byte.

### Street and multiplayer checks

The same 1,080-frame street walk ran twice per build in C D D C order.
The first D run included diagnostic counters and an aggregate timer for
`updateZombies`. It processed 16,410 of the 23,812 bounds updates (68.9%)
through the transform path. The whole function averaged just 0.008 ms
per frame with this workload.

At 34.1 visible actors on average, the street walk showed no speedup.
Completed frame time averaged 5.011 ms for C and 5.058 ms for D. Both D
runs were slightly slower than their paired controls. Across both pairs,
all 32 scene color and depth samples matched, along with camera positions,
visible counts, triangle totals and distant cache logs.

Repeating the mixed multiplayer replay with D sent all 61,440 moving
updates through the transform path and refreshed their bounds. All
61,440 stationary updates kept the clock path.
