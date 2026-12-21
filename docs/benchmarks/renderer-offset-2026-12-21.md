# Did eight bytes in the renderer slow down the crowd?

**The 3.6% slowdown did not repeat.** Keep the grouped tree flags. These
results give us little reason to add padding or require a particular
alignment for the [renderer](../../src/renderer.hpp).

## What moved

The [foliage depth counter](foliage-depth-2026-12-21.md) added one
`std::size_t` to `TreeRenderStats`. In the first build it shifted later
members of the enclosing renderer by eight bytes. Those include counters,
pointers and the small objects that manage the zombie arrays. The arrays
have their own allocations. Each [zombie](../../src/zombie_layer.hpp)
still occupied 480 bytes. Grouping three tree flags with a fourth used
existing padding and restored the original offsets.

| Bytes on x86-64 | Original | Added counter | Grouped flags |
|---|---:|---:|---:|
| Renderer size | 23,144 | 23,152 | 23,144 |
| Offset of `zombieRenderStates_` | 21,120 | 21,128 | 21,120 |
| Offset of `visibleZombies_` | 21,256 | 21,264 | 21,256 |
| Offset of `zombieRenderStats_` | 21,592 | 21,600 | 21,592 |

The original comparison also moved the start of
[`prepareZombieDraws`](../../src/zombie_renderer.cpp) by 768 bytes in
the executable. The two builds with the new foliage code put that
function at the same address relative to the executable. Of 1,800
disassembled instructions in its main body, 102 differed. All 102
differences were eight-byte adjustments to field addresses.

## Replaying the saved builds

The first four launches per build averaged 4.544 ms for the original
and 4.708 ms with the counter. In the later comparison against grouped
flags, the same original binary averaged 4.697 ms, a 3.4% change on its
own. To compare all three together, we ran each of the six possible
launch orders once on a Ryzen 5 7535HS with Radeon 660M graphics.

| Saved Release build | Completed ms/frame | CPU render ms | GPU ms |
|---|---:|---:|---:|
| Original (`ea77a3c2`) | 4.609 | 4.271 | 3.228 |
| Added counter, original flag order | 4.579 | 4.253 | 3.203 |
| Grouped flags (`b57c80d5`) | 4.581 | 4.247 | 3.204 |

Each launch ran six rounds of the [open crowd](../../tests/benchmark_zombie_crowd.cpp)
at 1280 × 720 with 32 warmup and 64 measured frames per round. All 18
launches drew 100,000 idle actors in ten draws with six million triangles.
Every reference screenshot matched byte for byte. The two foliage builds
each won three comparisons. Their mean difference was 0.002 ms, well
within the variation across launches.

## Moving the fields while keeping the code fixed

A temporary harness linked the Release renderer at `1c78683e`. Within
each process it placed eight renderer objects at eight-byte intervals
modulo a 64-byte cache line in separate page-aligned slots. It transferred
the same crowd between them outside timing. We checked the addresses of
the actor, render state, visibility, staging and camera arrays, the
100,000 LOD3 count and the final poses for every block.

Each of four processes ran 16 cycles through all eight positions in
balanced order, with eight warmup and 24 timed frames per position.
We used logical CPUs 0, 4, 4 and 0, reversing the slot assignments for
the second pair. This measured camera preparation alone, without GPU
draws. Moving the whole object tests the crowd fields' alignment, while
also moving the other renderer fields.

The original stack location allowed four positions for the start of
`zombieRenderStates_` within a cache line. The table pairs each with
its eight-byte shift. Times are mean render-thread CPU ms per frame.

| Byte positions | Original position | Shifted position |
|---|---:|---:|
| 0 → 8 | 3.458 | 3.460 |
| 16 → 24 | 3.468 | 3.463 |
| 32 → 40 | 3.461 | 3.467 |
| 48 → 56 | 3.458 | 3.459 |
| All four | 3.461 | 3.462 |

The original slowdown remains unexplained. This differs from the earlier
[per-actor animation layout problem](crowd-code-pages-2026-12-19.md).
With 488-byte records, the blend pointer fell outside the cache line
prefetched for the frame on 12,500 of 100,000 actors. The current record
keeps those fields together.
