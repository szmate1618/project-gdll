# Daylight tree shading in rain, mist and local light

We tried four ways of extending the [clear daylight tree
programs](daylight-tree-detail-2026-12-28.md) in the OpenGL renderer. Three helped on the
test machine.

* **Weather.** Keep the fixed tree mask, daylight and ground fog calculation when the
  clear sky weight changes. Read the actual weight each frame.
* **Extra lights.** Use the same program for other players' flashlights, multiple cars,
  rear lamps and muzzle flashes. The existing lighting code still evaluates every
  contributing light.
* **Low detail.** Compile the clear daylight program with the Low crown gradient and no
  grouped leaf samples.
* **Cached walls and terrain.** Fixing the detail level in the four cache programs gave
  mixed results. We left them unchanged.

The [selector](../../src/tree_renderer.cpp) and [fragment
shader](../../shaders/basic.frag) add two programs per eligible tree layer during loading.
One handles Low in clear daylight. The other shares the weather and lighting work across
all four detail settings. Neither requires recompilation on a weather change or a shot.
The original clear path still accepts a flashlight and one headlight pair.

## Measurement

Control revision `77669cff`, GCC 14.2, CMake Release (`-O3 -DNDEBUG`), Ryzen 5 7535HS with
integrated Radeon 660M, Mesa 24.2.8, OpenGL 4.3 target on a 4.6 context for the viewer.
The prepared Gödöllő map came from GLB `b84d6b2f57961a57` (SHA-256 prefix), with water,
33,002 mapped trees and 148,382 forest trees and shrubs. Both builds used the same assets.
All map timings are hidden 1920×1080 with 3072² sun shadows. CPU work overlaps GPU
execution. No run measures display latency.

### First-person walks

A simpler prototype replaced the clear programs with versions that could handle every
light. In the clear east forest its completed time rose from 7.687 to 7.953 ms. It lost
all eight timed blocks despite looking almost flat in a fixed view. This is why the final
version keeps the cheaper clear path.

