# Painted town compared with master, 2026-12-27

The merged build kept the fixes for the first close crowd encounter.
The main cost during play was drawing the painted scenery and the
higher resolution sun shadows. At the same 1024² shadow size as master,
the clear street averaged 8.7% fewer frames per second with AO off and
5.9% fewer with it on. In the crowd this gap narrowed to 1.1% and 0.3%.
These are whole-build comparisons. They include the visual changes
from the experimental branch as well as differences in scene setup.

Increasing just the merged build's sun shadows from 1024² to the
3072² default cost another **0.80 ms/frame** on both walks with either
AO setting. That is a larger change than the difference between builds
on either walk at matched settings. Ambient occlusion (AO) is off by
default in both builds.

## First-person gameplay

The clear street measures 15.39 m of travel along a building and road
edge. With 100 active zombies, the crowd blocks the walker after
1.37 m of measured travel and covers much of the ground. Both runs
use the same 1920×1080 camera and controls. Each row covers two
launches of 384 timed frames each. FPS is the reciprocal of the mean
completed frame time. The percentage columns compare each configuration
with master at the same AO setting. The paired column shows how the
result changed with launch order.

| Scene | AO | Build and shadow size | ms/frame | FPS | FPS vs master | Paired FPS changes |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Clear street | Off | Master 1024 | 5.919 | 168.9 | — | — |
| Clear street | Off | Merge 1024 | 6.481 | 154.3 | -8.7% | -8.2%, -9.1% |
| Clear street | Off | Merge 3072 | 7.280 | 137.4 | -18.7% | -18.9%, -18.4% |
| Clear street | On | Master 1024 | 8.218 | 121.7 | — | — |
| Clear street | On | Merge 1024 | 8.732 | 114.5 | -5.9% | -5.4%, -6.3% |
| Clear street | On | Merge 3072 | 9.528 | 104.9 | -13.8% | -13.7%, -13.8% |
| Crowded street | Off | Master 1024 | 5.996 | 166.8 | — | — |
| Crowded street | Off | Merge 1024 | 6.065 | 164.9 | -1.1% | -1.6%, -0.7% |
| Crowded street | Off | Merge 3072 | 6.869 | 145.6 | -12.7% | -13.3%, -12.1% |
| Crowded street | On | Master 1024 | 8.383 | 119.3 | — | — |
| Crowded street | On | Merge 1024 | 8.405 | 119.0 | -0.3% | -0.2%, -0.4% |
| Crowded street | On | Merge 3072 | 9.202 | 108.7 | -8.9% | -8.8%, -9.0% |

Camera positions, distances, mean visible zombie counts and town draws
matched at all four block boundaries across builds. The shadow tree
counts matched at the same shadow size. All eight color and depth
samples per run repeated exactly at the same settings. Changing AO
changed all eight color samples. Depth was stable across AO and shadow
settings within each build. Color and depth differed across builds.
The images show the painted palette and extra geometry along road edges.

### Loading and long frames

The first gameplay frame took much less CPU time, but the game still
took longer to reach play. Loading to the loop increased about 2.1–2.3 s
on the clear street and 2.8–3.0 s in the crowd. First frame CPU time
fell from 1.11–1.31 s to 48–58 ms. These are averages by configuration
on a machine with previously used driver caches.

The last two columns give the single slowest CPU work and GPU intervals
in the timed blocks across both launches. They exclude settling, warm-up
and the benchmark's synchronous samples. CPU work excludes presentation.

| Scene | AO | Build | Launch to loop, s | Frame 1 CPU, ms | Peak CPU, ms | Peak GPU, ms |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Clear street | Off | Master 1024 | 6.07 | 1109.0 | 27.9 | 9.9 |
| Clear street | Off | Merge 1024 | 8.31 | 52.3 | 19.0 | 10.4 |
| Clear street | Off | Merge 3072 | 8.18 | 57.2 | 19.2 | 11.3 |
| Clear street | On | Master 1024 | 6.04 | 1111.3 | 28.8 | 12.8 |
| Clear street | On | Merge 1024 | 8.36 | 54.3 | 21.1 | 12.9 |
| Clear street | On | Merge 3072 | 8.31 | 51.9 | 21.7 | 14.0 |
| Crowded street | Off | Master 1024 | 9.31 | 1313.5 | 23.6 | 10.3 |
| Crowded street | Off | Merge 1024 | 12.21 | 48.4 | 21.9 | 10.2 |
| Crowded street | Off | Merge 3072 | 12.12 | 53.5 | 20.9 | 11.2 |
| Crowded street | On | Master 1024 | 9.35 | 1310.6 | 24.2 | 12.9 |
| Crowded street | On | Merge 1024 | 12.32 | 48.3 | 21.0 | 15.6 |
| Crowded street | On | Merge 3072 | 12.38 | 50.6 | 20.7 | 13.6 |

