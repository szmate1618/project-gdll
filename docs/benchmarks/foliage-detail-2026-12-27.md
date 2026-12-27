# Foliage on the Cosmetic detail slider, 27 December 2026

This comparison starts from the [approved preview](canopy-light-2026-12-27.md)
at `20b3d2ad`. Each arrow goes from that build to the optimized version at
**the same slider level**. The baseline applied the detailed crown lighting
at every level. Both builds used 3072 sun shadows. AO means ambient occlusion.
Tests ran on a Ryzen 5 7535HS with integrated Radeon 660M graphics, on AC power
in performance mode, using OpenGL 4.6, Mesa 24.2.8 and GCC 14.2 Release builds
with `-O3 -DNDEBUG`.

## Twelve views at 1920×1080

| Detail | AO | ms/frame | FPS | FPS change | Paired FPS changes |
| --- | --- | ---: | ---: | ---: | ---: |
| Full | Off | 10.829 → 10.088 | 92.3 → 99.1 | +7.4% | +7.5%, +7.2% |
| Full | On | 12.893 → 12.159 | 77.6 → 82.2 | +6.0% | +6.1%, +6.0% |
| Cached | Off | 10.847 → 9.709 | 92.2 → 103.0 | +11.7% | +12.0%, +11.5% |
| Cached | On | 12.920 → 11.802 | 77.4 → 84.7 | +9.5% | +9.7%, +9.3% |
| Low | Off | 10.039 → 8.644 | 99.6 → 115.7 | +16.1% | +16.5%, +15.8% |
| Low | On | 12.113 → 10.695 | 82.6 → 93.5 | +13.3% | +13.2%, +13.4% |
| Off | Off | 9.210 → 7.423 | 108.6 → 134.7 | +24.1% | +24.0%, +24.2% |
| Off | On | 11.238 → 9.507 | 89.0 → 105.2 | +18.2% | +18.4%, +18.0% |

Full improved completed FPS by 7.4% with AO off and 6.0% with AO on.
Cached stays the default. It recovered the most time in the aerial forest
and residential lane. The aerial view averaged over 60 FPS on Cached
in both AO modes. Full still took over 18 ms per frame there. At dusk
the Full result was essentially flat, including a 0.8% drop with AO on.
Individual cameras and gameplay have different costs.

### Image comparison

Every Full capture matched the corresponding baseline RGB values exactly.
All 192 pairs across the four slider levels matched the floating-point
depth checksums. The same cameras, visible tree counts, full and billboard
counts, colour triangles, shadow casters, terrain modes and crops matched
within each pair. The table gives absolute differences in 8-bit RGB channel
values over whole images. A pixel with a different value in any channel
counts once in the last column. Both launch orders gave identical counts.

| Detail | Mean error, AO off | Mean error, AO on | Largest change, either AO mode | Pixels changed, AO off |
| --- | ---: | ---: | ---: | ---: |
| Full | 0 | 0 | 0 | 0% |
| Cached | 0.037 | 0.037 | 4 | 7.35% |
| Low | 0.286 | 0.283 | 14 | 25.49% |
| Off | 1.030 | 1.015 | 31 | 28.99% |

These checks cover the sampled cameras and driver. They cannot establish
bitwise equality for all animation times or hardware.

## First-person gameplay with Cached detail

| Scene | AO | ms/frame | FPS | FPS change | Paired FPS changes |
| --- | --- | ---: | ---: | ---: | ---: |
| Forest walk | Off | 9.236 → 8.576 | 108.3 → 116.6 | +7.7% | +7.7%, +7.7% |
| Forest walk | On | 11.794 → 11.215 | 84.8 → 89.2 | +5.2% | +5.8%, +4.6% |
| Residential lane | Off | 13.465 → 13.348 | 74.3 → 74.9 | +0.9% | +0.4%, +1.4% |
| Residential lane | On | 16.196 → 15.839 | 61.7 → 63.1 | +2.2% | +2.8%, +1.7% |
| Street with 100 zombies | Off | 8.017 → 7.668 | 124.7 → 130.4 | +4.5% | +4.5%, +4.6% |
| Street with 100 zombies | On | 10.368 → 10.074 | 96.4 → 99.3 | +2.9% | +2.6%, +3.2% |

