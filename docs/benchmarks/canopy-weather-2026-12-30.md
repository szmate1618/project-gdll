# Cloud cover and canopy lighting

On the Radeon 660M, full overcast removed about 2 ms per frame on a forest
walk. The same path under a clear full moon cost about 0.21 ms more.
The [canopy map](../FORESTS.md) took 17.36 MiB of RG8 texels on this level
(3017 × 3016). Five CPU builds on the loaded map took 135–145 ms each,
excluding upload. The cloud sampler keeps the 1 MiB tile in CPU memory.

## Completed frames

These are mean milliseconds per completed frame with a Release build, Linux,
Mesa 24.2.8 and OpenGL 4.6. Each pair used a local build based on `e4703ec0` before the
lighting changes, then the updated executable and shaders. A second pair
reversed the order. Both used the same map, placements and forest
patches. The timings cover the combined changes. Differences use unrounded times. The hidden runs omit VSync.

| Workload | Before | After | Change |
| --- | ---: | ---: | ---: |
| Clear noon walk | 7.45 | 7.47 | +0.02 |
| Storm at noon | 8.03 | 5.95 | −2.08 |
| Midnight walk, full moon | 7.11 | 7.32 | +0.21 |
| 12 daylight cameras | 7.27 | 7.51 | +0.25 |
| 8 fixed night cameras, base light only | 6.75 | 6.76 | +0.02 |
| Open field, 100,000 zombies | 4.83 | 4.89 | +0.05 |

At 1920 × 1080 the two walk means for each build differed by at most
0.08 ms. Each walk had 120 settling frames and three blocks of 24 warmup
and 96 measured frames. The camera, travel distance and six depth samples
matched. All eight zombies stayed out of view. The storm went from 709
trees per frame in the sun shadow pass to zero. The other walks kept
their caster counts. The held flashlight remained on.

Fixed cameras used 60 warmup frames and three blocks of 48 frames per
view at 1920 × 1080. The daytime cost ranged from +0.10 ms in the
unrestricted old forest to +0.47 ms in the industrial view. Geometry and
depth matched at all 20 views. All eight base-night images matched exactly.
The separate 1280 × 720 [open crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
used six rounds of 64 frames per run. Every frame submitted 100,000 zombies,
10 draws and 6 million triangles. The captures matched. The 0.05 ms difference
was smaller than the 0.15 ms variation between control runs.

## Timing detail

One further profiled run per walk and build sampled 288 timed frames.
The crowd rows use the 768 frames per build above. Times are milliseconds.
CPU work and asynchronous GPU intervals overlap. The GPU columns omit
unavailable timestamps and include the sample count. Missing timestamps
are especially frequent at night, so use the completed frames above for
comparisons. The hidden presentation step averaged 0.003 ms on walks and
zero in the crowd.

| Run | Simulation | Preparation | CPU render | CPU work mean / p95 | GPU mean / p95 | GPU samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Clear before | 0.86 | 3.54 | 1.76 | 6.16 / 12.28 | 7.08 / 10.37 | 272 |
| Clear after | 0.87 | 3.62 | 1.82 | 6.31 / 12.75 | 7.20 / 10.35 | 276 |
| Storm before | 0.88 | 3.66 | 2.24 | 6.78 / 13.64 | 7.69 / 11.12 | 283 |
| Storm after | 0.82 | 1.87 | 1.77 | 4.46 / 12.87 | 5.56 / 7.52 | 212 |
| Moon before | 0.82 | 2.52 | 1.58 | 4.92 / 18.34 | 6.73 / 8.12 | 175 |
| Moon after | 0.88 | 2.43 | 1.79 | 5.10 / 15.12 | 6.92 / 8.26 | 179 |
| Crowd before | 0.003 | 0.001 | 4.56 | 4.57 / 5.56 | 3.17 / 4.40 | 768 |
| Crowd after | 0.003 | 0.001 | 4.62 | 4.62 / 5.37 | 3.11 / 4.33 | 768 |

## Reproduction

Build `godollo_viewer`, `benchmark_render_wins` and `benchmark_zombie_crowd`
from each revision with matching shaders. From the project root, choose a
fresh output directory for each run.

```bash
out=$(mktemp -d build/benchmarks/canopy-XXXXXXXX)
./build/godollo_viewer output/godollo.glb --hidden --fixed-step --frames 480 \
  --windowed --resolution 1920x1080 --day-length 0 --time-of-day 12 \
  --animation-time 115 --no-audio --no-lightning --spawn -2715.12 2366.71 \
  --benchmark-walk -105 --zombie-count 8 --doodad-save "$out/moves.json" \
  --screenshot "$out/walk.ppm"
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json tests/outdoor_views.txt shaders "$out/map" \
  3 48 all --throughput --sun-receiver-culling --building-appearance --1080p
./build/benchmark_zombie_crowd assets/zombies/models "$out/crowd"
```

For clear noon use `--animation-time 0`. For the full moon also set
`--time-of-day 0`. Add `--frame-profile "$out/walk.csv"` for stage timings.
