# Daytime movement through town

The comparison uses `a1946c4` as the control. The Release builds ran on a
Radeon 660M with Mesa 24.2.8 at 1280×720. The map SHA-256 was
`b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
All runs kept the original view distance, geometry detail and sun shadows.

## Walking with the game running

The worst CPU frame during movement fell by about 59% with either cache
setting. Two launches per build and mode gave 1,920 moving frames each.
CPU work on frames 164, 181 and 249 fell from 21.2–31.0 ms to 2.8–6.8 ms
across the four walks. No moving frame in the new runs exceeded 16.67 ms
on either timer. The uncached median increased, so these results support
fewer long stalls on this route, with mixed results for typical frames.

| Distant cache | Timer | Median (ms) | p95 (ms) | p99 (ms) | Max (ms) |
| --- | --- | ---: | ---: | ---: | ---: |
| Off | CPU work | 3.90 → 4.10 | 6.72 → 6.90 | 9.75 → 8.41 | 29.73 → 12.27 |
| Off | GPU | 3.07 → 3.40 | 6.70 → 6.77 | 8.60 → 8.46 | 38.74 → 15.57 |
| On | CPU work | 3.44 → 3.11 | 6.90 → 6.24 | 8.83 → 8.33 | 31.03 → 12.77 |
| On | GPU | 2.88 → 2.74 | 6.98 → 6.76 | 9.43 → 8.33 | 31.26 → 10.86 |

Three stalls recurred when turning past parked vehicles and a flock.
The CPU profiler charged most of the delay to checking a previous frame's
OpenGL query. In separate diagnostic runs, synchronizing individual draws
localized the delays to vehicle and bird draws in frames 163, 180 and 248.
The first vehicle upload now exercises the loaded levels of detail and
glass in a one-pixel viewport before the normal scene clear. If the first
flock is offscreen, the bird pass submits one clipped low-detail instance.
Later empty bird passes skip state setup. Normal rendering adds no GPU waits.
This shifts work to the first frame. Its CPU time ranged from 707 to 939 ms
in the control and 739 to 866 ms with warmup. That variation precludes a
precise estimate of the added startup cost. The final game captures differed
from the first control by at most two RGB levels out of 255 per channel.
Repeated controls differed by up to three.

The test used a local copy of the viewer entry point with default settings,
the HUD, physics, 300 active zombies, 1,000 cars and 1,152 birds. It used
these arguments, with `--distant-scene-cache` added for the second mode.

```text
output/godollo.glb --spawn -526.465 296.095 --time-of-day 12 --day-length 0
--hidden --windowed --resolution 1280x720 --fixed-step --frames 1080
--no-audio --frame-profile <run>.csv --screenshot <run>.ppm
```

For reproducibility, the local input override after event polling and
before processing movement was

```cpp
app.keys[GLFW_KEY_W] = frameCount >= 120;
app.rig.camera().setOrientation(-90.f + std::max(0, frameCount - 120) * .75f, 0.f);
```

This gives two full turns over 960 moving frames at a fixed 60 Hz simulation
step. Camera positions sampled every 120 frames matched. Timings exclude
the initial 120 stationary frames. CPU work includes simulation, preparation,
render submission and any driver waits in those stages. GPU timestamps can
include gaps between submissions. The two measurements overlap and exclude
window presentation. Percentiles use the nearest rank.

## Isolating town and tree rendering

Run the [distant scene benchmark](../BENCHMARKS.md) with the town filter.

```bash
./build/benchmark_distant_scene output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json build/forest_perf/billboard-views.txt \
  shaders build/benchmarks/town-motion 4 240 town
```

The benchmark starts at (−526.465, 0.128, 296.095), uses 32 warmup frames per
round and allows up to four frames in flight. It omits actors, simulation,
HUD and presentation. The walking camera travels at 1.5 m/s and turns at
40°/s. The fast turn is 180°/s. The optional 1 km cache refreshes at 15 Hz.

Two launches per build in control, candidate, candidate, control order
gave 1,920 samples per mode. Packing sidedness with solid colors reduced
median town calls while walking from 1,058 to 426 with caching off. With
caching on, foreground calls fell from 177 to 102. On the 480 refreshes,
median distant calls including vegetation fell from 907.5 to 334.5.
The foreground reuses the sorted tree selection on compatible refreshes
and limits the billboard query between refreshes.

| Motion | Cache | GPU p95 (ms) | GPU p99 (ms) | GPU max (ms) | CPU render p99 (ms) |
| --- | --- | ---: | ---: | ---: | ---: |
| Walk and turn | Off | 5.19 → 2.39 | 6.17 → 2.43 | 6.47 → 9.31 | 3.69 → 2.24 |
| Walk and turn | On | 3.25 → 2.77 | 6.54 → 3.30 | 9.52 → 6.76 | 4.36 → 3.73 |
| Fast turn | Off | 4.86 → 2.34 | 6.22 → 2.37 | 11.08 → 5.13 | 4.12 → 1.95 |
| Fast turn | On | 3.66 → 2.69 | 6.05 → 2.76 | 8.65 → 4.47 | 3.93 → 2.80 |

These runs preceded restricting the new shader branch to programs that
draw buildings. A further launch with that restriction produced the same
draw counts but walking GPU p99 of 6.69 ms uncached and 6.97 ms cached.
The isolated timing gains varied substantially between launches. All six
motion captures and all 15 standard map captures matched the control byte
for byte. The static daytime street GPU median was 2.41 → 2.32 ms and
p95 was 5.65 → 5.85 ms over two rounds of 96 frames.

The [100,000-zombie open-area check](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
retained 10 draws, 6,000,000 triangles and identical captures. Across six
rounds of 64 frames the GPU median was 7.65 → 6.63 ms and CPU render median
was 12.71 → 12.87 ms. This scene contains no town buildings, cars or birds.
It serves as a control for run-to-run variation on the integrated GPU.
