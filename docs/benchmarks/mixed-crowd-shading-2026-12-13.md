# Ordered shader batches for mixed zombie crowds

One stained actor used to disable the fast daylight shader for every zombie
drawn before the town. The renderer now isolates exceptions within each
model and detail level. This tests the [proposal for crowded streets](../OPTIMIZATION_RESEARCH.md#crowded-streets-and-combat).
The walks measure the cost when stains are present. They do not measure
how often this happens in play.

## How grouping works

The [renderer](../../src/zombie_renderer.cpp) already collects visible
instances by model and level of detail. It records whether any early actor has
stains as it appends actors. If none do, the material alone chooses the
shader. Otherwise the draw loop scans compatible lists into a temporary
array of up to five groups. Consecutive instances that need the same
shader share a draw within each mesh. A clean actor, a stained actor
and another clean actor give three draws in that order. This preserves the winning
surface when two instances have exactly the same depth.

The limit of five draws per mesh covers two isolated stains between clean
actors. A sixth group switches that list to a single ordinary draw. A
masked material also keeps its model and detail level on the ordinary
shader. Unaffected lists keep their single upload. Split lists stream
each group from instance zero for OpenGL 3.3, retaining mesh order.

Lighting and view restrictions still apply to the entire pass. Fading
actors, wounds, shadows and the compact surface buffer retain their
existing paths. The optional [triangle-ID experiment](visibility-buffer-2026-12-13.md)
still requires one program throughout transform feedback.

## Walk results

Release on Linux with a Ryzen 5 7535HS, integrated Radeon 660M and Mesa
24.2.8. A is `b25596e`, B adds ordered batches. Both used the default
opaque shader and world shading cache. The table shows the final
comparison with one launch per build per case. A ran first on the two
street walks with stains. B ran first on the other two walks. Each row
averages the timed blocks. CPU and GPU work overlap. Completed time
includes simulation, UI and a GPU drain at the end of each block.

| Walk and stain pattern | Completed ms, A → B | GPU ms, A → B | Faster blocks | Early draws/frame, A → B | Fast triangles in B |
| --- | ---: | ---: | ---: | ---: | ---: |
| Street, one actor | 5.203 → 4.655 | 5.133 → 4.593 | 8/8 | 10.89 → 11.89 | 97.22% |
| Parked cars, one actor | 5.121 → 4.602 | 5.029 → 4.518 | 5/5 | 13.48 → 14.45 | 97.33% |
| Street, every fourth | 5.574 → 5.210 | 5.499 → 5.130 | 8/8 | 10.89 → 18.21 | 73.85% |
| Street, clean | 4.664 → 4.668 | 4.594 → 4.600 | 5/8 | 10.89 → 10.89 | 100% |

Draws and triangle shares cover all frames, including warmup. With
stains, A shaded the entire early crowd with the ordinary program. B
kept all eligible triangles on the fast shader in these walks. With
one stain, completed time fell by 10.5% and 10.1%. With every fourth
actor stained, the extra 7.32 draws still left a 6.5% reduction.
The five-group limit guards against more fragmented lists. These runs
do not establish an optimal limit.

An earlier prototype used the same draw order and stored the ranges
on each model. Two launches per version in A B B A order per case gave
reductions of 9.2%, 7.6% and 6.4% respectively. Clean street time was
5.116 ms in both versions. Compare within each pair because absolute
timings varied between launches.

All 58 paired scene color and depth checks on the final build and 116
on the prototype matched exactly. Camera positions, movement, crowd
counts and cache refresh logs agreed. The
[GPU regression](../../tests/test_actor_eyesight.cpp) also compares
overlapping meshes and coincident actors with the ordinary shader. It
covers masked materials, the group limit, stain removal, night lighting
and triangle-ID fallback under conventional and reversed depth.

## Why the open field is a control

The [100,000-actor benchmark](../../tests/benchmark_zombie_crowd.cpp) uses
an overhead camera without the early crowd pass. Every run submitted all
100,000 actors, six million triangles and ten draws. All RGB captures
were byte-identical. The benchmark ran at 1280 × 720 with
`--world-shading-cache`, six rounds of 32 warmup and 64 measured frames.
These figures average the two launch medians per version in each set.

| Open field | A, ms/frame | B, ms/frame |
| --- | ---: | ---: |
| Initial comparison of final code, A B B A | 9.475 | 10.466 |
| Same binaries side by side in the scratch directory, B A A B | 9.294 | 9.382 |

These results leave the CPU impact on this control uncertain. The first
prototype kept five ranges on every geometry and took 9.587 ms against
9.181 ms over four launches per build. The final implementation keeps
that array local to a draw, leaving model layout and instance selection
unchanged. After normalizing linked addresses, the disassembly of
`prepareZombieDraws` had identical instructions in A and B. The change
in storage alone did not reliably remove the gap.

A separate diagnostic linked the same profiled benchmark and renderer
with either the old or the new zombie drawing code. The median CPU draw
time was 0.860 and 0.822 ms respectively. The largest difference was in the
unchanged level-of-detail selection loop. It took 8.177 ms in A and
6.163 ms in B, reversing the ordering of the first comparison. This single diagnostic
does not establish the cause. The open field gives no evidence of a
speedup from shader batching.

## Reproducing the comparison

Use the [fixed-step gameplay walk](../BENCHMARKS.md#first-person-gameplay-walk)
with 100 zombies in a 150 m radius, a 1920 × 1080 scene, frozen noon,
`--hidden --no-audio --world-shading-cache --opaque-crowd` and separate
frame profiles and doodad saves. The street uses
`--frames 1080 --spawn -526.465 296.095 --benchmark-walk -90` and the car
route uses `--frames 720 --spawn -766.7 64.9 --benchmark-walk 151`.
Drop 120 settling frames and the first 24 frames of each 120-frame block.
Pair GPU times for the remaining 96 frames with the corresponding
`WALK_BLOCK` time.

For these measurements both scratch builds set a local ordinal to zero
at the start of `prepareZombieDraws`. Immediately before appending each
early camera instance, they set `cameraInstance.bodyStains = 16777215.f`
on ordinal zero, every fourth ordinal starting at zero, or none. Increment
the ordinal across all early instances. This affects only the copy sent
to the camera. The selected actor can change between frames. Both builds
counted early instances, draws and eligible triangles before the later
camera pass. The shipped code has no stain injection.
