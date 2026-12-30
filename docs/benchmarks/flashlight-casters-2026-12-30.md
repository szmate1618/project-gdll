# First zombie flashlight shadow

The first zombie to cast a flashlight shadow cost a frame of 156–264 ms
on the test Radeon 660M. With the loading draw and shader cleanup, those
frames took 17–18 ms. Recording and shadows stayed on throughout.

## What triggers the hitch

The client can finish loading before it receives any active zombies.
The hidden views then draw static shadows but never use the animated
flashlight variant. The first real caster sets `uAnimationLayout` in
[basic.vert](../../shaders/basic.vert). The old shadow pass turned off
animation but left that layout set for the rigid geometry that followed.

In isolation tests, skipping the zombie flashlight draws kept the affected
door and truck segments around 18 ms. Setting just the shared-position flag
with those draws still omitted brought back 103 and 201 ms frames.
With real draws enabled, resetting the layout alone reduced the affected
frames to 67–69 ms.
The application made no shader compile or link calls after frame one.
CPU samples in LLVM and the sensitivity to draw state point to deferred
driver compilation. Waiting for the image often charged that time to
replay capture in the [frame log](../REPLAY.md#finding-a-slow-frame).

[Material loading](../../src/renderer_warmup.cpp) now uses one existing
hidden flashlight pass with the selected material program. Off has its own
program. Low, Cached and Full share one. When NPC shadows are enabled and
the beam lacks a close caster, one populated batch supplies a baked idle
pose. Only the disposable light list sees it. The next view rebuilds the
list. The [shadow pass](../../src/renderer_shadows.cpp) clears the layout
after zombies and dogs for both lights. Neither change adds a GPU wait.

## Paired replay runs

These are scripted reconstructions of the playtest. The original recordings
predate frame logging. The local solo server and campaign copies used
the Máriabesnyő package from `e7441192` to preserve protocol and map data.
The relevant renderer sources matched `ae934aaa` before the patch.
Both builds included the same local frame logger, scripted controls,
draw counters and timing probes. Runs used a 60 Hz server and a real-time
client with VSync, 1280 × 720 rendering, 1920 × 1200 presentation, Cached
detail, all shadow groups, 3072 sun shadows, no audio and 60 FPS VAAPI
capture. Release C++17, GCC 14.2, `-O3 -DNDEBUG`, Ryzen 5 7535HS,
Radeon 660M, Mesa 24.2.8 and LLVM 19.1.1.

Each cell compares one baseline and one updated run. The truck ran in
reverse order. The event is the first gameplay frame to submit a zombie
to the flashlight depth map, which can precede its appearance on camera.
CPU render includes any replay wait. GPU and CPU work overlap.

| Route | Casters | Event ms | CPU render ms | GPU ms | LLVM samples | Client setup ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| House door | 17 → 19 | 201.9 → 17.1 | 200.3 → 1.7 | 13.3 → 8.1 | 70 → 0 | 2490 → 2529 |
| Truck lap | 1 → 1 | 264.4 → 16.7 | 263.3 → 2.0 | 14.2 → 5.6 | 100 → 0 | 2355 → 2455 |
| Sunset approach | 1 → 1 | 156.2 → 18.0 | 155.6 → 2.2 | 10.4 → 6.6 | 58 → 0 | 2344 → 2414 |

Linux perf sampled the process and its threads at 501 Hz. Counts cover
the render through presentation interval. Each updated run submitted
exactly one idle caster during loading. Setup covers graphics context
initialization through release of upload memory. The observed 39–100 ms
increase includes launch variation. Earlier single-draw experiments
measured 16.9–17.8 ms at the same three events.

| Route | Recorded renders | FPS | p95 ms | p99 ms | Frames over 33.3 ms | Worst ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| House, 12 s | 678 → 692 | 57.1 → 58.3 | 17.81 → 17.85 | 18.03 → 17.99 | 3 → 1 | 201.9 → 74.3 |
| Truck, 18 s | 1019 → 1041 | 57.4 → 58.4 | 17.86 → 17.88 | 26.56 → 18.62 | 8 → 7 | 264.4 → 43.2 |
| Sunset, 36 s | 2071 → 2082 | 58.1 → 58.4 | 17.83 → 17.83 | 18.15 → 18.09 | 10 → 6 | 156.2 → 44.2 |

All recorded renders had GPU samples. Timing statistics exclude the first
1.5 s of each clip. A separate 74 ms frame at 4.37 s as the player turned
inside still showed LLVM activity. At the truck, simulation took 39 ms
of a 43 ms frame. The sunset run also had a 44 ms frame with LLVM activity.

To reproduce the event, start a fresh client with dormant slots, enable
the flashlight and record before any zombie enters the beam. At the
house, walk inside and turn back to close the door. The test delayed 41
nearby zombies until closure. For the forest, approach the truck from
the south at sunset or start nearby and circle it. There were two zombies
within 25 m of the truck and fourteen within 150 m. Live AI and camera
positions vary. Align comparisons by the first nonempty zombie draw in
the flashlight pass.

## Renderer checks

The [startup regression](../../tests/test_zombie_renderer.cpp) counts
primitives with an unused first asset and a dormant slot in the second.
It checks Off and Cached detail, then activates the real actor and reads
back the shared shader's layout after the sun pass. It also checks camera
visibility and both shadow counts. The query and readback are test-only.

For throughput, compare Release builds with the same timing code in a
baseline, updated, updated, baseline sequence. Use a fresh directory
for each executable to isolate graphics preferences. The fixed-step
walk uses the two 96-frame timed blocks from the
[walk protocol](../BENCHMARKS.md#first-person-gameplay-walk).

```bash
cmake --build build --target test_zombie_renderer test_shadow_renderer \
  godollo_viewer benchmark_render_wins benchmark_zombie_crowd -j4
./build/test_zombie_renderer
./build/test_shadow_renderer
mkdir -p build/benchmarks
run=$(mktemp -d build/benchmarks/flashlight-XXXXXXXX)
cp build/godollo_viewer "$run/"
"$run/godollo_viewer" output/godollo.glb --shader-dir "$PWD/shaders" \
  --cosmetic-detail cached --flashlight-shadows --sun-shadow-resolution 3072 \
  --hidden --fixed-step --frames 360 --windowed --resolution 1280x720 \
  --time-of-day 19.5 --day-length 0 --no-audio --spawn -526.465 296.095 \
  --benchmark-walk -90 --zombie-count 100 --zombie-radius 150 \
  --doodad-save "$run/doodads.json" --window-save "$run/windows.sav" \
  --screenshot "$run/walk.ppm" --frame-profile "$run/walk.csv"
./build/benchmark_zombie_crowd assets/zombies/models "$run/crowd"
.venv/bin/python tools/summarize_render_benchmark.py "$run/crowd"
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json tests/outdoor_views.txt shaders "$run/map" \
  1 32 all --throughput --building-appearance
```

All 20 map captures and geometry counts matched, including both old forest
distances and flashlight shadows in town and forest. The walk covered
only 1.34 m during timed blocks because the crowd obstructed the player.
All four pre-overlay color and depth samples, camera positions and actor
counts matched. Each build produced the same two final images, differing
by at most one channel value in the ammunition overlay.

| Steady workload | Before, ms/frame | Updated, ms/frame |
| --- | ---: | ---: |
| Map, mean of 20 views per launch | 5.28, 5.25 | 5.30, 5.26 |
| Walk, mean and range of four blocks | 4.38 (4.25–4.48) | 4.42 (4.26–4.61) |
| Open 100k, mean and range of six launches | 4.76 (4.69–4.84) | 4.87 (4.73–5.09) |

Map timings cover 32 completed frames per view after 60 warmup frames.
Walk CPU simulation, preparation and rendering averaged 1.45, 0.66 and
1.57 ms before and 1.51, 0.50 and 1.70 ms after. The presentation interval
averaged 0.67 and 0.70 ms in the hidden viewer. Asynchronous GPU means
were 4.06 and 4.14 ms with 382 and 381 samples across 384 timed frames
per build. The gaps came from unavailable queries.

The [open crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submitted all 100,000 actors, ten draws and six million triangles per
frame. Four additional alternating pairs used fresh executable copies.
The images were identical. Each build returned all 2,304 GPU samples.
Mean GPU time was 3.14 → 3.15 ms and CPU render time was 4.48 → 4.59 ms.
CPU work p95/p99 was 5.40/7.65 → 5.50/7.60 ms. No presentation ran.

To check the 0.11 ms difference, add `--compare-streaming` to the crowd
command and read the `baseline-stages-*.txt` files. In two extra launches
per build, the baseline mode measured 4.87 → 4.93 ms per completed frame.
Shadow rendering averaged 0.0125 ms in both builds. Zombie detail
selection accounted for 3.38 → 3.43 ms. That code was unchanged.
The [earlier code placement measurements](crowd-code-pages-2026-12-19.md)
show one possible source of variation. The cause of the small difference
here remains uncertain. This overview has no zombies in either shadow map.
