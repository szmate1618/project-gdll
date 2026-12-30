# Cached materials and first-use stalls, 2026-12-27

These results describe commit `1898f6fa`. The subsequent merge uses
[shared combat preparation](crowd-depth-2026-12-27.md) for close crowds
and blood spray. The per-mesh loading draws described below are historical.

Changing Cosmetic detail to Cached used to link four programs every
time. The first selection took **247–255 ms** with an empty Mesa cache
and **41–48 ms** with a populated one. After the change it took
**0.02–0.04 ms** in all eight launches. This is the time to apply the
setting. Drawing the first frame still takes time.

The [viewer and game client](../../src/graphics_settings.cpp) now run
[hidden 128×72 draws](../../src/renderer_warmup.cpp) using the loaded
map. They cover daylight materials, a close car if available, a wall
large enough for caching, a downward view for both ground layers and
night lighting. Previously a forest start could miss all close cars.
The renderer also prepares the night path on maps without lamps.

The [material cache](../../src/world_shading.cpp) retains its programs,
wall index and 13.5 MiB texture array across changes. On this map the
two index vectors reserved 2.27 MiB of CPU memory. This storage now
remains allocated on Off, Low and Full. These modes skip page selection,
fills and lookups. Leaving Cached invalidates the page assignments,
including those for the loading cameras. Only the player's view
determines which pages are valid during play.

## First use

Single observations in milliseconds, comparing commit `e0f367a6` with
the new implementation. The control already had the [lamp warm-up](streetlights-2026-12-27.md).
Each configuration ran once per build with a separate empty Mesa cache
and again using that cache. The diagnostic waited for GPU completion
at each boundary and read back color and depth after each group of 12
draws. These waits and readbacks are confined to the diagnostic.

| Event | AO | Empty cache | Reused cache |
| --- | --- | ---: | ---: |
| First car view after loading in the forest, Off | Off | 282.0 → 33.0 | 309.7 → 30.2 |
| Same start, select Cached | Off | 255.30 → 0.02 | 44.13 → 0.03 |
| Same start, first Cached draw | Off | 277.4 → 50.8 | 274.8 → 48.2 |
| Same start, first Cached wall | Off | 62.2 → 15.4 | 61.8 → 16.5 |
| Start at car, first Cached draw from Off | Off | 44.6 → 81.6 | 48.9 → 51.9 |
| Start at car, first Cached draw from Full | On | 48.8 → 49.0 | 31.3 → 41.8 |
| Start at car, first Cached wall | On | 59.0 → 30.2 | 57.4 → 30.4 |
| Forest start without lamps, first car view | Off | 298.0 → 20.3 | 288.1 → 25.2 |
| Same start without lamps, first dusk draw | Off | 44.6 → 9.6 | 66.8 → 8.1 |

The first draw alone did not always get faster. The diagnostic pauses
between views to hash two 1080p buffers. Four additional launches on
the new build omitted readbacks and hashing but kept the GPU waits.
With AO off, the first Cached frame after Off took 14.6 and 15.5 ms.
With AO on, switching from Full took 14.5 and 16.0 ms. Returning to Cached
a second time took 12.1–18.2 ms across the four launches. The forest
to car jump still took 18.8–32.1 ms. The first Full frame with AO took
61–72 ms after resizing from the hidden loading resolution.

Each launch switched to Cached four times. The control made 32 explicit
shader compile calls and 16 program links after loading. The new build
made none. The driver can still do additional work on a first draw.
One camera per material cannot cover every mesh and rendering state.

The measured loading section included vehicle uploads and hidden draws.
At the car, extra loading was 0.01–0.11 s across the two AO settings.
After a forest start it was 0.63 s with lamps and 0.73–0.80 s without.
These probes used a car and no zombies. They exclude the rest of loading.

## Close crowds and first frames

The first full-size frame previously linked another four programs for
flashlight dust, distant scenery and the HUD backdrop. With the new
setup all 73 links with AO off and 75 with AO on happened before the
first gameplay frame. Separate instrumented launches counted zero
`glCompileShader` and `glLinkProgram` calls on frames 1–600 in both cases.

There were also stalls with no application shader calls. In a separate
diagnostic that waited for each program's draws to finish, detailed
flashlight shadows took about 576 ms on the first frame. The close
crowd depth pass took 83 and 28 ms around frames 156 and 268. Loading
now uses the configured shadow casters and draws one idle pose for
each eligible close [zombie mesh](../../src/zombie_renderer.cpp).
It does not move any actors. The regular frame loop has no added waits.

