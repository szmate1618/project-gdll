# Zombie cache-locality audit

**Rebuild visibility bounds in source-ID order when almost the whole
crowd needs a rebuild.** This saved about 1.5 ms per completed frame
with 100,000 moving actors. Keep the existing group walk for ordinary
sparse movement. Sharing collision cells with pursuit steering was a
smaller opportunity. These measurements come from temporary variants of
`1c78683e`. The `experiment/zombie-cache-locality` branch collects the
conservative refit, steering cache and two record compactions for further
testing. The measurements below isolate the individual changes.

## What the CPU reads

These are Release measurements with GCC 14.2 on x86-64, a Ryzen 5 7535HS
with 64-byte cache lines, 512 KiB L2 per core and 16 MiB shared L3. The
GPU was the integrated Radeon 660M. Sizes exclude separately allocated
storage. A big record can be cheap when a loop visits a small part of it.

| Record | Bytes | Access pattern and implication |
|---|---:|---|
| [ZombieInstance](../../src/zombie_layer.hpp) | 480 | A transform update reads the start through byte 95. The frame, clip and blend pointer at 224, 228 and 232 already share a prefetched line. Activation also checks flags at 376–377 and the root translation at 208. |
| [ZombieRenderState](../../src/renderer.hpp) | 56 | Selection walks these in increasing source ID. It uses both ends, from asset and local index to clip and camera slot. At 100k the array occupies 5.6 MB. |
| [ZombieGPUInstance](../../src/renderer.hpp) | 100 | Moving transforms write the first 64 bytes. Camera selection uses phase, frame and step at 64, 80 and 88. Ten character types distribute the writes over ten arrays. |
| [Visibility result and location](../../src/zombie_visibility.hpp) | 16 and 24 | Ordered results feed selection. Rebuilding a group follows its member IDs into the location array, then follows a pointer to each character's world bounds. |
| [ZombieBehavior](../../src/zombie_behavior.hpp) and [ScenarioRoute](../../src/zombie_layer.hpp) | 824 and 672 | Each includes 104 bytes of walking support cache and 448 bytes of contact candidates. Only active behaviors and travelers own these records. |
| [Crowd body](../../src/zombie_crowd.hpp) | 72 | Neighbor tests read 12 bytes of feet. The presence flag starts 64 bytes after the feet. Both fields are needed for the moving actor. |
| [Spatial index location](../../src/zombie_spatial_index.hpp) | 32 | Two cell coordinates, a bucket slot and a presence flag. Four [population-sized indexes](../../src/zombie_shooting.cpp) allocate these slots. |

This audit follows the [eight-byte renderer investigation](renderer-offset-2026-12-21.md).
The earlier [animation alignment fix](crowd-code-pages-2026-12-19.md) is in
the baseline. A prior [separate pose array](crowd-and-interiors-2026-12-19.md)
cost 2.4 MB at 100k and gave inconsistent results. Leave pose ownership
alone. Splitting the behavior and travel caches would affect a much smaller
population than the 480-byte records. We did not prototype that split.

## Visibility bounds

The [current refit](../../src/zombie_visibility.cpp) visits each group
whose membership or bounds changed. After actors cross cell boundaries,
the group's member order can jump around the source arrays. The test
cleared the same group bounds, walked the location array once in source
order and accumulated each live box into its group if the group was dirty.
It then cleared the dirty flags and rebuilt parent blocks as usual.
Empty groups, slot reuse, member buffer trimming, envelope checks, frustum
tests and the final output order kept their existing rules. No second
copy of the bounds or new per-actor storage was needed.

### Measuring the cause

The temporary probe timed the actual update and camera preparation
functions from the [open crowd](../../tests/benchmark_zombie_crowd.cpp).
All 100,000 actors were in view. Four processes used logical CPUs 4, 0,
0 and 4, with balanced order within each process, six warmup frames and
16 timed frames per block. The numbers below are mean milliseconds per
frame. Each moving comparison has 24 paired blocks. The view and
population stayed fixed within a process.

| Work | Group order | Source order | Source order faster |
|---|---:|---:|---:|
| Refit, first 1,000 actors moving | 0.020 | 0.132 | 0/24 |
| Refit, all 100,000 moving | 1.658 | 0.289 | 24/24 |

With all actors moving, retired instructions rose from 3.32 to 4.12 million
per refit, while cycles fell from 7.20 to 1.22 million. Demand data cache
fills attributed to local memory fell from 37,871 to 223. With 1,000
movers, only 1,662 members in 24 groups needed a refit on the sampled
last frame. Reading the entire 100,000-entry array wasted time.

