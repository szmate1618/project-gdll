# Distant zombie geometry and draw calls

Keep the current 60-triangle mesh. Simpler bodies lost visible detail
without a reliable improvement in completed frame time. Combining
character types in the distance was more promising on Gray–Scott
Corridors. All experiments stayed in temporary viewers.

The [distance policy](../../src/zombie_lod.cpp) selects LOD3 from 80 m
at the normal field of view. The default viewer stops drawing at 200 m.
Zoom scales both distances. The [open crowd](../../tests/benchmark_zombie_crowd.cpp)
disables the cutoff and puts the camera more than a kilometre from the
centre of the field. Its six million triangles come from 100,000 actors
at 60 triangles each, submitted in ten draws.

## Can we simplify the mesh?

The [existing mesh](../../src/zombie_prism_lod.py) has ten open triangular
prisms. Each has six vertices and six triangles. The 36-triangle trial
joined the shoulder ring directly to the wrist end of each arm and the
hip ring to the ankle end of each leg. This retained the animated ends
but lost elbow and knee bends. A deliberately extreme 12-triangle
control retained just the head and torso.

The other trials preserved all the triangles. Two used smaller indices
for the same 60 vertices. A third used a 16-bit triangle strip per
prism with a restart between prisms. The original list has 180 indices.
The strips need just 89 including restart markers.

| Idle overview | Triangles per actor | GPU ms | Completed ms | Faster rounds |
|---|---:|---:|---:|---:|
| Current 32-bit indices | 60 | 3.172 | 4.456 | — |
| 16-bit indices | 60 | 3.182 | 4.538 | 5/12 |
| 8-bit indices | 60 | 3.247 | 4.573 | 3/12 |
| Triangle strips | 60 | 4.479 | 4.844 | 1/12 |
| Straight limbs | 36 | 3.385 | 4.603 | 4/12 |
| Head and torso only | 12 | 2.169 | 4.447 | 8/12 |

With all actors moving, the current mesh averaged 20.897 ms per frame,
straight limbs 20.890 ms and head and torso 20.872 ms. The GPU interval
fell from 5.285 to 2.746 ms in the head-and-torso trial. CPU simulation,
preparation and rendering together took about 20.8 ms. The CPU and GPU
overlap, so saving GPU time alone had little effect on throughput.

### Silhouette checks

Four views at four animation times with both idle and moving actors
gave 32 comparisons per variant. Both smaller index formats and the
strips matched the original RGBA and depth hashes on all 32. For each
view, the pixels whose depth changed when omitting the distant actors
defined the combined crowd silhouette. The table shows the intersection
over union with the current mesh, averaged over the four poses. It
measures aggregate coverage, so one actor can fill another's gaps.

| View | Straight limbs, idle | Straight limbs, moving | Head and torso, moving |
|---|---:|---:|---:|
| Standard overview | 88.3% | 76.2% | 46.0% |
| Field edge, 4 m high, 200 m cutoff | 95.7% | 90.3% | 54.2% |
| Elevated, 58 m high, 200 m cutoff | 88.9% | 76.7% | 47.4% |
| Distant, 18 m high, unlimited | 98.5% | 96.9% | 80.6% |

The three extra cameras used X = 0 and Z = 584, 520 and 830 m respectively,
looking toward the field. The first two saw about 1,100 and 3,570 LOD3
actors. An initial higher view at Z = 650 m had no actors inside the
200 m cutoff, so the comparison uses the closer elevated view throughout.
Captures sampled 0.5, 0.8, 1.1 and 1.4 seconds.

## Gray–Scott Corridors

On the [scenario walk](../../scenarios/gray-scott-corridors/scenario.toml),
84.6 of 114.6 visible zombies used LOD3 on average. They accounted for
5,073 of 32,137 camera triangles, but 16.73 of 34.08 zombie draws.
The early opaque and later fading passes can each submit up to ten
character types. Temporarily skipping all distant camera draws reduced
mean completed time from 4.508 to 4.350 ms. This diagnostic deliberately
removed visible actors and also avoided their uploads and draw calls.

### Combining the ten meshes

The ten [LOD3 assets](../../assets/zombies/README.md) share the same
topology and material. A prototype concatenated their half-precision
animation samples and stored the 60 vertex colors per model in a
second table. Each instance selected its own pose offset and color row.
The [renderer](../../src/zombie_renderer.cpp) could then submit one
early and one fading batch, keeping the same number of triangles.
The extra tables occupied 4,656,000 bytes. Only the test viewer used
these tables and a modified [vertex shader](../../shaders/basic.vert).

The prototype kept the original lists for more than 2,048 instances
per batch, live skeletons, stains or interpolated poses. Shadows and
wounded actors stayed on their existing paths. The grouping can change
draw order relative to other mesh levels. A production version would
need to protect transparent ordering and depth ties, validate compatible
assets and check the cost of the shader change on other paths.

On all 1,320 frames of a separate walk, scene color and depth hashes
before the HUD matched the [earlier control](vehicle-occlusion-2026-12-21.md).
Each timing run also checked 20 frames. Both modes in the batching
comparison used the same modified executable and shader, so it measured
the effect of grouping within that build. The two pairs improved by
2.2% and 1.3%. The median saving across 20 blocks was 0.051 ms.

The grouped draw requested enough instance buffer space for the visible
actors. The original code reserves capacity for the entire character
type on each upload. A separate control kept all draws and changed only
the requested capacity for distant camera lists. The bytes written for
the visible records stayed the same.

| Gray–Scott trial | Distant draws before → after | Completed ms before → after | GPU ms before → after | Faster blocks |
|---|---:|---:|---:|---:|
| Omit distant actors, diagnostic only | 16.73 → 0 | 4.508 → 4.350 | 3.190 → 3.046 | 13/20 |
| Group by pass | 16.73 → 2 | 4.407 → 4.328 | 3.116 → 3.036 | 13/20 |
| Change buffer capacity alone | 16.73 → 16.73 | 4.433 → 4.506 | 3.140 → 3.149 | 7/20 |

Compare within each row. Grouping saved 1.8% on this route, while
changing capacity alone was slower in both pairs. The most useful
follow-up would compare grouping against the stock viewer on a second
crowded route, including near and distant actors crossing each other
at the opacity boundary.

## Method

Temporary Release builds used revision `1c78683e`, Mesa 24.2.8 and the
Radeon 660M at 1280 × 720. The open-field trials rotated variants within
each round and reversed the idle sequence on a second launch. Means
cover 12 idle rounds and six moving rounds per variant, each with 32
warmup and 64 measured frames. All timing runs in the overview retained
100,000 actors, ten camera draws, the same published poses and an
independent shadow pass. Moving actors walked or ran and half turned
on the standard synthetic timeline.

The [gameplay walk](../BENCHMARKS.md#first-person-gameplay-walk) used
`--fixed-step --frames 1320 --day-length 0 --time-of-day 13` with
`--spawn -700 300 --benchmark-walk -142.5`, OpenAL null output, all
shadow casters, ambient occlusion and a 1 km distant cache. Each pair
ran ABBA ABBA AB and its complement in 120-frame blocks after 120
settling frames. The first 24 frames of each block warmed up the mode.
The second pair reversed launch order. One interrupted batching run was
excluded and the comparison restarted with two complete pairs. Completed
time includes a GPU drain at the end of each timed block.
