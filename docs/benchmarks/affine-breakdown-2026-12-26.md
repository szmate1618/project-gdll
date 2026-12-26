# Reusing bone transforms, SIMD and packed 4×3 storage

**Reusing bone matrices saved 1.26 ms per target search.** Computing
one product per bone leaves only a few microseconds to save by speeding
up those products. The larger remaining opportunity is applying them to
vertices. A [follow-up with eight-vertex batches](#batching-hit-vertices)
kept the 64-byte matrices and reduced search time from 1.684 to 0.593 ms.

The experiments below used the [same seeded walk and machine](affine-transforms-2026-12-26.md#game-measurements)
as the original comparison, with the [first-shot shader fix](first-shot-2026-12-26.md)
held constant. The 1280 × 720 viewer ran 1,080 fixed steps on the crowded
street at noon with 100 zombies and eight dogs. These results cover a
Ryzen 5 7535HS with Radeon 660M, GCC 14.2 Release, Linux and Mesa 24.2.8.
The timing probes and packed layouts were confined to the comparison builds.

## Splitting reuse from faster multiplication

Four launches at `0408bbe1` repeated the crowded street walk with the
same 12 seeded pistol shots. At each shot, a temporary viewer build replayed
[`findShotTarget`](../../src/zombie_shooting.cpp) with five ways to
transform the head and torso vertices. The game applied the shot once.
The times below cover the warmed zombie search on the calling thread.
The [earlier 5.34 → 2.80 ms weapon update](affine-transforms-2026-12-26.md#pistol-shots-in-the-crowded-street)
includes other work and measures elapsed time during normal play.
The two measurements have different scopes.

| How the search formed the bone matrices | Mean ms/shot | p95 ms/shot |
| --- | ---: | ---: |
| General 4×4 for each nonzero vertex weight | 2.926 | 3.497 |
| Portable affine for each nonzero weight | 2.705 | 3.231 |
| General 4×4 once per bone | 1.664 | 1.981 |
| Portable affine once per bone | 1.660 | 1.979 |
| AVX affine once per bone | 1.663 | 1.985 |

Computing each bone matrix once cut the mean product count from 108,906 to
867 per shot (−99.2%). With general 4×4 math, this saved **1.262 ms** per
search (1.249–1.272 ms across launches). Switching the remaining products
to affine with AVX saved a further **1.3 µs** on average. That difference
ranged from a 0.7 µs loss to a 2.6 µs gain. The combined improvement was
1.264 ms (43.2%). Reuse alone delivered over 99% of it in this comparison.

The order matters. Switching to portable affine first saved 0.221 ms
while the game still repeated the products. Reuse then saved another
1.045 ms. Adding the two standalone gains would double-count time spent
on the eliminated products.

The search sampled 25.5 zombie poses per shot on average. To resolve the
small difference in the remaining work, a separate benchmark timed
[`applyInverseBinds`](../../src/skinning_palette.cpp) alone. The code
keeps 4×4 storage and exploits the known bottom row of an affine matrix.
AVX processes two columns at a time in this loop.

| Bone matrices for one pose | General 4×4 | Portable affine | Affine with AVX |
| --- | ---: | ---: | ---: |
| Dog, 25 bones | 112.7 ns | 72.0 ns | 45.2 ns |
| Zombie, 34 bones | 167.1 ns | 113.8 ns | 76.3 ns |

For a zombie this saves 90.9 ns per pose, including 37.6 ns from AVX.
At 25.5 poses per search that predicts 2.3 µs, of which about 1 µs comes
from AVX. That is small enough to be obscured by variation in the full
search. The two fastest search timings above do not establish which
version is faster end to end.

One additional walk counted 6,546 calls on 34-bone rigs across 768 timed
frames. Of those, 4,076 updated the pose in place. In a focused in-place
test that restored the input before each call, the corresponding savings
were 92.3 ns per pose, including 30.0 ns from AVX. Weighting each cost
by its call count gives these estimates for bone matrix multiplication.

| Frames | Mean calls/frame | Estimated CPU savings/frame vs 4×4 | Of which AVX |
| --- | ---: | ---: | ---: |
| 756 between shots | 8.1 | 0.74 µs | 0.26 µs |
| 12 firing | 35.3 | 3.21 µs | 1.28 µs |

These estimates exclude other uses of affine math, such as building
ragdoll transforms, and do not predict a measurable FPS gain.

## Completed frames with the shader fix in place

Eight more walks used the same executable and shaders at `0408bbe1`.
Each shot ran once at its normal point in the simulation. The four
methods below each ran in two blocks per launch. Across each set of
four launches, each method ran at every block position once. Each row
covers 1,536 timed frames, including 24 shots. All times are in ms.

| Bone products | Mean completed frame | CPU work | CPU p95 / p99 | GPU | Presentation | CPU on firing frames | Weapon update on shots |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Per weight, 4×4 | 5.291 | 5.207 | 9.68 / 13.30 | 4.423 | 0.072 | 13.33 | 4.48 |
| Reuse, 4×4 | 5.290 | 5.210 | 9.54 / 12.29 | 4.450 | 0.068 | 11.51 | 2.63 |
| Reuse, portable affine | 5.393 | 5.313 | 9.65 / 12.39 | 4.523 | 0.069 | 12.32 | 2.98 |
| Reuse, AVX affine | 5.186 | 5.114 | 9.61 / 12.04 | 4.369 | 0.060 | 11.58 | 2.75 |

Compared with per-weight products, reuse with AVX saved a median
**1.42 ms of CPU work on firing frames** (19 of 24 faster). Weapon
updates improved in 22 of 24 shots. Reuse with ordinary 4×4 math
already saved a median 1.40 ms of CPU work on those frames.

The average across whole blocks is less conclusive. The combined change
saved 0.216 ms/frame in the first four launches and cost 0.006 ms/frame
in the next four. AVX versus portable affine saved 0.397 then 0.017 ms
per frame. Both differences far exceed the measured cost of the
matrix loop itself. The variation in the other work is too large to
attribute a whole-frame gain to AVX. All eight walks matched the seeded
reference on gameplay checks and sampled images. Four GPU samples were
unavailable across the 6,144 frames.

To repeat the comparison, number the four methods in table order from
0 to 3. Use block order `0 1 3 2 2 3 1 0` for the first set and
`2 3 1 0 0 1 3 2` for the second. Add offsets 0 through 3 modulo four
to every entry in the first set, then offsets 3 through 0 in the second.
Switch before each block's warmup. Only the zombie surface query uses
per-weight products in method 0. Other calls to `applyInverseBinds` use
the general 4×4 loop in methods 0 and 1. All other optimizations stay on.

## Memory layout

The [palette](../../src/skinning_palette.hpp) still stores 64 bytes per
`glm::mat4`. In the Release build the AVX loop advances each pose and
output pointer by 64 bytes and writes two 32-byte vectors per bone.
The 34-bone palette occupies 2,176 bytes. A packed 12-float representation
would occupy 1,632 bytes, but the current build uses all four lanes per
column. The change to [vertex skinning](../../src/zombie_wounds.cpp)
does improve reuse. Each nonzero weight now reads one matrix from a
contiguous palette. Previously it read the pose and the inverse bind
from separate arrays and multiplied them again. The reuse measurement
includes both the memory access change and the eliminated arithmetic.
It does not isolate cache misses.

### Trying 48-byte matrices

Four further launches repeated the five-method search procedure with
different CPU palette layouts. All methods used the AVX inverse-bind
calculation. The packed versions wrote the twelve coefficients directly
to the final array. The timer includes allocation, packing and all reads
by the vertex loop. Source poses, inverse binds and GPU buffers stayed
unchanged. A 34-bone palette saved 544 bytes (25%).

| Vertex transform | Bytes per bone | Mean search ms | p95 ms |
| --- | ---: | ---: | ---: |
| Current GLM 4×4 | 64 | 1.665 | 1.985 |
| GLM 4×3, four columns of three floats | 48 | 1.632 | 1.951 |
| Explicit SIMD, four columns of four floats | 64 | 1.399 | 1.667 |
| Explicit SIMD, four columns of three floats | 48 | 1.403 | 1.679 |
| Explicit SIMD, three rows of four floats | 48 | 1.453 | 1.737 |

With the same SIMD approach, packed columns ranged from 0.1% faster to
0.8% slower across launches. The big improvement came from the vertex
calculation. On this compiler the current vertex loop uses scalar
floating-point instructions. Computing XYZ together with 128-bit SIMD
at the original stride saved 0.266 ms (16.0%) and won all 48 comparisons.
The speedup applies to target selection on shots.

The column version multiplies each basis column by the corresponding
point coordinate, adds the first two products and then adds the sum of
the third product and the translation. Preserve the order when accumulating
weighted points. With 12 floats, load four lanes at offsets 0, 3, 6 and
8, then shuffle the last load to put translation in lanes 0–2. Ignore
lane 3. This avoids reading beyond the last matrix. The row version
uses three dot products with pairwise sums. Before timing, each launch
checked all 10,404 bone matrices and 1,188,796 transformed positions
against the current path. All XYZ values, selected poses and hits matched.

Another eight normal walks used the completed-frame schedule above,
numbering the methods in the order shown below. Only the zombie shot
query changed. Each row covers 1,536 frames including 24 shots. Positive
savings are the median of paired weapon update differences relative to
the current method, matched by shot and set of four launches.

| Vertex transform | Mean completed ms/frame | Median weapon savings/shot | Faster shots |
| --- | ---: | ---: | ---: |
| SIMD 4×4, 64 bytes | 5.370 | 0.254 ms | 20/24 |
| SIMD 4×3, 48 bytes | 5.280 | 0.253 ms | 18/24 |
| GLM 4×3, 48 bytes | 5.278 | −0.020 ms | 10/24 |
| Current GLM 4×4, 64 bytes | 5.313 | — | — |

Comparing the two SIMD layouts directly, packing won 9 of 24 weapon
updates and cost a median 0.043 ms per shot. Both SIMD versions saved
about 0.25 ms per shot relative to the current loop, equivalent to
roughly 0.004 ms per frame at 12 shots in 768 frames. The variation in
completed frame times was much larger. These walks provide no reliable
evidence of an FPS gain from packing. All eight walks matched the
reference gameplay checks and sampled images.

## Batching hit vertices

The [new CPU path](../../src/zombie_wound_skinning.cpp) groups vertices by
their ordered sequence of positive-weight joints within a model's head or
torso. Each AVX lane gets a separate position and weights. On the ten
prepared models, 15,720 of 17,422 selected vertices fit into 1,965 batches
of eight. The other 1,702 use the single-vertex path. Each query also
reuses transformed points for the 1,554 corners of the intact closures.
Individual wounds still refer to the original triangle and vertex IDs.

The control here is `d3f4f5eb`, which already includes palette reuse, AVX
bone products and the shader fix. All methods use the same 4×4 matrices.
The [replay procedure](#replay-procedure) gave 48 matched searches per
method. The table shows calling-thread time, including allocating and
posing the points, testing triangles and choosing the closest hit.

| Vertex method | Mean ms/search | p95 ms | Time saved vs control |
| --- | ---: | ---: | ---: |
| Original GLM, full mesh scans | 1.684 | 2.004 | — |
| Single-vertex SIMD, full scans | 1.481 | 1.767 | 12.0% |
| GLM, prepared regions | 1.058 | 1.267 | 37.1% |
| Single-vertex SIMD, prepared regions | 0.881 | 1.051 | 47.7% |
| Eight-wide AVX with single-vertex remainder | 0.593 | 0.712 | 64.8% |

With SIMD enabled, walking only the prepared regions and reusing rim
points saved 0.601 ms. Batching then saved another 0.288 ms (32.6% of
the remaining search), winning all 48 comparisons. Total savings varied
from 64.5% to 64.9% across launches. Before timing, each launch compared
all 256,578 surviving triangles in 612 region queries against the original
code, including vertex order and coordinates. All hits and poses matched.

### Normal gameplay

Eight walks used the [block schedule](#completed-frames-with-the-shader-fix-in-place)
with one search per shot. In order, the four methods were the original
loop, single-vertex SIMD, prepared regions with single-vertex SIMD, and
the eight-wide path. The full change saved a median 1.02 ms per weapon
update and 1.26 ms of CPU work on firing frames. Completed frame times
averaged 5.532, 5.515, 5.550 and 5.556 ms respectively.

Four additional pairs ran separate Release executables, alternating
launch order. Only the common seed, trigger script and timing probes
were added to the [crowded walk](affine-transforms-2026-12-26.md#reproduction).
Each version contributed 48 shots and 3,072 timed frames.

| Metric | Mean before → after, ms | p95 before → after, ms |
| --- | ---: | ---: |
| Weapon update on shots | 3.229 → 1.521 | 6.78 → 2.79 |
| CPU work on shots | 13.115 → 11.348 | 60.54 → 63.14 |
| CPU work across all timed frames | 5.633 → 5.410 | 9.83 → 9.78 |
| GPU interval | 4.772 → 4.598 | 8.54 → 8.37 |
| Presentation | 0.073 → 0.062 | 0.008 → 0.008 |

Weapon time fell 44–56% across the four pairs. It improved on 44 of 48
shots, with a median paired saving of 1.23 ms. CPU work on firing frames
improved on 35 of 48 shots, with a median saving of 1.31 ms. The longest
frames still include unrelated waits. CPU p99 across all timed frames fell
from 13.13 to 12.57 ms. Two control GPU samples were unavailable.

Completed frame time averaged 5.720 → 5.486 ms, but pairs ranged from
15.0% faster to 9.3% slower. Only 12 of every 768 timed frames fired a
shot. The per-shot improvement was repeatable. A sustained FPS improvement
was inconclusive. The walks matched on shot frames, ragdolls, camera
endpoints, travel, scene counts and pre-HUD color and depth samples.

For the intermediate controls, keep the old triangle loops and substitute
`posedWoundVertex` for the single-vertex test. For the two prepared
single-vertex tests, retain a source index for every point in compact
order. Use the original GLM or SIMD vertex function on each index instead
of invoking `poseBatches`. Compare ordered output triangles before the
timed searches and use the unmodified query path for the final paired runs.

### Single-actor cost and preparation

The [actor benchmark](../../tests/benchmark_actor_transforms.cpp) ran
four alternating pairs pinned to CPU 4. Mean time to trace a single
zombie fell from 58.75 to 13.94 µs. Melee query time fell from 118.10
to 79.77 µs. All 32 measured rounds improved in both tests and the
checksums matched. The separate dog trace averaged 14.98 → 14.97 µs.

Preparing both hit regions for all ten models rose from 25.88 to
26.51 ms. This measurement times the 20 calls to
`prepareZombieWoundRegion` after loading the models, using the same two
warmups and eight timed rounds per launch as the actor benchmark.
The new data uses about 645 KiB shared across actors, including 8,188
triangle records. This counts the objects and their vector capacities
on the tested 64-bit build, excluding allocator and shared pointer
overhead. Individual queries allocate a temporary array of positions.

The [focused regression](../../tests/test_zombie_wound_skinning.cpp)
covers eight influences, repeated joints, zero-weight gaps, partial
batches, cross-primitive grouping and independent damage. It also passed
with sanitizers on the AVX, SSE-only and portable implementations on
the same x86 CPU.

### Rendering controls

The [map and open-field comparisons](affine-transforms-2026-12-26.md#reproduction)
used separate Release builds without the scripted trigger or replay code.
All 20 outdoor views matched on geometry, camera, image bytes and depth
hashes. One pair of launches averaged 2.810 → 2.818 ms (+0.29%).

Every timed open-field frame submitted all 100,000 actors in 10 draws
and all captures matched. Four idle pairs averaged 6.076 → 6.285 ms
(+3.45%). The change was +5.83% and +8.01% when the control ran first,
and +0.98% and −0.68% with reversed order. CPU rendering rose from
5.73 to 5.91 ms, while preparation stayed below 0.002 ms on average.
Two moving pairs averaged 25.829 → 23.236 ms (−10.04%), with CPU
preparation falling from 9.17 to 7.09 ms. Neither timed loop queries
hit surfaces. These comparisons do not establish that the vertex code
caused either change.

## Replay procedure

Use the [seeded walk](affine-transforms-2026-12-26.md#reproduction) and the same Release flags and CPU
as above. In a scratch build, switch the [surface query](../../src/zombie_shot_query.cpp)
between the per-weight vertex code from `22d79b83` and the shared palette.
Use current headers throughout. For the portable case replace only
`pose * inverseBind` with `affineProduct(pose, inverseBind)`. For the shared
palette, also test the ordinary GLM product and the runtime AVX loop.
Count products separately from timing.

Pin the calling thread to CPU 4 during each replay. Run two warmups and
20 timed searches per method, rotating the starting method and reversing
direction every five rounds. Record `CLOCK_THREAD_CPUTIME_ID`, then take
the median per shot per launch. The table summarizes those 48 medians per
method. All methods agreed on hit fields, poses and query counts. Shot
frames, ragdoll counts, block endpoints, scene counts and all 16 color
and depth samples per launch matched the ordinary seeded walk.

For the isolated loop, use the reference poses, pinning and round sizes
from the [AVX comparison](affine-transforms-2026-12-26.md#how-much-did-avx-contribute).
Run all six launch orders of the three methods, with separate input and
output buffers first, then in place.
Restore the reference pose by copying it before every in-place call for
all methods. Each result matched GLM. Both steps from general to affine
to AVX reduced the time in all 48 matched rounds for the zombie rig.
