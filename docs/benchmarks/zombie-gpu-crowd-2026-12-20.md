# GPU-driven zombie crowd on the Radeon 660M

With all 100,000 actors moving, OpenGL 4.3 compute reduced completed frame
time from **21.61 to 16.77 ms** (46.3 to 59.6 frames/s) while preserving the
current camera poses on the CPU. With the crowd idle, frame time increased
from **5.08 to 6.98 ms**. Both effects held in all 12 paired rounds.

| Workload | Variant | Completed ms/frame | Change vs baseline | CPU render ms | GPU interval ms |
| --- | --- | ---: | ---: | ---: | ---: |
| Moving | baseline | 21.612 | — | 10.302 | 6.980 |
| Moving | gpu | 16.769 | −22.4% | 5.227 | 7.681 |
| Moving | gpu-only | 13.347 | −38.2% | 1.384 | 6.924 |
| Idle | baseline | 5.080 | — | 4.757 | 4.194 |
| Idle | gpu | 6.978 | +37.4% | 6.654 | 6.929 |
| Idle | gpu-only | 5.614 | +10.5% | 0.062 | 4.859 |

Moving actors make the ordinary camera query and per-actor animation
selection expensive. Offloading both saved about 5 ms of CPU rendering time
even with feedback. Idle actors already share a clock and reuse staged
records. Compute work and synchronous readback outweighed those smaller
savings. Even without feedback the idle trial took longer to complete.

The trial stays in the benchmark. The regular OpenGL 3.3 viewer path is
unchanged. A practical next test would vary the fraction of moving actors
and the fraction visible to a street camera. The prototype supports intact
idle, walking and running actors with standard distance detail. Gameplay
with wounds, live poses, animation blends, flashlight shadows or player
eyesight would need additional handling.

## What ran

The [OpenGL 4.3 trial](../../src/zombie_gpu_crowd.cpp) uses the viewer's
existing meshes, material shaders and baked animation textures. The
[compute shader](../../shaders/zombie_crowd.comp) transforms the bounds,
tests the camera and sun frusta independently, selects a mesh and animation
rate, and samples each actor's clip. A second dispatch compacts each list
in source order using 128-actor visibility masks. It writes instance
counts into indexed indirect commands for each mesh. The CPU still binds
the mesh and material for each draw.

The idle case uploads a 96-byte record per actor once per trial and updates
the shared clip time per model. The moving case writes all 9.6 MB directly
into a freshly mapped range each frame. Any changed actor currently triggers
a full refresh. At 100,000 actors the output buffer reserves 50 MB for four
camera lists and one sun list. The overview writes 10 MB of visible records.
Shared system RAM still sees traffic from those reads and writes.

- **baseline** uses the normal CPU visibility, pose selection and instance uploads.
- **gpu** reads back the current frame and distance for each actor (0.8 MB)
  and the command counts before drawing. It publishes the poses used by shot
  queries and ragdoll handoff and skips empty draws.
- **gpu-only** omits that CPU feedback. It issues all 40 camera commands,
  including 30 empty ones in the overview. The benchmark reads the command
  history after the timed block. This diagnostic leaves gameplay poses stale.

Both GPU modes retain the ordinary CPU transform updates and spatial index.
The GPU replaces the camera query. A subsequent CPU shot query can incur
the cost of refitting dirty index bounds. The measured frames have no shots.
The synchronous feedback path also waits on previous GPU work. GPU timestamp
intervals can include gaps while the CPU prepares or publishes data.

## Method and checks

Linux Release build on a Ryzen 5 7535HS with integrated Radeon 660M,
radeonsi Mesa 24.2.8. The reported runs used Mesa's OpenGL 4.3 and GLSL 430
version overrides. The driver also ran the trial with its normal 4.6 context.
Two independent launches per workload each exercised all six orders of the
three variants. Each variant ran 32 warmup and 64 measured frames per round
on the same fixed 60 Hz timeline. Times are medians of 12 round means per
variant (768 measured frames). Completed frame time includes the behavior
update, renderer preparation, command submission and the final GPU drain.
Presentation is excluded. CPU and GPU intervals overlap.

The [standard open field](../BENCHMARKS.md) at 1280 × 720 shows the entire
crowd. All 100,000 actors use mesh level 3, with ten nonempty draws and
6,000,000 camera triangles. Sun shadows are enabled but no actor falls inside
the overview's shadow frustum. The moving case updates every transform and
clock, with half walking and half running. AI pursuit, navigation and dynamic
physics are outside the workload.

The [benchmark](../../tests/benchmark_zombie_crowd.cpp) checks indirect
commands for every warmup and measured GPU frame. An untimed ground camera
also checks each mesh level, shadows, actor pose retirement and a shot against
the CPU reference. Camera levels 0 through 3 contained 27, 168, 740 and 2,674
actors, respectively. Sun shadows used 739,680 triangles. The pose feedback
matched the CPU frames and clips for the initial overview, the ground view
and the end of the first round. Initial, ground and first-round final captures
matched byte for byte in both GPU modes.

## Reproduce

Use the [local zombie assets](../../assets/zombies/README.md) with all three
prepared levels. Run each comparison twice with fresh output directories to
repeat the measurement.

```bash
cmake -S . -B build
cmake --build build --target benchmark_zombie_crowd -j4
export MESA_GL_VERSION_OVERRIDE=4.3 MESA_GLSL_VERSION_OVERRIDE=430
./build/benchmark_zombie_crowd assets/zombies/models build/benchmarks/gpu-idle --compare-gpu-crowd
./build/benchmark_zombie_crowd assets/zombies/models build/benchmarks/gpu-moving --compare-gpu-crowd --moving
.venv/bin/python tools/summarize_render_benchmark.py build/benchmarks/gpu-idle
.venv/bin/python tools/summarize_render_benchmark.py build/benchmarks/gpu-moving
```

Use `throughput.csv` for completed frame times. The profiler summary reports
separate CPU and GPU intervals. The Mesa overrides are optional on hardware
already exposing OpenGL 4.3 or newer.
