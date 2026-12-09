# Daytime town rendering

The renderer skips local lighting calculations on town surfaces when the
night blend is zero and there are no active point lights. It also culls
offscreen sections of large fences, railways and fitted paths using the
existing terrain and road index. Neither change lowers the detail level,
shadow resolution or view distance.

## Completed frames at four cameras

Median completed frame time fell by 8.6–11.7% across four daytime views.
The optimized renderer finished faster in all 24 paired blocks. The last
column counts triangles removed across the camera and sun passes together,
measured separately with `GL_PRIMITIVES_GENERATED`.

| Camera | Before (ms) | After (ms) | Time saved | Fewer triangles per frame |
| --- | ---: | ---: | ---: | ---: |
| Street | 3.186 | 2.894 | 9.2% | 68,040 |
| Shop | 3.282 | 2.897 | 11.7% | 66,248 |
| Path near buildings | 2.628 | 2.402 | 8.6% | 68,770 |
| Industrial yard | 2.798 | 2.486 | 11.1% | 54,444 |

These are medians of six block averages on an AC-powered Radeon 660M,
Mesa 24.2.8, Release build, 1280×720, 1024² sun shadows, nearest vegetation
filtering and the distant cache off. A local instrumented map benchmark
alternated the order of the two modes each round in one process. The control
used the full town shader and restricted direct chunk culling to terrain and
roads, as in `e9684a3`. Both modes used the same loaded data. Each block
ran 24 warmup and 128 measured frames, flushing each frame and waiting for
GPU completion at the block boundary. At each camera, the two RGB captures
were identical and matched the corresponding standalone builds.

To compare separate builds, use the [map benchmark](../BENCHMARKS.md#other-isolated-renderer-comparisons)
with this camera file and `3 128 day- --throughput`. The published map SHA-256
was `b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.

```text
0 day-street eye -526.465 0.127522 296.095 yaw -90 pitch 0
1 day-shop eye -777.2 -2.67591 758.2 yaw -135 pitch 0
2 day-facade eye -656.325 3.13896 229.86 yaw -90 pitch 0
3 day-industrial eye -1967.99 18.1946 -1585.78 yaw -90 pitch 0
```

Those separate launches used 60 warmup frames per block and showed larger
reductions of 10.8–17.8%. Clock speeds and background work can vary between
launches, so the table uses the alternating comparison.

## In-game noon check

The standalone viewer ran 300 fixed steps at the shop spawn with the HUD,
300 zombies, vehicle scenery and bird flocks. After discarding the first
60 frames, median GPU time fell from 1.859 to 1.693 ms and median CPU render
time fell from 1.704 to 1.317 ms. GPU time at the 95th percentile rose
slightly from 2.728 to 2.769 ms. The final screenshots were byte-identical.
This was one short run per build with a stationary player and audio disabled.
It does not predict sustained gameplay FPS.

```bash
./build/godollo_viewer output/godollo.glb --spawn -777.2 758.2 \
  --time-of-day 12 --day-length 0 --hidden --windowed --resolution 1280x720 \
  --fixed-step --frames 300 --no-audio --frame-profile build/benchmarks/noon.csv \
  --screenshot build/benchmarks/noon.ppm
```

## Camera motion and controls

The [motion benchmark](../BENCHMARKS.md#experimental-distant-scenery-cache)
used `2 80 town` with 32 warmup frames per round and a fixed 60 Hz timeline.
The table gives median asynchronous GPU milliseconds over 160 frames per
case. Each column pair compares separate builds with matching shaders.

| Camera motion | Cache off, before | Cache off, after | Cache on, before | Cache on, after |
| --- | ---: | ---: | ---: | ---: |
| Stationary | 2.646 | 2.402 | 2.098 | 1.918 |
| Walking at 1.5 m/s, turning 40°/s | 2.747 | 2.503 | 2.185 | 1.968 |
| Turning 180°/s | 2.660 | 2.395 | 2.201 | 1.968 |

All six motion captures matched. With the optional cache enabled, the 95th
percentile rose from 3.738 to 5.375 ms when stationary and from 3.825 to
4.732 ms while walking. It fell from 5.368 to 2.962 ms during fast turns.
With the cache disabled, all three 95th percentiles fell.

All 15 standard map captures matched with `2 96 all`. Median GPU time fell
from 2.877 to 2.414 ms in the standard daytime street view. Night town
medians changed by less than 0.08 ms. The 95th percentile for night driving
in town rose from 3.605 to 5.680 ms. These map runs exclude simulation,
audio, the HUD and presentation.

The [open-area crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
retained all 100,000 actors, 10 draws and 6 million triangles in every round.
Its capture and metadata matched. Median GPU time rose from 5.794 to
6.012 ms and median CPU render time fell from 10.878 to 10.703 ms. The
crowd has no town streets or fences. CPU and GPU work overlap, and these
single-launch measurements do not establish a crowd speedup.
