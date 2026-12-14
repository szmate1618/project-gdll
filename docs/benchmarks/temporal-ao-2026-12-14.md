# Ambient occlusion sampling, 14 December 2026

**We chose four spatial samples per half-resolution pixel.** Compared
with eight, this reduced full-frame time by 0.70 ms on the crowded street
(8.6%) and 0.53 ms outside the shop (5.8%). Four fresh samples were cheaper
than four reprojected samples in 13 of 16 matched gameplay blocks.
Reprojection reduced grain on walls and steps but introduced shimmer and
softened moving contact shadows.

The [shader](../../shaders/ambient_occlusion.frag) runs the same spiral
with four taps across the full radius. It uses only the current frame.
Both applications retain the existing on/off setting, which defaults off.
The six mode names below label the original experiment. The prototype
and its command-line switches were removed.

## Full frames at 1920 × 1080

Mean milliseconds per completed frame, including simulation, preparation,
rendering, overlays, HUD and a GPU drain at each block boundary. Hidden
windows skip display swap. The GPU columns are asynchronous timings of
the same frames and overlap CPU work.

| Mode | Street frame | Street GPU | Shop frame | Shop GPU | Faster blocks than spatial8 |
| --- | ---: | ---: | ---: | ---: | ---: |
| `off` | 5.546 | 4.968 | 5.822 | 5.477 | 16/16 |
| `spatial8` | 8.139 | 7.691 | 9.156 | 8.823 | — |
| `spatial4` | 7.443 | 7.014 | 8.627 | 8.266 | 15/16 |
| `temporal4` | 7.656 | 7.187 | 8.607 | 8.271 | 16/16 |
| `spatial2` | 7.016 | 6.647 | 8.076 | 7.762 | 16/16 |
| `temporal2` | 7.123 | 6.713 | 8.131 | 7.854 | 16/16 |

Relative to eight samples, temporal four saved 0.48 and 0.55 ms (about
6% of the full frame). Temporal two saved 1.02 and 1.03 ms (11–12%).
Most of the saving comes from sampling less. At four samples the median
cost of adding history to a matched block was 0.19 ms on both routes.
The shop means are effectively tied because the first spatial-four block
took 9.66 ms against 8.09 ms for temporal four. All blocks are included.
Small differences on one integrated GPU should be treated cautiously.

The street route starts among 100 moving zombies. Nearby actors constrain
movement. The shop route passes exterior walls and steps without zombies.
Both use the standard 60 Hz walk, noon, no audio, the world shading cache,
opaque crowd rendering and a 1 km distant cache. Each of six launches
settled for 120 frames, then ran eight blocks of 24 warmup and 96 measured
frames. Switching modes and checking readbacks happened before timing.
Each mode saw each block once, giving 768 timed frames per mode and route.
The camera, travel distance, draw counts, crowd counts, cache statistics
and all 16 sampled depth hashes matched across launches on each route.
At the start of every block both temporal modes matched the spatial-eight
color hash.

Hardware was an AMD Radeon 660M with Mesa 24.2.8 and OpenGL 4.6. A separate
Release build used `339fef7` plus the AO changes to keep concurrent player
injury edits out of the comparison. Timings are local to this system.
After removing the prototype, we rebuilt on `b878879` and enabled AO through
saved settings. On both 240-frame walks, pre-HUD color and depth hashes at
frames 120 and 123 matched the four-sample spatial trial exactly.

## How much changes on screen?

The reference is the previous eight-sample effect. It has its own noise.
For each pixel, measure the largest absolute difference across R, G and B
on a 0–255 scale. The table aggregates 52 full 1080p frames per route.
The affected mean covers pixels where disabling AO changed the reference
by more than two levels. They account for 19.0% of street pixels and
6.7% of shop pixels.

| Route | Mode | Mean | Affected mean | 99th percentile | Pixels over 10 | Peak |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Street | spatial4 | 0.362 | 1.48 | 4 | 0.035% | 40 |
| Street | temporal4 | 0.431 | 1.70 | 6 | 0.155% | 32 |
| Street | spatial2 | 0.576 | 2.44 | 7 | 0.305% | 61 |
| Street | temporal2 | 0.705 | 2.83 | 9 | 0.694% | 50 |
| Shop | spatial4 | 0.139 | 1.50 | 3 | 0.003% | 27 |
| Shop | temporal4 | 0.079 | 0.88 | 2 | <0.001% | 14 |
| Shop | spatial2 | 0.219 | 2.45 | 4 | 0.041% | 34 |
| Shop | temporal2 | 0.160 | 1.83 | 3 | 0.004% | 25 |

