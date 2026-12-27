# Canopy light and atmospheric colour, 27 December 2026

The revised palette adds warm patches to upper branches, cools the shade,
warms nearby walls and carries the colour of grass and paths into the
distance. It also restores a denser ground layer, stronger blue haze and
the preview's sky and cloud colours at dusk.

## Gameplay at 1920×1080

Each arrow goes from `47902c95` to the revised build. Both use Cached
cosmetic detail and 3072 sun shadows. AO means ambient occlusion.
Percentages refer to completed FPS on a Radeon 660M.

| Scene | AO | ms/frame | FPS | FPS change | Paired FPS changes |
| --- | --- | ---: | ---: | ---: | ---: |
| Clear street | Off | 7.852 → 8.157 | 127.4 → 122.6 | -3.7% | -2.5%, -5.0% |
| Clear street | On | 9.997 → 10.660 | 100.0 → 93.8 | -6.2% | -9.4%, -2.9% |
| Crowded street | Off | 7.442 → 8.076 | 134.4 → 123.8 | -7.9% | -7.0%, -8.7% |
| Crowded street | On | 10.076 → 10.321 | 99.2 → 96.9 | -2.4% | -4.8%, +0.0% |
| Courtyard at dusk | Off | 7.052 → 8.020 | 141.8 → 124.7 | -12.1% | -11.5%, -12.6% |
| Courtyard at dusk | On | 9.512 → 10.538 | 105.1 → 94.9 | -9.7% | -9.0%, -10.4% |
| Forest walk | Off | 8.266 → 9.165 | 121.0 → 109.1 | -9.8% | -3.0%, -16.6% |
| Forest walk | On | 10.130 → 12.495 | 98.7 → 80.0 | -18.9% | -23.2%, -14.2% |
| Forest with zombies | Off | 9.001 → 10.500 | 111.1 → 95.2 | -14.3% | -13.1%, -15.7% |
| Forest with zombies | On | 13.822 → 13.660 | 72.3 → 73.2 | +1.2% | -10.6%, +16.0% |

The biggest consistent cost in first person was the forest walk with AO.
Both pairs slowed down. CPU time at the 99th percentile rose from 19.63 to
31.45 ms, with 79 of 768 samples above 16.67 ms, up from 28. With AO off,
the same walk lost 9.8% of its average FPS and both versions had 23 CPU
samples above the threshold.

The forest encounter with AO varied too much to call the 1.2% average
change a gain. One pair lost 10.6% and the other gained 16.0%. Both builds
had long frames. The CPU 99th percentile went from 56.92 to 58.75 ms and
the number of samples above 16.67 ms went from 101 to 116 out of 768.

The clear street and forest walks each covered 15.39 m. With zombies
present, the player advanced only 1.37 m on the street, 1.42 m in the
courtyard and 1.18 m in the forest. Treat those runs as close encounters.
Travel and scene counts matched across all eight runs per route. All eight
sampled depth images per run matched across versions and AO settings.
Switching AO changed the colour of every sampled image.

## Fixed views and the open field

| Scene | AO | ms/frame | FPS | FPS change | Paired FPS changes |
| --- | --- | ---: | ---: | ---: | ---: |
| 12 map cameras | Off | 9.259 → 11.132 | 108.0 → 89.8 | -16.8% | -18.4%, -15.1% |
| 12 map cameras | On | 11.523 → 13.197 | 86.8 → 75.8 | -12.7% | -13.1%, -12.2% |
| 100k idle | Off | 5.371 → 5.018 | 186.2 → 199.3 | +7.0% | +10.5%, +3.7% |
| 100k idle | On | 5.718 → 5.047 | 174.9 → 198.1 | +13.3% | +6.0%, +20.3% |
| 100k moving | Off | 20.855 → 20.862 | 47.9 → 47.9 | 0.0% | -0.4%, +0.3% |
| 100k moving | On | 20.885 → 20.691 | 47.9 → 48.3 | +0.9% | +1.2%, +0.7% |

