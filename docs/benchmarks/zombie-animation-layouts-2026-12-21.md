# Baked animation storage on the OpenGL client

The selected layout reduced the ten zombie models' animation buffers from
486.69 to 193.40 MiB. All ten characters, three reduced meshes per character,
attack clips, severed meshes and wound closures were present. The main gain
comes from sharing positions at hard edges while preserving separate normals.
All game simulation, shot queries, instance transforms and live bone palettes
retain their original precision.

## What goes into the buffer

The [packer](../../src/zombie_animation_buffer.cpp) finds vertices at the same
position in the first pose. Before reusing a position index it compares the
three FP32 coordinates for every frame in every clip against that candidate.
An idle contact that separates later gets its own track. This leaves mesh
indices, UVs and the vertex IDs used by wound masks intact.

The [uploader](../../src/zombie_renderer.cpp) puts the 16-bit position index
in the upper half of the second joint index. The [shader](../../shaders/basic.vert)
masks off those bits during live skinning. Each frame has one RGBA16F texel per
shared position, then one per two vertex normals. Each normal takes two FP16
octahedral coordinates. The shader decodes the endpoints before interpolating
and skips normal fetches in shadow passes.

Unshared meshes such as the farthest level, severed variants and primitives
unsuitable for indexing use two positions with their respective normal X
components, then a texel containing both normal YZ pairs. Pairs can span frame
boundaries. This uses 12 bytes per sample plus any final padding. It preserves
all six half components. A primitive with unsafe half conversions uses the
same arrangement at full float precision.

## Visual and memory trials

Measurements used a Linux Release build of local master at `50563f7a` and
variants on the same Radeon 660M with Mesa 24.2.8. The animation sizes sum
OpenGL buffer sizes at upload, covering 350 buffers and 31,895,606 samples
including the closure geometry. The figures exclude textures, skin weights,
static vertex and index buffers, and driver overhead.

An independent CPU readback of the packed data checked all 31,895,606 samples
against the original half conversion. All position components were bit-identical.
Of 350 buffers, 140 used shared positions. Compared with the old FP16 normals,
the largest angular difference at any frame endpoint was 0.0774° and the
root-mean-square difference was 0.0174°. This compares endpoint directions
before lighting. The image comparisons below also exercise interpolation.

| Animation layout | MiB | Daylight error | Flashlight error |
|---|---:|---:|---:|
| Original two RGBA16F texels | 486.69 | 0 | 0 |
| Paired FP16 samples | 365.02 | 0 | 0 |
| Shared positions and full FP16 XYZ normals | 307.76 | 0 | 0 |
| FP16 XYZ and two 8-bit octahedral coordinates | 243.34 | 0.09192 | 0.09666 |
| **Selected shared positions with paired fallback** | **193.40** | **0.00292** | **0.00383** |
| Shared positions and geometric triangle normals | 187.57 | 3.60309 | 3.65031 |
| Shared positions and averaged triangle normals | 187.57 | 0.58787 | 0.46828 |
| Shared positions and octahedral vertex normals on every mesh | 186.11 | 0.00292 | 0.00383 |
| Averaged octahedral triangle normals and paired distant meshes | 136.45 | 0.57824 | 0.46890 |
| Averaged octahedral triangle normals throughout | 126.00 | 0.58857 | 0.46890 |
| Shared positions with fragment derivatives | 64.41 | 3.60651 | 3.65436 |

Error is the mean absolute difference per foreground RGB channel on a 0–255
scale. The hardware renderer produced 960 daylight views at 1280 × 720, with
ten models, four distances (4, 16, 45 and 100 m), idle/walk/run, four fractional
phases and two yaws. The flashlight sequence followed one running character
for 60 consecutive frames at 60 Hz from 2.1 m with flashlight shadows. Every
foreground mask matched the original. The selected layout changed no daylight
channel by more than one level. Two of 3,307,021 flashlight foreground pixels
changed by more than five levels, with a maximum channel change of 12.

The face trials baked one normal per triangle per frame. Averaging the three
authored directions better preserved the lighting around joints than taking
the cross product of the animated edges. The all-face trials rotated indices
within each triangle to select a unique provoking vertex. The partial trial
expanded corners on detailed meshes and kept pairs on distant meshes. Both
added work. The lowest-detail models have 60 triangles and 60 vertices each,
so switching from vertex to face normals there saves no normal records.
The derivative trial dropped stored normals and reconstructed face directions
per shaded pixel. These trials and the 8-byte integer texture trial stayed
outside the shipped rendering paths.

## Timing

The [open crowd benchmark](../../tests/benchmark_zombie_crowd.cpp) drew
100,000 actors at 1280 × 720. The mixed case uses `--wounded 1000` to force
1,000 full meshes and 99,000 distant meshes. Its wound masks are empty of
damage. Each process ran six rounds of 32 warmup and 64 timed frames. GPU
times use the median of the six round means. Completed times use the median
per-frame throughput of the six rounds. The final comparison ran selected,
original, original, selected, averaging the two process results per build.

| Scene | Original GPU ms | Selected GPU ms | Original completed ms | Selected completed ms |
|---|---:|---:|---:|---:|
| Distant crowd | 3.187 | 3.193 | 4.720 | 4.782 |
| Mixed detail | 6.862 | 7.095 | 6.975 | 7.204 |

The selected layout trades approximately 3.3% more completed time in the
mixed stress test for lower graphics memory. The 126 MiB face trial averaged
3.800 ms of GPU time in the distant view across two runs. Keeping paired
distant geometry brought that down to 2.983 ms in a single trial, but the
mixed view took 7.494 ms. These are renderer workloads. Neither predicts
frame rate on the Intel i3-N305.

## Client measurements

The client joined a private server in a separate process. The 12-second
daylight bot runs used the Gödöllő map, 1,000 parked cars, a 1280 × 720
scene, ten zombie models and 10,000 reserved interior slots. The larger
population is the world count. The client receives a local subset.
Gameplay values are medians after the first three seconds of play. Peak RSS
uses the process lifetime high-water mark. Linux DRM allocation counters
and process RSS can overlap on integrated graphics.

| World zombies | Build | Gameplay RSS (MiB) | Peak RSS (MiB) | Graphics allocations (MiB) |
|---:|---|---:|---:|---:|
| 100 | Original | 1,875.77 | 2,663.97 | 1,482.00 |
| 100 | Selected | 1,898.68 | 2,626.43 | 1,189.12 |
| 100,000 | Original | 2,209.96 | 2,954.89 | 1,789.95 |
| 100,000 | Selected | 2,130.23 | 2,881.57 | 1,495.99 |

Each row represents one run. Graphics allocations fell by 292.88 and
293.96 MiB, consistent with the reduction in animation buffer sizes. Peak
RSS fell in both cases. Gameplay RSS rose by 22.91 MiB in the smaller world
and fell by 79.73 MiB in the larger one. These short runs establish no
consistent reduction in gameplay RSS. Adding the graphics and RSS changes
would risk counting the same memory twice.

## Verification

The Release client and viewer built successfully. Ten focused tests passed,
including the animation packer, zombie renderer and shadow renderer. Additional
checks exercised all ten zombie assets, dog rendering, ragdolls, 192 full-float
reference views and 15 map views. The open crowd benchmark produced identical
ground-view images and shot poses across the CPU, compute and GPU-only paths.
