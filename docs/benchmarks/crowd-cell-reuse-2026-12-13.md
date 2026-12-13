# Reusing collision candidates in the crowd grid

December 2026. Comparison with `5db7ede` on a Ryzen 5 7535HS, Linux,
Release build, logical CPU 6.

The [crowd solver](../../src/zombie_crowd.cpp) can reuse cell lookups
across nearby movers, slides and simulation ticks. Its [sector tables](../SIMULATION_QUERIES.md#reusing-live-crowd-cells)
store pointers to live buckets and remember empty cells. Every move reads
the latest positions, recomputes its padded bounds and spends the original
neighbor budget. Only cells in the mover's sector qualify. The previous
empty-sector test runs first.

## Choosing the scope

Three designs were tested in scratch builds.

* Remembering the same rectangle only during a slide saved about 20% in
  a packed convergence test. The town routes averaged fewer than one
  traveler slide per tick, leaving little opportunity for reuse there.
* Maintaining eight links per occupied cell helped packed crowds but cost
  about 20% in a sparse grid. Each new occupied cell had to find its
  neighbors even when the actor never needed another lookup.
* Lazily remembering cells in an 8 m sector avoided that bookkeeping.
  The implementation allocates a 520-byte table only after a qualifying
  sweep. It also adds a pointer to each sector record on this machine.

## Isolated movement checks

A temporary harness recorded two real movement streams, each with 60 warmup
and 900 measured ticks on the scenarios below. It replayed population changes,
sweeps and steering calls in order. All 1,699,502 nonzero moves in the horde
and 1,484,704 in the mixed scenario retained identical sweep outputs and
neighbor counts. The steering outputs matched too.

The same harness drove 6,400 actors on an 80 × 80 lattice toward its center
in stable ID order. Each actor committed its result before the next moved.
Hashes covering every committed position and aggregate check counts matched. Timings cover
grid setup, movement and grid updates only. One untimed correctness pass
preceded three timings per launch. The table averages two launch medians
per build in original, updated, updated, original order.

| Lattice spacing, step length, ticks | Original | Updated | Time saved |
| --- | ---: | ---: | ---: |
| 0.65 m, 0.15 m, 70 | 426.0 ms | 332.0 ms | 22.1% |
| 0.74 m, 0.02 m, 90 | 160.4 ms | 112.5 ms | 29.9% |
| 11 m, 0.02 m, 90 | 33.67 ms | 33.86 ms | −0.6% |

The isolated case continued to use the empty-sector check. Its two launch
pairs disagreed on the direction of the small timing difference. The
[tracked crowd test](../../tests/test_zombie_crowd.cpp) also exercises two
10,000-actor replays and independently checks the final separations.

## Town simulation

The [walker benchmark commands](zombie-walker-updates-2026-12-09.md#reproduce-a-single-run)
ran with CPU 6, 60 warmup and 1,800 measured ticks at 60 Hz. Each launch
alternated 60-tick unprofiled and profiled blocks. The horde ran in A B B A
order and the mixed scenario in B A A B order, where A is original. The
horde had 1,600 travelers. The mixed scenario had 1,000 travelers and 450
nearby actors initially investigating the observer. Rendering, networking
and physics advancement are excluded.

In separate launches each row averages the two launch medians and p95s
for **unprofiled** ticks. Both scenarios gave one win and one loss in
their paired comparisons. Timing variation extended to stages outside the
collision code.

| Scenario | Median update, ms | p95 update, ms | Median profiled sweep, ms |
| --- | ---: | ---: | ---: |
| Horde | 1.562 → 1.665 | 2.786 → 3.184 | 0.189 → 0.210 |
| Mixed | 2.699 → 2.749 | 3.881 → 4.128 | 0.236 → 0.231 |

The last column uses only the profiled ticks and covers all crowd sweeps
in one tick. The small number of runs gives limited precision.

For a closer comparison, two processes took turns on the same core.
Each paused and resumed inside a profiled block. Discarding the first
unprofiled block left 14 matched blocks of 60 unprofiled ticks per build.
The original went first in the horde and second in the mixed scenario.

| Scenario | Median update, ms | p95 update, ms | Mean update, ms | Faster block medians |
| --- | ---: | ---: | ---: | ---: |
| Horde | 1.488 → 1.492 | 2.588 → 2.583 | 1.617 → 1.618 | 6 of 14 |
| Mixed | 2.720 → 2.649 | 3.956 → 4.112 | 2.802 → 2.798 | 9 of 14 |

Mean tick time barely changed. The mixed median improved while the p95
got worse. The evidence supports keeping the cache for packed movement.
Neither town scenario establishes a consistent whole-simulation speedup.

Across all 1,800 measured ticks, the horde reused 360 of 663 lookups per
tick (54%) and the mixed scenario reused 806 of 1,319 (61%). These are
fine-cell lookups including empty cells. The existing isolation check
already skipped about 1,616 and 1,284 searches per tick respectively.

For both scenarios the route files, starting positions, final poses and
quality reports matched byte for byte. Every tick retained the same
crowd moves, neighbor checks, empty-sector skips and budget stops. No
runtime path searches were requested. The [benchmark](../../tests/benchmark_zombie_updates.cpp)
writes both cell counters alongside these checks.