The forest walk gained 7.7% with AO off and 5.2% with AO on. With AO
on, 44 of 768 CPU samples exceeded 16.67 ms, down from 69. The 99th
percentile still reached 21.49 ms. The lane was tougher. With AO on,
the GPU spent over 16.67 ms in 249 of 768 samples after the change,
down from 266. The CPU exceeded that budget in 276 samples, down from
304. Even with an average above 60 FPS the lane still had long frames.

Both clear walks covered 15.39 m during the timed intervals. Zombies
limited the street run to 1.37 m, so it measures an encounter. Each
launch sampled colour and depth eight times before drawing the HUD.
Camera positions, distances, sampled depth, visible actor counts, tree
shadow counts, terrain modes and cache refreshes matched across all
eight runs per scene. Mean town draws on the lane ranged from 184.927
to 184.935 per frame. Pre-HUD colour repeated exactly at each setting.
Final screenshots after the HUD could differ by one 8-bit channel value
between repeats, including in the baseline.

The fixed lane view included 9,300 trees. The walk used a 1 km distant
scenery cache and ended with only 1,275 trees in the live foreground.
The crowded street ended with 1,405. We first tried a 2,048 threshold
on the foreground. The lane gained 1.4% and 1.5% with AO off and on,
and the crowded street changed by −0.3% and +0.2%. Reducing the
foreground threshold to 1,024 doubled the final tree draw counts from
10 to 20 on both streets. It made little difference to the lane.
We kept it for the crowded street, where the improvement repeated in both
orders and both AO modes. The first frame on that route took 16–23 ms
more CPU time, outside the measurements of sustained gameplay.

## Individual camera FPS

| Camera | AO | Full | Cached | Low | Off |
| --- | --- | ---: | ---: | ---: | ---: |
| Road 22 | Off | 93.8 → 98.2 | 93.3 → 98.6 | 107.1 → 113.3 | 128.3 → 137.2 |
| Road 22 | On | 75.9 → 78.9 | 74.9 → 78.5 | 85.1 → 89.1 | 96.7 → 102.8 |
| 100 m forest cutoff | Off | 74.7 → 78.0 | 75.5 → 78.3 | 78.1 → 85.1 | 80.4 → 92.0 |
| 100 m forest cutoff | On | 62.6 → 64.2 | 62.6 → 65.1 | 64.4 → 69.2 | 66.7 → 74.5 |
| Forest interior | Off | 76.2 → 78.0 | 76.0 → 80.6 | 77.4 → 86.3 | 78.2 → 93.5 |
| Forest interior | On | 62.9 → 64.8 | 62.8 → 65.9 | 64.3 → 70.5 | 64.6 → 74.2 |
| Clearing | Off | 105.2 → 107.6 | 106.4 → 113.3 | 112.8 → 125.6 | 118.4 → 145.2 |
| Clearing | On | 90.8 → 91.9 | 91.2 → 95.2 | 95.7 → 105.2 | 100.8 → 116.4 |
| Aerial forest | Off | 50.7 → 55.1 | 50.8 → 64.1 | 51.2 → 72.1 | 52.4 → 88.8 |
| Aerial forest | On | 50.2 → 53.7 | 50.1 → 61.9 | 50.5 → 69.6 | 51.7 → 84.6 |
| Facade | Off | 145.5 → 155.2 | 145.3 → 158.1 | 159.0 → 176.1 | 169.9 → 196.2 |
| Facade | On | 116.3 → 123.3 | 115.6 → 125.8 | 124.5 → 136.2 | 133.5 → 146.8 |
| Town | Off | 112.7 → 124.7 | 111.5 → 128.7 | 122.8 → 143.6 | 133.3 → 166.2 |
| Town | On | 88.5 → 95.9 | 88.1 → 97.7 | 94.2 → 108.0 | 101.0 → 117.8 |
| Palace grounds | Off | 132.1 → 140.2 | 132.2 → 143.4 | 156.4 → 172.8 | 183.3 → 207.5 |
| Palace grounds | On | 108.2 → 113.6 | 107.7 → 113.6 | 124.7 → 134.3 | 141.8 → 152.4 |
| Residential lane | Off | 76.7 → 99.0 | 75.7 → 100.2 | 86.8 → 117.9 | 98.0 → 135.3 |
| Residential lane | On | 64.1 → 78.8 | 63.3 → 80.0 | 70.4 → 89.9 | 78.5 → 101.3 |
| Car park | Off | 122.7 → 132.8 | 122.2 → 134.2 | 127.9 → 141.2 | 149.3 → 169.2 |
| Car park | On | 101.6 → 109.0 | 101.8 → 109.0 | 104.3 → 113.9 | 119.4 → 131.5 |
| Courtyard at dusk | Off | 129.8 → 130.1 | 130.0 → 134.5 | 141.8 → 153.2 | 175.2 → 203.2 |
| Courtyard at dusk | On | 97.9 → 97.1 | 98.3 → 101.8 | 104.6 → 111.1 | 119.9 → 134.5 |
| Parked Corolla | Off | 88.1 → 92.1 | 87.4 → 92.4 | 102.0 → 108.5 | 117.3 → 126.3 |
| Parked Corolla | On | 71.8 → 75.5 | 72.5 → 75.6 | 81.5 → 85.6 | 91.8 → 97.3 |

