# Reducing overdraw in close zombie crowds

Drawing nearby zombies into depth first reduced completed frame time
by 4.1–4.2% at 720p and 5.6–6.7% at 1080p on two crowded walks.
The light street and Gray–Scott walks showed no clear speedup.

The [daylight forward renderer](../../src/renderer.cpp) draws opaque
zombies before town geometry. That saves work on the ground behind the
crowd. Actors can still cover each other because their meshes are grouped
by model and detail level. On the crowded street at 1280 × 720, the GPU
ran the crowd fragment shader about 658,000 times for 472,000 covered
pixels. Sorting all the actors could split draw batches and change which
surface wins at equal depth.

The [crowd renderer](../../src/zombie_renderer.cpp) now draws depth for
the closest part of a dense crowd. It reuses the fully prepared camera
poses, skinning palettes, meshes and opaque program with color writes off.
A polygon offset of eight units away from the camera lets the ordinary
strict depth test pick the original winner on ties. The color pass
retains its complete list and order. The extra draws leave the sun,
flashlight, late actors, surface buffer and triangle-ID passes alone.

## Choosing the depth subset

A temporary viewer replayed just the opaque crowd at 33 poses per walk,
one every 37 frames from frame 120. Each pose tested six alternatives
in rotating order, each with four warmup and 24 timed repetitions, a
framebuffer clear per repetition and GPU drains at block boundaries.
This included the extra instance uploads and draws. The animation pose
was held fixed throughout each comparison. Fragment queries and image
readbacks ran separately. An initial diagnostic reused the full instance
count after filtering a list. I discarded that run and checked the range
lengths before repeating it.

The first trial measured mean milliseconds per isolated crowd draw on
the Radeon 660M at 720p. The last three columns use horizontal distance
to the actor root.

| Route | Color only | All early actors in depth | Closest actor only | Within 1.65 m | Within 2.5 m |
|---|---:|---:|---:|---:|---:|
| Street | 0.867 | 0.826 | 0.871 | 0.781 | 0.800 |
| Forest | 1.023 | 0.957 | 1.016 | 0.883 | 0.913 |
| Gray–Scott Corridors | 0.355 | 0.377 | 0.338 | 0.332 | 0.326 |

The nearest root alone often belonged to an actor barely onscreen.
A second trial restricted the depth pass to roots ahead of the camera,
with a 35 cm allowance at each side of an approximate 90° horizontal
field. Of the 1.85 m and 2.25 m radii tested with this allowance,
1.85 m took less time on all three routes. Narrower versions without
the allowance shaded more fragments. The table compares the selected
shape with its own control in this second trial.

| Route | Mean depth actors | Extra triangles | Color invocations before → after | Crowd ms before → after |
|---|---:|---:|---:|---:|
| Street | 6.45 | 12,004 | 658,491 → 485,769 | 0.852 → 0.737 |
| Forest | 8.00 | 14,592 | 793,457 → 545,413 | 1.019 → 0.831 |
| Gray–Scott Corridors | 1.48 | 2,788 | 188,962 → 143,338 | 0.342 → 0.319 |

The final selection uses the actual horizontal projection and ignores
roots more than 3 m above or below the camera. It requires three selected
actors and an estimated crowd area of at least half the screen. The
existing area estimate projects one square metre per actor and counts
overlaps. It only decides whether to look for extra depth work. In the
second trial the 27 Gray–Scott poses below these thresholds averaged
0.222 → 0.225 ms. The six remaining poses averaged 0.882 → 0.744 ms.
This motivated the thresholds. They were calibrated on these walks.

The first trial also ran on the 1080p street and forest walks. Across
the five distance trials and three directional trials, all 1,320
alternative draws matched the corresponding crowd color and depth
from the unmodified pass. These comparisons used the camera buffer
immediately after the actors, before drawing any scenery.

Scopes and batches with masks or body stains skip the extra pass. This
keeps the vertex program the same for each selected mesh in both draws.
The [renderer test](../../tests/test_actor_eyesight.cpp) checks the selected
instance count, a tie across two materials, a transparent mask, movement
across the boundary and a stain. It compares color and depth with the
ordinary renderer in conventional 24-bit and 32-bit depth and reversed
32-bit depth.

## Work removed in the integrated renderer

A separate instrumented build ran the final code at 720p. Every tenth
frame from 120 through 1320, when the opaque pass ran, it drew the same
crowd with and without the depth subset. The table averages all sampled
frames, including those where the final rule skipped the extra pass.
Coverage counts pixels with non-clear depth immediately after the crowd.
The fragment counts come from `GL_FRAGMENT_SHADER_INVOCATIONS_ARB`.

