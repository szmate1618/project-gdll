# Adaptive GPU queue timing on the Radeon 660M

21 December 2026 · OpenGL 4.6 · Mesa 24.2.8 · Linux, GLFW and GLX · Release build based on `95f6da7e`

**Keep driver scheduling as the default.** Hidden walks showed a shorter
queue with adaptive pacing. In a matched test with real buffer swaps,
the driver already kept the queue short. The experiment did not establish
a reduction in input-to-screen latency.

## Why presentation matters

The same 360-frame forest walk ran with a hidden window and with a
384 × 216 window presenting the 1080p render at swap interval zero.
All four final images matched exactly. Delay measures the time from just
before polling input until the GPU finished drawing the frame. It excludes
waiting before polling, display scanout and panel response.

| Presentation | Queue | Mean earlier frames pending at input | Mean delay | Delay p99 |
|---|---|---:|---:|---:|
| Hidden, flush only | Driver | 14.95 | 60.81 ms | 72.27 ms |
| Hidden, flush only | Adaptive | 4.88 | 23.05 ms | 25.96 ms |
| Windowed, VSync off | Driver | 1.00 | 8.23 ms | 10.31 ms |
| Windowed, VSync off | Adaptive | 1.00 | 8.22 ms | 10.26 ms |

The display reported 60 Hz with its output disabled. Both windowed runs
spent about a second in the final GPU drain, and the interval-one test
stalled. Use hidden runs for throughput. Check visible pacing separately
with an active display, verifying that the requested swap interval takes
effect. Intel hardware and normal VSync-on gameplay remain untested.

## Hidden throughput

The experimental limiter used delayed GPU timer results to choose a limit
of two to eight frames. It targeted about 22.5 ms of GPU work including the
current frame. It waited before sampling input and could wait for part of a
frame when two whole frames would exceed the target.

Each row compares driver scheduling with adaptive pacing. CPU p99 includes
elapsed queue waits. GPU gap p99 measures the interval between consecutive
GPU completions.

| Scene | Completed FPS | CPU p99 (ms) | GPU gap p99 (ms) | Mean delay (ms) |
|---|---:|---:|---:|---:|
| Street | 314.2 → 314.6 | 7.89 → 5.13 | 4.73 → 4.73 | 51.1 → 22.3 |
| Close encounter | 218.2 → 220.0 | 13.41 → 7.30 | 6.40 → 6.38 | 73.4 → 22.6 |
| Forest walk | 253.2 → 254.4 | 11.39 → 6.35 | 5.72 → 5.73 | 62.2 → 23.3 |
| Clearing | 306.8 → 306.1 | 9.83 → 6.17 | 5.35 → 5.35 | 53.3 → 22.2 |
| Close encounter at 205% render scale | 63.0 → 63.1 | 47.56 → 20.88 | 20.55 → 20.57 | 251.7 → 21.6 |

A fixed three-frame limit gave lower mean delay in the street and close
encounter at native resolution (9.5 and 13.7 ms). At 205% scale it took
47.4 ms against 21.6 ms for the adaptive policy. The similar GPU gaps give
little evidence that lower CPU p99 translated into smoother visible output.

The walks used predictive scenery, eight zombies, fresh saves, a fixed
1/60 s simulation step, the same extra startup draws and 120 settling
frames. Timings cover 1,440 frames per launch at 1080p or 600 frames at
3936 × 2214, including the final GPU drain. The street and both encounter
loads used two launches per policy in opposite order.
The street and native encounter pool the two versions of the limiter,
which used the same policy above two frames. The 205% case uses the
revised partial wait for both adaptive runs. The other walks and fixed-depth
controls used one launch each. Differences below 1% in throughput
are too small here to establish a speedup.

The separate 100,000-zombie open-area capacity test at 1280 × 720
averaged 215.7 FPS with driver scheduling and 216.7 FPS with adaptive
pacing across four 64-frame rounds. It contributes no weight to the walks.

## Experiment archive

The experimental branch `codex/experimental-adaptive-gpu-queue` preserves
the first policy at `cff4244b` and the revised version at `f7c83177`.
Its `experiments/gpu-queue/README.md` covers the diagnostic build, replay
settings, interactive chart, timing tables and resolution-change traces.
Both commits are separate from the main renderer.
