# Should distant scenery refresh in layers?

**Try a wider single capture first for turning.** On the Radeon 660M
it gave the best average time on the crowded street. Including a
building selection shortcut, it saved 8.5% at 960×540 and 2.5% at
1920×1080. Two layers saved 7.2% and 1.3% respectively, with a lower
GPU p95 at 960×540. A second layer reduced the cost of keeping
parallax errors small during fast sideways movement. A stationary
camera gained nothing from either change. These were local experiments on `a2fa794`.
The [follow-up](#water-and-building-checks) changed building selection and
ridge culling. Both apps still use one scenery image.

## What limits reuse

The [current cache](../DISTANT_SCENE_CACHE.md) already redraws at 5 Hz
when still. Its usual moving deadline is 15 Hz. Large turns can trigger
earlier captures. Only the four corners of a single textured rectangle
are reprojected. Depth orders geometry during capture, then the live
scene sees only the rectangle's color where its own depth is clear.

**Rotation** moves the edges of the captured field of view by the same
angle at every distance. At a fixed eye position the projected rectangle
already handles rotation inside its original view. The missing information
is just outside the image. Giving two rectangles identical coverage and
turn thresholds would make them expire together. A guard band captures
extra scenery around the edges so the camera can turn farther before
running out of image.

**Translation** changes parallax by depth. Near the image center, a
sideways displacement of `s` metres leaves about
`f × |s| × |1/Z − 1/P|` pixels of error, where `f` is focal length in
pixels, `Z` is forward depth and `P` is proxy depth. At 960×540 with
60° vertical FOV, `f ≈ 468`. Moving 1 m shifts an object 1 km ahead
about 1.4 pixels too far on the 250 m plane. This is where a second
plane can help. Radial cutoffs, off-axis rays, newly exposed surfaces
and moving foliage limit the accuracy of this estimate.

There is enough geometry to make the experiment worthwhile. In 184
recorded [street refreshes](scenery-occlusion-cost-2026-12-11.md) at
250 m, **83.9% of submitted town and map-chunk triangles** had bounds
wholly beyond 1 km. At 500 m the share was 86.9%. This recount used
the nearest point of each full bounding box to the capture eye. It
excludes vegetation and says little about fragment cost or how many
separate draws will survive batching.

## The regular grid and the water layer

The base map stores 401 × 401 height samples. Each of the 400 × 400
cells has two triangles in a known order. [TerrainHorizon](../../src/terrain_horizon.cpp)
checks that topology, spacing and opacity. It can then bound terrain
heights along the directions to a building group. If every sightline
to the group must cross a ridge first, the renderer can skip the
whole group before sorting and drawing it. During a cache refresh
the ridge must itself lie inside the cached scenery.

The [water loader](../../src/water_layer.cpp) removes 5,704 of the
320,000 original triangles and inserts 194,819 bank and bed triangles
on this map. The original grid alone no longer proves that a ray hits
the surface. In the baseline this disabled the ridge test for the
whole map, even on a dry street. The distant image cache still worked.

The baseline [camera pass](../../src/renderer.cpp) put **two shortcuts behind
the same grid check**. The first is the ridge test. The second skips
static building groups wholly outside the live horizontal radius
around the last capture eye on reuse frames. The second needs only
bounds and a valid capture. Groups crossing the boundary still go
through the full 3D test. For example, with a 250 m cutoff a fixed
building group captured 800 m away is already in the background.
The renderer can omit it from the live building list without knowing
the height of a single hill. The gameplay experiment below separates
that second shortcut from the ridge test, with water loaded throughout.

## Water and building checks

The follow-up separated distance selection on reuse from ridge testing on
refresh. Removing even one original triangle marks its cell as changed.
On this map, 3,285 of 160,000 cells changed, leaving **97.95% intact**.
The [renderer](../DISTANT_SCENE_CACHE.md#terrain-horizon) checks for an
uninterrupted strip of original terrain between a valley and a ridge.
That strip can start beyond a creek. The opaque water still writes depth
during rendering. A partially covered cell supplies no assumed water height.

These are total **capture draw calls** during two measured blocks on each
250 m walk. Each control used `--no-terrain-horizon` with water loaded.
The last column counts building batches rejected by ridges per refresh.

| Walk | Refreshes | Control calls | Updated calls | Reduction | Batches per refresh |
| --- | ---: | ---: | ---: | ---: | ---: |
| Forest | 45 | 44,556 | 33,604 | 24.6% | 899.8 |
| Clearing | 46 | 30,448 | 25,864 | 15.1% | 334.5 |
| Street | 46 | 22,505 | 21,603 | 4.0% | 47.7 |
| Lakeshore | 46 | 44,086 | 42,490 | 3.6% | 68.7 |
| Creek | 46 | 39,276 | 36,571 | 6.9% | 213.8 |

All 20 pre-overlay color and depth samples matched, as did refresh counts,
foreground town calls, camera motion and visible actor counts. With caching
disabled, the forest walk dropped from 187,486 to 61,900 town calls across
192 measured frames. Both additional color and depth samples matched.

The Release viewer ran each [fixed-step walk](../BENCHMARKS.md#first-person-gameplay-walk)
for 360 frames at noon with audio off. It settled for 120 frames, then
measured 96 of every 120 frames at 960×540 with shadows off and the highest
detail skipped. The [first three routes](outdoor-gameplay-2026-12-10.md#what-ran)
kept their original actor populations. The [shore and creek](water-terrain-2026-12-11.md)
used their published X/Z and yaw with 100 actors within 150 m. The draw
counts measure work saved. The walks were single pairs, so their timings
are unsuitable for estimating a typical frame rate gain.

### Frame times with water

The [cached horizon comparison](../BENCHMARKS.md#cached-terrain-horizon)
isolated both changes in one process. A scratch copy of
`benchmark_render_wins` called `applyWaterLayer` after loading the trees
and before constructing collision and forest data. It used the standard
forest and clearing cameras, the town camera at (−526.465, 0.127522, 296.095)
looking at yaw −90° and pitch 0°, and the published shore and creek
cameras. Each mode ran eight
balanced rounds per view, with 60 warmup and 96 measured frames per round.
The 250 m profile used fixed 15 Hz cache refresh at 60 simulated frames
per second. The table shows mean completed **renderer milliseconds per
frame** on the Radeon 660M. Each block includes the final GPU wait and
excludes gameplay, HUD and swap. Color and depth matched the control on
the fresh and reused frames checked in every view.

| View | Off | Ridge only | Distance only | Both | Both faster than off |
| --- | ---: | ---: | ---: | ---: | ---: |
| Forest | 2.2770 | 2.2585 | 2.2873 | 2.2627 | 5/8 |
| Clearing | 1.3448 | 1.3205 | 1.3523 | 1.3315 | 6/8 |
| Street | 1.1047 | 1.0851 | 1.0966 | 1.0961 | 5/8 |
| Lakeshore | 1.4495 | 1.4467 | 1.4389 | 1.4507 | 3/8 |
| Creek | 1.7086 | 1.6972 | 1.7225 | 1.6977 | 7/8 |

With the cache active, the combined change saved 0.6–1.0% at four fixed
views. The lakeshore was 0.08% slower. Only one in four frames refreshed
the image, and the number of submitted draws describes only part of the
cost of a refresh.

With the cache disabled, the same fixed forest view benefited on every
frame. The [outdoor comparison](../BENCHMARKS.md#outdoor-rendering-experiments)
ran six balanced rounds of 64 measured frames at 1280×720. With sun
receiver culling enabled, adding the ridge test reduced mean completed
render time from **5.068 to 4.501 ms** (11.2%). With receiver culling off
it fell from 5.768 to 5.279 ms (8.5%). Both comparisons improved in all
six rounds. The horizon rejected 2,723 building batches and reduced town
draws from 753 to 69. Scene color and depth matched. This result is for
one forest camera at a different resolution from the cached tests.

## Crowded street with gameplay and water

The standalone viewer ran with copies of the multiplayer graphics
profile at 250 m and the viewer profile at 1 km. **Range only** keeps
the current cache and allows early building selection on reuse when a
visible distant terrain chunk guarantees caching. The grid remained
unsupported on every launch. Wide and Split both include this shortcut.
The [capture sizes and refresh rules](#renderer-comparison) are below.

| Profile | Variant | Game ms | CPU render ms | GPU p95 ms | GPU p99 ms | Inner / outer refreshes |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 960×540, 250 m | Current | 3.684 | 1.267 | 4.219 | 6.416 | 553 / — |
| | Range only | 3.602 | 1.162 | 4.130 | 6.282 | 553 / — |
| | Wide | **3.369** | 0.935 | 3.996 | 6.226 | 192 / — |
| | Split | 3.418 | 1.017 | **3.783** | **5.599** | 334 / 192 |
| 1920×1080, 1 km | Current | 8.947 | 2.122 | 11.549 | 13.255 | 601 / — |
| | Range only | 8.943 | 1.998 | 11.494 | 13.020 | 601 / — |
| | Wide | **8.726** | 1.519 | 11.393 | 12.891 | 192 / — |
| | Split | 8.832 | 1.682 | 11.369 | 12.569 | 335 / 192 |

Game time is mean completed wall time including a GPU completion
boundary. CPU render time overlaps GPU work. GPU percentiles come
from asynchronous timestamps. They describe spikes in GPU work.
The 0.024 ms difference in GPU p95 at 1080p is small.

- Range only saved 2.2% at 250 m, winning 18 of 24 matched blocks. At
  1 km it saved 0.04%, winning 13 of 24. Both profiles retained the
  exact capture draw counts and all 48 sampled color and depth pairs.
- Compared with Range only, Wide saved a further 6.5% and 2.4%,
  winning all 24 blocks at each resolution. Split saved 5.11% and 1.25%.
  Wide beat Split in 18 of 24 blocks at 250 m and all 24 at 1 km.
- At 250 m only seven frames refreshed both layers together. Spreading
  work out may explain the lower GPU p95. The isolated town turn below
  aligned every outer refresh with an inner refresh and lost that benefit.

Each profile used four 3,000-frame [gameplay walks](../BENCHMARKS.md#first-person-gameplay-walk)
at noon from X −526.465, Z 296.095, heading −90°. The first 120 frames
settled the game. A rotating order assigned each variant once to each
of 24 matching blocks. Each block began with a fresh capture and 24
warm-up frames, leaving 96 measured frames or 2,304 per variant.
One interrupted launch was repeated in full. Earlier trials that fell
back to the default settings or skipped the experimental path are
excluded. The final harness checked both the resolution and activation
of the second layer.

The route included 100 outdoor zombies, 1,000 parked cars, 1,152 birds,
physics, weather and the 1920×1200 HUD. Audio, networking and display
swap were excluded. All matched blocks agreed on position, distance
and visible zombie count. The crowd limited timed travel to 7.28 m
and averaged 35.6 visible zombies. These results cover a congested
street with frequent turns.

Against Current, Wide and Split matched all 48 pre-overlay depth
samples per profile, 43 of 48 color samples at 250 m and all 48 at
1 km. The two experimental variants matched each other on those
samples. Final images with the HUD differed from Current by at most
one level per 8-bit channel. The pre-overlay samples were taken at
the start of each block and three frames later. The overview tests
below show why a street with limited distant visibility is insufficient
for image review.

## Renderer comparison

The map harness used the base GLB, trees and forests, without the
optional water companion. It used the application's adaptive refresh
policy. The original [map benchmark](../BENCHMARKS.md#experimental-distant-scenery-cache)
uses fixed 15 Hz refresh.
The following captures kept the scene's pixel density and used the
same geometry detail policy.

| Variant | First cached distance to split | Beyond split |
| --- | --- | --- |
| Current | One screen-sized capture across both bands | Same capture |
| Wide | One capture 1.25× as wide and 1.20× as tall across both bands | Same capture |
| Split | 1.10× width and height | 1.25× width and 1.20× height |
| Hybrid | Current coverage and cadence | 1.25× width and 1.20× height |

For each enlarged capture, invert the projected rectangle to map the
four current viewport corners into its texture. Refresh when any
corner leaves the usable area with a half-texel inset, the capture
reaches 200 ms, or `f × travel / P` exceeds one pixel. This last rule
is a **trial tolerance**. Actual image errors can exceed one pixel.
The trial changes coverage and scheduling together.

The split was at 1 km for the 250 m and 500 m caches and 2 km for
the 1 km cache. The outer boundary stayed fixed at the starting eye
for each short run or gameplay block. The inner live cutoff followed
the usual capture eye. Both layers classified complete building batches,
map chunks, tree bounds and forest volumes. Each had independent
capture depth and a separate visibility query on refresh. The outer
color was composited first, then the inner color, both behind live
geometry. Neither wrote depth to the main scene.

Mean completed milliseconds per render, including a GPU fence at the
end of each block. Lower is faster. Direct renders every frame without
the cache. These numbers exclude gameplay, UI and display swap.

| Camera and motion | Cache start | Direct | Current | Wide | Split | Hybrid |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Town, stationary | 250 m | 1.483 | **1.035** | 1.055 | 1.066 | 1.066 |
| Town, walk and turn 40°/s | 250 m | 1.446 | 1.115 | **1.020** | 1.079 | 1.082 |
| Town, turn 180°/s | 250 m | 1.317 | 1.259 | **1.198** | 1.433 | 1.286 |
| Town, sweep ±24° | 250 m | 1.450 | 1.147 | **1.040** | 1.073 | 1.086 |
| Town, sweep ±24° | 500 m | 1.464 | 1.168 | **1.052** | 1.099 | 1.124 |
| Overview, stationary | 250 m | 1.161 | **0.269** | 0.281 | 0.328 | 0.322 |
| Overview, walk and turn 40°/s | 250 m | 1.280 | 0.578 | **0.427** | 0.576 | 0.549 |
| Overview, turn 180°/s | 250 m | 1.163 | 0.783 | **0.708** | 1.153 | 0.800 |
| Overview, sideways 20 m/s | 250 m | 1.260 | **0.364** | 0.950 | 0.715 | 0.455 |
| Town, walk and turn 40°/s | 1 km | 6.590 | 6.556 | **6.249** | 6.375 | 6.454 |
| Overview, walk and turn 40°/s | 1 km | 3.802 | 3.194 | **2.967** | 3.194 | 3.222 |

On the town walk at 250 m, the wide image refreshed 14 times in 144
frames, down from 36. Split refreshed the inner image 29 times and
the outer 14 times. At 180°/s, the small inner margin ran out every
frame. Each additional capture brings another selection, scene draw
and target clear. Each layer also costs a composite every frame.

**Refresh spikes matter.** On the turning overview at 250 m the wide
image cut mean completed time by 26%, but GPU p95 rose from 1.285 to
1.501 ms. Split reached 0.976 ms GPU p95 there, with 1.518 ms p99
versus 1.316 ms for current. In town the corresponding GPU p95 values
were 1.573 ms current, 1.620 ms wide and 1.822 ms split. A better
average can come with more expensive individual refreshes.

With one RGBA8 and one four-byte depth surface per capture, nominal
storage at 960×540 is 3.96 MiB current, 5.93 MiB wide and 10.72 MiB
split. At 1920×1080 those figures are 15.82, 23.73 and 42.87 MiB.
This excludes driver padding. A shared scratch depth surface could
reduce peak allocation if captures remain sequential.

### Image quality

The clear overview exposes distant detail hidden on the street.
Each cell gives mean absolute error per RGB channel on a 0–255 scale
and the share of pixels differing by more than eight levels in any
channel against direct rendering at the same pose. The 18 samples
per motion include fresh and reused frames.

| Overview at 250 m | Current | Wide | Split | Hybrid |
| --- | ---: | ---: | ---: | ---: |
| Stationary | 0.58 / 1.36% | 0.61 / 1.44% | 0.68 / 1.58% | 0.65 / 1.52% |
| Walk and turn | 4.46 / 12.80% | 4.03 / 14.23% | 3.74 / 12.88% | 4.49 / 13.56% |
| Fast turn | 4.10 / 9.93% | 2.85 / 9.76% | 1.76 / 5.15% | 3.92 / 10.20% |
| Sideways | 6.04 / 15.90% | 1.97 / 6.00% | 2.02 / 6.37% | 4.33 / 12.43% |

On the walk, the current capture left visible sky along the exposed
right edge. The wide one covered it. The wide version also reused
filtered pixels longer and changed more pixels beyond the threshold.
At 1080p with a 1 km cache, overview walk error increased from 0.85
to 0.93 levels with the wide capture. Check motion and fine silhouettes
before choosing a default. Sampled pixel errors cannot measure flicker.

**Sideways motion is the strongest case for layers.** To enforce the
same travel tolerance, the wide image refreshed at 30 Hz. Split kept
30 Hz for the nearer band and about 8 Hz for the outer one. It cost
25% less than wide with similar error. The current cache stayed at
5 Hz and was still cheaper, with about three times the mean error.
This was a synthetic lateral camera move above town. Ground-level
driving still needs testing.

### What to try next

1. Try one wide capture during sustained turns. Keep the ordinary
   size at rest and avoid reallocating targets every time motion
   changes. Compare several travel tolerances during actual driving.
2. Consider two layers when the nearer band needs frequent parallax
   updates or refresh spikes remain a problem. Schedule the two
   captures apart when coverage allows. Compare against a single
   wide image with the same error tolerance.

## Can every mesh run at a different frame rate?

Yes, if the renderer chooses **which work to repeat** for each mesh.
On the next frame the renderer clears the camera target. Skipping a
draw makes the mesh disappear unless something else supplies its pixels.
An independent image per object would also have to handle objects that
overlap, move behind each other or reveal previously invisible surfaces.
The [current compositor](../../shaders/distant_cache.frag) has no
per-pixel depth information to resolve those cases.

The useful distinction is between refreshing a pose, shading a surface
and drawing it from the current viewpoint. The first two can sometimes
run slowly while the third keeps current visibility, movement and depth.
The following are candidates for separate experiments.

| Work | What can persist | What should stay current |
| --- | --- | --- |
| Distant opaque and masked scenery | One color capture per coherent group, with optional separation by depth | Camera projection, coverage checks, live boundary and nearer depth |
| Moving characters | Sampled animation, bone palettes and unchanged instance data | Root transforms, visibility, depth, interactions and the pose published to gameplay |
| Vehicles and props | Stable instance data until a pose or material revision changes | Camera visibility, wheel motion and depth. Keep glass in the live transparency pass |
| Expensive lighting | Static shadow contributions or slowly varying surface lighting, if profiling shows a bottleneck | Moving casters, moving lights, specular response and invalidation on lighting changes |
| Water, weather, foreground and HUD | Assets and genuinely unchanged data | Ripples, reflections, flashes, transparent effects, input feedback and composition |

This renderer already does some of it. [Zombie detail](../../src/zombie_lod.cpp)
targets 10 Hz from 35 m and 5 Hz from 80 m at normal FOV for eligible
animations. [The renderer](../../src/zombie_renderer.cpp) still draws
visible instances every frame and publishes their selected poses. Blends,
attacks and ragdolls have exceptions. [Dogs](../../src/dog_renderer.cpp)
also sample poses by detail. [Vehicles](../../src/vehicle_visibility.cpp)
skip unchanged pose revisions. Merely sampling a baked pose less often
does not eliminate the cost of drawing its triangles.

For a future scheduler, start with existing spatial groups and instanced
batches. Predict the **uncompensated** motion in pixels before the next
update. A point moving sideways at 3 m/s for 100 ms moves about 7 pixels
at 20 m and 1.4 pixels at 100 m at 960×540. Updating the root every
frame removes that component from the pose error. Account separately
for deformation and lighting. Promote immediately on visibility changes,
close interaction, zoom or invalidation. Spread optional updates across
frames by stable group ID and prioritize groups nearing their error or
age limit. Keep simulation and networking independent.

Per-mesh image caches would sacrifice an important advantage here. The
[open-field control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
rendered 100,000 actors and six million triangles in just ten draws.
Six rounds each with the normal and experimental renderers retained these
counts and produced byte-identical final captures. Both bypassed scenery
caching. Timing differences between those launches cannot be credited
to the cache.

### Related work

[Rendering with Coherent Layers](https://www.microsoft.com/en-us/research/publication/rendering-with-coherent-layers/)
describes choosing update rates and resolution for reusable layers.
[Layered Depth Images](https://www.microsoft.com/en-us/research/publication/layered-depth-images/)
stores multiple surfaces along a ray to help reconstruct newly visible
areas. Two flat color captures leave that problem largely open.
[Decoupled Sampling](https://dspace.mit.edu/entities/publication/de08db56-fddb-4daf-8157-4bce307e8d69)
separates visibility and shading. [Epic's animation budget allocator](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-budget-allocator-in-unreal-engine)
illustrates scaling animation work by significance. These are design
references. All timings here come from this project.

## Test setup and limits

The local Release harness used the Radeon 660M with Mesa 24.2.8 and
a fixed 60 Hz simulation or presentation clock. The 250 m and 500 m
cases rendered at 960×540 with shadows off and the highest detail
skipped. The 1 km case used 1920×1080 with all shadow groups, ambient
occlusion and the highest detail available. Compare variants within
each profile. The profiles change several settings at once.

The isolated comparison used the [distant benchmark's cameras](../../tests/benchmark_distant_scene.cpp),
noon, sky, clear-weather fog in town and no haze or ground fog on
the overview. Each of five rounds rotated the order of the five
variants. Each variant ran 24 warm-up and 144 measured frames.
Walk speed was 1.5 m/s along the initial heading. The sweep used
the [gameplay walk's](../../src/gameplay_walk.hpp) yaw and pitch
at a fixed position. GPU timestamps were read after block completion.
Screenshots and error comparisons ran outside timing.

One additional round covered each of the two forest interiors,
old forest with and without the 100 m cutoff, clearing and aerial
views. The restricted old forest bypassed caching for every measured
frame. These cases check coverage. They do not establish repeatable
speedups. In total the map test recorded 43,920 timed frames and
1,224 image comparisons. The open-field control ran separately.

The prototype used a frozen outer split for short paths and left
foreground scenery occlusion off. A shipping version would need a
coordinated handoff when the split moves, so an object cannot vanish
between captures or appear twice. Conservative bounding boxes can
overlap in depth, especially for terrain, roads and large buildings.
Compositing inner over outer can therefore be wrong even on fresh
frames. A depth-aware alternative would also have to handle gaps and
newly exposed pixels. [Earlier tiled results](distant-rectangle-2026-11-02.txt)
show why the added passes need their own measurements.

The experiment sources and raw results are local to
`build/benchmarks/layer-study-OGuUJlZT/`. The `main/` directory holds
the map comparison and `walk-study/` holds the water-enabled gameplay
and crowd runs. They use scratch translation units linked against the
same Release libraries. The local `experiment-source.zip` contains the
trial code and reproduction instructions. These modes are absent from
the regular game binaries.
