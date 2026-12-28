# Walker routes and patrols

## One-way compatibility

The [test horde](../../scenarios/test-horde/scenario.toml) used seed 42,
1,600 travelers and 10,000 dormant slots. The control was the workspace
build before the route changes. Both builds used GCC 14.2, Release
(`-O3 -DNDEBUG`), logical CPU 4 on a Ryzen 5 7535HS, and the same prepared
town. Each launch ran 60 warmup ticks and 600 measured ticks at 60 Hz.
The table reports CPU milliseconds per zombie update for the 305 ticks per
launch with detailed profiling off. Rows follow launch order.

| Build | Median | p95 | p99 |
| --- | ---: | ---: | ---: |
| Before | 1.127 | 2.157 | 2.624 |
| After | 1.127 | 2.114 | 2.534 |
| After | 1.147 | 2.161 | 2.456 |
| Before | 1.210 | 2.332 | 2.886 |

Variation between launches was large enough to obscure small differences.
All four launches produced byte-identical `routes.csv`, `quality.csv` and
`final-poses.bin` and made no runtime path searches. The one-way horde
used 1,318,864 waypoint bytes. These timings exclude loading, planning,
rendering and networking.

## Repeating routes

The [town sample](../../scenarios/walker-patrol/scenario.toml) planned 36
legs for 12 walkers. Each of six shuttles planned two outbound legs. Each of
six circuits planned three outbound legs plus one return. They occupied 768
waypoint bytes. With a distant observer, all 12 remained active on the mesh
after 12,059 ticks. No additional paths were requested. The same headless
simulation using an extracted Linux client and town pack produced identical
routes, quality records and final poses.

The waypoint count depends on obstacles and distance. Each route stores
its spawn once and adds the corners and endpoint of each planned leg.
Reversals require no extra waypoints. The 10 MB limit covers waypoint
coordinates only. Sampled stop records and per-walker state use separate
memory. Repeating routes keep movement work active across laps.

## Reproduce

Run the horde command with each build and use a fresh output directory per
launch. Filter `run-0.csv` to `detailed = 0` and compare `cpu_update_ms`.

```bash
cmake --build build -j4 --target benchmark_zombie_updates
mkdir -p build/benchmarks
run=$(mktemp -d build/benchmarks/walker-patrol-XXXXXXXX)
taskset -c 4 ./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/test-horde/scenario.toml "$run/horde" \
  --steps 600 --rounds 1 --profile-block-steps 61
./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/walker-patrol/scenario.toml "$run/sample" -526 296 optimized \
  --steps 11999 --rounds 1 --profile-block-steps 61
```
