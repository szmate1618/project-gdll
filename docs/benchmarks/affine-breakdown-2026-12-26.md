# Reusing bone transforms, SIMD and packed 4×3 storage

**Reusing bone matrices saved 1.26 ms per target search.** Computing
one product per bone leaves only a few microseconds to save by speeding
up those products. The larger remaining opportunity is applying them to
vertices. A temporary SIMD implementation reduced search time by about
16% with either 48-byte or 64-byte matrices.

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

### Further opportunities

Across the ten prepared zombie models, the head and torso regions contain
17,422 selected vertex entries. Of these, 7,123 have one full-weight
joint. Grouping by ordered joint indices within each model and region
would put 15,720 entries into full batches of eight. Each batch could
share the matrix loads while keeping individual vertex weights. All 1,554
vertices referenced by triangles that close the wound surfaces were also
in the selected sets. Retaining those transformed points through the
closure tests could avoid computing them twice. These are counts of the
intact geometry, independent of how often the game visits each model.
Neither approach was timed.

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
