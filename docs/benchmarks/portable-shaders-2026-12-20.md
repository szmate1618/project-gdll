# Clouds, grass, particles, weapon lighting and bird animation

The largest isolated saving was **0.204 ms** for an unobstructed level sky
with clouds at 1280 × 720. The average time to render the full map stayed
within 0.2% of the control, both in the standard views and with rain and
clouds enabled. There was no repeatable whole-frame speedup.

## What changed

- [Cloud rendering](../../src/cloud_renderer.cpp) skips rows where even the
  highest ray points below the horizon. The scissor keeps two guard rows
  and preserves the viewport, original triangle and caller's scissor state.
  The map renderer already uses a depth test to skip sky behind scenery.
- [Grass](../../src/ground_detail.cpp) uses an ordered list of 1,149
  possible one-metre cells around the camera. The old square submitted
  1,600. Each has 15 vertices, so this saves 6,765 vertices per draw.
  The vertex shader (`da337ccf:shaders/grass_tuft.vert`) derives the texel
  directly from the jitter bytes and the field dimensions. This relies
  on the whole-metre field origin and integral texels per metre.
- [Rain](../../src/rain_renderer.cpp), splashes, tire spray and
  [blood mist](../../src/blood_mist_renderer.cpp) use four-vertex triangle
  strips in place of six non-indexed vertices. Values constant across a
  particle use flat interpolation. Roof runoff still interpolates position
  and fade along each streak.
- [Weapon lighting](../../shaders/weapon.frag) returns the existing vertex
  color when the flash color is zero. An inactive flash still has a range
  of eight metres by default.
- [Bird animation](../../shaders/bird.vert) retains the phase reduction
  and compares the next frame index with the clip length to wrap once.

## GPU time for individual effects

| Work measured | Before (ms) | After (ms) | Change |
| --- | ---: | ---: | ---: |
| Cloudy sky, level | 0.47805 | 0.27421 | −42.6% |
| Cloudy sky, 25° up | 0.47763 | 0.43987 | −7.9% |
| Cloudy sky, 20° down | 0.47762 | 0.14202 | −70.3% |
| Grass tuft draw | 0.03188 | 0.02920 | −8.4% |
| Rain over an empty scene | 0.01771 | 0.01509 | −14.8% |
| Weapon without flash | 0.02222 | 0.00664 | −70.1% |
| Weapon with flash | 0.02226 | 0.02187 | −1.8% |
| 128 animated birds | 0.14506 | 0.14292 | −1.5% |

One draw call submits all the grass tufts. A temporary benchmark wrapper
placed OpenGL GPU timestamps immediately before and after that
[draw call](../../src/renderer.cpp#L1239) in the synthetic grass scene.
The table gives the median of 1,024 samples per build across four launches.
The difference is 2.68 microseconds. The full synthetic scene with ground
detail enabled took 0.963 → 0.970 ms, with the two pairs changing in
opposite directions. The [earlier vegetation trial](plant-silhouettes-2026-12-20.md)
also found little change in completed frames from removing grass cells.

Other rows use a separate offscreen test with the actual renderer classes,
an RGBA8 target and 24-bit depth. Each sample measured a block of 128 frames
including framebuffer clears using `GL_TIME_ELAPSED`, after 32 warmup frames.
The table averages eight rounds per launch and two launches per build.
The sky had no foreground geometry. The bird test submitted 90,880
triangles. The two bird comparisons changed by +0.3% and −3.2%.

## Completed frames

| Case | Before (ms) | After (ms) | Change by launch pair |
| --- | ---: | ---: | --- |
| All 20 standard map views | 3.6743 | 3.6785 | −0.28%, +0.51% |
| Nine daylight views with rain and clouds | 3.2961 | 3.2971 | +0.49%, −0.43% |
| 100,000 idle zombies in the open | 5.1144 | 5.0814 | −1.89%, +0.63% |

The crowd GPU timer averaged 3.3366 → 3.3399 ms. This case is a control.
The five changes do not target the main zombie animation program.

## Assembly and verification

RadeonSI generated 238 → 220 static instructions for the grass vertex
shader and 464 → 434 for the bird test. The idle weapon fragment variant
went from 76 to 11 instructions. RadeonSI specialized the zero light color.
The lit variants had 74 instructions and the generic fallback had 85.
The mist vertex program grew from 225 to 226 instructions, but the
renderer submits one third fewer vertices. Other GPUs may compile the same
GLSL differently.

The two builds matched byte for byte in 40 standard map captures, 18 wet
map captures, two open crowd captures, four synthetic ground captures and
14 isolated effect captures. The map geometry logs agreed. Separate checks
matched 295 rain, vehicle, weapon and flash color readbacks, 14 bird images,
ten vehicle images and four terrain images. Regression tests cover scissor
restoration and pitched skies, grass roots across field refreshes and the
bird animation loop. The seven affected renderer tests passed with Mesa
limited to OpenGL 3.3 and GLSL 330.

## Conditions and reproduction

Release builds ran on battery on a Radeon 660M with Mesa 24.2.8,
RadeonSI and LLVM 19.1.1. Both included the
[previous actor and lighting optimizations](shader-instructions-2026-12-20.md).
The control was built before these five changes. Use matching shader and
executable snapshots because the grass vertex inputs and particle topology
changed together. Alternate launch order between the two builds.

Run the [standard map and idle crowd commands](shader-instructions-2026-12-20.md#measurement-and-reproduction)
twice per build, plus the [synthetic grass test](../BENCHMARKS.md#ground-detail-cost).
For the wet comparison a local copy of `benchmark_render_wins.cpp` added
`renderer.setSky(true, true)` and `renderer.setRain(true)` after
`renderer.setSurfaceBuffer(surfaces)` and selected `trial-` in place of
`all`. Map runs used two rounds of 60 warmup and 96 measured frames per
view with deterministic 60 Hz animation. The crowd used six rounds of 32
warmup and 64 measured frames. These are rendering benchmarks with no
live gameplay simulation. Assembly captures ran separately from timings.
