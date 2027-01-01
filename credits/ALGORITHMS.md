# Algorithm credits

These credits trace ideas to people and publications without claiming who
first invented each technique. See [software credits](software/README.txt)
for third-party code and licenses.

- Sources cited during development cover [zombie visibility](#adaptive-simd-byte-array-scan-for-zombie-visibility),
  [opaque draws](#opaque-building-and-scene-draw-ordering),
  [crowd collisions](#reusing-crowd-collision-lookups),
  [distant scenery](#dynamic-impostors-for-distant-scenery),
  [vehicle texture filtering](#vehicle-texture-filtering),
  [directional grass](#directional-grass),
  [wound content rotations](#wound-content-rotations),
  [weapon sway](#weapon-sway),
  [procedural windows](#procedural-windows) and
  [offline asset compression](#offline-asset-compression).
- [Optimization experiments](#optimization-experiments) include trials
  that stayed on experimental branches.
- [Published methods identified later](#published-methods-identified-later)
  match the implementation but have no recorded source in the original work.

## Weapon sway

Radko Voda's [Weapon Sway & Fatigue](https://dev.arma3.com/post/oprep-weapon-sway-fatigue)
for Bohemia Interactive inspired the way breathing, posture, fatigue and
injury affect held aim. Our [aiming model](../src/weapon_aim.cpp) shares a
weapon's resting error between visible movement and random dispersion. The
motion curves and calibration are local work. No game code or assets were reused.

## Wound content rotations

Glenn Fiedler describes the smallest-three quaternion method in
[Snapshot Compression](https://gafferongames.com/post/snapshot_compression/).
Our [wound codec](../multiplayer/wound_codec.cpp) independently implements
the method for loose torso pieces and brains. Two bits select the component
to recover from unit length, leaving ten bits for each transmitted component.
Ropes use shared endpoints instead.

## Procedural windows

Daniel Vogel's [Malé environment demonstration](https://x.com/EpicVogel/status/2135074158677557334)
inspired the use of small instance records for repeated building details.
Our [encoder](../src/window_quads.cpp) extracts the dimensions and corner
choices from the existing window triangles. The [vertex shader](../shaders/window.vert)
reconstructs those triangles while preserving the original blend order.
The record layout and implementation are local. No code or assets were copied.

## Adaptive SIMD byte-array scan for zombie visibility

Spatial traversal returns actors in cell order. The renderer reads actor
data more efficiently in ascending ID order. When enough actors are visible,
we can recover that order by scanning a byte array indexed by actor ID.

### Sources of inspiration

- Amadou Ngom, Prashanth Menon, Matthew Butrovich, Lin Ma, Wan Shen Lim,
  Todd C. Mowry and Andrew Pavlo,
  [Filter Representation in Vectorized Query Execution](https://db.cs.cmu.edu/papers/2021/ngom-damon2021.pdf)
  (DAMON 2021). Their comparison of selection vectors and bitmaps suggested
  choosing between a list of IDs and a mask based on the fraction selected
  and the work that follows.
- Junchang Wang, Fei Gao, Fu Xiao and Manos Athanassoulis,
  [BitEngine: Rethinking Query Processing with Bitmap Indexes](https://www.vldb.org/pvldb/vol19/p5011-athanassoulis.pdf)
  (PVLDB 2026). Their use of bitmaps across query operations illustrated
  how to carry selection information through multiple processing steps.
- Daniel Lemire,
  [Iterating over set bits quickly (SIMD edition)](https://lemire.me/blog/2018/03/08/iterating-over-set-bits-quickly-simd-edition/)
  (2018). His explanation of finding the lowest set bit by counting
  trailing zeros informed how we visit occupied slots in a partially
  filled group.

### How the renderer applies these ideas

[ZombieVisibility::orderVisible and orderByPassMask](../src/zombie_visibility.cpp)
implement the scan locally. The three flags, SSE2 grouping and thresholds
come from our renderer requirements and [measurements](../docs/benchmarks/adaptive-zombie-ordering-2026-12-13.md).

1. Clear one byte per allocated actor slot. For each unique result, store
   camera visibility in bit 0, sun shadow membership in bit 1 and flashlight
   shadow membership in bit 2. Zero means absent. A shadow-only actor keeps
   its place even when the camera bit is clear.
2. Compare 16 bytes at a time with zero using SSE2. Form a 16-bit mask with
   one set bit per occupied slot. Skip empty groups and emit full groups in
   order. For mixed groups, emit the lowest set bit's ID and clear that bit
   with `mask &= mask - 1` until the mask is empty.
3. Check any remaining bytes individually. The resulting list has ascending
   IDs and preserves all three flags for every actor.

The scan runs on SSE2 builds when the union of the three passes contains
at least 4,096 actors and covers at least 5% of allocated slots. Comparison
sorting handles up to 256 results. Radix sorting handles the remaining
cases. The [research notes](../docs/OPTIMIZATION_RESEARCH.md#1-dense-crowds-benefit-from-a-different-result-format)
trace the experiments behind this choice.

## Opaque building and scene draw ordering

[OpaqueSceneOrder::sort](../src/opaque_scene_order.cpp) adapts the density
choice and set-bit iteration above. Each opaque draw list needs only one
membership bit per source ID. Scanning the bitset restores source order
for coplanar surfaces, separately for near and distant draws.

Up to 256 draws use comparison sorting. For larger lists we try a bitset
if it fits in four machine words per result on average. Sparser lists use
radix sorting. A repeated ID also triggers radix sorting so both draws
survive.

The [ordering benchmarks](../docs/benchmarks/tree-town-order-2026-12-14.md)
also cover a separate [tree optimization](../src/tree_depth_order.cpp).
It extends the project's stable depth ordering from commit `7ccd1bd` by
using SSE2 to assign four trees at a time to 8 m depth bands.

## Reusing crowd collision lookups

The [proposal to reuse neighbors during a slide](../docs/OPTIMIZATION_RESEARCH.md#reuse-neighbor-candidates-during-sliding)
drew on two molecular dynamics techniques.

- Szilárd Páll, Artem Zhmurov, Paul Bauer, Mark Abraham, Magnus Lundborg,
  Alan Gray, Berk Hess and Erik Lindahl describe how GROMACS builds a broad
  list of pairs and prunes it more frequently in
  [Heterogeneous Parallelization and Acceleration of Molecular Dynamics Simulations in GROMACS](https://arxiv.org/abs/2006.09167)
  (2020).
- The LAMMPS developers explain how to
  [use displacement to decide when to rebuild a neighbor list](https://docs.lammps.org/latest/neigh_modify.html).
  Our proposal similarly limited reuse to movement inside a known search area.

The [slide-only trial](../docs/benchmarks/crowd-cell-reuse-2026-12-13.md#choosing-the-scope)
found few repeated slides in town. The [crowd solver](../src/zombie_crowd.cpp)
instead remembers which 1 m cells in an 8 m sector are empty and keeps
pointers to the occupied cells. Membership changes update the table. Each
sweep still checks current positions in the original order, so nearby movers
can share lookups without sharing old collision results.

## Dynamic impostors for distant scenery

The [atlas study](../docs/benchmarks/runtime-impostors-2026-12-12.md#what-counts-as-a-refresh)
cites Stefan Jeschke, Michael Wimmer and Werner Purgathofer's
[Image-based Representations for Accelerated Rendering of Complex Scenes](https://www.cg.tuwien.ac.at/research/publications/2005/jeschke-05-ISTAR/)
(2005) for grouping geometry and reusing rendered views. Jeschke and Wimmer's
[An Error Metric for Layered Environment Map Impostors](https://www.cg.tuwien.ac.at/research/publications/2002/TR-186-2-02-04/)
(2002) provides background on how parallax limits reuse.

Our [optional atlas](../src/scenery_atlas.cpp) caches one screen-aligned
image per distant group. The [composite shader](../shaders/scenery_atlas.frag)
uses a single inverse depth per occupied texel to correct the sample position.
The [refresh policy](../docs/DISTANT_SCENE_CACHE.md#texture-atlas) estimates
displacement at both ends of the group's depth range. Its six-pixel trigger
is a local heuristic. A newly exposed surface can still be missing.

## Directional grass

Kristin J. Dana, Bram van Ginneken, Shree K. Nayar and Jan J. Koenderink
describe how a texture varies with viewing and lighting directions in
[Reflectance and Texture of Real-World Surfaces](https://cave.cs.columbia.edu/old/publications/pdfs/Dana_TOG99.pdf)
(1999). M. A. Shah, Jaakko Konttinen and Sumanta Pattanaik combine this
idea with depth for [Real-time Rendering of Realistic-looking Grass](https://doi.org/10.1145/1101389.1101403)
(2005).

Our [offline baker](../tools/bake_grass_views.cpp) and
[terrain shader](../shaders/basic.frag) adapt the project's static grass
prototype. The prototype explored the view-dependent part of this idea.
We generate the patch procedurally and pair adjacent horizontal views
in one filtered lookup. Our overhead projection blends the same blade
tips with the average of all side views to keep the grass stable underfoot.
Lighting comes from the game and depth from the
terrain. The papers provide background. No code or measured textures were
taken from them.

## Vehicle texture filtering

Carlo Tomasi and Roberto Manduchi's
[Bilateral Filtering for Gray and Color Images](https://users.cs.duke.edu/~tomasi/papers/tomasi/tomasiIccv98.pdf)
(ICCV 1998) describes weighting neighbors by both color similarity and spatial
distance to smooth images while retaining edges. Our independent
[vehicle texture filter](../src/vehicle_texture.py) uses a 7×7 neighborhood
and one weight across the three sRGB channels. The color curves and limits
on sharpening were tuned locally for the small vehicle textures.

## Offline asset compression

The [vegetation baker](../tools/prepare_vegetation.cpp) uses Fabian Giesen's
DXT compressor, ported to C by Sean Barrett in
[stb_dxt](https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_dxt.h).
[stb_image_resize2](https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/deprecated/stb_image_resize2.h)
by Jeff Roberts, Jorge L. Rodriguez and contributors filters each mip. We
filter sRGB colors in linear space and average the alpha mask independently
to preserve gaps between leaves.

The baker and [reader](../src/vegetation_ktx.cpp) use Khronos
[KTX-Software](https://github.com/KhronosGroup/KTX-Software/tree/v4.4.2)
to store and retrieve complete BC1 mip chains for opaque crop and scrub
canopies and BC3 mip chains for cutouts and forest textures. Yann Collet's
[Zstandard](https://github.com/facebook/zstd) losslessly compresses each mip
level, the [published GLB](../src/map_compression.py) and the
[packed animation buffers](../tools/prepare_zombie_animations.cpp). One frame
per primitive lets the [client](../src/zombie_animation_cache.cpp) inflate a
single buffer for upload without holding the other poses in RAM.
The [map reader](../src/compressed_map.cpp) preserves the original GLB
fingerprint across storage formats.

## Multiplayer snapshot compression

The [snapshot codec](../multiplayer/snapshot_compression.cpp) links Yann
Collet's [Zstandard](https://github.com/facebook/zstd) library under its
[BSD license](software/zstd.txt). We use its raw dictionary support with the
bytes of a previously acknowledged update. Our selection policy follows the
[zombie replication schedule](../multiplayer/server/replication.cpp) so the
same groups of actors tend to appear together.

## Optimization experiments

### Rendering studies

- **Looking ahead during turns.** Jed Lengyel and John Snyder's
  [Rendering with Coherent Layers](https://www.microsoft.com/en-us/research/publication/rendering-with-coherent-layers/)
  (1997, section 3.2) describes extending an image in the direction
  suggested by screen motion. This is a precedent for the local
  [scenery cache](../src/distant_scene_cache.cpp). We extrapolate camera
  yaw and pitch for one distant layer and shorten the prediction until
  the current view fits. Our coverage test follows the
  [earlier wide-image study](../docs/benchmarks/scenery-layers-2026-12-12.md#renderer-comparison).
  No external code was used.
- **Draw data and ownership.** Sebastian Aaltonen’s
  [No Graphics API](https://www.sebastianaaltonen.com/blog/no-graphics-api/)
  inspired the [renderer proposal](../tasks/renderer-throughput.md).
  It adapts the idea of small shader inputs referencing persistent data
  to existing buffer indices. Turn prediction was developed separately.
  No code was taken from the article.
- **Temporal ambient occlusion.** Oliver Mattausch, Daniel Scherzer and
  Michael Wimmer, [High-Quality Screen-Space Ambient Occlusion using Temporal Coherence](https://www.cg.tuwien.ac.at/research/publications/2010/mattausch-2010-tao/)
  (2010), inspired our [experiment](../docs/benchmarks/temporal-ao-2026-12-14.md)
  with reprojecting previous estimates to reduce sampling per frame.
  Our prototype split the existing spiral across frames, checked depth
  and capped the contribution from history. We kept four current-frame
  samples in the [shader](../shaders/ambient_occlusion.frag) for their
  lower cost in most matched blocks and stable shading at rest.
- **Independent scenery layers.** Jed Lengyel and John Snyder's
  [Rendering with Coherent Layers](https://www.microsoft.com/en-us/research/publication/rendering-with-coherent-layers/)
  (1997) was a design reference for the [two-band trial](../docs/benchmarks/scenery-layers-2026-12-12.md#related-work).
  We tested separate capture deadlines for two distance ranges. The default
  [scenery cache](../src/distant_scene_cache.cpp) retained one image.
- **Tighter sun-shadow queries.** Bartłomiej Dybisz and Michał Witanowski's
  [Shadows Optimizations in Cyberpunk 2077](https://history.siggraph.org/wp-content/uploads/2022/06/2021-Talks-Dybisz_Shadows-Optimizations-in-Cyberpunk-2077.pdf)
  (2021) describes using the camera view to bound potential shadow casters.
  Jiří Bittner, Oliver Mattausch, Ari Silvennoinen and Michael Wimmer's
  [Shadow Caster Culling for Efficient Shadow Mapping](https://dcgi.fel.cvut.cz/en/publications/2011/bittner-i3d-scc/)
  (2011) uses visible receivers to restrict that work. Our
  [tree experiment](../docs/OPTIMIZATION_RESEARCH.md#2-narrower-shadow-queries-remove-work-with-little-return)
  added four diagonal bounds and found little benefit from extra CPU tests.
  For the [3072² study](../docs/benchmarks/sun-shadow-3072-2026-12-27.md) we
  adapted the receiver mask idea. We [bound the view cone analytically](../src/sun_lighting.cpp),
  query its rectangle and initialize the depth buffer with a conservative
  polygon in [OpenGL](../src/renderer_shadows.cpp) and [Vulkan](../src/vulkan/renderer.cpp).
  This avoids a camera depth prepass and hierarchical occlusion queries.
  We wrote the implementation independently.
- **Early depth rejection.** Matt Pettineo's
  [To Early-Z, or Not To Early-Z](https://therealmjp.github.io/posts/to-earlyz-or-not-to-earlyz/)
  (2025) and AMD's [RDNA Performance Guide](https://gpuopen.com/learn/rdna-performance-guide/)
  explain the cost of fragment discard. They informed the
  [front-to-back crowd trial](../docs/OPTIMIZATION_RESEARCH.md#3-front-to-back-draw-order-depends-on-the-route).
  We kept the original order. The later [batching study](../docs/benchmarks/mixed-crowd-shading-2026-12-13.md)
  shows how [the renderer](../src/zombie_renderer.cpp) groups consecutive
  actors by shader eligibility while preserving depth ties.

### Prototypes on experimental branches

These files are available at the indicated Git revisions. For example,
`git show ddb7c7b:shaders/grass.glsl` opens the original grass shader.

- **Grass slices.** Ralf Habel, Michael Wimmer and Stefan Jeschke,
  [Instant Animated Grass](https://www.cg.tuwien.ac.at/research/publications/2007/Habel_2007_IAG/)
  (2007). The shader at `ddb7c7b:shaders/grass.glsl` composites implicit
  slices front to back and bends them with generated wind textures. The
  current [grass renderer](#directional-grass) blends precomputed views.
- **Procedural grass heights.** Mark Jarzynski and Marc Olano evaluated
  Melissa E. O'Neill's [PCG](https://www.pcg-random.org/paper.html) in
  [Hash Functions for GPU Rendering](https://jcgt.org/published/0009/03/02/paper.pdf)
  (2020). The shader at `d580527:shaders/grass_height_hash.glsl` used PCG
  RXS-M-XS to generate occupancy and height. The matching texture lookup
  was faster in `d580527:docs/benchmarks/grass-heightmap-hash-2026-10-27.txt`.
- **Cloth solver substeps.** Miles Macklin, Matthias Müller and Nuttapong
  Chentanez describe [XPBD](https://matthias-research.github.io/pages/publications/XPBD.pdf)
  (2016). Our comparison in `6012665:docs/benchmarks/cloth-solvers-2026-11-04.txt`
  cites [Small Steps in Physics Simulation](https://matthias-research.github.io/pages/publications/smallsteps.pdf)
  (2019) by Miles Macklin, Kier Storey, Michelle Lu, Pierre Terdiman,
  Nuttapong Chentanez, Stefan Jeschke and Matthias Müller. The prototype
  at `6012665:src/xpbd_cloth.cpp` used eight substeps with two constraint
  iterations each. The [current canopy](../src/canopy.cpp) uses articulated
  rigid bodies.

## Published methods identified later

The following methods match the code. The available history does not tell
us which publication the original contributor consulted or whether they
reused source code.

### Visibility and shading

- **Remembering the last rejecting plane.** Ulf Assarsson and Tomas Möller
  describe this test in section 3.2 of
  [Optimized View Frustum Culling Algorithms for Bounding Boxes](https://cgvr.cs.uni-bremen.de/teaching/cg_literatur/vfc_bbox.pdf)
  (2000 revision). Our [frustum test](../src/visibility.cpp) tries that
  plane first against current bounds. The [AVX2 implementation](../src/visibility_simd.cpp)
  shares one starting plane across eight boxes.
- **Reusing frustum decisions across camera motion.** Related work identified
  after the tree prototype includes plane masking and translation/rotation
  coherence in sections 3.4–3.5 of [Assarsson and Möller](https://cgvr.cs.uni-bremen.de/teaching/cg_literatur/vfc_bbox.pdf),
  and safe distances for terrain vertices in Xiaohong Bao, Renato Pajarola
  and Michael Shafae's [SMART](https://www.ifi.uzh.ch/dam/jcr%3Affffffff-82b7-d340-0000-000050033b2d/SMART.pdf#page=4).
  Our independent [implementation](../src/frustum_cache.cpp) accumulates
  changes in normalized planes relative to a local origin. Each box gets
  its own limit, including a case where only one plane needs retesting.
  [Moving crowds](../src/zombie_visibility.cpp) renew those limits when
  actors outgrow a padded block. No code was taken from the papers.
- **Triangle-ID visibility buffer.** Christopher A. Burns and Warren A. Hunt,
  [The Visibility Buffer](https://jcgt.org/published/0002/02/04/paper.pdf)
  (2013). Our [opt-in experiment](../src/visibility_buffer.cpp) saves animated
  vertices with transform feedback and shades the [winning triangle](../shaders/visibility.frag)
  at each covered pixel in a later pass.
- **Clipping buried foundations.** Ivan E. Sutherland and Gary W. Hodgman,
  [Reentrant Polygon Clipping](https://doi.org/10.1145/360767.360802) (1974).
  Our independent [foundation check](../src/foundation_cover.cpp) clips
  the projected underside against each terrain triangle one edge at a time.
  It carries height through the intersections to check the minimum clearance
  across the overlap.
- **Octahedral normals.** Quirin Meyer, Jochen Süßmuth, Gerd Süßner, Marc
  Stamminger and Günther Greiner, [On Floating-Point Normal Vectors](https://diglib.eg.org/server/api/core/bitstreams/bf6b8e46-ad4a-4c12-83c4-cde7728b82b2/content)
  (2010). The separate [compact surface experiment](../docs/benchmarks/unified-surfaces-2026-12-13.md)
  [packs a normal](../shaders/basic.frag) into two 10-bit coordinates.
  The [animation packer](../src/zombie_animation_buffer.cpp) adapts the same
  local projection to two FP16 coordinates. The [vertex shader](../shaders/basic.vert)
  unfolds and normalizes both endpoints before interpolating animated poses.
- **Interleaved gradient noise.** Jorge Jimenez presented this sampling
  technique in [Next Generation Post Processing](https://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare/)
  (2014). The [ambient occlusion shader](../shaders/ambient_occlusion.frag)
  uses a variant with a multiplier of `52.982` to rotate a four-sample spiral
  by a stable angle per pixel.

### Hashing and simulation

- **Stable scheduling and placement.** The shifts and both multipliers in
  [zombie perception scheduling](../src/zombie_perception.cpp),
  [ground effect placement](../src/ground_effect_grid.hpp) and the former
  grass placement (`5f934d9e:shaders/grass_tuft.vert`) match Christopher Wellons's
  [`lowbias32` integer mixer](https://github.com/skeeto/hash-prospector#two-round-functions).
  Mixing actor IDs spreads checks across ticks. Mixing cell coordinates
  gives repeatable positions when a cell comes back into view.
- **Shader noise.** David Hoskins's [Hash without Sine](https://www.shadertoy.com/view/4djSRW)
  (2014), also discussed in [Jarzynski and Olano's survey](https://jcgt.org/published/0009/03/02/paper.pdf),
  uses fractional arithmetic and component mixing. Variants appear in the
  [rain and stain shader](../shaders/basic.frag) and [roof runoff](../shaders/roof_runoff.vert).
  The stain calculation evaluates four scalar hashes together.
- **Bounded flock steering.** Craig Reynolds's [Boids](https://www.red3d.com/cwr/boids/)
  combines separation, alignment and cohesion. Our [fixed-point simulation](../src/boid/simulation.cpp)
  steers toward the flock center and uses [local sampling](../src/boid/flock_neighbors.cpp)
  for separation and alignment. The sampler rotates its starting point each
  tick and inspects at most eight entries per cell.