The 12-view average weights cameras equally. The overhead forest camera
was the costliest change in both AO modes. The forest interior varied
between launches with AO enabled, so its small average difference is
inconclusive. Each of the four art review views stayed above 60 FPS on
average, with the residential lane closest to that threshold.

| Camera | AO off, ms | AO off, FPS | AO on, ms | AO on, FPS |
| --- | ---: | ---: | ---: | ---: |
| Road 22 | 10.01 → 13.55 | 99.9 → 73.8 | 12.37 → 13.14 | 80.8 → 76.1 |
| 100 m forest cutoff | 11.50 → 13.96 | 87.0 → 71.6 | 16.77 → 19.80 | 59.6 → 50.5 |
| Forest interior | 11.03 → 13.62 | 90.6 → 73.4 | 16.35 → 16.21 | 61.2 → 61.7 |
| Clearing | 7.80 → 9.65 | 128.1 → 103.6 | 9.34 → 10.94 | 107.1 → 91.4 |
| Aerial forest | 11.86 → 19.58 | 84.3 → 51.1 | 12.28 → 19.75 | 81.4 → 50.6 |
| Facade | 6.43 → 6.81 | 155.6 → 146.9 | 7.89 → 8.58 | 126.7 → 116.5 |
| Town | 7.87 → 8.81 | 127.1 → 113.5 | 9.93 → 11.26 | 100.7 → 88.8 |
| Palace grounds | 7.13 → 7.47 | 140.2 → 133.8 | 8.47 → 9.15 | 118.1 → 109.3 |
| Residential lane | 11.96 → 13.20 | 83.6 → 75.8 | 14.05 → 15.68 | 71.2 → 63.8 |
| Car park | 7.58 → 8.03 | 132.0 → 124.5 | 8.94 → 9.64 | 111.9 → 103.7 |
| Courtyard at dusk | 7.13 → 7.67 | 140.3 → 130.3 | 9.10 → 10.54 | 109.9 → 94.9 |
| Parked Corolla | 10.80 → 11.23 | 92.6 → 89.1 | 12.79 → 13.66 | 78.2 → 73.2 |

### How much time went into the new canopy shading?

One additional AO-off comparison kept all of the revised lighting and
replaced just the body of `lightCanopy` after the existing canopy-cover
tint with an immediate return. The four launches used revised, previous
canopy, previous canopy, revised. Each ran the same six cameras. Camera
positions, draw counts, terrain modes and geometry counts matched.

The table reports median asynchronous GPU times over rounds two and three
of each launch, 64 samples per camera per launch. The first 32-frame round
was reserved for warm-up. Paired differences compare each revised launch
with its adjacent control. Completion times were unstable in this diagnostic,
including long stalls outside the GPU timer, so use the paired gameplay
results above for throughput.

| Camera | Previous canopy, GPU ms | Revised canopy, GPU ms | Paired changes, ms |
| --- | ---: | ---: | ---: |
| Aerial forest | 10.99 | 17.44 | +6.40, +6.52 |
| 100 m forest cutoff | 10.26 | 11.64 | +1.43, +1.33 |
| Forest interior | 9.72 | 11.58 | +1.89, +1.81 |
| Residential lane | 10.91 | 11.63 | +0.72, +0.72 |
| Palace grounds | 6.36 | 6.59 | +0.23, +0.21 |
| Courtyard at dusk | 5.92 | 6.61 | +0.69, +0.70 |

The largest extra GPU time was in the overhead view, where tree cards
fill the screen. This comparison measures the combined canopy changes.
It does not separate the second texture lookup from the height gradient,
noise and colour arithmetic.

Both field cases submitted 100,000 actors, ten draws and six million
triangles per frame. The idle and moving captures matched across builds
at each AO setting. Moving crowd throughput changed by less than 1%.
The idle case ran faster in this batch, but the absence of trees and sky
and the spread between repeats make it a poor predictor of gameplay.

