# Vulkan terrain shading and tree cards on the Radeon 660M

Fixed **2×2 fragment shading on terrain** saved about **0.21 ms** in a
native Vulkan replay of terrain and trees using the viewer's observed
material choices as a baseline. The advantage came from shading the ground
directly at reduced frequency while keeping full-resolution coverage and
avoiding a second pass to reconstruct the color. Tree cards stayed at full
rate. The other experiments gave little reason to change how trees render.

OpenGL remains the default. The first experiment measures part of a frame
on one integrated GPU. A [follow-up in the live viewer](#live-vulkan-scene-viewer)
includes the map, sun shadows and presentation. Both leave the cost of full
gameplay on Vulkan open.

## Terrain

Times are completed milliseconds per Vulkan replay at 1920 × 1080. Each
row averages per-camera medians. The two forest interiors and two town
views are subsets of the eleven outdoor views.

| Workload | Full | Half + resolve | Fixed 2×2 | Adaptive tiles | Viewer choices¹ |
| --- | ---: | ---: | ---: | ---: | ---: |
| Terrain alone | 0.890 | 0.489 | 0.259 | 0.718 | 0.467 |
| Terrain and trees | 1.583 | 1.190 | 0.960 | 1.434 | 1.167 |
| Forest interiors, both passes | 2.493 | 2.248 | 2.018 | 2.423 | 2.248 |
| Town, both passes | 0.848 | 0.711 | 0.474 | 0.741 | 0.711 |

¹ The live OpenGL benchmark selected half resolution in ten views and
full resolution in the aerial forest view, where terrain covered only
0.75% of the screen. The last column selects the matching **Vulkan** time
for each view after the run. It excludes the cost of making this decision.

Fixed 2×2 beat forced half resolution in 88 of 88 paired terrain blocks
and 44 of 44 combined blocks. Against the viewer choices it won 42 of 44
combined blocks, saving 17.7% on average. The two forest interiors saved
10.2% and the town views saved 33.3% on these passes. The absolute savings
were similar at roughly 0.23 ms. Trees account for more time in the forest.

The half path draws a 960 × 540 target and resolves it with filtering and a
base-color fallback at uncovered samples. The fixed path shades one
fragment per 2×2 group where the hardware permits it. The tile path
rebuilds a shading-rate image every frame. It samples four corners and the
center of each 8×8 tile, keeping full rate if any sample is off terrain or
within about six meters. That rule preserved more detail at a higher cost.

| Terrain difference from full rate | Half + resolve | Fixed 2×2 | Adaptive tiles |
| --- | ---: | ---: | ---: |
| Mean absolute error per visible RGB channel (0–255) | 0.746 | 0.496 | 0.117 |
| Mean pixels per view with any channel changing by more than 8 | 18,486 | 8,267 | 5,380 |

Coverage matched in every view. On `forest-east`, fixed 2×2 raised the
mean error from 0.586 to 0.592 and increased the count above 8 from 773
to 1,981. Fixed cameras cannot establish how stable the shading looks
while walking. A follow-up should check that view and nearby ground in
motion with full lighting and shadows before using this path in gameplay.

## Trees

Compare variants within a row. Each row ran in a separate process with
its own baseline. Values are completed milliseconds across the same
eleven cameras.

| Experiment | Baseline | Variant A | Variant B | Variant C |
| --- | --- | --- | --- | --- |
| Texture selection | Bound per batch 0.660 | Nonuniform index 0.844 | Same with indirect multi-draw 0.845 | Same with indirect mesh shaders 0.855 |
| Binding controls | Bound per batch 0.710 | Uniform index per draw 0.703 | Mesh, bound per batch 0.715 | Mesh, uniform index 0.708 |
| Billboard transforms with full-rate terrain | Vertex shader 1.606 | Compute before terrain 1.596 | Same queue, delayed barrier 1.604 | Separate compute queue 1.618 |

The captured views had only one to nine card batches each. Indexing the
texture array nonuniformly in the fragment shader cost 28% more here.
Indirect draws reduced CPU recording from 14.3 to 8.9 µs without recovering
the lost time. Selecting one texture index per draw or using mesh shaders
with ordinary bindings changed the mean by about 1% or less. These results
apply to this small batch count and card geometry.

The compute variants prepare billboard matrices once per instance. The
separate queue submits terrain independently and waits on a semaphore at
the tree vertex stage. This was 0.8% slower than computing the matrices in
the vertex shader. All three tree comparisons matched their respective
reference colors and depths exactly.

## Scope and controls

- Radeon 660M, Mesa 24.2.8, RADV Vulkan 1.3.289. The scratch capture used
  the Release map benchmark at `4ecc6ff9`, frame 10 of the full material
  variant. It saved the terrain indices, attributes, textures and mips,
  visible tree card batches, transforms, shading data and opaque depth.
  The first eleven [terrain cameras](../../tests/terrain_material_views.txt)
  have equal weight. The extra old-forest views and repeated street pose
  are controls. The 100 m old-forest pose had no terrain material draw.
- The replay gates terrain with a fixed full-resolution visibility mask
  from the OpenGL depth-equal pass. It uses the ground detail shader with
  an RGBA8 ground field and simplified daylight. Trees use alpha testing
  and their own cleared depth buffer. Other surfaces contribute no color.
  The replay omits visibility selection, cache updates, shadows, wind,
  fog, gameplay and presentation. It performs no timed capture or readback.
- Each block warms up for 24 frames. Four variants rotate through balanced
  orders. Terrain uses 8 rounds × 96 timed frames, queue tests 4 × 60,
  and other tests 4 × 72. Wall time includes recording, submissions,
  three rotating fenced frame slots and the final drain. A separate
  Khronos validation run reproduced all 264 measured quality records
  without validation errors.

The live OpenGL control measured GPU timestamps for the whole map across
the same eleven cameras. Full, forced half and adaptive terrain averaged
3.110, 2.575 and 2.524 ms respectively. The different timing boundaries
and rendering workloads prevent a direct API comparison. The separate
100,000-zombie open-area control completed in 4.980 ms per frame (median
of six blocks, ten draws, six million triangles). It exercises neither
terrain nor trees.

Run the OpenGL controls from the repository root with fresh output paths.

```bash
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json tests/terrain_material_views.txt shaders \
  build/terrain-reference 3 64 all --1080p --water --distant-cache \
  --building-appearance --world-shading-cache --compare-adaptive-terrain
./build/benchmark_zombie_crowd assets/zombies/models build/terrain-crowd-control
```

The native Vulkan capture and replay used a temporary research harness.
The CMake targets above reproduce the OpenGL controls. For a repeatable
Vulkan measurement, use the live viewer below.

## Live Vulkan scene viewer

The [optional Vulkan viewer](../VIEWER.md#experimental-vulkan-scene-viewer)
now runs the map directly. This follow-up compares two Vulkan terrain
settings at 1920 × 1080 on the same Radeon 660M. All other geometry uses
full-rate shading. Each camera ran twice per setting, reversing order in
the second pair. Numbers are wall milliseconds per frame, including CPU
visibility, recording, drawing, presentation and the final drain.

| Walking spawn X, Z | Full rate, two runs | 2×2, two runs | Mean saving |
| --- | ---: | ---: | ---: |
| Town −526.465, 296.095 | 5.754 / 5.697 | 5.076 / 5.076 | 0.650 ms (11.3%) |
| Forest 2354.35, −1250.22 | 7.976 / 8.021 | 7.311 / 7.271 | 0.708 ms (8.8%) |

These are stationary walking cameras looking north at −4° pitch, with
14,533 draw ranges and 11,020 visible trees and shrubs in town, and 230
ranges and 4,163 trees and shrubs in the forest. The sample is small.
Neither view includes actors, the HUD or gameplay simulation. The earlier
replay and OpenGL map controls have different timing boundaries and content.

Build the [experimental viewer](../VIEWER.md#experimental-vulkan-scene-viewer).
For each spawn, run both `full` and `adaptive` and confirm the startup
log reports 1×1 and 2×2 respectively. If the driver falls back to 1×1,
both runs exercise the same rate. The first 30 frames are warmup.

```bash
./build-vulkan/godollo_viewer output/godollo.glb --renderer vulkan --windowed \
  --resolution 1920x1080 --fixed-step --hidden --frames 150 --profile \
  --spawn -526.465 296.095 --terrain-material adaptive
```
