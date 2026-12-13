# Which optimizations are worth trying in Gödöllő?

December 2026 · Code at `5db7ede` · Linux, C++17 and OpenGL 3.3

**Use the fraction of visible actors to choose how to order the draw list.**
This was the strongest of three isolated experiments. The 100,000-actor
overview took 10.6% less time per frame with a SIMD scan, down from
11.84 to 10.59 ms. The two ordinary street walks point elsewhere.
Cached wall materials were used in just 10 of 1,080 frames on
one route and zero of 720 on the other. Neither used cached ground. A
faster lookup into those textures would do little for these walks.

| Workload | First choice | Evidence | Engineering cost |
| --- | --- | --- | --- |
| Dense crowds filling the view | Restore actor order with a byte array indexed by ID | Scalar won four pairs and SIMD won three more | Small |
| Crowded streets | Profile simulation and the opaque actor pass separately | Simulation used 55% of CPU work, actor coverage was high | Small for measurement |
| Walls, pavement, long lateral walks | Allocate material pages by predicted savings and texture footprint | Existing cache helps close views, new policy untested | Moderate |
| Forests | Measure masked foliage overdraw before cutting more geometry | Fewer tree shadow casters saved little frame time | Small for measurement |
| Congested movement and long sessions | Reuse nearby candidate lists and publish changed physics poses | Relevant repeated work in the code, untested here | Moderate |
| Distant city | Try simplified static geometry only if capture spikes remain | Previous image-per-building and extra-buffer trials were costly | High |

These are separate workloads. The [standard benchmarks](BENCHMARKS.md)
explain their different simulation and rendering costs. The experiments
below used scratch builds and the existing assets. They leave the game's
defaults, saves and source files unchanged.

## 1. Dense crowds benefit from a different result format