Around the two [earlier close-crowd stalls](cache-warmup-2026-12-27.md#close-crowds-and-first-frames)
(frames 154–159 and 266–271), peak CPU work stayed below 14 ms in all
merged runs. The largest measured CPU spike elsewhere in the merged
walks was 21.9 ms. None of the available GPU intervals in the timed
walk blocks exceeded 16.67 ms. The crowded route with AO on did have
more CPU work intervals above that threshold at the merged default,
16 of 768 compared with 5 of 768 on master.

### Frame timing

All values are milliseconds except the last two columns, which count
samples over a 60 Hz frame budget. Means separate simulation, preparation,
render submission and presentation. CPU work and asynchronous GPU times
overlap. Percentiles use the nearest rank across both launches and
exclude unavailable GPU results. Presentation includes the waits at
the end of each timed block.

| Scene | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Clear street | Off | Master 1024 | 0.58 | 2.80 | 1.63 | 0.90 | 10.02 / 14.46 | 5.65 | 8.41 / 9.47 | 6/768 | 0/763 |
| Clear street | Off | Merge 1024 | 0.59 | 3.13 | 1.75 | 0.98 | 10.49 / 14.87 | 6.20 | 8.91 / 9.78 | 2/768 | 0/764 |
| Clear street | Off | Merge 3072 | 0.60 | 3.78 | 1.79 | 1.08 | 11.92 / 16.10 | 6.94 | 9.67 / 10.53 | 6/768 | 0/762 |
| Clear street | On | Master 1024 | 0.58 | 4.98 | 1.76 | 0.88 | 13.74 / 17.21 | 7.89 | 11.07 / 11.92 | 9/768 | 0/768 |
| Clear street | On | Merge 1024 | 0.58 | 5.41 | 1.71 | 0.97 | 14.15 / 17.00 | 8.37 | 11.58 / 12.26 | 10/768 | 0/768 |
| Clear street | On | Merge 3072 | 0.58 | 6.07 | 1.76 | 1.06 | 14.86 / 17.76 | 9.19 | 12.46 / 13.28 | 12/768 | 0/768 |
| Crowded street | Off | Master 1024 | 1.63 | 1.49 | 1.94 | 0.92 | 9.92 / 14.10 | 5.65 | 8.60 / 9.54 | 4/768 | 0/767 |
| Crowded street | Off | Merge 1024 | 1.64 | 1.58 | 1.91 | 0.91 | 10.08 / 13.36 | 5.72 | 8.06 / 9.77 | 2/768 | 0/767 |
| Crowded street | Off | Merge 3072 | 1.68 | 2.16 | 2.00 | 1.02 | 11.08 / 13.97 | 6.54 | 9.33 / 10.28 | 2/768 | 0/764 |
| Crowded street | On | Master 1024 | 1.75 | 3.61 | 2.05 | 0.93 | 12.89 / 16.14 | 8.08 | 11.52 / 12.21 | 5/768 | 0/768 |
| Crowded street | On | Merge 1024 | 1.75 | 3.61 | 2.05 | 0.95 | 13.70 / 16.95 | 8.11 | 11.39 / 12.25 | 8/768 | 0/768 |
| Crowded street | On | Merge 3072 | 1.78 | 4.28 | 2.05 | 1.03 | 14.78 / 17.95 | 8.84 | 12.16 / 12.84 | 16/768 | 0/768 |

## 100,000 zombies in an open field

Both builds rendered all 100,000 actors in 10 draws with six million
triangles at 1280×720. Each row covers two launches of six 64-frame
rounds, or 768 measured frames. Neither build had active shadow casters
at this camera, so both used 1024² shadows. The snapshots repeated
exactly within each configuration. The sky and ground colors differ
between builds.

The average FPS difference was under 1% in every case. The moving
test was CPU limited. CPU work took about 20.5 ms per frame on both
builds and exceeded 16.67 ms on every frame. Switching AO on added
about 0.4 ms of GPU work while the CPU was busy.

| Scene | AO | Build and shadow size | ms/frame | FPS | FPS vs master | Paired FPS changes |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Idle field | Off | Master 1024 | 4.886 | 204.7 | — | — |
| Idle field | Off | Merge 1024 | 4.909 | 203.7 | -0.5% | -0.8%, -0.2% |
| Idle field | On | Master 1024 | 5.018 | 199.3 | — | — |
| Idle field | On | Merge 1024 | 5.063 | 197.5 | -0.9% | -3.2%, +1.5% |
| Moving field | Off | Master 1024 | 20.450 | 48.9 | — | — |
| Moving field | Off | Merge 1024 | 20.484 | 48.8 | -0.2% | +0.0%, -0.3% |
| Moving field | On | Master 1024 | 20.561 | 48.6 | — | — |
| Moving field | On | Merge 1024 | 20.538 | 48.7 | +0.1% | -0.3%, +0.6% |

| Scene | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Idle field | Off | Master 1024 | 0.00 | 0.00 | 4.60 | 0.00 | 5.35 / 7.31 | 3.11 | 4.33 / 4.63 | 0/768 | 0/768 |
| Idle field | Off | Merge 1024 | 0.00 | 0.00 | 4.62 | 0.00 | 5.57 / 8.14 | 3.17 | 4.38 / 4.64 | 0/768 | 0/768 |
| Idle field | On | Master 1024 | 0.00 | 0.00 | 4.65 | 0.00 | 5.36 / 6.63 | 3.19 | 4.39 / 4.87 | 0/768 | 0/768 |
| Idle field | On | Merge 1024 | 0.00 | 0.00 | 4.70 | 0.00 | 5.50 / 7.64 | 3.27 | 4.47 / 5.01 | 0/768 | 0/768 |
| Moving field | Off | Master 1024 | 5.10 | 5.02 | 10.22 | 0.00 | 20.89 / 21.28 | 4.74 | 7.21 / 8.54 | 768/768 | 0/768 |
| Moving field | Off | Merge 1024 | 5.08 | 5.03 | 10.26 | 0.00 | 20.87 / 21.20 | 4.84 | 7.28 / 9.40 | 768/768 | 0/768 |
| Moving field | On | Master 1024 | 5.10 | 5.01 | 10.33 | 0.00 | 20.96 / 21.45 | 5.15 | 7.88 / 9.33 | 768/768 | 0/768 |
| Moving field | On | Merge 1024 | 5.09 | 5.03 | 10.31 | 0.00 | 20.97 / 21.35 | 5.16 | 7.86 / 9.25 | 768/768 | 0/768 |

## Eight fixed map views

These measurements isolate rendering at 1920×1080 without gameplay
simulation or the distant scene cache. Each row covers two launches,
each with two 32-frame rounds at each camera, or 1,024 measured frames.
Each camera contributes equally to mean frame time, which determines
the combined FPS.

At 1024² the merge lost 11.2% with AO off and 8.8% with AO on.
The largest differences at this setting came from the two close street
views, `r22` and `park4`. Raising shadows to 3072² on the merged build
added 2.48 ms per frame with AO off and 2.41 ms with it on, averaged
across the eight cameras. The cost varied from almost zero in the
aerial view to about 5.2 ms in `old100` and `forest`, each with over
1,600 trees casting shadows. The fixed views show how much the cost
can vary outside the gameplay route.

| Scene | AO | Build and shadow size | ms/frame | FPS | FPS vs master | Paired FPS changes |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Map views | Off | Master 1024 | 5.887 | 169.9 | — | — |
| Map views | Off | Merge 1024 | 6.630 | 150.8 | -11.2% | -11.1%, -11.3% |
| Map views | Off | Merge 3072 | 9.105 | 109.8 | -35.3% | -35.1%, -35.6% |
| Map views | On | Master 1024 | 7.950 | 125.8 | — | — |
| Map views | On | Merge 1024 | 8.714 | 114.8 | -8.8% | -9.1%, -8.4% |
| Map views | On | Merge 3072 | 11.120 | 89.9 | -28.5% | -28.5%, -28.5% |

### Mean frame time by camera in milliseconds

The tree, grass, scrub, forest volume and town draw counts matched.
At 3072² the number of trees casting shadows rose by one in `r22` and
fell by one in `forest` relative to 1024². All fixed camera captures
repeated exactly within each configuration.

| Camera | Master off | Merge 1024 off | Merge 3072 off | Master on | Merge 1024 on | Merge 3072 on |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| r22 | 6.23 | 7.42 | 9.54 | 8.71 | 9.97 | 11.98 |
| old100 | 6.00 | 6.44 | 11.71 | 8.66 | 9.07 | 14.32 |
| forest | 5.48 | 5.72 | 10.97 | 8.18 | 8.48 | 13.64 |
| clearing | 5.01 | 5.44 | 7.28 | 6.58 | 7.15 | 8.85 |
| aerial | 8.42 | 9.43 | 9.43 | 8.99 | 9.85 | 9.87 |
| facade | 4.26 | 4.74 | 6.20 | 5.96 | 6.44 | 7.90 |
| town | 4.96 | 5.83 | 7.60 | 7.31 | 8.28 | 9.95 |
| park4 | 6.74 | 8.03 | 10.11 | 9.22 | 10.47 | 12.47 |

### Fixed camera frame timing

| Scene | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Map views | Off | Master 1024 | 0.00 | 0.00 | 0.97 | 0.00 | 1.91 / 2.39 | 5.20 | 7.28 / 8.40 | 0/1024 | 0/1024 |
| Map views | Off | Merge 1024 | 0.00 | 0.00 | 0.96 | 0.00 | 1.88 / 2.40 | 5.83 | 8.21 / 9.11 | 0/1024 | 0/1024 |
| Map views | Off | Merge 3072 | 0.00 | 0.00 | 1.14 | 0.00 | 2.11 / 3.17 | 8.00 | 10.20 / 13.15 | 0/1024 | 0/1024 |
| Map views | On | Master 1024 | 0.00 | 0.00 | 1.03 | 0.00 | 1.96 / 2.50 | 6.96 | 8.02 / 9.96 | 0/1024 | 0/1024 |
| Map views | On | Merge 1024 | 0.00 | 0.00 | 1.10 | 0.00 | 2.05 / 2.57 | 7.66 | 9.13 / 11.06 | 0/1024 | 0/1024 |
| Map views | On | Merge 3072 | 0.00 | 0.00 | 1.11 | 0.00 | 2.04 / 2.54 | 9.80 | 12.59 / 15.17 | 0/1024 | 0/1024 |

## What changed at the merge

Both parents prepared the first depth-only draw of a close zombie group.
The merged version uses the [combat loading pass](../../src/zombie_wound_renderer.cpp)
from `9fa0631e` once. The [actor shader](../../shaders/basic.vert) now
branches on the animation format independently of mesh size. This
replaces the extra per-mesh draws in the material loading views.
The [startup test](../../tests/test_zombie_renderer.cpp) counts primitives
across the initial resize and hidden views. The opaque path adds exactly
one draw of its four-triangle fixture. First visible and first wounded
frames also match the reference.

The viewer configures weather before that initial resize so that the
debris draw is ready for the first gust. The multiplayer client enables
the player shader path before connecting and replaces the temporary
render attributes with the server's values before drawing gameplay.
Both keep the [hidden material views](../../src/renderer_warmup.cpp) for
cars, walls, terrain, shadows and streetlights. The [lighting shader](../../shaders/basic.frag)
keeps the painted canopy tint and applies the local muzzle flash once,
including on the daylight path.

The Linux Release build passed 28 focused CTest cases and a separate
dog rendering check. A single-player launch of the multiplayer client
with AO enabled also reached the street and rendered a visible scene.
The gameplay timings above come from the viewer.

## Repeating the comparison

Use separate Release builds of `master` at `9fa0631e` and the merge with
`1898f6fa`. The control used an archive of the master sources and its
original, prepared version 1 vegetation. The merge used the painted
version 2 vegetation. Point each build at its own shaders and matching
prepared trees, forests and crops, including the crop directory resolved
from the compiled forest configuration path. Both used the same prepared
Gödöllő map and placements. The tree and forest manifest SHA-256 prefixes
were `61ad0d611438` and `142a91d52084`.

Hardware was a Ryzen 5 7535HS with integrated Radeon 660M on AC power
in performance mode. Both used GCC 14.2, `-O3 -DNDEBUG`, OpenGL 4.6 and
Mesa 24.2.8. Each test used fresh processes and the existing driver cache.
The GPU ran one benchmark at a time. Two untimed crowded launches with
AO on checked the setups before timing.

For the [walks](../BENCHMARKS.md#first-person-gameplay-walk), copy each
viewer to an isolated directory and use a separate `userdata/settings.toml`
for each AO selection. Keep the 1,000 m distant cache, predictive scenery,
object shadows, vehicle lighting and full mesh detail, with the scenery
atlas off and no explicit GPU queue limit. Use `world_shading_cache = true`
on master and `cosmetic_detail = "cached"` on the merge. Set
`ambient_occlusion` to false or true. Set `run` to a new directory and
`viewer` to the corresponding executable. Run from that revision's root.

```bash
street_walk() {
    "$viewer" output/godollo.glb --shader-dir "$PWD/shaders" \
        --hidden --fixed-step --frames 600 --windowed --resolution 1920x1080 \
        --time-of-day 15.5 --day-length 0 --no-audio --scrub-clumps --clouds \
        --spawn 266.651 -654.739 --benchmark-walk -86 \
        --sun-shadow-resolution "$size" --doodad-save "$run/doodads.json" \
        --window-save "$run/windows.sav" --screenshot "$run/last.ppm" \
        --frame-profile "$run/frames.csv" "$@" > "$run/run.log" 2>&1
}
```

Pass `--no-zombies` on the clear street and
`--zombie-count 100 --zombie-radius 150` on the crowded street.
Run master at 1024, then the merge at 1024 and 3072 with AO off. Repeat
in reverse with AO on. Reverse the entire order for the second round.
Use a 1/60 s simulation step, 120 settling frames and four blocks of
24 warm-up and 96 measured frames. Average the completed times in
`WALK_BLOCK`, including the final GPU drain per block. The ordinary
benchmark readbacks are outside these intervals. Launch timing ends
at the line-buffered fixed-step message before the loop. Hidden windows
skip display swap, so these results cannot quantify input latency.

For the [100,000-zombie tests](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
use `benchmark_zombie_crowd` with `--world-shading-cache --shadow-resolution 1024`.
Add `--moving` for the motion case. In an isolated copy of the benchmark,
set `renderer.setAmbientOcclusion(ao)` after renderer creation. All other
benchmark code was identical on both builds. Use the same order as the
walks with the 3072 launches omitted. This view has no active sun shadow
casters. Each launch has six rounds of 64 timed frames at 1280×720. The
test updates scripted motion and bounds for every moving actor. It does
not simulate 100,000 active pursuers.

For [fixed views](cosmetic-off-2026-12-27.md#how-to-repeat-the-comparison),
use adaptive terrain, the material cache enabled, grass, crops, scrub,
trees, forests, sky and clouds, no flashlight and no distant scene cache.
Use the renderer directly without the application loading draws. Enable
AO and sun shadow resolution per the walk order. Time two rounds per
view at 1080p with 18 and 10 warm-up frames respectively. Measure 32
frames per round including the final GPU drain. Advance animation and
presentation in steps of 1/60 s starting at 1 s. The last camera adds a
parked Corolla 0.81 m west and 5.4 m north of the eye, at 199° yaw.
All other fixed views exclude vehicles. The table gives local X and Z
in metres, eye height in metres, angles in degrees and time in hours.
A star denotes absolute Y instead of height above ground.

| View | X | Z | Eye height | Yaw | Pitch | Hour | Clouds |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| r22 | 266.651 | -654.739 | 0.95 | -95.869 | -13 | 15.9 | 0.49 |
| old100 | 2354.35 | -1250.22 | 1.7 | 180 | 0 | 9.6 | 0.8 |
| forest | -2715.12 | 2366.71 | 79.0499* | -105 | 5 | 10 | 0.8 |
| clearing | 2991.82 | -507.753 | 39.254* | -135 | 1.11 | 9 | 0.75 |
| aerial | 2249.35 | -1250.22 | 241.585* | 0 | -89 | 15.9 | 0.79 |
| facade | -656.325 | 229.86 | 1.7 | -59 | 5 | 15.5 | 0.72 |
| town | -526.465 | 296.095 | 1.7 | -90 | 0 | 12 | 0.70 |
| park4 | 266.651 | -654.739 | 1.45 | -85 | -9 | 15.9 | 0.49 |
