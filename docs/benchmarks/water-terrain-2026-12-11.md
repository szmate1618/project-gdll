# Water coverage and terrain draw cost on Radeon 660M

At 1280 × 720, the extra terrain draw saved **1.178 ms** looking down at
Horgásztó, **0.105 ms** from its shore and **0.308 ms** at a Rákos-patak
bend. It cost **0.083–0.091 ms** in the two dry views. All six rounds
agreed on the direction in each view.

## Fixed cameras

Each timing cell shows median / p95 scene GPU milliseconds. Off and On use
the same optimized shader. Earlier uses the first version of the reflections
and direct terrain. Water coverage counts visible pixels after depth testing.

| View | Water | Earlier | Off | On | Automatic | Automatic draw |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Full-screen lake | 100.0% | 2.765 / 2.825 | 2.645 / 2.692 | 1.467 / 1.486 | 1.464 / 1.485 | On |
| Shoreline | 31.5% | 2.994 / 3.073 | 2.890 / 2.969 | 2.785 / 2.882 | 2.885 / 2.969 | Off |
| Creek bend | 45.0% | 3.431 / 3.490 | 3.403 / 3.466 | 3.095 / 3.171 | 3.404 / 3.479 | Off |
| Dry clearing | 0% | 2.529 / 2.616 | 2.669 / 2.759 | 2.760 / 2.816 | 2.658 / 2.731 | Off |
| Dry street | 0% | 2.025 / 2.085 | 2.108 / 2.165 | 2.191 / 2.274 | 2.097 / 2.158 | Off |

With late shading, the first terrain draw fills depth. The second shades
only terrain still visible after opaque water and town geometry. Each
camera gained one town draw when forced on. The direct counts were 7, 734,
804, 500 and 409 respectively. The default tests whether a nearby opaque
water triangle covers the central half of each screen axis. At the shore
and the bend, enough terrain was hidden to pay for the draw even though
that test stayed off.

The shared shader changes also affected dry scenes. Holding the terrain
draw off in both versions, the optimized shader took 0.140 ms longer in
the clearing and 0.083 ms longer on the street.

In the original paired full-screen run, the complete optimization reduced
GPU time from 2.830 to 1.465 ms. Holding terrain order fixed isolated a
0.224 ms shader saving. Diagnostic runs before that change saved 0.494 ms
when bypassing reflections, 0.281 ms with a flat reflection normal and
0.040 ms when bypassing ripple filtering. Each diagnostic used a separate
control, so those savings overlap.

## First-person gameplay

The same shore, bend and street also ran through the standalone viewer's
walking controller, physics, AI and HUD. The view swept 24° to either
side, with pitch from −7° to −1°. The player encountered a crowd, which
limited travel to 9.17 m at the shore, 3.51 m at the bend and 4.36 m on
the street during each run's measured frames.

Alternating the draw inside each replay gave the result below. Off and On
show median / p95 GPU milliseconds. A positive matched saving means that
forcing the extra draw was faster in the same part of the walk.

| Route | Off | On | Matched saving | Windows faster with draw |
| --- | ---: | ---: | ---: | ---: |
| Shoreline | 3.971 / 8.140 | 3.889 / 8.006 | +0.072 ms | 18 / 32 |
| Creek bend | 3.992 / 7.944 | 4.251 / 8.551 | −0.301 ms | 5 / 32 |
| Dry street | 3.159 / 6.372 | 3.281 / 6.828 | −0.145 ms | 10 / 32 |

The walking shoreline showed a small, inconsistent gain. The bend changed
direction between the fixed, downward-looking camera and the crowded,
near-level walking replay. The draw helped in all six fixed-camera rounds
there and cost time in 27 of 32 walking windows. The dry street favored
direct terrain in both tests. These sampled water percentages describe the
fixed poses. A walk changes the visible terrain, water and foreground actors.

Each route ran four times, in terrain order 0, 1, 1, 0. Each order switches
the pass every 12 frames. In each timed block, the first four frames of
each group were excluded to allow the GPU queue to settle. That left 512
frames per mode and route. For each adjacent off/on group pair, take the
median of each eight-frame sample and subtract On from Off. Average the two
differences from complementary launches at the same simulation frames.
The table gives the median of those 32 matched differences. The medians
of the two launch pairs were +0.074 / +0.067 ms at the shore,
−0.202 / −0.332 ms at the bend, and −0.121 / −0.145 ms on the street.

