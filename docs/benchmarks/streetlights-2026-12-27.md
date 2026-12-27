# Streetlight startup and sunset, 2026-12-27

The original viewer loaded the lamp geometry and created shaders on the
first frame after sunset. An instrumented walk on the Gödöllő map showed
**four program links on frame 181**. GPU time on that frame was 500.2 ms
and the CPU spent 483.9 ms waiting in preparation on the next frame.

After [scene setup](../../src/graphics_settings.cpp) exercised the real
night materials during loading, the same trace measured **3.7 ms of GPU
time on frame 181** and 3.8 ms in preparation on the next frame. There
were no explicit compile or link calls on frames 2–600. The four unrelated
links on frame one remained. Linker wrappers counted `glCompileShader` and
`glLinkProgram` by frame in separate diagnostic launches with ambient
occlusion (AO) off. These runs are excluded from the gameplay averages.

## First use

Single observations in milliseconds at 1920×1080 on the same Radeon 660M.
Each cell gives the old and new **first frame** with the corresponding
Mesa shader cache. Every before/after pair ran once with a new cache
directory and again with that directory populated. The diagnostic waited
for the GPU at each boundary. No waits were added to the game.

| Transition | Cosmetic detail | AO | Empty cache | Reused cache |
| --- | --- | --- | ---: | ---: |
| Sunset at the parked car | Off | Off | 309.2 → 7.6 | 145.4 → 7.7 |
| Sunset at the parked car | Full | On | 354.1 → 12.1 | 166.8 → 9.2 |
| Sunset after starting in the forest | Off | Off | 300.8 → 4.2 | 166.3 → 7.7 |
| Jump from afternoon to midnight | Off | Off | 372.0 → 7.4 | 219.0 → 5.8 |
| First switch from Off to Full at night | Full | Off | 395.6 → 15.0 | 238.5 → 13.8 |
| First switch from Full to Off at night | Off | On | 328.9 → 6.7 | 171.1 → 11.0 |

The [renderer](../../src/renderer.cpp) warms Off and Full at night. Full
also exercises the nearby ground capture. Using Low instead left 75–77 ms
on the first nighttime switch to Full. Compiling a program alone can still
leave substantial work for the driver on the first actual draw.

When the starting view is far from any light, the
[lamp renderer](../../src/streetlight_renderer.cpp) queries the vehicle
visibility index for a car near a mapped lamp. This lets a hidden draw
include close wheels and glass. Using the first lamp without looking for
a car left 146–151 ms at sunset after a forest start. Drawing all vehicle
models with the general upload routine still left 105–116 ms. Framing a
nearby vehicle in the normal scene eliminated that pause in the test.

The two extra hidden draws move work into loading. In the parked-car
diagnostic the measured setup section, including vehicle uploads, took
0.84–0.93 s before and 1.23–1.64 s after. The paired increases were
0.31–0.78 s. This excludes the rest of loading and the separate player
renderers. Lamp data, its roughly 2 MiB CPU field and 2 MiB GPU texture
can become resident earlier. Daylight still skips the lamp pass.

The forest trial teleported the camera straight to the parked car in
daylight before testing dusk. That first daylight draw still took
281–299 ms, compared with 277–308 ms before. The test isolates the
subsequent lighting change. Unseen meshes and driver-specific first use
could still stall. At this revision, enabling Cached created its own
material cache. The [follow-up measurements](cache-warmup-2026-12-27.md)
cover daylight geometry and Cached during loading.

## Gameplay walk

The viewer started under a mapped light with 100 active zombies. The
crowd blocked most of the walk, limiting travel to 1.68 m during the
timed blocks. Both builds used Cosmetic Details Off. Each row covers
two paired 600-frame launches with the same AO setting. Values are
milliseconds from the previous build to the new one. The peak CPU
column is the range of maxima within frames 176–187, including any
delayed submission stall. The first lit frame was 181 in every run.

| AO | GPU on frame 181 | Peak CPU near sunset | Mean of first block | Mean of next three blocks |
| --- | ---: | ---: | ---: | ---: |
| Off | 455–472 → 3.6–4.0 | 483–488 → 3.5–3.7 | 10.006 → 4.586 | 5.559 → 5.456 |
| On | 483–501 → 5.4–5.5 | 490–528 → 9.4–10.0 | 12.082 → 6.769 | 7.718 → 7.736 |

Across all four timed blocks, completed frame time dropped from
6.670 to 5.239 ms with AO off and 8.809 to 7.494 ms with AO on.
The two pairs saved 1.40–1.46 ms and 1.28–1.35 ms respectively.
A single half-second pause dominates these averages. Later frames
changed little. There is no clear sustained speedup.

Positions, distances, visible actor counts and the eight pairs of
color and depth sample hashes matched at each AO setting. All GPU
samples in the sunset windows were available. Across the 768 timed
frames per setting and build, the number of GPU samples over 16.67 ms
fell from 2 to 0 with AO off (757 available per build) and 3 to 0
with AO on (768 available). The viewer uses asynchronous timestamps.
These samples do not measure display drop counts.

## Timing detail

Mean CPU stages, presentation, asynchronous GPU samples and percentiles
are in milliseconds. The walk includes the sunset block. CPU preparation
can wait for the GPU. Presentation includes the hidden viewer flush and
profiling work. CPU and GPU intervals overlap.