[Ngom et al., DAMON 2021](https://db.cs.cmu.edu/papers/2021/ngom-damon2021.pdf)
compared lists of selected records against bitmaps. Which representation
wins depends on the operation and the fraction selected.
[Wang et al., BitEngine, PVLDB 2026](https://www.vldb.org/pvldb/vol19/p5011-athanassoulis.pdf)
show how selection masks can remain useful through later processing.
The transferable idea is to exploit bounded IDs and selection density.
The first test uses scalar C++ and a byte per ID. A follow-up scans the
same bytes with SSE2. Neither needs a database library or AVX-512.

[ZombieVisibility::orderVisible](../src/zombie_visibility.cpp) restores
ascending ID order after spatial traversal. The renderer then accesses actor
state in a predictable order. [Dropping the sort](benchmarks/zombie-visibility-no-sort-2026-10-29.txt)
previously hurt the consumer. The [current radix sort](benchmarks/zombie-visibility-radix-2026-10-29.txt)
needs three passes for 100,000 slots.

The trial retained comparison sorting through 256 hits. Above that, it tried
a byte array when at least one eighth of slots were present, keeping radix
sorting for sparser results. The transition was an experimental choice.

1. Clear one byte per allocated actor slot. At 100,000 slots this costs about 98 KiB.
2. For each unique visible ID, store three bits for camera, sunlight and flashlight.
3. Scan the array in ID order. Emit each nonzero ID with its original flags into
   the existing result vector. All three pass memberships remain independent.

| CPU visibility fixture | Returned IDs | Current query | Trial query |
| --- | ---: | ---: | ---: |
| Dense 100k | 100,000 | 1.149 ms | 0.444 ms |
| Spread 53k, stationary | 1,164 | 0.0469 ms | 0.0476 ms |
| Spread 53k, 1,000 moving | 1,165 | 0.1696 ms | 0.1693 ms |
| Separated 1k | 1 | 0.0208 ms | 0.0211 ms |

In a separate profiled run the dense ordering stage went from 0.910 to
0.190 ms. The existing visibility tests passed with both scans. The benchmark checked
the ordered result against a full search on each round's first and last
measured frames. All per-round checksums, which include every timed frame's
IDs and pass flags, matched. The sparse fixtures retained their original
algorithms.

| Open-field 100k | Current | Byte array | Difference |
| --- | ---: | ---: | ---: |
| Completed frame | 12.010 ms | 10.904 ms | −1.106 ms |
| CPU render | 11.534 ms | 10.447 ms | −1.087 ms |
| GPU elapsed | 6.985 ms | 6.324 ms | −0.661 ms |

Each measured frame submitted **100,000 instances, six million actor triangles and
ten draws**. All eight RGB captures matched byte for byte. The median time fell by 9.2%.
Paired reductions ranged from 2.6% to 12.1%. CPU and GPU intervals
overlap. The code only changed CPU ordering. The [integrated GPU measurements](BENCHMARKS.md#interpreting-gpu-time-under-cpu-load)
explain why the lower GPU interval cannot establish a shader improvement.

The overview uses the lowest mesh level and idle behavior. It excludes
active pursuit and network traffic. The multiplayer [interest limit](../multiplayer/protocol.hpp)
is 10,000 actors, and the renderer [sizes the index](../src/zombie_renderer.cpp)
by population. A 100,000-slot client with 10,000 hits falls below the
trial's one-eighth threshold. Expect the gain to depend on how many slots a
camera or light actually returns.

### When does scanning all the slots lose?

I shuffled a 100,000-actor lattice and repeated the query with 13 view
sizes. An ordinary loop past every slot became slower than radix sorting
at several densities, including 12.5%. The second variant used SSE2 to find
nonempty bytes in groups of 16. It skips empty groups, processes full groups
directly and enumerates the set bits in mixed groups in ascending order.
[Daniel Lemire's explanation of set-bit enumeration](https://lemire.me/blog/2018/03/08/iterating-over-set-bits-quickly-simd-edition/)
covers the underlying iteration technique.

| Hits in 100,000 slots | Radix | Byte loop | Byte array with SSE2 |
| ---: | ---: | ---: | ---: |
| 961 | **0.039 ms** | 0.092 ms | 0.044 ms |
| 2,500 | 0.079 ms | 0.134 ms | **0.076 ms** |
| 4,900 | 0.128 ms | 0.177 ms | **0.115 ms** |
| 10,000 | 0.211 ms | 0.266 ms | **0.179 ms** |
| 12,544 | 0.260 ms | 0.319 ms | **0.224 ms** |
| 24,964 | 0.450 ms | 0.503 ms | **0.356 ms** |
| 49,729 | 0.835 ms | 0.880 ms | **0.645 ms** |
| 74,529 | 1.225 ms | 0.959 ms | **0.884 ms** |
| 100,000 | 1.259 ms | 0.657 ms | **0.627 ms** |

The test forced each path above 256 hits. Every checksum matched. The
shuffled layout and light volumes differ from the standard fixture. Compare
within a row. At 10,000 hits, the SIMD saving was only 0.031 ms. This is
useful evidence against applying the dense scalar policy to all clients.

### Does the SIMD variant help a full frame?

I ran a second open-field series with three launches per build. Each build
ran first, second and last once. This time the SSE2 path used the thresholds
below. All nine RGB captures matched the first series. Instance, triangle
and draw counts stayed the same.

| Open-field 100k, second series | Current | Byte loop | Byte array with SSE2 |
| --- | ---: | ---: | ---: |
| Completed frame | 11.843 ms | 11.326 ms | **10.591 ms** |
| CPU render | 11.371 ms | 10.885 ms | 10.073 ms |
| GPU elapsed | 6.490 ms | 6.581 ms | 6.711 ms |

Against the current code, the scalar saving fell to 4.4% in this series.
SSE2 saved 10.6% overall and 10.1–13.1% within the three rotations.
The GPU interval increased slightly. The small gap between the two scans
in the CPU-only dense sweep gives little reason to attribute the entire
full-frame difference between them to SIMD. Its clearest advantage is the
ability to handle partially occupied arrays.

**Proposed policy for a production trial.** On x86-64, start with SSE2 at
4,096 or more hits covering at least 5% of slots. Keep the existing sort
below that. On platforms without a fast mask scan, try scalar scanning only
above 75% occupancy and keep radix available. Treat these as starting
values. Validate clustered IDs, multiple client views, changing density,
erase/reinsert and actor retirement. Use scratch space owned by the
visibility index. The lab used reusable thread-local storage to keep the
renderer binary layout unchanged.

## 2. Narrower shadow queries remove work with little return

[Dybisz and Witanowski, SIGGRAPH 2021](https://history.siggraph.org/wp-content/uploads/2022/06/2021-Talks-Dybisz_Shadows-Optimizations-in-Cyberpunk-2077.pdf)
describe fitting a convex caster volume more tightly to the camera.
[Bittner et al., I3D](https://dcgi.fel.cvut.cz/en/publications/2011/bittner-i3d-scc/)
use visible shadow receivers to limit caster work. The project already
[restricts the sun map](../src/sun_lighting.cpp) to a padded rectangle
around the projected camera cone inside the 120 m shadow range.

I kept the existing rectangular query and raster scissor. The experiment
added four diagonal bounds in light space using the same 32-slice bound
calculation, padded by six shadow texels. It rejected a tree only if its
entire padded bounding box lay outside one of those bounds. It kept the
full light-depth range for off-camera casters. The extra test ran after
the tree hierarchy query and affected sunlight only.

| 1080p workload | Selected tree casters | Completed ms/frame | Improvement |
| --- | ---: | ---: | ---: |
| Forest A (`osm:4:2:0`) | 867 → 732 | 6.913 → 6.870 | 0.62% |
| Forest B (`osm:-6:-5:0`) | 919 → 737 | 7.584 → 7.543 | 0.55% |
| Nine fixed views | 2,187 → 1,767 | 5.134 → 5.122 | 0.23% |
| Street turn | 653 → 527 | 4.034 → 4.030 | 0.11% |
| Forest A turn | 8,015 → 6,302 | 7.069 → 7.030 | 0.55% |

Counts sum over the listed poses. Times for the nine views average the
per-view medians. Forest A and B are included in those nine. All 33 sampled
color and depth comparisons matched. The industrial view had zero tree
casters in either mode and still varied by 0.021 ms. The average saving
across fixed views was only 0.012 ms. **Keep the existing rectangle.**
Revisit diagonal tests at hierarchy nodes only if profiling identifies
a larger cost in traversing or submitting shadow geometry.

## 3. Front-to-back draw order depends on the route

[Matt Pettineo's 2025 Early-Z measurements](https://therealmjp.github.io/posts/to-earlyz-or-not-to-earlyz/)
explain why closer opaque surfaces can save fragment work. A shader
containing `discard` can restrict early depth writes, although some hardware
can still reject hidden fragments. [AMD's RDNA performance guide](https://gpuopen.com/learn/rdna-performance-guide/)
also recommends avoiding discard in expensive shaders where possible.

The [previous surface study](benchmarks/unified-surfaces-2026-12-13.md#submission-and-coverage)
found that characters occupied 51% of sampled pixels on the street and 43%
by the parked cars before later passes. Coverage does not measure overdraw.
I tested whether ordering could save some of the cost with the
[existing opaque forward shader](../src/zombie_renderer.cpp). The trial sorted
opaque actors within each asset and mesh level by camera-space root depth,
then ordered those batches by their nearest actor. It kept the same batches,
source-ID processing order, shadows and fading passes.

| 1080p walk | Completed ms/frame | GPU ms/frame | Faster paired blocks |
| --- | ---: | ---: | ---: |
| Street | 6.136 → 6.294 | 5.382 → 5.436 | 6 of 16 |
| Parked cars | 5.620 → 5.500 | 4.946 → 4.799 | 6 of 10 |

All 52 paired samples matched in color and depth. Block-end positions
and aggregate opaque triangle counts matched too. The street launch
pairs disagreed, while both car pairs improved. Mean CPU simulation
time changed by +0.123 ms and −0.080 ms respectively despite unchanged
simulation code. **Keep the existing actor order.** These results give no
consistent reason to pay for sorting. Depth ties in other scenes still need
testing before changing submission order.

## 4. What to try in ordinary gameplay

These are proposals, in priority order for the specified scenes. The papers
informed the hypotheses. All performance figures above come from this
project. No published speedup is used to forecast a game speedup.

### Crowded streets and combat

The original draw order gives a useful breakdown of the two walks.

| Route | CPU work | Of which simulation | Of which rendering | GPU elapsed |
| --- | ---: | ---: | ---: | ---: |
| Street | 6.017 ms | 3.325 ms | 2.604 ms | 5.382 ms |
| Parked cars | 5.464 ms | 2.990 ms | 2.331 ms | 4.946 ms |

Simulation took about **55% of CPU work** on both walks. Break that
interval down with the [existing stage profiler](../src/frame_stage_profile.hpp)
before choosing between crowd movement, character queries and physics.
The [simulation query guide](SIMULATION_QUERIES.md) identifies which
callers already reuse work. CPU and GPU execution overlap, so a lower GPU
time alone may leave the completed frame unchanged.

In all eight walk launches, the specialized shader ran every frame. Wall
pages were active for 10 street frames per launch and zero car frames.
Those figures explain why another material cache optimization is unlikely
to help these particular routes. They leave the cost of the actor pass open.

1. Extend the [sun-shadow timer](../src/renderer_shadows.cpp) coverage
   with delayed GPU timestamps around opaque actors, town, vegetation
   and post-processing. The [frame profiler](../src/frame_profile.cpp)
   already has a ring of [timestamp queries](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_timer_query.txt).
   Skip samples when all slots are busy. Avoid nesting the [elapsed-time
   queries](../src/gpu_timer.cpp). Tag frames with cache refills, light
   state and the reason for using the general shader. Compare the median
   and 95th percentile per pass. Disable extra queries for throughput runs.
2. Repeat a route with clean actors, one stained actor, a mixed crowd and
   night lighting. [One stained actor](../src/zombie_renderer.cpp) can
   [disqualify the entire early list](../src/visibility_buffer.cpp).
   An incompatible mesh can do the same. Count how many otherwise eligible
   triangles switch shaders, and measure the extra time. The clean walks
   give no evidence that this happens frequently in play.
3. If the cost is material, split eligible and exceptional instances during
   preparation, keeping both in the same early depth phase. Preserve global
   [light and view restrictions](../src/renderer.cpp), fading and shadow
   behavior. Limit the experiment to forward rendering. Check depth ties,
   extra draws and the [stain and recovery test](../tests/test_actor_eyesight.cpp).
   Compare mixed frames against a wholly general-shader reference.

### Shops, pavement and sideways camera movement

The [existing test](benchmarks/world-space-shading-2026-12-13.md#adaptive-cache)
saved 5.3% over 12 fixed views. The shop walk used a cached wall every
frame with three fills. [WorldShadingCache](../src/world_shading.cpp) samples
25 screen locations, favors expensive and resident walls and fills at most
one of [six 768 × 768 pages](../src/world_shading.hpp) per frame.

Three papers suggest a more selective approach.

* [Schüßler et al., EGSR 2025](https://diglib.eg.org/items/959136a7-5496-4392-9514-c54532cf7239)
  choose intermediate results to cache in a procedural texture graph.
  Apply the cost comparison to material components. Leave fine normals,
  grain, moving light and shadows live.
* [Vining et al., FastAtlas, 2025](https://arxiv.org/abs/2502.17712)
  pack visible surface patches and control how many texture samples
  correspond to a screen pixel. This concerns **surface shading**. The
  [scenery atlas](DISTANT_SCENE_CACHE.md#texture-atlas) stores projected
  scenery images. Borrow the footprint estimate for walls. Full per-frame
  packing on the GPU would complicate the OpenGL 3.3 path.
* [Mueller et al., ACM TOG 2021](https://tugraz.elsevierpure.com/en/publications/temporally-adaptive-shading-reuse-for-real-time-rendering-and-vir/)
  use changes in shading to control reuse. Start with a short history of
  projected area and motion. Let a wall leaving the screen lose priority.
  Keep a small margin around the visible part of a wall during a pan.

For each page, estimate the following in microseconds using offline timings
per material and a moving estimate of pixels covered over its remaining life.

```text
expected saving = predicted shaded pixels × (direct cost/pixel − cached cost/pixel)
                  − fill cost − extra draw cost − remaining value of evicted page
```

First test admission alone with the current memory and one-fill limit.
Keep direct shading within 1.5 m of a wall. Only then try changing the
area covered by a page to cap stretching at grazing angles. Track wasted
fills, page lifetime, reuse and fill-frame p95 on shop, street and sudden
turns. Compare pre-HUD captures against direct shading during pans,
uncovering surfaces and page transitions. Report depth mismatches and
RGB errors. [ColorVideoVDP, SIGGRAPH 2024](https://www.cst.cam.ac.uk/research/rainbow/projects/colorvideovdp/)
could also measure visible flicker at a declared display size, viewing
distance and frame rate. A low average RGB error can hide a crawling edge.

### Forests and long views

* **Cut down transparent pixels.** [SpeedTree's GPU guide](https://docs.unity.com/en-us/speedtree-runtime-sdk/10/gpu-performance)
  discusses overlapping foliage. [Simplygon](https://www.simplygon.com/features/vegetationoptimization)
  describes trimming geometry to the opaque portions of a texture.
  This engine already [splits cards](../src/tree_card_split.cpp) and
  [orders trees by depth](../src/tree_depth_order.cpp). Compare a few
  conservative outlines around the visible parts of side cards with the
  current rectangles. Account for all mip levels, alpha cutoffs, wind and
  padding. Test color and shadow passes independently. Extra triangles are
  a loss if the pass is already limited by geometry.
* **Reduce the cost of rebuilding distant views.** [Roblox SLIM, 2025](https://about.roblox.com/newsroom/2025/12/introducing-roblox-slim-scalable-lightweight-interactive-models)
  and its [SIGGRAPH 2026 presentation](https://advances.realtimerendering.com/s2026/index.html)
  combine parts into successively simpler 3D models. The engine already
  [merges static roofs in 128 m cells](../src/building_batch.cpp).
  If p95 spikes coincide with rebuilding scenery, try simplified exterior
  meshes for those cells in the capture pass. Keep the original geometry
  near cell boundaries and preserve skyline, gaps and courtyards. Test
  driving toward the horizon, sudden turns and overhead views. This could
  help both scenery modes. [Per-building images](benchmarks/runtime-impostors-2026-12-12.md)
  already proved expensive even with perfect reuse.
* **Defer a persistent static shadow map.** [Unity HDRP's mixed shadow
  caching](https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.high-definition/Documentation~/Shadows-in-HDRP.md?plain=1)
  needs a copy before drawing dynamic casters and refreshes when the light
  changes. Here [snapping the sun projection](../src/sun_lighting.cpp) in
  two axes still allows the depth transform to move. Trees also respond
  to wind. Measure static-only cost, copy cost and actual uninterrupted
  reuse before adding a second depth map.
* **Keep distant actors a separate experiment.** [Sun and O’Sullivan,
  CVM 2026](https://iccvm.org/2026/files/papers/400.pdf) compare perception
  of meshes, impostors and neural representations at different distances.
  Their controlled character study cannot set a gameplay distance for this
  camera. If the far actor pass becomes GPU-bound, compare a small animated
  impostor set against [the existing mesh levels](BENCHMARKS.md#zombie-lod-image-quality)
  by projected height. Count disappearing silhouettes, animation errors
  and transition flicker in moving crowds. The 100k trial above already
  points to substantial CPU work even with ten draws.

## 5. Simulation and multiplayer opportunities

These ideas target slow simulation ticks or overloaded connections. The
open-field rendering benchmark cannot evaluate them.

### Reuse neighbor candidates during sliding

[GROMACS dual neighbor lists](https://arxiv.org/abs/2006.09167) separate
expensive candidate construction from frequent cheap filtering.
[LAMMPS](https://docs.lammps.org/latest/neigh_modify.html) rebuilds when
motion consumes a safety margin. An equivalent first test here is local
to **one actor's movement**. The [existing index](SIMULATION_QUERIES.md#precomputing-zombie-neighbor-candidates)
uses a 1 m grid and skips isolated work using 8 m sectors.

For a move that needs several slide attempts, collect candidates in a
padded swept region once. Reuse only while every subsequent segment and
body radius stay inside the proven region and other actors have not moved.
Keep the original cell visitation order, exact live positions, vertical
checks and the shared 64-test budget. A cached superset must not consume
that budget on extra IDs. On overflow, teleport, changed membership or
a new segment outside the region, query the grid again. Avoid a global
all-pairs list in a pileup. Compare against the [mixed and horde cases](benchmarks/zombie-walker-updates-2026-12-09.md),
including p95 update time, overflow counts and identical per-tick positions.

### Consume physics changes once per step

[Box3D's body events](https://box2d.org/documentation3d/md_simulation.html)
are transient. [PhysicsWorld](../src/physics_world.cpp) already consumes
them to advance owner revisions. If active-door scans show up in the
profile, record changed owner IDs as well. Deduplicate across fixed
substeps, retain the final pose and handle activation, manual edits,
removal and ID reuse explicitly. Start with [drawing door poses](../src/door_layer.cpp).
Keep [collision checks](../src/zombie_door_collision.cpp) for actors
entering a sleeping door's area. A stationary door can acquire a new
neighbor without producing a motion event.

### Bound the age of replicated motion when packets are full

[Epic's Iris prioritization](https://dev.epicgames.com/documentation/en-us/unreal-engine/iris-prioritization-in-unreal-engine)
accumulates priority until data is sent. [Replication here](../multiplayer/server/replication.cpp)
already ranks actors and uses 3, 12 and 60 tick periods with deadlines.
Once the packet is full, remaining IDs cannot use those deadlines.
Measure p95 and maximum time since the last motion sample per distance
band during sustained overload. If some actors are starved, reserve a
small share for the oldest eligible updates within the interest set.
Preserve setup acknowledgements, urgent nearby updates, byte limits and
server authority. Judge this by remote motion smoothness and server CPU
time. It has no direct effect on standalone rendering.

## 6. Measurement details and limits

* **Environment.** Release build at `5db7ede` with `-O3 -DNDEBUG`, Linux, Ryzen 5 7535HS, integrated Radeon 660M,
  Mesa 24.2.8. The driver exposed OpenGL 4.6. The prototypes fit the
  project's 3.3 rendering path. CPU and GPU share power and memory.
  Clocks were not locked. The small number of launches limits the
  precision of these estimates.
* **CPU visibility.** [Existing fixture](../tests/benchmark_zombie_visibility.cpp)
  on logical CPU 6. Each launch had four rounds of 30 warmup and 120
  measured queries per case. The first table uses the median of four
  launch medians per mode in A B B A B A A B order. The ordering timer
  used a separate profiled launch per mode. The shuffled density sweep
  used a 3 m lattice, seed 42, nested camera and light rectangles, three
  rotated launches per mode and three rounds of 20 warmup and 60 measured
  queries per case.
* **Open field.** [Crowd benchmark](../tests/benchmark_zombie_crowd.cpp)
  at 1280 × 720 with `--world-shading-cache`. Six rounds per launch with
  32 warmup and 64 measured frames each. Each launch contributes its
  median completed time across rounds and the median of the round means
  for CPU and GPU. First series in A B B A B A A B order. Second series
  in A B C, B C A, C A B order. A is current, B is scalar and C is SSE2.
* **Sun shadows.** [Map benchmark](../tests/benchmark_render_wins.cpp)
  with [nine cameras](../tests/outdoor_views.txt) at 1920 × 1080,
  1 km distant cache, building appearance and world shading enabled.
  Alternate modes over six rounds of 60 warmup and 72 measured frames
  per view. For each turn use four rounds of 60 warmup and 240 measured
  frames at 90°/s, checking images at 12 angles.
* **Street walks.** [Standard routes](benchmarks/unified-surfaces-2026-12-13.md#reproduce-the-retained-modes)
  at 1920 × 1080 with the default opaque shader and world shading enabled.
  Noon, fixed 60 Hz simulation, 100 actors within 150 m, audio off.
  Street used A B B A over 1,080 frames per launch, parked cars B A A B
  over 720. A is unchanged order and B is depth-sorted. Skip 120 initial
  frames, then 24 warmup frames per 120-frame block. Report the mean of
  the resulting 96-frame block timings. Color and depth checks used
  sampled frames. Matching samples do not establish equivalence everywhere.

**Next decision.** Test the gated SSE2 scan in a moving horde and in a
sparse multiplayer client. Require identical ordered IDs and pass flags,
and check the crossover on a second CPU. For ordinary gameplay, measure
the largest simulation stages alongside actor shading and track how
often exceptional materials force the slower path.
