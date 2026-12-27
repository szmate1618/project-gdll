# Outdoor lighting and haze, 2026-12-27

The [outdoor lighting changes](../VIEWER.md#atmospheric-haze) added
**0.60–1.16 ms per completed frame** on three 1080p gameplay walks.
The largest cost was in the courtyard at dusk with ambient occlusion (AO)
off. With AO on, the updated build averaged 101–106 FPS on these walks.
CPU work still exceeded 16.67 ms on some frames, especially on the clear
street with AO enabled. These averages do not guarantee a steady frame rate.

The comparison keeps Cached cosmetic detail and 3072 sun shadows on both
builds. It measures the combined effect of shadow tint and highlight
compression, distance-dependent haze, character lighting, toned-down
metal fences and the revised sky and cloud palette. The new lighting uses
the existing passes. The measurement does not isolate individual effects.

## Gameplay at 1920×1080

| Scene | AO | Build | ms/frame | FPS | FPS vs before | Paired FPS changes |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Clear street | Off | Before | 7.019 | 142.5 | — | — |
| Clear street | Off | Updated | 7.696 | 129.9 | -8.8% | -7.6%, -10.0% |
| Clear street | On | Before | 9.297 | 107.6 | — | — |
| Clear street | On | Updated | 9.897 | 101.0 | -6.1% | -6.6%, -5.5% |
| Crowded street | Off | Before | 6.549 | 152.7 | — | — |
| Crowded street | Off | Updated | 7.408 | 135.0 | -11.6% | -12.2%, -11.0% |
| Crowded street | On | Before | 8.982 | 111.3 | — | — |
| Crowded street | On | Updated | 9.833 | 101.7 | -8.7% | -9.3%, -8.0% |
| Dusk walk | Off | Before | 5.902 | 169.4 | — | — |
| Dusk walk | Off | Updated | 7.058 | 141.7 | -16.4% | -15.9%, -16.9% |
| Dusk walk | On | Before | 8.566 | 116.7 | — | — |
| Dusk walk | On | Updated | 9.462 | 105.7 | -9.5% | -9.8%, -9.2% |

The clear street covered 15.39 m during the measured blocks. The 100 active
zombies limited movement to 1.37 m on the same street and 1.42 m in the
dusk courtyard. Compare builds within each route. The camera, distance,
town draws, shadow tree counts and visible actors matched at each block
boundary. All eight depth readbacks per launch matched across builds and
AO settings on each route. Colour changed as intended and repeated
exactly for the same build and settings.

### Frame times

All stage times are milliseconds. Simulation, preparation, render submission
and presentation are means. CPU work excludes presentation and can include
driver waits. GPU samples are asynchronous. CPU and GPU intervals overlap.
Percentiles use nearest rank over the timed frames from both launches.
The last columns count samples over the 60 Hz budget and show the total
available samples. Some asynchronous queries did not return a time.

| Scene | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Clear street | Off | Before | 0.64 | 3.40 | 1.88 | 1.06 | 11.48 / 15.13 | 6.78 | 9.48 / 10.36 | 2/768 | 0/767 |
| Clear street | Off | Updated | 0.61 | 4.13 | 1.78 | 1.17 | 12.72 / 16.46 | 7.42 | 10.10 / 11.54 | 5/768 | 0/759 |
| Clear street | On | Before | 0.58 | 5.87 | 1.75 | 1.03 | 14.57 / 17.21 | 8.93 | 11.98 / 12.64 | 14/768 | 0/768 |
| Clear street | On | Updated | 0.59 | 6.37 | 1.78 | 1.07 | 16.58 / 18.60 | 9.53 | 12.68 / 13.46 | 36/768 | 0/768 |
| Crowded street | Off | Before | 1.68 | 1.88 | 1.98 | 1.00 | 10.64 / 14.45 | 6.23 | 8.89 / 10.26 | 5/768 | 0/764 |
| Crowded street | Off | Updated | 1.68 | 2.56 | 2.02 | 1.12 | 12.70 / 16.28 | 7.07 | 9.97 / 11.26 | 7/768 | 0/768 |
| Crowded street | On | Before | 1.74 | 4.14 | 2.05 | 1.01 | 13.98 / 17.55 | 8.71 | 12.04 / 12.72 | 11/768 | 0/768 |
| Crowded street | On | Updated | 1.80 | 4.76 | 2.14 | 1.07 | 15.32 / 18.12 | 9.50 | 12.81 / 13.52 | 16/768 | 0/768 |
| Dusk walk | Off | Before | 1.42 | 1.96 | 1.58 | 0.92 | 9.94 / 11.78 | 5.63 | 8.41 / 9.57 | 0/768 | 0/761 |
| Dusk walk | Off | Updated | 1.45 | 2.83 | 1.64 | 1.12 | 12.04 / 15.14 | 6.75 | 9.49 / 11.45 | 2/768 | 0/757 |
| Dusk walk | On | Before | 1.51 | 4.27 | 1.75 | 0.96 | 12.80 / 15.02 | 8.22 | 11.28 / 12.75 | 2/768 | 0/768 |
| Dusk walk | On | Updated | 1.53 | 5.08 | 1.74 | 1.07 | 13.47 / 16.44 | 9.09 | 12.03 / 14.00 | 5/768 | 0/768 |

The GPU mean increased by 0.60–1.13 ms. The GPU p99 stayed at or below
14.00 ms on these walks, while the highest updated CPU p99 was 18.60 ms.
On the clear street with AO on, CPU samples over budget rose from 14 to
36 of 768. The CPU timings alone cannot tell us how many frames a display dropped.

### Loading and peaks

Launch and first-frame times are means. Peak CPU and GPU times cover only
the measured blocks. A first frame near 117 ms was already present at dusk.
The results do not cover empty driver caches, every combat event or input
latency with display synchronisation.

| Scene | AO | Build | Launch to loop, s | Frame 1 CPU, ms | Peak CPU, ms | Peak GPU, ms |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Clear street | Off | Before | 8.54 | 62.4 | 31.9 | 10.8 |
| Clear street | Off | Updated | 8.26 | 55.6 | 19.8 | 12.4 |
| Clear street | On | Before | 8.34 | 51.8 | 20.9 | 13.2 |
| Clear street | On | Updated | 8.39 | 50.5 | 22.6 | 14.0 |
| Crowded street | Off | Before | 12.18 | 49.8 | 21.5 | 11.4 |
| Crowded street | Off | Updated | 12.10 | 56.8 | 20.8 | 12.5 |
| Crowded street | On | Before | 12.20 | 52.0 | 22.7 | 13.6 |
| Crowded street | On | Updated | 12.32 | 53.1 | 21.1 | 13.9 |
| Dusk walk | Off | Before | 12.00 | 117.3 | 13.9 | 10.6 |
| Dusk walk | Off | Updated | 12.06 | 117.9 | 17.7 | 12.1 |
| Dusk walk | On | Before | 12.17 | 116.8 | 17.0 | 13.3 |
| Dusk walk | On | Updated | 12.16 | 116.8 | 20.1 | 14.5 |

## Open field at 1280×720

All 100,000 actors were visible in ten draws, six million triangles per
frame, all at the lowest mesh level. No sun shadow casters were in view.

| Scene | AO | Build | ms/frame | FPS | FPS vs before | Paired FPS changes |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Idle field | Off | Before | 4.970 | 201.2 | — | — |
| Idle field | Off | Updated | 5.009 | 199.6 | -0.8% | -4.3%, +2.9% |
| Idle field | On | Before | 4.983 | 200.7 | — | — |
| Idle field | On | Updated | 4.969 | 201.2 | +0.3% | -0.9%, +1.5% |
| Moving field | Off | Before | 20.623 | 48.5 | — | — |
| Moving field | Off | Updated | 20.857 | 47.9 | -1.1% | -0.8%, -1.4% |
| Moving field | On | Before | 20.599 | 48.5 | — | — |
| Moving field | On | Updated | 21.022 | 47.6 | -2.0% | -2.1%, -1.9% |

For each AO setting the two idle pairs disagree on the direction of the
change. With all
100,000 actors moving, frame time increased by 0.23 ms with AO off and
0.42 ms with AO on. CPU work exceeded 16.67 ms on every moving frame.
The AO pass ran when enabled, but the [effect fades out by 35 m](../../shaders/ambient_occlusion.frag).
The distant overhead camera produced identical snapshots with AO off and
on within each build. Use the walks to assess the near-field cost of AO.

| Scene | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Idle field | Off | Before | 0.00 | 0.00 | 4.69 | 0.00 | 6.14 / 8.14 | 3.23 | 4.44 / 5.69 | 0/768 | 0/768 |
| Idle field | Off | Updated | 0.00 | 0.00 | 4.70 | 0.00 | 5.58 / 7.49 | 3.15 | 4.33 / 4.73 | 0/768 | 0/768 |
| Idle field | On | Before | 0.00 | 0.00 | 4.61 | 0.00 | 6.74 / 8.68 | 3.29 | 4.47 / 4.73 | 0/768 | 0/768 |
| Idle field | On | Updated | 0.00 | 0.00 | 4.61 | 0.00 | 6.11 / 8.16 | 3.30 | 4.52 / 4.78 | 0/768 | 0/768 |
| Moving field | Off | Before | 5.10 | 5.05 | 10.36 | 0.00 | 21.27 / 22.81 | 4.88 | 7.26 / 9.32 | 768/768 | 1/768 |
| Moving field | Off | Updated | 5.08 | 5.30 | 10.37 | 0.00 | 21.31 / 21.85 | 4.87 | 7.17 / 9.21 | 768/768 | 0/768 |
| Moving field | On | Before | 5.10 | 5.07 | 10.31 | 0.00 | 21.02 / 21.44 | 5.35 | 7.91 / 12.19 | 768/768 | 4/768 |
| Moving field | On | Updated | 5.11 | 5.39 | 10.39 | 0.00 | 21.50 / 22.05 | 5.21 | 7.60 / 9.66 | 768/768 | 1/768 |

## Fixed cameras at 1920×1080

Each camera contributes the same number of frames. The average FPS
uses the reciprocal of the mean frame time over all twelve cameras.

| Scene | AO | Build | ms/frame | FPS | FPS vs before | Paired FPS changes |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Map views | Off | Before | 8.141 | 122.8 | — | — |
| Map views | Off | Updated | 9.141 | 109.4 | -10.9% | -11.0%, -10.9% |
| Map views | On | Before | 10.199 | 98.0 | — | — |
| Map views | On | Updated | 11.187 | 89.4 | -8.8% | -9.1%, -8.6% |

The new lighting added 1.00 ms per frame with AO off and 0.99 ms with
AO on. The overhead forest view (`aerial`) had the largest increase,
about 2.6 ms with either setting. The residential lane had the longest
mean frame time with AO enabled, 14.28 ms. Camera positions and counts
for scene draws, trees, crops, shadows and cached pages matched across
all eight launches.

Mean completed milliseconds per frame by camera follow. Off and On refer
to AO. The [camera list](#fixed-views-and-stress-cases) gives the positions.

| Camera | Before off | Updated off | Before on | Updated on |
| --- | ---: | ---: | ---: | ---: |
| r22 | 8.97 | 9.92 | 11.44 | 12.54 |
| old100 | 10.94 | 11.56 | 13.40 | 14.23 |
| forest | 10.29 | 10.95 | 12.90 | 13.63 |
| clearing | 6.90 | 7.71 | 8.48 | 9.23 |
| aerial | 9.48 | 12.12 | 9.83 | 12.44 |
| facade | 5.74 | 6.31 | 7.48 | 8.03 |
| town | 6.91 | 7.73 | 9.27 | 10.01 |
| palace | 6.33 | 6.95 | 8.00 | 8.66 |
| lane | 10.40 | 11.85 | 13.03 | 14.28 |
| carpark | 6.62 | 7.37 | 8.41 | 9.01 |
| dusk | 5.65 | 6.52 | 8.23 | 9.07 |
| park4 | 9.47 | 10.70 | 11.93 | 13.11 |

| Scene | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Map views | Off | Before | 0.00 | 0.00 | 1.18 | 0.00 | 2.20 / 2.71 | 7.15 | 9.50 / 11.16 | 0/1536 | 0/1536 |
| Map views | Off | Updated | 0.00 | 0.00 | 1.23 | 0.00 | 2.22 / 2.89 | 8.06 | 10.59 / 12.98 | 0/1536 | 0/1536 |
| Map views | On | Before | 0.00 | 0.00 | 1.21 | 0.00 | 2.12 / 2.58 | 8.98 | 11.86 / 13.32 | 0/1536 | 0/1536 |
| Map views | On | Updated | 0.00 | 0.00 | 1.26 | 0.00 | 2.24 / 2.91 | 9.86 | 12.57 / 14.78 | 0/1536 | 0/1536 |

## Visual checks

Compare the archived prototype with the pre-change and updated viewer
using identical scenario spawns and orientations. Use 1280×720, AO off,
four fixed steps, fixed time of day, animation time 1 s and seed 42. The
live builds use Cached detail and 3072 shadows. The archive retains the
prototype materials, hand tint and lit windows. Its dusk capture used 1024
sun shadows at a time with no direct sun. The prototype was not benchmarked.

| Scene | Spawn X, Z (m) | Yaw, pitch (°) | Hour | Clouds |
| --- | --- | --- | ---: | --- |
| Courtyard at dusk | −526.465, 296.095 | −90, −5 | 18.19 | On |
| Palace grounds | −725, 255.2 | −20, −6 | 16.2 | Off |
| Residential lane | −1220.12, −6 | −81, −2 | 16.2 | On |
| Car park | −620, −22 | −35, −5 | 15.5 | Off |

The lane spawn settles at approximately (−1219.86, −6.97) m in X/Z.
The fixed-camera performance runs below use the settled position and
omit the gameplay populations. The biggest visible change is at dusk.
The fence reflects less of the flashlight, and blue air separates the
building and silhouettes. The updated foreground remains darker than
the prototype. The daylight changes are subtler along the palace roofline
and in the distance behind the car park.

## Method

The control was `5ca182e2`. Both Linux Release builds used GCC 14.2,
`-O3 -DNDEBUG`, OpenGL 4.6 and Mesa 24.2.8 on a Ryzen 5 7535HS with
integrated Radeon 660M graphics, on AC power in performance mode. The
executables and shader directories were kept separate. Both used the same
prepared Gödöllő map, vegetation, models, textures and placements. The
original art study is a visual reference only.

For each workload the first four launches were before/off, updated/off,
updated/on and before/on. The next four reversed this order. Two untimed
crowded walks with AO on preceded the measurements. The driver cache
remained enabled. Each launch used a fresh process. FPS is 1000 divided
by mean completed milliseconds per frame, with equal weight per launch.
The paired changes compare each pass with its own control. Two pairs
give a sense of variation, especially for small differences.

### Walks

Use [the gameplay walk setup](../BENCHMARKS.md#first-person-gameplay-walk).
For each executable, set `ambient_occlusion` in its isolated
`userdata/settings.toml`. Keep 1,000 m distant scenery, predictive
scenery, object shadows and full mesh detail, with the atlas disabled
and no explicit queue limit. Set `results` to a new output directory for each pass and configuration.
From the project root, set `viewer` and `shaders` to the corresponding
build and shader directory. The following function takes the output
directory, hour, spawn X and Z, yaw and population flags.

```bash
outdoor_walk() {
    local run="$1" hour="$2" x="$3" z="$4" yaw="$5"
    shift 5
    mkdir -p "$run"
    stdbuf -oL "$viewer" output/godollo.glb --shader-dir "$shaders" \
        --cosmetic-detail cached --sun-shadow-resolution 3072 \
        --hidden --fixed-step --frames 600 --windowed --resolution 1920x1080 \
        --time-of-day "$hour" --day-length 0 --no-audio --scrub-clumps --clouds \
        --spawn "$x" "$z" --benchmark-walk "$yaw" "$@" \
        --doodad-save "$run/doodads.json" --window-save "$run/windows.sav" \
        --screenshot "$run/last.ppm" --frame-profile "$run/frames.csv" \
        > "$run/run.log" 2>&1
}
outdoor_walk "$results/street" 15.5 266.651 -654.739 -86 --no-zombies
outdoor_walk "$results/crowd" 15.5 266.651 -654.739 -86 --zombie-count 100 --zombie-radius 150
outdoor_walk "$results/dusk" 18.19 -526.465 296.095 -90 --zombie-count 100 --zombie-radius 150
```

The simulation advances 1/60 s per frame. Discard 120 settling frames,
then use four blocks of 24 warm-up and 96 measured frames. Each
`WALK_BLOCK` includes the final GPU drain. The benchmark readbacks
fall outside the measured intervals. Launch timing ends at the fixed-step
message before the loop. The hidden window skips display swap.

### Fixed views and stress cases

Use [the previous fixed camera procedure](merged-rendering-2026-12-27.md#repeating-the-comparison)
with 3072 shadows, Cached detail, adaptive terrain, clouds, no flashlight
and the distant cache disabled. Use two rounds per camera, 18 and 10
warm-up frames respectively, then 32 timed frames per round including
the final GPU drain. The renderer runs without simulation or actors.
Animation starts at one second and advances by 1/60 s per frame. Angles
are degrees. Y is eye height above the ground unless marked absolute.
The last view adds a parked 1999 Corolla at offset (−0.81, −5.4) m in
X/Z with yaw 199°.

| Camera | X (m) | Z (m) | Y (m) | Yaw | Pitch | Hour | Clouds |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| r22 | 266.651 | -654.739 | 0.95 | -95.869 | -13 | 15.9 | .49 |
| old100 | 2354.35 | -1250.22 | 1.7 | 180 | 0 | 9.6 | .8 |
| forest | -2715.12 | 2366.71 | 79.0499 absolute | -105 | 5 | 10 | .8 |
| clearing | 2991.82 | -507.753 | 39.254 absolute | -135 | 1.11 | 9 | .75 |
| aerial | 2249.35 | -1250.22 | 241.585 absolute | 0 | -89 | 15.9 | .79 |
| facade | -656.325 | 229.86 | 1.7 | -59 | 5 | 15.5 | .72 |
| town | -526.465 | 296.095 | 1.7 | -90 | 0 | 12 | .70 |
| palace | -725 | 255.2 | 1.7 | -20 | -6 | 16.2 | 0 |
| lane | -1219.86118 | -6.965926 | 1.7 | -81 | -2 | 16.2 | 1 |
| carpark | -620 | -22 | 1.7 | -35 | -5 | 15.5 | 0 |
| dusk | -526.465 | 296.095 | 1.7 | -90 | -5 | 18.19 | 1 |
| park4 | 266.651 | -654.739 | 1.45 | -85 | -9 | 15.9 | .49 |

For the [100,000-zombie case](../BENCHMARKS.md#required-case-zombies-open-100k-v1),
use `benchmark_zombie_crowd` with `--world-shading-cache --shadow-resolution 3072`,
adding `--moving` for motion. In an isolated copy of the harness pass
the corresponding shader path and set `renderer.setAmbientOcclusion(ao)`
after renderer creation. Keep all six rounds of 64 timed frames. This
fixture disables the sky, haze and ground fog. It exercises actor lighting
and submission, including position and bounds updates in the moving case.
It does not simulate pursuit or measure the town's atmospheric effects.
