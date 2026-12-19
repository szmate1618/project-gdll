# Server tick cost with active ragdolls

With 400 ragdolls in continuous motion, mean server work fell from **48.69
to 12.47 ms per tick**. The slowest optimized tick took 16.77 ms, just over
the 16.67 ms available at 60 Hz. At 200 ragdolls the slowest optimized tick
took 11.65 ms.

## Results

Each cell compares the original one-worker build with the timer patch and
four workers. Each build ran twice at each population, in opposite order on
the second pass. Times are milliseconds. The p95 is the nearest-rank 95th
percentile of the 480 measured ticks per build and population.

| Awake ragdolls | Mean Box3D | Mean whole tick | Whole tick p95 | Ticks over budget |
|---:|---:|---:|---:|---:|
| 0 | 0.011 → 0.012 | 0.225 → 0.227 | 0.309 → 0.311 | 0 → 0 |
| 100 | 8.95 → 1.38 | 12.58 → 4.62 | 15.18 → 5.91 | 7 → 0 |
| 200 | 18.90 → 2.46 | 24.05 → 7.21 | 26.26 → 9.35 | 480 → 0 |
| 400 | 39.69 → 4.41 | 48.69 → 12.47 | 53.22 → 14.07 | 480 → 1 |

### Separating the changes

Mean whole-tick milliseconds with the original library and with the
[stall timer patch](../../patches/README.md#continuous-collision-stall-timers)
at different worker counts. The two-worker cases and the patched single-worker
200-ragdoll case used one run each. All other entries used two.

| Awake ragdolls | Original, 1 worker | Patched, 1 worker | Patched, 2 workers | Patched, 4 workers |
|---:|---:|---:|---:|---:|
| 100 | 12.58 | 6.55 | 5.47 | 4.62 |
| 200 | 24.05 | 11.00 | 8.25 | 7.21 |

The timer change saved the most time on this Linux host, which uses HPET
as its clock source. Systems with cheaper clock reads may see smaller gains.
The four-worker mean at 200 ranged from 6.71 to 7.70 ms across runs.
At 400, an average 4.41 ms went to Box3D, 5.61 ms to other simulation work
and 2.43 ms to replication. Commands took another 0.02 ms.

## Method and checks

- [Reproduction commands](../BENCHMARKS.md#server-ticks-with-active-ragdolls)
  use the [server benchmark](../../tests/benchmark_server_ragdolls.cpp).
  Release build on a Ryzen 5 7535HS (6 cores, 12 threads), GCC 14.2,
  `-O3`, no LTO or PGO. The control linked the same benchmark and game
  objects against the saved Box3D `f555ee42` library with the six previous
  project patches and `GD_PHYSICS_WORKERS=1`. The automatic setting selected
  four workers, including the simulation thread. Both used four substeps,
  continuous collision detection and normal sleep settings.
- On `output/godollo.glb`, four stationary players joined near (−681, −357)
  with the default 100 m zombie radius and 1,000 parked cars. The benchmark
  knocked down all outdoor zombies and staggered impulses across the population
  every half second. It logged 120 warmup ticks and 240 measured ticks per run.
  Exactly 1,100, 2,200 and 4,400 bodies were awake during the three measured
  stress cases. The idle control had no awake bodies.
- [Server timing](../../tests/benchmark_server_tick.hpp) covers input,
  `World::step`, snapshots, pose compaction, encoding and acknowledgments.
  The 20 Hz snapshot schedule sent to two, one and one peers on successive
  ticks. Each peer could receive up to 100 poses per send. All three stress
  cases encoded 32,000 poses per measured run. Every rig still simulated
  each tick. The benchmark excludes transport, real network delays, pacing,
  rendering, spawn costs, fixture impulses and output checks.
- Across all 360 ticks of each matched run, SHA-256 hashes of the ragdoll
  transforms and bone palettes matched, as did awake counts, snapshot counts,
  pose counts and encoded byte totals. A separate fast sphere versus mesh
  check confirmed that explicitly enabling stall diagnostics restored all
  three warnings and their six clock reads, with identical impact height.