- **Motion.** At a moving collar, a 48 × 48 patch averaged 14.3 levels of
  error with temporal four and 22.8 with temporal two at frame 177. The
  camera transform cannot follow independently moving limbs. Two samples
  also produced more visible grain near the feet and the base of the door.
- **Still camera.** At the shop, the change in signed error between consecutive
  frames averaged 0.082 levels with temporal four and 0.138 with temporal two.
  The fraction changing by more than two levels was 0.31% and 1.29%
  respectively. Both reduced spatial controls had zero change there.
- **Sensitivity to old shadows.** An initial blend with 75% history at four
  samples nearly erased the collar shadow. Limiting the correction and
  reducing the weight lowered the street mean from 0.657 to 0.431, and
  the fraction over ten levels from 1.06% to 0.16%.

For quality, separate fixed-mode diagnostic runs read RGBA and depth at
the [walk sample point](../../src/gameplay_walk.hpp), before overlays.
Frame 0 checked initialization. Frames 108–135, 170–181 and 222–233 supplied
the metrics. Depth hashes and alpha matched across variants. The still
interval used adjacent pairs through frame 120 at the shop. The street
has moving actors even when the player stands still. Readbacks were
excluded from the performance runs.

## Temporal prototype

The prototype alternated two half-resolution RG16F targets, adding
1.98 MiB at 1080p. It started with eight samples, then split the spiral
over two or four frames. It projected each visible point into the previous
camera and rejected history outside the prior view, beyond 35 m, or with
a depth mismatch of at least the larger of 2 cm and 1.5% of depth.

For four samples, the prototype clamped the difference between previous
and current AO to ±0.14 and applied 60% of the correction. For two, the
limits were ±0.17 and 72%. The depth-aware filter always used current
depth. Switching modes, resizing, changing projection or depth format,
or moving at least 1 m or about 15 degrees in a frame reset history.
See the [algorithm credits](../../credits/ALGORITHMS.md#rendering-studies)
for the research reference.

## Additional controls at 1280 × 720

The overhead [100,000-zombie case](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
rendered every actor in ten calls and six million triangles throughout
36 trials. The six modes produced identical images at the same warmup frame.
The camera is 681 m above the field. All geometry is beyond the AO fade,
so the effect still pays for the two passes but skips nearby samples.
The six 64-frame rounds per mode include 32 untimed warmup frames per
round and rotate the mode order. Mean completed times were 8.15 ms off,
8.32 spatial eight, 7.79 spatial four, 8.26 temporal four, 7.88 spatial
two and 7.94 temporal two. GPU means spanned 5.01–5.18 ms. This view
cannot establish a sampling speedup.

The standard map sweep used one 64-frame render-only block after 60
warmup frames for each mode and view. These single observations, in ms
per frame, are a check across different workloads. The gameplay walks
above give stronger evidence for small differences.

| View | Off | Spatial 8 | Spatial 4 | Temporal 4 | Spatial 2 | Temporal 2 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Forest interior 1 | 5.78 | 7.20 | 7.02 | 7.04 | 7.23 | 7.46 |
| Forest interior 2 | 5.64 | 7.07 | 7.03 | 6.83 | 6.66 | 6.65 |
| Aerial | 4.04 | 4.47 | 4.34 | 4.27 | 4.32 | 4.45 |
| Clearing | 3.33 | 4.18 | 3.89 | 3.77 | 3.85 | 3.94 |
| Old forest, 100 m | 4.79 | 6.40 | 6.10 | 6.21 | 5.94 | 5.97 |
| Old forest, unrestricted | 6.61 | 8.07 | 7.72 | 7.81 | 7.57 | 7.65 |
| Town | 2.71 | 4.31 | 4.21 | 3.80 | 3.58 | 3.96 |
| Median across all 15 views including night | 4.63 | 6.11 | 5.84 | 5.92 | 5.76 | 5.62 |

## Checking the retained shader

Use the [gameplay walk protocol](../BENCHMARKS.md#first-person-gameplay-walk)
with `graphics.ambient_occlusion = true` in the benchmark executable's
`userdata/settings.toml`, 1920 × 1080 and 1,080 frames. Use the same build
and settings for both runs. The eight-sample control is the shader at
`b878879`. Choose the matching spawn and walking direction for each route.

- Street — `--spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 100 --zombie-radius 150`
- Shop — `--spawn -777.2 758.2 --benchmark-walk -135 --no-zombies`

Pair `WALK_BLOCK` times by block and compare the depth hashes in
`WALK_SAMPLE`. The scene color can change with the sample count.