### Whole-route controls

Two independent runs of each mode replayed the same input in reverse
launch order. Each cell below shows the median GPU time / mean completed
frame time in milliseconds. There were 768 measured frames per mode and
route. Automatic selected the extra draw on zero of its 2,304 measured
frames across these three routes. Off and Automatic sometimes differed
by more than the forced-draw effect within these independent launches.

| Route | Off | On | Automatic |
| --- | ---: | ---: | ---: |
| Shoreline | 3.840 / 6.055 | 3.867 / 6.381 | 4.066 / 6.703 |
| Creek bend | 4.040 / 6.167 | 4.082 / 6.070 | 3.990 / 6.051 |
| Dry street | 3.265 / 5.698 | 3.287 / 5.460 | 3.019 / 5.141 |

Across all 30 launches, the 120 pre-overlay scene samples matched their
corresponding route and frame exactly in color and depth. Block-end camera
positions, travel and mean visible zombie counts matched too. The final
composited captures from the single-mode runs differed by at most two
8-bit channel levels, including between repeats of the same mode.

## Setup and reproduction

The Release build used an AMD Ryzen 5 7535HS with integrated Radeon 660M,
Mesa 24.2.8, a 1280 × 720 scene, frozen 16:00 sunlight, shadows enabled
and ground fog disabled. The reference material is commit `2a68c73` and
the optimized renderer is `2626c8f`. The replay used the saved water
companion from the original full-screen comparison.

| Input | SHA-256 |
| --- | --- |
| Town | `b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d` |
| Water | `e91d0d18b42b5ac5110d1f1f85caa6f5a8caa065ed50042a8ab18c821350a539` |
| Trees | `20337b09274941aa7dfccf9189eba54f482921ba8e31b32306c28d2be566600d` |
| Forests | `26450b759f5d5ec9a18a4866c486620b787c8d1f044636eb2d5f8d6c69579e2d` |

| Camera | Eye X, Y, Z in metres | Yaw | Pitch |
| --- | --- | ---: | ---: |
| Lake | 464.16, −19.75, 2551.15 | 170° | −43° |
| Shore | 567, −20.4, 2539 | −130° | −22° |
| Creek | −988.9, 17.6, −2712.1 | 33.6° | −16° |
| Clearing | 2991.82, 39.254, −507.753 | −135° | 1.11082° |
| Street | −526.465, 0.127522, 296.095 | −90° | 0° |

The fixed-camera benchmark reversed mode order each round. Each of six
rounds had 48 warmup and 128 measured frames per mode, with four
asynchronous `GL_TIME_ELAPSED` queries. The water clock advanced at 60 Hz.
Readback, simulation and presentation were outside the interval. All four
modes produced identical RGBA and depth at 5.25 seconds in each view.
For a separate coverage capture, the town fragment shader set the final
water color to opaque magenta. This gave 921,600, 290,483, 415,175, 0 and
0 water pixels respectively. The ordinary captures had zero magenta pixels.
[Fixed-camera benchmark commands](../BENCHMARKS.md#mapped-water-and-terrain-shading).

For the walks, place the measured water file at `water.glb` beside the
town and its vegetation companions. Copy the executable to a fresh run
directory for default graphics settings. Use a separate doodad save and
frame profile for each launch. For example, with `map` pointing to the town
GLB and `trial` to that directory, the first interleaved shoreline run is

```bash
"$trial/godollo_viewer" "$map" --hidden --fixed-step --frames 600 \
  --windowed --resolution 1280x720 --time-of-day 16 --day-length 0 \
  --vegetation osm-tuned2 --no-audio --no-ground-fog --zombie-count 100 \
  --zombie-radius 150 --spawn 567 2539 --benchmark-walk -130 \
  --benchmark-terrain-order 0 --frame-profile "$trial/shore-1.csv" \
  --doodad-save "$trial/shore-1-doodads.json"
```

Use the X/Z and yaw from the camera table for each route. For a full
single-mode launch, replace the terrain order argument with
`--no-deferred-terrain`, `--deferred-terrain`, or omit it for automatic.
After 120 settling frames, each 120-frame block has 24 warmup and 96
measured frames. GPU timestamps include the scene, overlays and HUD. The
completed frame time also includes simulation and render preparation.
[First-person walk protocol](../BENCHMARKS.md#first-person-gameplay-walk).