We alternated the saved original and final viewer builds in two pairs per route, reversing
the order for the second pair. Each launch ran 600 fixed simulation steps. Four 96-frame
blocks followed 120 settling frames and 24 warm-up frames per block. The [walk
timer](../BENCHMARKS.md#first-person-gameplay-walk) includes GPU completion. Each build
contributes 768 timed frames per route. FPS is the reciprocal of mean completed frame
time.

| Walk | Metres | Frame (ms) | FPS | FPS change | Paired FPS changes | Faster blocks |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| East, clear, Cached | 15.29 | 7.688 → 7.669 | 130.1 → 130.4 | +0.3% | 0.0%, +0.5% | 5/8 |
| East, clear, Low | 15.29 | 7.762 → 7.068 | 128.8 → 141.5 | +9.8% | +9.8%, +9.8% | 8/8 |
| East, rain, Cached | 15.29 | 9.116 → 8.485 | 109.7 → 117.9 | +7.4% | +7.5%, +7.4% | 8/8 |
| West, mist, Full | 13.94 | 10.529 → 9.959 | 95.0 → 100.4 | +5.7% | +6.2%, +5.2% | 8/8 |
| Town, clear, Cached | 1.44 | 5.864 → 6.183 | 170.5 → 161.7 | -5.2% | -9.5%, -0.3% | 2/8 |

The east forest uses baked-only AO. The west forest uses Full detail with Full AO. The
town route uses Cached with baked-only AO and 100 zombies. Movement in town was obstructed
after just 1.44 m. Treat that route as a populated street control.

CPU simulation, preparation and rendering are means in milliseconds. These times can
include stalls on the calling thread. Flush includes the hidden-window flush and the
end-of-block wait. GPU timings are asynchronous. Sample counts show how many queries
returned a value out of 768. Missing samples were excluded from GPU statistics.

| Walk | Sim | Prep | Render | Flush | GPU | GPU p95 | GPU p99 | Samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| East, clear, Cached | 0.970 → 0.996 | 3.372 → 3.301 | 2.239 → 2.241 | 1.097 → 1.121 | 7.282 → 7.284 | 10.67 → 10.88 | 13.75 → 13.07 | 759 / 756 |
| East, clear, Low | 0.926 → 0.909 | 3.576 → 3.070 | 2.103 → 2.044 | 1.146 → 1.022 | 7.340 → 6.681 | 10.95 → 9.99 | 14.01 → 12.75 | 759 / 756 |
| East, rain, Cached | 1.060 → 0.971 | 3.774 → 3.607 | 3.175 → 2.899 | 1.064 → 0.998 | 8.688 → 8.105 | 12.41 → 12.41 | 15.06 → 14.20 | 768 / 768 |
| West, mist, Full | 1.280 → 1.106 | 4.450 → 4.584 | 3.290 → 2.819 | 1.468 → 1.392 | 10.089 → 9.582 | 13.61 → 13.47 | 15.92 → 15.62 | 755 / 755 |
| Town, clear, Cached | 1.778 → 2.221 | 1.426 → 0.849 | 1.763 → 2.331 | 0.887 → 0.767 | 5.493 → 5.746 | 8.89 → 9.23 | 10.88 → 11.39 | 766 / 766 |

Across all five walks, CPU work at p95 and p99 was 15.17 → 14.57 and 18.84 → 18.41 ms. The
number of CPU samples over 16.67 ms fell from 101 to 81 out of 3,840 per build. Those
counts exclude the flush and drain, so they cannot predict missed display refreshes.

Median time from launch to the fixed-step loop was 9.55 → 9.27 seconds including loading.
The first final-build launch on the clear route took 11.12 seconds, then 9.13 seconds on
the repeat. This did not isolate cold linking or clear the driver cache. A one-second
process monitor caught background compilation or linking during seven of the 20 launches.
Concurrent CPU work can also affect GPU time on this integrated part. One interrupted
launch ended during loading and was rerun.

We saved the eight pre-HUD samples per affected route in separate untimed replays. Their
hashes matched the timed viewer runs. Across the 24 distinct comparisons, at most four
pixels changed in a frame by a single level per channel. Depth matched exactly. Camera
positions, distance, visible actor counts and shadow caster counts also matched. The clear
forest and town had identical pre-HUD colour and depth samples. The final town
screenshots, taken after the HUD, varied by one channel level even between launches of the
same version. The mist route differed by up to 22 town draws over a 96-frame block. In a
separate trace the changed draws coincided with [adaptive terrain
resolution](../../src/terrain_shading.cpp) switching on different frames as asynchronous
coverage queries completed. Tree counts and tree draws matched in that trace.

**Town is inconclusive.** One trial launch took 6.494 ms while the other took 5.872 ms.
Mean CPU simulation alone varied from 2.634 to 1.809 ms. We repeated both pairs during a
sustained background build. Completed time averaged 6.459 → 6.492 ms, with opposite
results in the two pairs (6.490 → 6.215 and 6.427 → 6.768 ms). Mean GPU time was 5.872 →
5.879 ms. The repeated pre-HUD captures matched exactly. Keep the initial slowdown and the
repeat separate. A quiet street test on a longer unobstructed route would give a better
estimate.

### Fixed cameras

A separate local harness switched shader programs within one renderer. It used the real
map, sky, crops, weather and shadows with no distant cache, ambient occlusion, simulation
or actors. Each camera ran six rounds, alternating order for two variants and rotating and
reversing it for three. We warmed 24 frames per variant in round one, then 12 in later
rounds. Each block timed 32 frames with at most four outstanding GPU queries and a final
drain. The table compares the original with the selected variant. Completed time is the
median across rounds. GPU and CPU values are per-frame means unless marked p95. All values
are milliseconds.

| Camera and condition | Visible trees | Completed | GPU | GPU p95 | CPU render | Faster rounds |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| East, rain | 24085 | 9.757 → 9.198 | 8.589 → 7.997 | 11.978 → 8.403 | 2.259 → 1.990 | 6/6 |
| West, mist, Full | 11422 | 9.889 → 9.194 | 8.432 → 7.827 | 8.531 → 7.979 | 1.208 → 1.123 | 6/6 |
| Old forest, rain, 100 m | 402 | 10.260 → 9.716 | 8.719 → 8.233 | 9.003 → 8.451 | 0.437 → 0.438 | 6/6 |
| Old forest, rain, unrestricted | 24828 | 10.441 → 9.784 | 9.241 → 8.587 | 12.586 → 9.010 | 1.968 → 1.822 | 6/6 |
| Aerial, overcast | 2156 | 16.191 → 14.072 | 13.993 → 12.040 | 14.574 → 12.522 | 0.326 → 0.307 | 6/6 |
| Clearing, rain | 17070 | 8.301 → 7.869 | 7.062 → 6.693 | 7.144 → 6.731 | 1.226 → 1.189 | 6/6 |
| Town, rain | 11046 | 7.143 → 6.943 | 6.091 → 5.895 | 6.122 → 5.903 | 1.204 → 1.192 | 6/6 |
| West, clear, Low | 11422 | 8.602 → 7.979 | 7.265 → 6.800 | 7.412 → 6.910 | 1.529 → 1.580 | 6/6 |
| East, mist | 24085 | 9.626 → 9.042 | 8.467 → 8.017 | 10.313 → 9.832 | 2.977 → 2.746 | 6/6 |
| West, overcast | 11422 | 9.502 → 8.778 | 8.042 → 7.557 | 8.135 → 7.849 | 1.917 → 1.825 | 6/6 |
| East, clear, Low | 24085 | 8.661 → 8.274 | 7.533 → 7.366 | 7.888 → 11.320 | 2.608 → 2.620 | 6/6 |
| East, rain, Low | 24085 | 8.812 → 8.376 | 7.768 → 7.304 | 9.635 → 7.756 | 3.010 → 2.843 | 6/6 |
| East, remote flashlight | 24085 | 11.038 → 10.444 | 9.787 → 9.228 | 13.121 → 12.641 | 2.546 → 2.566 | 6/6 |
| East, muzzle flash | 24085 | 10.094 → 9.548 | 8.867 → 8.338 | 12.224 → 11.751 | 2.703 → 2.796 | 6/6 |
| East, two cars | 24085 | 10.420 → 9.967 | 9.221 → 8.655 | 12.555 → 10.479 | 2.636 → 2.714 | 6/6 |
| West, rain and all three lights, Full | 11422 | 11.898 → 11.094 | 10.186 → 9.528 | 10.429 → 9.651 | 1.739 → 1.758 | 6/6 |

The overview is particularly sensitive to foliage coverage. A busy compiler shared the CPU
and GPU power budget during parts of the Low and additional light trials. Repeating the
remote flashlight, muzzle flash and two-car cases with 48 frames per block also saved time
in all six rounds for each. The two-car timing exercised headlights. The [canopy
regression](../../tests/test_tree_canopy_renderer.cpp) separately checks light from the
second car, red braking and white reversing lamps on a textured leaf.

Across the selected fixed-camera comparisons, tree counts, draws, triangles, town draws,
shadow casters, terrain resolution, cache use and captured depth agreed. At most five of
2,073,600 pixels changed in a frame, by at most one level per 8-bit channel.

### Cached wall and ground experiment

In a separate trial we replaced the uniform `uCosmeticDetail` with the constant 2 only in
the four [world shading programs](../../src/world_shading.cpp). We cleared pages before
warming each variant. Both sets of captures matched exactly. Six pairs per view used 56
frames, then 44 in a second pass with reordered views. Positive numbers indicate less
completed time in the trial. These are medians of paired differences in milliseconds.

| Active cache view | First pass | Repeat | Mean GPU time on repeat |
| --- | ---: | ---: | ---: |
| Apartments | +0.134 | +0.031 | 7.816 → 7.954 |
| House | +0.012 | −0.084 | 6.966 → 7.037 |
| Lane | −0.017 | +0.019 | 6.322 → 6.341 |
| Ground looking down | −0.003 | −0.058 | 4.909 → 4.914 |
| Road | +0.038 | −0.084 | 6.136 → 6.131 |
| Grass | +0.003 | +0.416 | 4.340 → 4.315 |

The grass result varied substantially between runs with little change in GPU time. A
concurrent benchmark also affected part of the first pass. The repeat gave no reliable
gain across surfaces. The old facade in the [wall
fixture](../../tests/world_shading_views.txt) used zero pages, so it only served as a
control.

### Open crowd

The 1280×720 control has no vegetation. We used two launches per build in control, trial,
trial, control order, each with six 64-frame rounds. All 1,536 measured frames submitted
100,000 idle actors in ten draws and six million triangles. The four captures were
byte-identical.

Completed time was effectively flat at 4.934 → 4.946 ms per frame (round ranges
4.647–5.451 and 4.803–5.399). Mean CPU simulation, preparation and rendering were 0.003 →
0.003, 0.002 → 0.002 and 4.650 → 4.647 ms. GPU mean, p95 and p99 were 3.146 → 3.090, 4.330
→ 4.327 and 4.880 → 4.566 ms. Presentation was disabled. This tests shared renderer
overhead. It does not measure active crowd AI.

## Reproduction

Build each revision in Release. Pair its executable with its own shader directory. Run
from the repository root with the same prepared map, default graphics settings and fresh
output paths. The following example measures one rainy walk and the [standard open
crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1).

```bash
cmake --build build --target godollo_viewer benchmark_zombie_crowd test_tree_canopy_renderer -j4
mkdir -p build/benchmarks
out=$(mktemp -d build/benchmarks/daylight-XXXXXXXX)
cp build/godollo_viewer "$out/"
"$out/godollo_viewer" output/godollo.glb --shader-dir shaders \
  --hidden --fixed-step --frames 600 --windowed --resolution 1920x1080 \
  --time-of-day 12 --day-length 0 --no-audio --scrub-clumps \
  --sun-shadow-resolution 3072 --cosmetic-detail cached --ambient-occlusion baked-only \
  --spawn 2354.35 -1250.22 --benchmark-walk 180 --no-zombies --animation-time 115 \
  --doodad-save "$out/doodads.json" --window-save "$out/windows.sav" \
  --frame-profile "$out/frames.csv" --screenshot "$out/last.ppm"
./build/benchmark_zombie_crowd assets/zombies/models "$out/crowd" \
  --world-shading-cache --shadow-resolution 3072
```

For clear and Low, replace `--animation-time 115` with `--clouds` and select the
corresponding detail setting. For mist use `--spawn -2715.12 2366.71 --benchmark-walk -105
--animation-time 180` with Full detail and Full AO. For the town control use `--spawn
-526.465 296.095 --benchmark-walk -90 --clouds` and replace `--no-zombies` with
`--zombie-count 100 --zombie-radius 150`. Freezing the weather and animation input leaves
the fixed 1/60 s simulation step intact.

For the diagnostic camera tests use the [standard forest, clearing and aerial
views](../BENCHMARKS.md), plus the grounded old forest at (2249.35, −1250.22) facing 180°
and the town spawn above. Sample the forecast at 0, 60, 115 and 180 seconds for clear,
overcast, rain and mist respectively. Use a remote flashlight aligned with the camera, a
flash two metres forward with an eight-metre range, or two headlight pairs five and ten
metres ahead. The temporary program switch and image readbacks were confined to the
benchmark directory.