## What changed

The [tree shader](../../shaders/basic.frag) issues the original texture
read and the coarse leaf sample together, before the alpha discard.
Only the original sample controls transparency. Full skips the four
noise hashes where illumination is already saturated. The noise shifts
the crown transition by at most 9% of the tree height. Below 34% even
that shift leaves a branch in shade. Above 92% the branch is already lit.

The [camera depth pass](../../src/tree_renderer.cpp) already masked the
nearest layers of a dense stand. In an open street or a top-down view the
nearby count can be low while thousands of distant billboards overlap.
When billboards outnumber the other trees, the ordered, indexed daylight
path now draws the visible list into depth first. This requires at least
2,048 instances, or 1,024 in the live part of a view with distant scenery
cached. The renderer reuses the existing mask shader and depth bias.
It adds draws but saves work shading hidden leaves. The regular colour
pass still handles ties. The old-forest radius, night, explosion effects on
vegetation, shadow maps and distant captures keep their previous policies.

Eight of the twelve views gained a mask pass. In the residential lane
this increased tree submissions from 10 to 20 draws. The colour pass still
drew 37,706 triangles. In the aerial view the draw count went from 5 to 10
with 7,232 colour triangles. Each mask pass drew the same number of
triangles as the corresponding colour pass. In a separate experiment,
drawing every layer into depth in dense forest increased median GPU time
at the 100 m cutoff from 11.03 to 11.57 ms. Dense stands retain the
nearby groups.

### Isolating the foliage tradeoff

These are diagnostic GPU times in ms with AO off. All other materials
used Cached. Only the foliage varied in these shader tests. Every
column uses the same mask policy.
The values are per-camera medians from the last two 26-frame rounds,
following a warm-up round. Cached has two launches. Full, Low
and Off each have one. The main tables use completed times from the real slider.

| Camera | Full | Cached | Low | Off |
| --- | ---: | ---: | ---: | ---: |
| 100 m forest cutoff | 11.28 | 11.08 | 10.72 | 10.22 |
| Forest interior | 11.22 | 10.89 | 10.35 | 9.73 |
| Aerial forest | 16.22 | 13.83 | 12.17 | 9.80 |
| Palace grounds | 6.18 | 6.10 | 6.10 | 6.03 |
| Residential lane | 8.81 | 8.65 | 8.52 | 8.28 |
| Courtyard at dusk | 6.59 | 6.34 | 6.15 | 5.95 |

All levels keep the neighbouring canopy shade and the original alpha
test. Full retains the original spatial variation. Cached uses the mean
height shift of 4.5% and keeps the coarser leaf sample. Low drops that
sample but retains warm tops and cool shade. Off skips both the extra
sample and the height-based tint. All levels share one colour program
per tree rendering path. Switching settings invalidates stored scenery
and vegetation. The change needs no new textures, shader variants or
asset preparation.

## Open field

| Scene | AO | ms/frame | FPS | FPS change | Paired FPS changes |
| --- | --- | ---: | ---: | ---: | ---: |
| 100k idle | Off | 4.890 → 4.947 | 204.5 → 202.1 | -1.1% | +0.1%, -2.4% |
| 100k idle | On | 4.956 → 5.006 | 201.8 → 199.7 | -1.0% | -0.9%, -1.1% |
| 100k moving | Off | 20.565 → 20.737 | 48.6 → 48.2 | -0.8% | -1.0%, -0.7% |
| 100k moving | On | 20.437 → 20.603 | 48.9 → 48.5 | -0.8% | -1.0%, -0.6% |