## Frame timing

All stage times are milliseconds. Simulation, preparation, rendering and
presentation are CPU means. CPU percentiles cover work before presentation.
GPU timing is asynchronous. CPU and GPU intervals overlap, so adding them
would overstate frame time. The last two columns count samples above the
60 FPS budget in each interval. They cannot establish display frame drops.
GPU denominators exclude unavailable timing samples. See the [integrated
GPU timing caveat](../BENCHMARKS.md#interpreting-gpu-time-under-cpu-load).

| Scene | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Clear street | Off | Current | 0.67 | 3.94 | 2.05 | 1.17 | 13.88 / 17.01 | 7.56 | 10.26 / 11.33 | 8/768 | 0/764 |
| Clear street | Off | Revised | 0.64 | 4.28 | 1.98 | 1.24 | 13.56 / 16.46 | 7.85 | 10.55 / 11.77 | 6/768 | 0/761 |
| Clear street | On | Current | 0.64 | 6.01 | 2.15 | 1.13 | 15.75 / 19.23 | 9.64 | 12.79 / 13.65 | 27/768 | 0/768 |
| Clear street | On | Revised | 0.72 | 6.40 | 2.37 | 1.12 | 16.89 / 20.76 | 10.28 | 13.69 / 15.14 | 41/768 | 3/768 |
| Crowded street | Off | Current | 1.73 | 2.45 | 2.11 | 1.13 | 12.40 / 16.11 | 7.09 | 9.87 / 11.15 | 7/768 | 0/768 |
| Crowded street | Off | Revised | 1.71 | 3.04 | 2.06 | 1.23 | 12.69 / 16.67 | 7.71 | 10.42 / 11.75 | 8/768 | 0/766 |
| Crowded street | On | Current | 2.16 | 3.97 | 2.80 | 1.08 | 15.94 / 21.38 | 9.72 | 13.13 / 16.66 | 33/768 | 7/768 |
| Crowded street | On | Revised | 2.06 | 4.30 | 2.77 | 1.14 | 16.76 / 19.48 | 10.02 | 13.29 / 14.29 | 40/768 | 0/768 |
| Courtyard at dusk | Off | Current | 1.52 | 2.60 | 1.80 | 1.12 | 11.71 / 14.77 | 6.72 | 9.41 / 10.29 | 1/768 | 0/757 |
| Courtyard at dusk | Off | Revised | 1.54 | 3.34 | 1.84 | 1.24 | 14.45 / 17.71 | 7.68 | 10.41 / 12.90 | 13/768 | 0/756 |
| Courtyard at dusk | On | Current | 1.54 | 5.09 | 1.78 | 1.07 | 13.86 / 16.86 | 9.11 | 12.03 / 13.98 | 9/768 | 0/768 |
| Courtyard at dusk | On | Revised | 1.57 | 5.77 | 1.93 | 1.21 | 15.32 / 18.46 | 10.20 | 13.08 / 15.48 | 17/768 | 1/768 |
| Forest walk | Off | Current | 1.06 | 3.41 | 2.59 | 1.18 | 14.53 / 20.51 | 7.62 | 11.63 / 14.40 | 23/768 | 3/758 |
| Forest walk | Off | Revised | 1.04 | 4.35 | 2.40 | 1.33 | 15.39 / 21.07 | 8.82 | 11.80 / 14.98 | 23/768 | 0/761 |
| Forest walk | On | Current | 0.94 | 5.84 | 2.20 | 1.07 | 15.71 / 19.63 | 9.76 | 12.68 / 14.96 | 28/768 | 0/768 |
| Forest walk | On | Revised | 1.03 | 7.64 | 2.43 | 1.33 | 18.77 / 31.45 | 12.07 | 15.01 / 24.42 | 79/768 | 29/768 |
| Forest with zombies | Off | Current | 1.21 | 4.17 | 2.41 | 1.18 | 15.92 / 38.91 | 8.22 | 10.61 / 35.68 | 33/768 | 16/765 |
| Forest with zombies | Off | Revised | 1.23 | 5.30 | 2.48 | 1.43 | 18.76 / 51.12 | 9.66 | 12.24 / 26.67 | 57/768 | 13/758 |
| Forest with zombies | On | Current | 1.39 | 7.81 | 2.99 | 1.50 | 33.40 / 56.92 | 12.17 | 30.60 / 53.28 | 101/768 | 60/768 |
| Forest with zombies | On | Revised | 1.40 | 7.89 | 2.87 | 1.38 | 22.50 / 58.75 | 12.63 | 17.79 / 40.83 | 116/768 | 48/768 |

| Scene | AO | Build | Sim | Prep | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 12 map cameras | Off | Current | 0.00 | 0.00 | 2.26 | 0.00 | 3.70 / 4.37 | 8.22 | 10.52 / 13.18 | 0/1536 | 0/1536 |
| 12 map cameras | Off | Revised | 0.00 | 0.00 | 1.66 | 0.00 | 3.73 / 5.29 | 9.88 | 17.43 / 18.24 | 0/1536 | 132/1536 |
| 12 map cameras | On | Current | 0.00 | 0.00 | 1.72 | 0.00 | 3.29 / 4.32 | 10.21 | 14.57 / 20.47 | 1/1536 | 51/1536 |
| 12 map cameras | On | Revised | 0.00 | 0.00 | 1.78 | 0.00 | 3.26 / 4.23 | 11.77 | 18.05 / 22.76 | 0/1536 | 205/1536 |
| 100k idle | Off | Current | 0.00 | 0.00 | 5.06 | 0.00 | 8.12 / 9.89 | 3.52 | 4.78 / 6.05 | 0/768 | 0/768 |
| 100k idle | Off | Revised | 0.00 | 0.00 | 4.74 | 0.00 | 6.71 / 8.31 | 3.20 | 4.37 / 4.93 | 0/768 | 0/768 |
| 100k idle | On | Current | 0.00 | 0.00 | 5.29 | 0.00 | 9.23 / 10.65 | 3.66 | 5.14 / 6.37 | 0/768 | 0/768 |
| 100k idle | On | Revised | 0.00 | 0.00 | 4.67 | 0.00 | 5.42 / 8.18 | 3.23 | 4.47 / 4.89 | 0/768 | 0/768 |
| 100k moving | Off | Current | 5.10 | 5.38 | 10.27 | 0.00 | 21.36 / 21.82 | 4.85 | 7.28 / 8.23 | 768/768 | 2/768 |
| 100k moving | Off | Revised | 5.16 | 5.09 | 10.51 | 0.00 | 22.22 / 24.39 | 5.10 | 8.17 / 12.84 | 768/768 | 5/768 |
| 100k moving | On | Current | 5.10 | 5.38 | 10.30 | 0.00 | 21.60 / 22.32 | 5.23 | 8.07 / 12.09 | 768/768 | 2/768 |
| 100k moving | On | Revised | 5.12 | 5.07 | 10.37 | 0.00 | 21.61 / 23.22 | 5.37 | 8.21 / 13.00 | 768/768 | 2/768 |

## Visual checks

The reference was the final art preview at 1280×720, AO off. Each capture used
the same scenario, camera, fixed hour, four 1/60 s simulation steps, animation
time 1 s, Cached detail and 3072 shadows. All four scenarios used clear
weather. The residential lane and courtyard included clouds.

| View | Hour | Largest absolute difference in an 8-bit RGB channel |
| --- | ---: | ---: |
| Palace grounds | 16.20 | 1 |
| Residential lane | 16.20 | 1 |
| Car park | 15.50 | 1 |
| Courtyard at dusk | 18.19 | 0 |

The game computes the sunlight and cloud colours on the CPU and reuses the
existing material, vegetation and sky passes. The tree shader takes a second
sample of the original texture to group leaves. The alpha test still uses the
first sample. The distance tint begins as the local ground texture fades.
Cloud cover, very dense fog, darkness and water retain their own transitions.

## Method

The baseline was commit `47902c95`. Each version had its own Release executables
and shader directory. Both used GCC 14.2 with `-O3 -DNDEBUG`, OpenGL 4.6 and
Mesa 24.2.8 on a Ryzen 5 7535HS with integrated Radeon 660M graphics, on AC power
in performance mode. The runs used the same prepared Gödöllő map, placements,
models and vegetation textures, nearest vegetation filtering, Cached cosmetic
detail and 3072 sun shadows. Driver caches remained enabled.

Two warm-up launches of the crowded street with AO on preceded measurement.
For each workload the first four launches were current/off, revised/off,
revised/on and current/on. The next four reversed that order. Each cell has
two independent launches. FPS is 1,000 divided by mean completed milliseconds
per frame. The two paired changes show run-to-run variation.

### Repeating the walks

Use the [fixed-step setup](../BENCHMARKS.md#first-person-gameplay-walk) with
separate output and settings directories. Set `graphics.ambient_occlusion`
in the executable's own `userdata/settings.toml` for each run. Keep object
shadows, 1,000 m distant scenery, prediction, full mesh detail, no atlas
and the default driver queue. Use the same binary and shader revision for
each invocation. With `viewer`, `shaders` and `results` set for the run, use
the following commands from the project root.

```bash
canopy_walk() {
    local run="$1" hour="$2" x="$3" z="$4" yaw="$5"
    shift 5
    mkdir -p "$run"
    stdbuf -oL "$viewer" output/godollo.glb --shader-dir "$shaders" \
        --hidden --fixed-step --frames 600 --windowed --resolution 1920x1080 \
        --cosmetic-detail cached --sun-shadow-resolution 3072 --no-audio \
        --time-of-day "$hour" --day-length 0 --scrub-clumps --clouds \
        --spawn "$x" "$z" --benchmark-walk "$yaw" "$@" \
        --doodad-save "$run/doodads.json" --window-save "$run/windows.sav" \
        --screenshot "$run/last.ppm" --frame-profile "$run/frames.csv" \
        > "$run/run.log" 2>&1
}
canopy_walk "$results/street" 15.5 266.651 -654.739 -86 --no-zombies
canopy_walk "$results/crowd" 15.5 266.651 -654.739 -86 --zombie-count 100 --zombie-radius 150
canopy_walk "$results/evening" 18.19 -526.465 296.095 -90 --zombie-count 100 --zombie-radius 150
canopy_walk "$results/woods" 12 2354.35 -1250.22 180 --no-zombies
canopy_walk "$results/forest" 12 2354.35 -1250.22 180 --zombie-count 8 --zombie-radius 150
```

Each launch settled for 120 frames, then ran four blocks of 24 warm-up
and 96 timed frames. Use the mean of the four `WALK_BLOCK` times for
completed throughput. For profile samples, subtract one from the CSV frame
number, skip the first 120 frames and keep offsets 24–119 in each block.
The hidden window skips display swap. The trials exclude load time, first
frame compilation and audio.

### Rendering fixtures

Use the [12 camera poses and renderer setup](outdoor-light-2026-12-27.md#fixed-views-and-stress-cases)
with the same cached materials, adaptive terrain and no distant scenery
cache. Both rounds have 32 timed frames per camera after 18 and 10 warm-up
frames respectively. Advance animation by 1/60 s per frame and drain the
GPU before stopping the timer. The fixed views omit simulation.

Use the [open field](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
at 1280×720, with `--world-shading-cache --shadow-resolution 3072`, adding
`--moving` for the moving case. The local harness selects the corresponding
shader directory and calls `renderer.setAmbientOcclusion(ao)` after renderer
creation. Each launch has six rounds of 64 timed frames. The field disables
the sky, ground mist and haze, and contains no trees. Scripted movement
updates transforms and bounds independently of pursuit AI.