The [multiplayer follow-up](flashlight-casters-2026-12-30.md) covers a
different start where all slots can still be dormant. The current renderer
prepares one idle caster for the startup material program if needed.

The table reports ranges across four runs per build, including both AO
settings. The two crowd rows show the maximum CPU frame time in each
window, using the one-based frame numbers in the profile. CPU and GPU
times overlap.

| Event | Before | With loading draws |
| --- | ---: | ---: |
| Launch to start of the viewer loop | 11.91–12.20 s | 14.20–14.35 s |
| Frame 1 CPU | 797–816 ms | 73–85 ms |
| Frame 1 GPU | 797–826 ms | 89–138 ms |
| Frame 3 CPU | 67–73 ms | 66–71 ms |
| Frames 154–159 CPU peak | 89–92 ms | 3–14 ms |
| Frames 266–271 CPU peak | 31–32 ms | 5–6 ms |

## Gameplay and controls

The street test started in Cached at 1920×1080 with 100 active zombies.
The crowd blocked the walker after 1.37 m of measured travel. This
exercises repeated close encounters. The separate forest jump tests
the sudden appearance of new geometry. All eight walk samples per
launch matched in color and depth at each AO setting. Movement and
scene counts matched as well.

Mean completed milliseconds per frame, with the two paired differences
in parentheses. Negative values mean the new build took less time.

| Test | AO | Before | With loading draws | Paired differences |
| --- | --- | ---: | ---: | ---: |
| Street | Off | 7.070 | 6.812 | −0.249, −0.268 |
| Street | On | 9.198 | 9.193 | +0.042, −0.052 |
| Open field, 100,000 idle zombies | Off | 6.304 | 6.223 | −0.523, +0.361 |
| Open field, 100,000 idle zombies | On | 6.409 | 6.409 | +0.218, −0.218 |

CPU and GPU times in milliseconds, before → after. Each row pools two
launches of 384 measured frames per build. Percentiles use nearest
rank. Presentation is separate from CPU work.

| Test | AO | Simulation | Preparation | Render CPU | Present | GPU | GPU p95 | GPU p99 | CPU p99 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Street | Off | 1.88 → 1.86 | 1.86 → 1.65 | 2.30 → 2.29 | 1.03 → 1.00 | 6.69 → 6.42 | 9.86 → 9.54 | 13.08 → 10.65 | 32.08 → 13.33 |
| Street | On | 1.95 → 1.88 | 3.77 → 3.85 | 2.46 → 2.41 | 1.00 → 1.03 | 8.87 → 8.80 | 12.45 → 12.44 | 13.13 → 13.10 | 32.11 → 18.67 |
| Field | Off | 0.00 → 0.00 | 0.00 → 0.00 | 5.96 → 5.87 | 0.00 → 0.00 | 3.76 → 3.86 | 5.54 → 5.74 | 6.10 → 6.07 | 12.15 → 12.12 |
| Field | On | 0.00 → 0.00 | 0.00 → 0.00 | 5.94 → 5.93 | 0.00 → 0.00 | 4.09 → 4.09 | 5.97 → 6.01 | 6.44 → 6.33 | 11.76 → 11.75 |

Street CPU frames over 16.67 ms fell from 13 to 2 with AO off and 19
to 15 with AO on, out of 768 per build and setting. The longest remaining
measured CPU frames were 21.8 and 31.4 ms respectively. GPU samples over
16.67 ms fell from 6/767 to 0/766 and 4/768 to 0/768. A few timer results
were unavailable. All 768 samples per field configuration stayed under
16.67 ms. The averages give little evidence of a change to sustained
throughput with AO on or in the open field.

The 1280×720 field had 100,000 rendered actors, 10 draws and 6 million
triangles, with Cached selected. Eight fixed 1080p map views in Off
averaged 8.059 → 8.078 ms with AO off and 10.044 → 10.019 ms with AO on.
These included a road, a parked car, the previous 100 m forest boundary,
forest interior, clearing, aerial view, facade and town. All control
images and counts matched. These controls ran before the final
loading-only shadow and crowd changes. Their direct renderer harnesses
bypass those loading draws.

## Remaining hitches