At 1280×720 every run rendered 100,000 actors in ten draws with six
million triangles. The captures matched across builds and launch orders
at each AO setting. This scene has no foliage. The measured slowdown
was 0.05–0.06 ms per frame when idle and 0.17 ms in motion. The moving
case remained CPU limited at about 48 FPS. Both builds exceeded the
60 FPS CPU budget on every moving frame.

## Frame timing

All times below are milliseconds. Simulation, preparation, rendering and
presentation are CPU means. CPU percentiles count work before presentation.
GPU timing is asynchronous, with unavailable samples excluded. The last two
columns count samples over the 60 FPS budget. They do not measure displayed
frame drops. CPU and GPU intervals overlap, and
[CPU load can affect GPU timing](../BENCHMARKS.md#interpreting-gpu-time-under-cpu-load).

### First person

| Scene | AO | Build | Sim | Prepare | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Forest walk | Off | Before | 0.92 | 4.69 | 2.21 | 1.38 | 15.60 / 21.03 | 8.87 | 11.91 / 14.00 | 29/768 | 0/759 |
| Forest walk | Off | After | 0.93 | 4.13 | 2.24 | 1.25 | 14.42 / 19.60 | 8.24 | 11.19 / 14.04 | 22/768 | 0/758 |
| Forest walk | On | Before | 0.94 | 7.33 | 2.19 | 1.26 | 18.46 / 21.91 | 11.45 | 14.55 / 17.13 | 69/768 | 14/768 |
| Forest walk | On | After | 0.94 | 6.82 | 2.17 | 1.21 | 16.95 / 21.49 | 10.88 | 13.80 / 16.63 | 44/768 | 7/768 |
| Residential lane | Off | Before | 0.83 | 5.62 | 5.79 | 1.17 | 22.67 / 27.56 | 13.18 | 17.45 / 18.55 | 120/768 | 54/768 |
| Residential lane | Off | After | 0.82 | 5.63 | 5.68 | 1.13 | 22.68 / 28.45 | 13.07 | 16.88 / 18.62 | 103/768 | 42/768 |
| Residential lane | On | Before | 0.81 | 8.58 | 5.55 | 1.14 | 26.73 / 32.83 | 15.86 | 19.76 / 20.74 | 304/768 | 266/768 |
| Residential lane | On | After | 0.80 | 8.23 | 5.57 | 1.11 | 25.96 / 31.99 | 15.54 | 19.84 / 21.07 | 276/768 | 249/768 |
| Street with 100 zombies | Off | Before | 1.71 | 2.99 | 2.04 | 1.20 | 12.88 / 16.95 | 7.71 | 10.49 / 11.74 | 9/768 | 0/767 |
| Street with 100 zombies | Off | After | 1.69 | 2.77 | 2.02 | 1.14 | 12.18 / 16.24 | 7.31 | 10.11 / 11.15 | 6/768 | 0/768 |
| Street with 100 zombies | On | Before | 1.79 | 5.22 | 2.11 | 1.15 | 16.44 / 19.69 | 10.04 | 13.36 / 14.24 | 33/768 | 0/768 |
| Street with 100 zombies | On | After | 1.81 | 5.00 | 2.12 | 1.11 | 16.43 / 20.10 | 9.73 | 13.00 / 13.65 | 34/768 | 0/768 |

### Fixed cameras

| Detail | AO | Build | Sim | Prepare | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Full | Off | Before | 0.00 | 0.00 | 1.19 | 0.00 | 2.20 / 3.21 | 9.58 | 17.65 / 18.06 | 0/1248 | 104/1248 |
| Full | Off | After | 0.00 | 0.00 | 1.16 | 0.00 | 2.08 / 2.49 | 8.88 | 16.11 / 16.34 | 0/1248 | 1/1248 |
| Full | On | Before | 0.00 | 0.00 | 1.25 | 0.00 | 2.30 / 3.12 | 11.42 | 17.96 / 18.11 | 0/1248 | 113/1248 |
| Full | On | After | 0.00 | 0.00 | 1.24 | 0.00 | 2.21 / 2.66 | 10.75 | 16.61 / 16.99 | 0/1248 | 48/1248 |
| Cached | Off | Before | 0.00 | 0.00 | 1.22 | 0.00 | 2.17 / 2.63 | 9.63 | 17.65 / 17.97 | 0/1248 | 104/1248 |
| Cached | Off | After | 0.00 | 0.00 | 1.21 | 0.00 | 2.25 / 2.88 | 8.55 | 13.79 / 14.06 | 0/1248 | 0/1248 |
| Cached | On | Before | 0.00 | 0.00 | 1.27 | 0.00 | 2.26 / 2.90 | 11.45 | 17.95 / 18.30 | 0/1248 | 119/1248 |
| Cached | On | After | 0.00 | 0.00 | 1.33 | 0.00 | 2.38 / 3.05 | 10.42 | 14.26 / 14.73 | 0/1248 | 1/1248 |
| Low | Off | Before | 0.00 | 0.00 | 1.16 | 0.00 | 2.10 / 3.27 | 8.87 | 17.51 / 17.81 | 0/1248 | 104/1248 |
| Low | Off | After | 0.00 | 0.00 | 1.15 | 0.00 | 2.09 / 2.72 | 7.59 | 12.15 / 12.47 | 0/1248 | 0/1248 |
| Low | On | Before | 0.00 | 0.00 | 1.21 | 0.00 | 2.19 / 2.87 | 10.72 | 17.81 / 17.99 | 0/1248 | 106/1248 |
| Low | On | After | 0.00 | 0.00 | 1.29 | 0.00 | 2.32 / 2.99 | 9.44 | 12.75 / 13.32 | 0/1248 | 0/1248 |
| Off | Off | Before | 0.00 | 0.00 | 1.11 | 0.00 | 2.00 / 2.46 | 8.11 | 17.06 / 17.34 | 0/1248 | 104/1248 |
| Off | Off | After | 0.00 | 0.00 | 1.12 | 0.00 | 2.14 / 2.80 | 6.53 | 9.83 / 12.18 | 0/1248 | 0/1248 |
| Off | On | Before | 0.00 | 0.00 | 1.20 | 0.00 | 2.18 / 2.64 | 9.89 | 17.37 / 17.52 | 0/1248 | 104/1248 |
| Off | On | After | 0.00 | 0.00 | 1.20 | 0.00 | 2.17 / 2.73 | 8.33 | 11.80 / 12.25 | 0/1248 | 0/1248 |

### 100,000 actors

| Scene | AO | Build | Sim | Prepare | Render | Present | CPU p95 / p99 | GPU mean | GPU p95 / p99 | CPU > 16.67 | GPU > 16.67 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100k idle | Off | Before | 0.00 | 0.00 | 4.60 | 0.00 | 5.50 / 7.73 | 3.17 | 4.37 / 4.70 | 0/768 | 0/768 |
| 100k idle | Off | After | 0.00 | 0.00 | 4.65 | 0.00 | 5.49 / 7.59 | 3.12 | 4.35 / 4.50 | 0/768 | 0/768 |
| 100k idle | On | Before | 0.00 | 0.00 | 4.61 | 0.00 | 6.93 / 8.46 | 3.32 | 4.46 / 4.76 | 0/768 | 0/768 |
| 100k idle | On | After | 0.00 | 0.00 | 4.63 | 0.00 | 5.41 / 6.88 | 3.21 | 4.44 / 4.75 | 0/768 | 0/768 |
| 100k moving | Off | Before | 5.09 | 5.03 | 10.33 | 0.00 | 21.07 / 21.79 | 4.78 | 7.09 / 8.13 | 768/768 | 0/768 |
| 100k moving | Off | After | 5.10 | 5.15 | 10.37 | 0.00 | 21.11 / 21.37 | 4.88 | 7.20 / 8.87 | 768/768 | 1/768 |
| 100k moving | On | Before | 5.06 | 5.03 | 10.23 | 0.00 | 20.89 / 21.37 | 5.28 | 7.91 / 10.57 | 768/768 | 1/768 |
| 100k moving | On | After | 5.12 | 5.10 | 10.27 | 0.00 | 21.01 / 21.29 | 5.12 | 7.45 / 9.23 | 768/768 | 0/768 |

### Startup

Time until the loop includes asset loading and warm-up. First frame CPU
time comes from the first profile row. These are averages of two launches
with warm driver caches, reported separately from gameplay.

| Walk | AO | Until loop (s) | First frame CPU (ms) |
| --- | --- | ---: | ---: |
| Forest walk | Off | 8.83 → 8.32 | 59.3 → 59.5 |
| Forest walk | On | 8.48 → 8.42 | 57.5 → 57.3 |
| Residential lane | Off | 8.20 → 8.22 | 104.0 → 99.2 |
| Residential lane | On | 8.26 → 8.34 | 104.5 → 99.0 |
| Street with 100 zombies | Off | 12.11 → 12.07 | 52.0 → 68.4 |
| Street with 100 zombies | On | 12.19 → 12.30 | 46.6 → 69.5 |

## Repeating the measurements

Commit `20b3d2ad` contains the approved canopy lighting and atmosphere.
Compare it with the optimized renderer and its corresponding shaders.
Use separate Release binaries and shader directories with the same map,
prepared foliage, 3072 sun shadows and nearest mip filtering. For each
workload run before with AO off, after with AO off, after with AO on,
before with AO on, then repeat in reverse. Each result includes two
launches. The two paired changes show the spread between launches. Each
FPS value is 1,000 divided by mean completed milliseconds per frame.
There were two untimed warm-up launches of the street with 100 zombies,
one per build with AO enabled. Leave driver caches enabled. Only
completed launches count. Two interrupted launches were repeated from
the beginning.

### Fixed views

Use the [twelve camera poses and renderer settings](outdoor-light-2026-12-27.md#fixed-views-and-stress-cases)
with ambient occlusion set once per launch, the distant cache disabled
and adaptive terrain enabled. The local test driver loads the prepared
town and forests, water, crops and vehicle assets. It calls
`renderer.setCosmeticDetail(detail, model)` before each block. Test
all four levels in each of two rounds per camera. Rotate the slider order
by the zero-based camera index plus twice the round index, modulo four,
starting with Off, Low, Cached, Full. Both builds use the same order.

Use 18 warm-up frames in round one, 10 in round two, then time 26 frames
in each block. Render at 1920×1080 with animation at 1 + frame / 60 seconds,
starting at a negative frame index during warm-up. Allow up to four pending
GPU timer queries. Drain the GPU before starting and stopping the clock.
After round one's timed block, render animation frame two again and save
RGB and a checksum of the floating-point depth buffer. Capture and readback
are outside the timing interval. Each camera contributes the same number
of frames. There is no gameplay simulation in these views.

### Gameplay and open field

Use the [previous fixed-step walk commands](canopy-light-2026-12-27.md#repeating-the-walks)
and separate settings and save directories for each build. Set
`graphics.ambient_occlusion` in the corresponding executable's
`userdata/settings.toml`. Keep Cached detail, object shadows, 1,000 m
distant scenery, prediction, full mesh detail, no atlas, no audio and
the default driver queue. In the shell that defines `canopy_walk`, use

```bash
canopy_walk "$results/woods" 12 2354.35 -1250.22 180 --no-zombies
canopy_walk "$results/lane" 16.2 -1219.86118 -6.965926 -81 --no-zombies
canopy_walk "$results/crowd" 15.5 266.651 -654.739 -86 --zombie-count 100 --zombie-radius 150
```

All walks use 600 fixed 1/60 s steps at 1920×1080. Skip 120 settling
frames, then run four blocks of 24 warm-up and 96 timed frames. Use
`WALK_BLOCK` times including the final GPU drain for throughput. Frame
profiles contain 384 measured rows per launch. The window stays hidden.

Use the [open 100,000-zombie setup](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
at 1280×720. Use an isolated copy of the crowd harness to select the
shader directory and call `renderer.setAmbientOcclusion(ao)` after renderer
creation. Pass `--world-shading-cache --shadow-resolution 3072` and add
`--moving` for motion. Keep six rounds of 64 frames. The field has no trees,
sky, ground fog or haze. Movement updates poses and bounds without pursuit AI.

The fixed views, forest walk and field measurements used the original
2,048 threshold. The later change only affects a live foreground with
1,024 to 2,047 visible trees and no dense nearby group. The fixed views
ran without distant scenery caching, the forest walk stayed in dense
trees and the field had none. Both affected street walks were repeated
with fresh baseline runs in both orders. Their main results use the new
threshold.