We counted user-mode cycles, instructions and local demand, hardware
prefetch and software prefetch fills together on the calling thread.
The [counter definitions](water-crowd-2026-12-19.md#repeating-the-counter-measurements)
include local DRAM or I/O. These counts describe the source of fills.
They do not count every cache miss. Enabled and running times matched.

### When to switch

A first rule switched when at least half the occupied groups were queued
and their members covered at least half the slots. That was too permissive.
With 64 actors per cell and randomized IDs, the 51,200-member refit
rose from 0.344 to 0.529 ms. With only one actor per cell, even counting
the affected members could add measurable work.

The more conservative trial required at least 4,096 slots, at most one
occupied group per 16 slots and at least half the occupied group count
in the dirty queue before counting members. It switched only if the
queued groups contained at least 90% of all slots. Vacant slots count
toward the denominator because the scan visits them too. These are
experimental thresholds for this CPU.

| Synthetic 100k refit, all groups dirty | Group order, µs | Conservative trial, µs |
|---|---:|---:|
| 64 per cell, IDs together | 332 | 332 |
| 64 per cell, IDs shuffled | 671 | 278 |
| 32 per cell, IDs shuffled | 695 | 324 |
| 16 per cell, IDs shuffled | 708 | 377 |
| 1 per cell, IDs together | 1,187 | 1,203 |

The sweep used 100,000 bounds stored in ID order, four cell populations,
ordered and seeded shuffled IDs, and seven fractions of groups updated
on two cores. Each case had 12 paired measurements. All group and parent
bounds matched. With 16 actors per cell, ordered IDs and 90% coverage,
the trial still lost 13 µs. Being dense alone does not guarantee a win.
The [visibility tests](../../tests/test_zombie_visibility.cpp) passed with
the original walk, adaptive choice and forced source-order scan.

### Completed frames

The [open field](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
used 1280 × 720, a fixed 60 Hz timeline, ten character types, ten camera
draws and six million triangles. In each process both paths used the same
renderer, actors, allocations and executable. We alternated which path
ran first. Each block used 32 warmup and 64 measured frames with the
standard GPU drain. Unlike the CPU probes, these processes had no CPU
affinity restriction or hardware counter reads.

| All 100,000 moving | Original ms/frame | Trial ms/frame | Trial faster |
|---|---:|---:|---:|
| First rule, four launches | 21.373 | 19.796 | 24/24 |
| Conservative rule, two launches | 20.953 | 19.490 | 12/12 |

With the conservative rule the CPU render interval fell from 9.681 to
8.175 ms. GPU time changed from 5.154 to 5.074 ms. These intervals
overlap. The benchmark animates and moves the actors synthetically. It
does not simulate 100,000 independent AI decisions.

The conservative rule never selected the scan with 0 or 1,000 movers.
The short controls nevertheless slowed down, so we repeated just those
cases with 16 pairs per launch instead of four.

| Moving out of 100k visible | Short control → trial, ms | Longer control → trial, ms | Longer trial faster |
|---|---:|---:|---:|
| 0 | 4.487 → 4.644 | 4.661 → 4.567 | 19/32 |
| 1,000 | 4.539 → 4.639 | 4.849 → 4.848 | 16/32 |

Neither control established a repeatable change. Across the completed
frame trials, all 88 captures matched byte for byte within their workload.
Final displayed frames and clips matched at each block boundary. All
draw, triangle and visible actor checks passed. The dense result applies
to a mass of moving zombies. The usual Gray–Scott scenario has about
1,000 travelers and a large dormant reserve. These results give no reason
to expect a similar rendering gain on that route.

## Prefetching and rendering records

The [transform update](../../src/zombie_renderer.cpp) already requests
the future staging and bounds destinations 12 changed IDs ahead. With
all actors moving, removing these two hints slowed the update in all
24 comparisons. Demand fills nearly tripled. Adding two more hints for
the source actor's first field and clock was slower in 16 of 24 blocks.

| Transform update, 100k moving | Mean ms | Demand fills per frame |
|---|---:|---:|
| Existing destination prefetch | 5.872 | 23,850 |
| No destination prefetch | 7.898 | 68,278 |
| Destinations and source | 6.116 | 26,262 |

The separate displayed-pose hint was less decisive. With idle actors,
selection averaged 3.017 ms at the current 20 actors ahead, 3.003 at
eight, 3.024 at 40 and 3.011 with it disabled. With all actors moving,
disabling it gave 6.814 → 6.689 ms and won 22/24 comparisons. This was
a runtime switch in an instrumented loop. Check uninstrumented full
frames, sparse visibility and multiple code placements before changing
that policy. Keep the two transform hints.

## Collision and pursuit

We recorded calls to [crowd movement](../../src/zombie_crowd.cpp) and
[pursuit steering](../../src/zombie_crowd_steering.cpp) from the
[headless update benchmark](../../tests/benchmark_zombie_updates.cpp).
This used the real map, seed 42, 60 warmup and 300 measured steps at
60 Hz. Gray–Scott used the scenario spawn (−700, 300), 53,000 outdoor
actors, 10,000 dormant slots and 1,000 travelers. The pursuit case
started the nearest 450 investigating the player. The [crossing horde](../../scenarios/test-horde/scenario.toml)
had 1,600 travelers and a player at (2258.579, 2258.579).

Separate replays retained the original update, erase, sweep and steering
order. We compared each returned vector bit for bit and checked the
per-sweep budget and total neighbor checks. Replay times include reading
the trace and writing answers. Only the complete update timings below
measure effects on the rest of the simulation.

### Smaller records

Moving `present` from byte 64 into padding at byte 12 reduced the body
to 64 bytes. A second version aligned that record to 64 bytes. A third
used a separate 16-byte feet and presence array with 48 bytes of grid
membership per ID. Each saves 800,000 bytes at 100k. Eight replays per
layout rotated the order across logical CPUs 0 and 4.

| Crowd replay, mean µs/step | Original | Packed | Packed and aligned | Separate positions |
|---|---:|---:|---:|---:|
| Gray–Scott | 74.2 | 70.6 | 71.4 | 73.0 |
| Gray–Scott, 450 investigating | 197.3 | 194.4 | 195.2 | 197.7 |
| Crossing horde | 88.7 | 87.5 | 87.2 | 88.3 |
| Synthetic packed 10k | 9,853 | 9,754 | 9,712 | 9,495 |

Most sweeps proved the sector empty on the recorded routes. In ordinary
Gray–Scott about 1,000 of 1,142 moves per step took that shortcut and only
17 neighbors needed collision checks. To stress the opposite extreme,
the synthetic replay used 10,000 shuffled IDs on a 0.95 m grid, one
steering query, sweep and update per actor, six warmup steps and 36 timed
steps. Only there did the separate position array give a clear advantage.
The simple flag move is the cheapest memory saving to pursue.

The [20 m index](../../src/zombie_spatial_index.cpp) also fit in less
space by reserving an invalid bucket slot for absence. A location fell
from 32 to 24 bytes. Four arrays of 100,000 entries would save 3.2 MB.
One-index replays of the recorded feet and stationary activation query
returned identical ordered IDs. They took 9.27 → 9.41 µs on Gray–Scott,
14.00 → 13.95 µs with pursuit and 14.14 → 14.41 µs on the horde.
The [spatial tests](../../tests/test_zombie_spatial_index.cpp) passed.
Treat this as a memory option only.

### Sharing the existing sector cache

Steering can reuse [live 1 m buckets](../SIMULATION_QUERIES.md#reusing-live-crowd-cells)
inside the actor's 8 m sector and look up only the cells beyond its edges.
The loop visits the same cells and neighbors in the same order, reads live
feet and keeps the separate 64-neighbor steering limit. Caching only fully
contained searches reduced pursuit replay time from 199.6 to 181.0 µs.
Reusing in-sector cells even for searches crossing an edge gave 164.1 µs.
All six paired replays agreed on the direction of both changes.

The second variant then ran in the full headless simulation. Each scenario
ran eight seeded populations on CPU 4, alternating original (A) and trial
(B) in ABBA BAAB order. Timings cover `updateBehavior` with detailed stage
clocks off. They exclude loading, rendering, networking and physics steps.

| Mean ms per complete update | Original | Shared tables | Faster pairs | Live tables at end |
|---|---:|---:|---:|---:|
| Gray–Scott | 0.910 | 0.905 | 4/4 | 162 → 170 |
| Gray–Scott, 450 investigating | 1.737 | 1.702 | 4/4 | 221 → 289 |

The pursuit run ended with 68 extra 520-byte tables, about 35 kB before
allocator overhead. The trial retired about 125,000 fewer instructions
per tick, though local demand fills rose by 9%. The saving came with
fewer hash lookups. Keep steering and sweep counters distinct if this
goes into the game, since the prototype combined table hit counts.

The [crowd tests](../../tests/test_zombie_crowd.cpp) passed. Per-step
movement and neighbor counts, budget stops, sight checks, final poses
and end-of-run contact and navigation records matched. There were no
runtime path searches. These small CPU gains are specific to the tested
workloads and hardware. No gameplay frame-rate improvement is established.

## What to try in the game

1. Start with the adaptive visibility refit if the target is a dense
   moving crowd. Exercise removals, reused group slots, mixed passes,
   ray queries and transitions between sparse and dense movement.
   Keep the thresholds provisional until tested on another CPU.
2. For pursuit-heavy gameplay, try the shared steering lookup separately.
   Check sector edges, budget exhaustion and how many tables stay live
   on a long route. The payoff in normal play was only 5 µs per step.
3. If memory is the priority, pack the body flag first. The two compactions
   together could save 4 MB per 100,000 slots across the four indexes
   and crowd bodies. We measured them independently. Avoid a general
   conversion to separate arrays based on the packed-grid stress test.
