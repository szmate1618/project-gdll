# Walker update cost, 9 December 2026

Typical zombie updates got faster in both town scenarios. The slowest ticks
varied enough between runs that these results do not establish a consistent
95th-percentile improvement. The headless benchmark times `updateBehavior`
on the CPU and excludes rendering, networking and physics advancement.

The reference was `204596e`. Both Release builds used the same map, seed 42,
60 Hz simulation, 60 warmup ticks and 1,800 measured ticks on a Ryzen 5 7535HS.
The horde had 1,600 travelers. The mixed Gray–Scott scenario had 1,000
travelers and started 450 nearby zombies investigating the observer.

## Separate launches

Each build ran twice per scenario on logical CPU 0. The table pools the 900
unprofiled ticks per launch. Values are milliseconds per simulation tick.

| Workload | Median before | Median after | p95 before | p95 after |
| --- | ---: | ---: | ---: | ---: |
| Horde | 1.85 | 1.54 | 3.25 | 2.69 |
| Mixed | 3.39 | 3.13 | 4.86 | 5.71 |

## Alternating runs

To check the effect of changing machine load, two benchmark processes took
turns on logical CPU 6. Each paused during a profiled block and resumed in
that block before the next unprofiled window. Discarding the initial window
left 14 matched blocks of 60 unprofiled ticks per build. The new build went
first for the horde and second for the mixed scenario.

| Workload | Median before | Median after | p95 before | p95 after | Faster block medians |
| --- | ---: | ---: | ---: | ---: | ---: |
| Horde | 1.87 | 1.67 | 3.20 | 3.59 | 11 of 14 |
| Mixed | 3.60 | 2.71 | 6.36 | 4.59 | 13 of 14 |

## Movement checks

The builds produced byte-identical route lists, starting positions, final
poses and quality reports in each scenario. Neither build requested paths
during simulation. The number of actual neighbor checks matched on each
tick. The wider sector check let the horde skip 1,613 fine-grid searches
per tick on average, up from 1,176. Mixed runs went from 944 to 1,264.

The separate short-corner regression exercises a deliberate behavior change.
A goal fewer than 15 cm away across a blocked corner now stays reachable by
following the bend on the original route.

## Reproduce a single run

Use a different output directory for each run. Filter the resulting
`run-0.csv` to `detailed == 0` before summarizing `cpu_update_ms`.

```bash
cmake --build build --target benchmark_zombie_updates -j6
taskset -c 0 ./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/test-horde/scenario.toml build/benchmarks/walkers-horde \
  --steps 1800 --rounds 1 --profile-block-steps 60
taskset -c 0 ./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/gray-scott-corridors/scenario.toml build/benchmarks/walkers-mixed \
  -700 300 optimized --activate-nearest 450 --steps 1800 --rounds 1 --profile-block-steps 60
```