The first full-resolution frames are still slow. During play, CPU frame
194 exceeded 21 ms on all four new runs. In a separate AO-on trace, a
single check for GPU timer availability in the optional frame profiler
took 26.6 ms on that frame and 66.1 ms on frame 3. Disabling CSV profiling
moved this work to the regular [GPU timer](../../src/gpu_timer.cpp).
Its availability check took 73.2 ms on frame 3 and up to 16.7 ms in
measured blocks. Neither timer requests a result until the driver marks
it ready. Waiting inside an availability check can reflect earlier GPU
work. These traces cannot establish how long the player sees a frozen
image. The benchmark also takes synchronous screenshots between timed
blocks. Those frames are excluded.

The first use of other effects can still construct programs, including
[fire and torches](../../src/fire_renderer.cpp) and
[blood spray](../../src/blood_mist_renderer.cpp). Enabling AO in play
also creates its programs. Those actions were not part of the walks.

## Image checks

All 96 first-use comparisons matched depth and active page counts.
64 matched color exactly. The two wall samples, downward view and
midnight view differed in each launch. In a separate pixel comparison
of the forest-start case with lamps and AO off, the wall, ground and
night captures differed at 508, 138 and 104 of 2,073,600 pixels. The
maximum channel change was 1/255. The wall page itself matched byte for
byte. The cause of the last rounding difference on the wall is unclear.

The [general grass shader](../../shaders/basic.frag) now takes texture
gradients after scaling the coordinates, as the dedicated terrain shader
does. This corrected a one-channel discrepancy in the distant scenery
regression test that also reproduced on the control. No comparison
tolerance changed. The single-player client was also checked at 1080p
with Cached and AO enabled, using a separate profile.

## Repeating the measurements

Both builds used GCC 14.2, `-O3 -DNDEBUG`, Mesa 24.2.8 and the integrated
Radeon 660M of a Ryzen 5 7535HS on AC power with the performance profile.
Use the same prepared map, vehicles, nearest tree filtering and 3072²
shadows across revisions.

For the [first-use diagnostic](cosmetic-off-2026-12-27.md#how-to-repeat-the-comparison),
use the parked Corolla view at (727.7, −1303.2) m, eye height 1.55 m,
yaw −108°, pitch −9°. Use full terrain materials, no flashlight and
no distant cache. Call `initializeRendererSettings` with Full, then
resize to 1080p. For the forest starts, give the loading function the
camera at (−2715, 79, 2366) m with yaw −105° and pitch 5° instead.
For the no-lamp case omit the pole file. The AO-on trial starts the
visible sequence on Full. The other three start on Off.

At hour 15 draw the initial setting, Cached, Full and Cached again.
At hour 15.8 draw Cached, Full and Cached at (−1322.47, 17.73, −190.1) m,
yaw −20.66°, pitch −10°. Look down at the car at −60° at hour 15,
then visit the forest at hour 10. Return to the car in Off at 15 and
18.01 and switch to Cached at midnight. Use 12 draws per step with
animation and presentation time fixed at 1 s. Count application shader
calls in a separate trace with the linker's `--wrap` for `glCompileShader`
and `glLinkProgram`. Use a fresh Mesa cache directory per build and
case, then reuse it for the second launch.

For the [fixed-step walk](../BENCHMARKS.md#first-person-gameplay-walk),
use [isolated settings](road-edges-2026-12-27.md#repeat-the-routes)
with 1,000 m distant scenery, object shadow casters, Cached and both
values of `ambient_occlusion`. Set `run` to an unused directory and
`viewer` to the corresponding build. Run from each revision's root.

```bash
mkdir -p "$run"
"$viewer" output/godollo.glb --shader-dir "$PWD/shaders" \
    --cosmetic-detail cached --sun-shadow-resolution 3072 \
    --hidden --fixed-step --frames 600 --windowed --resolution 1920x1080 \
    --time-of-day 15.5 --day-length 0 --no-audio --scrub-clumps --clouds \
    --spawn 266.651 -654.739 --benchmark-walk -86 --zombie-count 100 --zombie-radius 150 \
    --doodad-save "$run/doodads.json" --window-save "$run/windows.sav" \
    --screenshot "$run/last.ppm" --frame-profile "$run/frames.csv" > "$run/run.log" 2>&1
```

Time launch to the line-buffered fixed-step message. Use a simulation
step of 1/60 s, 120 settling frames and four blocks of 24 warm-up and
96 measured frames. Compare the four `WALK_BLOCK` times. Run old/new
with AO off and new/old with AO on, then reverse the order. The
[open field](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
uses six rounds of 64 frames per launch. Use the
[fixed view procedure](cosmetic-off-2026-12-27.md#how-to-repeat-the-comparison)
with two rounds of 32 frames per camera and one paired launch per AO
setting.