| Scene | AO | Simulation | Preparation | CPU render | Presentation | GPU | GPU p95 | GPU p99 | CPU p99 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Street | Off | 2.08 → 1.93 | 1.80 → 0.62 | 2.07 → 1.84 | 0.71 → 0.83 | 6.19 → 4.87 | 8.09 → 7.79 | 9.58 → 8.80 | 12.37 → 9.88 |
| Street | On | 2.03 → 1.90 | 3.70 → 2.68 | 2.18 → 2.02 | 0.87 → 0.87 | 8.34 → 7.03 | 10.49 → 10.51 | 11.57 → 11.01 | 13.85 → 13.04 |
| Field | Off | 0.00 → 0.00 | 0.00 → 0.00 | 5.95 → 5.96 | 0.00 → 0.00 | 3.82 → 3.78 | 5.66 → 5.67 | 5.97 → 6.04 | 11.97 → 12.03 |
| Field | On | 0.00 → 0.00 | 0.00 → 0.00 | 6.06 → 6.05 | 0.00 → 0.00 | 4.19 → 4.10 | 6.11 → 6.10 | 6.91 → 6.46 | 12.33 → 12.05 |

The 1280×720 field submitted all 100,000 idle zombies in ten draws
and six million triangles. It has no lamp layer. With AO off, four pairs
averaged 6.289 → 6.309 ms. The two extra pairs ran in reversed order
and changed the sign of the initial difference. Paired changes ranged
from −0.203 to +0.247 ms. With AO on, two pairs averaged 6.549 → 6.540 ms
with changes of +0.060 and −0.077 ms. No consistent difference emerged.
All captures matched. All 1,536 GPU samples per build with AO off and
768 per build with AO on were below 16.67 ms.

## Controls and visual checks

The eight fixed views cover a road, a parked car, two other town views,
the forest, the 100 m old-forest boundary, a clearing and the aerial view.
Average completed time with AO off was 8.087 → 8.015 ms. With AO on it
was 10.109 → 10.049 ms. This single pair per setting is a visual and
workload check. All 16 images and the recorded draw counts matched.

All eight parked-car night captures also matched byte for byte. The
instrumented runs reported no shader compiles or links in the measured
transitions after setup. The viewers reported no OpenGL errors. The
game client spawned at the lamp at midnight in local single-player
mode with Cached detail and AO. The client, street, forest and open
field captures were inspected visually.

Five rendering tests passed, covering lamps, vehicle detail, shadows,
terrain and multiplayer players. The lamp regression starts far from
the fixture, changes its pole manifest after loading and verifies
daylight, nighttime illumination and flicker. This detects a second
file load after sunset. Other cases exercise disabled lights,
conventional and reversed depth, and late setup by direct renderer users.

## Reproduction

The control was commit `f14f426e` with its matching shaders. The trial
included only the streetlight startup changes. Both Release builds used
GCC 14.2, `-O3 -DNDEBUG`, Mesa 24.2.8, a Ryzen 5 7535HS with integrated
Radeon 660M, AC power and the performance profile. Both used 3072² shadows,
nearest tree filtering and the same prepared map, vegetation and vehicles.

For the [first-use procedure](cosmetic-off-2026-12-27.md#how-to-repeat-the-comparison)
use the same local diagnostic and parked Corolla. Hold each state for
25 frames. Change the game hour from 15 to 17.99, then 18.01 and midnight.
Switch detail, switch back, then use noon and midnight to check a second
night. For the direct jump skip the two intermediate sunset times. For
the distant start only, run the loading draws with the camera at
(−2715, 79, 2366) m, then use the same parked-car view as the other runs.

For the [fixed-step walk](../BENCHMARKS.md#first-person-gameplay-walk),
copy each viewer next to its own isolated settings as in the
[route instructions](road-edges-2026-12-27.md#repeat-the-routes).
Set `cosmetic_detail = "off"`, use 1,000 m distant scenery and test
`ambient_occlusion = false` and `true` separately. Set `run` to an
unused directory for each launch and `viewer` to the corresponding
executable. Run from the repository root.

```bash
mkdir -p "$run"
"$viewer" output/godollo.glb --shader-dir "$PWD/shaders" \
    --cosmetic-detail off --sun-shadow-resolution 3072 \
    --hidden --fixed-step --frames 600 --windowed --resolution 1920x1080 \
    --time-of-day 17.8797 --day-length 600 --no-audio --scrub-clumps --clouds \
    --spawn 727.7 -1303.2 --benchmark-walk -108 --zombie-count 100 --zombie-radius 150 \
    --doodad-save "$run/doodads.json" --window-save "$run/windows.sav" \
    --screenshot "$run/last.ppm" --frame-profile "$run/frames.csv" > "$run/run.log" 2>&1
```

The walk uses a 1/60 s simulation step, 120 settling frames and four
blocks of 24 warm-up and 96 measured frames. Compare the first
`WALK_BLOCK` separately from the other three. Treat frames 176–187 in
the one-based profile CSV as the sunset window. Paired launches run in
old/new order with AO off and new/old with AO on, followed by the reverse.

The [open field](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
uses the same Off and AO settings in the renderer harness, with six
rounds of 64 frames per launch. The fixed views use the
[existing camera procedure](cosmetic-off-2026-12-27.md#how-to-repeat-the-comparison)
with two rounds of 32 frames per camera and one paired launch per AO
setting. These controls skip the application startup draws.