| Walk | Active samples | Extra draws | Extra triangles | Covered pixels | Color invocations before → after | Change |
|---|---:|---:|---:|---:|---:|---:|
| Street | 109/121 | 4.99 | 11,912 | 468,528 | 661,370 → 481,989 | −27.1% |
| Forest | 121/121 | 5.98 | 14,603 | 526,885 | 796,909 → 545,214 | −31.6% |
| Gray–Scott | 25/121 | 1.06 | 2,324 | 137,935 | 194,980 → 151,546 | −22.3% |
| Light street | 3/103 | 0.09 | 171 | 80,948 | 100,557 → 99,233 | −1.3% |

On this driver the depth-only draws registered zero fragment shader
invocations. They still cost geometry processing and depth tests. On
the street, shader invocations per covered pixel fell from 1.41 to
1.03. In the forest they fell from 1.51 to 1.03. Both reductions remove
about 93% of the work above one invocation per covered pixel in this
pass. All 466 pairs matched in RGBA and depth. The timing runs below
excluded these queries and replays.

## Full viewer

The Release control was `206498f0` on a Radeon 660M with Mesa 24.2.8.
Both viewers ran hidden and windowed with the same graphics settings,
isolated saves, ambient occlusion, all shadow casters and a 1 km distant
cache. Each [walk](../../src/gameplay_walk.hpp) ran
`--fixed-step --frames 1320 --day-length 0` at 1/60 s per simulation step.
The first 120 frames settled the world. Ten blocks each used 24 warmup
and 96 measured frames. Times include simulation and a GPU drain at
the end of each block. GPU percentiles use asynchronous frame timestamps.
The crowded street and forest used two launches per build at each
resolution, with the build order reversed for the second pair. The two
other routes used one launch per build. All used nearest vegetation
filtering and the same map, tree and forest data.

The street started at X −526.465, Z 296.095, yaw −90°. The forest
started at X 2354.35, Z −1250.22, yaw 180°. Both used noon, no audio
and 100 zombies in a 150 m radius. The light street used eight zombies
instead. [Gray–Scott Corridors](../../scenarios/gray-scott-corridors/scenario.toml)
started at X −700, Z 300, yaw −142.5° at 13:00, with OpenAL's null
output. Measurements on one integrated GPU can vary with CPU load.

| Route | Completed ms before → after | Change | GPU p95 ms before → after | Faster blocks |
|---|---:|---:|---:|---:|
| Street, 720p | 3.151 → 3.021 | −4.1% | 3.907 → 3.779 | 18/20 |
| Forest, 720p | 3.880 → 3.716 | −4.2% | 4.830 → 4.705 | 20/20 |
| Street, 1080p | 6.347 → 5.991 | −5.6% | 7.472 → 7.149 | 20/20 |
| Forest, 1080p | 7.370 → 6.878 | −6.7% | 8.765 → 8.218 | 20/20 |
| Gray–Scott, 720p | 4.529 → 4.537 | +0.2% | 4.349 → 4.252 | 5/10 |
| Light street, 720p | 3.048 → 3.068 | +0.7% | 3.781 → 3.798 | 4/10 |

The crowded street and forest averaged 33 and 49 visible zombies.
Collisions limited travel in the timed blocks to 4.59 m and 3.16 m,
respectively. The light street averaged four visible zombies over
34.28 m. Gray–Scott averaged 115 over 30.95 m. Most were distant for
much of the walk, so the count alone says little about overdraw.

All 200 pre-HUD color and depth sample pairs matched. The builds
agreed on camera positions, travel, visibility, terrain and cache
counters and the number of triangles submitted for opaque crowd color.
The four final forest screenshots matched exactly. The other six
screenshots including the HUD differed by at most one 8-bit channel step.

## Controls

The [fixed outdoor cameras](../../tests/outdoor_views.txt) have no
crowd. All 20 screenshots matched the saved control images, and the
geometry and draw counters matched in all 80 rounds. This check used
the 720p map benchmark with building appearance and both the distant
and world shading caches enabled.

The [100,000-zombie overview](../../tests/benchmark_zombie_crowd.cpp)
bypasses the early crowd pass. Every measured frame submitted ten
actor draws and six million triangles. Four launches per build each
ran six rounds of 32 warmup and 64 measured frames at 1280 × 720.
The median of the 24 round means went from 4.743 to 4.564 ms.
Launch medians ranged from 4.371 to 4.904 ms across both builds, and
the four screenshot pairs matched. The timing difference here cannot
be credited to the depth pass.
