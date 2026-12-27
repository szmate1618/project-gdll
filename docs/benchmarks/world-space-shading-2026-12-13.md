# World-space shading cache trial

The [adaptive cache](#adaptive-cache) is active on the default Cached stop in
both applications. Under [F12 → Graphics → Cosmetic detail](../VIEWER.md#settings),
choose Full to compare direct shading with the same effects.
The original trial below used a different refresh policy and a separate build.

**Prototype result.** Reuse helped most near textured walls and large areas of
pavement. The shop walk saved 0.55 ms per frame on average. The quiet
street walk cost an extra 0.14 ms. These results motivated more selective
reuse and changes to preserve close-range detail.

The prototype reuses the color and fine surface detail of nearby walls
and ground across frames. The camera still draws the original triangles.
Turning in place costs no material refresh. Depth, perspective, silhouettes
and the interaction with moving geometry follow the current camera.

This was a separate development build on a Radeon 660M with Mesa 24.2.8.
The retained map benchmark has `--building-appearance` to make wall costs reproducible.

## What was cached

The viewer already shares a mipmapped wall noise texture, packed terrain
textures and a 64 m ground field for soil and road coverage. The experiment
goes one step further and stores the result of combining these ingredients
at a particular place. It runs after the ground field is ready.

* **Ground.** Draw nearby terrain, asphalt, dirt and gravel into separate
  layers from above. Map X/Z positions to texels on a square snapped to
  whole metres. Reuse the chunk index during capture.
* **Walls.** Select the nearest four detailed wall draws intersecting the
  local box. Each has one layer with four quadrants, selected by the sign
  and dominant horizontal component of its normal. Each quadrant projects
  height and the other horizontal coordinate. Clip the sampled region to
  the neighbourhood so a large building does not consume all the texels.
* **Contents.** Bake procedural wear, paint, base color and ground detail.
  Fold the small-scale ground normal contribution into color using a ratio
  of diffuse lighting with and without the perturbation. Store square-root
  encoded RGB and a coverage mask in RGBA8. Require full coverage for a
  cache hit. Filtered edges, missing pages and out-of-range pixels use
  ordinary shading. Live lighting still applies sunlight, shadow visibility,
  atmospheric haze and fog. Characters, vehicles and vegetation keep their
  usual draws. No extra fullscreen pass is needed.
* **Updates.** Eight 768 × 768 layers use 18 MiB. The square is 16 m across,
  giving 48 ground texels per metre. Recenter after a component of camera
  displacement exceeds 3 m or the normalized sun direction changes by about
  1.15°. Invalidate all layers and fill at most one per frame, ground first.
  This bounds updates by page count. The time per page still varies.

## Evidence at 1920 × 1080

The ordinary camera benchmark loads a raw map. In this build, removing
the wall finish function from its shader changed zero pixels in seven
daytime views. The standalone viewer calls `prepareBuildingAppearance`
after world preparation. With that same step enabled, a separate diagnostic
that skipped weathering saved between 1.33 and 2.67 ms on five close walls.
That diagnostic omits visible detail and serves only to estimate the
available work.

These are elapsed milliseconds per completed render frame. Both modes
kept the 1 km distant cache enabled. Positive savings mean faster frames.

| Cameras | Ordinary | Cached | Saving | Faster cameras |
| --- | ---: | ---: | ---: | ---: |
| Five town views, fixed | 4.320 | 4.106 | 5.0% | 4/5 |
| Five wall close-ups, fixed | 7.051 | 6.102 | 13.5% | 5/5 |
| Road looking down 70°, fixed | 3.640 | 2.802 | 23.0% | 1/1 |
| Five town views, moving | 4.349 | 4.211 | 3.2% | 3/5 |
| Five wall close-ups, moving | 6.084 | 5.750 | 5.5% | 5/5 |
| Road looking down 70°, moving | 3.609 | 2.811 | 22.1% | 1/1 |

The five town cameras are the shop, facade, industrial site, road and
street. The last of those was slower by 1.9% stationary and 3.2% moving.
A near wall or large area of ground can justify the extra lookup. If the
cache misses or foreground objects cover that geometry, the renderer still
pays for the selection and shader branches.

The fixed averages give each camera equal weight. Each camera used two
launches per mode with three 72-frame rounds each, taking the median
within each launch. Moving results use one launch per mode and two rounds
of 192 frames per camera. Each round had 60 warmup frames and a GPU fence
before timing. The captured timing includes the final GPU drain. For
movement, frame `t` from the start of timing offsets X/Z by
`(0.055, 0.015) * t` metres and yaw by `45 * sin(t / 24)` degrees.
This is a rendering path through the scene, without player collision.
Moving cameras triggered 132 cache updates in 6,072 frames including
warmup and captures. Fixed cameras triggered one update per view.

## Image quality and cost of updates

All 12 fixed and 12 moving depth captures matched the corresponding
ordinary rendering exactly. In the five fixed town captures the mean
absolute RGB channel error was 0.60 on an 8-bit scale. It was 1.59 for
close walls and 4.39 looking down at the ground. Fine grit and metal ribs
softened. The industrial wall had 11.5% of its pixels differ by more than
eight levels in at least one channel. Substantial screen coverage increases
both the potential gain and the visibility of lost detail.

An early 64 m version used 1,024² texels per layer and eight wall slots,
48 MiB total. It rebuilt all layers together. GPU time per full refill
reached 7.21 ms after the first view. A 2,048² test with four wall slots
used 128 MiB and reached 15.30 ms. The smaller 16 m version used a more
conservative coverage test and spread updates over frames. In a separate
diagnostic its 62 individual page updates averaged 0.30 ms and peaked
at 1.63 ms, including clears of empty layers. These GPU queries were
read outside the timed fixed-camera blocks. A repeat with queries removed
also contributed to the fixed-camera averages.

## Gameplay walks

Each comparison used two launches per mode with the order reversed on the
repeat. The viewer took 1,080 fixed steps at 60 Hz with the clock frozen
at noon. The reported times average eight 96-frame blocks per launch
after 120 settling frames and 24 warmup frames per block. Completed time
includes simulation and GPU completion. GPU work overlaps the CPU.

| Walk | Completed ms/frame, ordinary → cached | GPU ms/frame, ordinary → cached | Faster completed blocks |
| --- | ---: | ---: | ---: |
| Shop, no zombies | 6.335 → 5.785 | 6.041 → 5.520 | 16/16 |
| Street, no zombies | 5.202 → 5.338 | 4.904 → 5.034 | 2/16 |
| Street, 100 zombies | 6.299 → 6.099 | 5.437 → 5.314 | 11/16 |

Use the [street walk recipe](unified-surfaces-2026-12-13.md#reproduce-the-retained-modes).
The quiet walks use `--no-zombies` in place of the zombie count and radius.
The shop starts at `--spawn -777.2 758.2 --benchmark-walk -135`. The crowded
walk used `--opaque-crowd` in **both** variants. All camera positions and
all 16 sampled depth hashes matched in each pair.

The shop walk saved 8.7% in completed time. It had six updates and 12 wall
page fills in each launch. Both street walks had zero wall fills, with six
ground updates on the quiet walk and two on the crowded walk. The quiet
walk was 2.6% slower. The crowded walk was 3.2% faster, though simulation
time dropped too. With no cached wall draws on this route, that small
gain cannot be attributed to reusing wall finishes.

The standard 1280 × 720 open-area benchmark submitted 100,000 zombies
and six million camera triangles in both builds. The overhead camera
was too high for any ground or wall to enter the cache. Screenshots
were identical. Median completed time over six 64-frame rounds was
11.973 ms ordinary and 10.995 ms with the prototype. This is a control
with zero cache hits. Its variation illustrates why small timing
differences from separate launches deserve caution.

## Adaptive cache

The viewer accepts `--no-world-shading-cache` for the direct reference and
`--world-shading-cache` to force the cache on. Both render benchmarks keep
direct shading as their reference and accept `--world-shading-cache` to opt in.
The renderer allocates six 768 × 768 RGBA8 layers
(13.5 MiB) and fills at most one per frame. The distant scenery cache
still runs independently. The ordinary programs handle night, local lights,
restricted forest views, scoped views and indoor sun occlusion. The shared
surface buffer uses its own material shaders and excludes this option.

### Selection cost

The renderer groups static wall vertices into planes when the cache is enabled.
After normal visibility and detail selection, it checks detailed walls
within 16 m. A 5 × 5 grid of camera rays estimates their screen coverage
by intersecting wall rectangles. Each sample retains the nearest face.
The test uses no GPU readback. It ignores window openings and non-wall
occluders, so it can schedule a page that ends up contributing very little.
It cannot reject geometry.

Plaster needs three samples to qualify. Other finishes need five because
their expensive detail is more limited. An existing page gets a 25% bonus.
Keep one face per draw and up to four pages, replacing the least recently
used one when necessary. Each page covers up to 8 × 6 m near the camera,
increasing to 16 × 12 m for farther faces. A turn or a ground refresh
leaves the resident faces intact. Walking along a long wall can request
a new section. At less than 1.5 m from the wall plane the full material
stays live. Metal ribs and concrete joints always use the camera pixel size.

The other two layers cover 16 × 16 m of terrain and asphalt. Looking
down more than about 24° enables them, and raising the view to within
about 14° of level disables sampling. Movement beyond 3 m on any axis
requests a new area. Height in the alpha channel rejects empty texels and
most mismatches between road levels. Fine grain and normal perturbations
stay live so the sun can move without invalidating the pages. Wet asphalt
and underwater views bypass ground caching. Dirt, gravel and water shading
stay live. At page boundaries the amount of texture filtering can change.

### Gameplay measurements

On the Radeon 660M, the `--profile` timer for page selection averaged
**0.0067 ms/frame** near the shops and **0.0037 ms/frame** on the quiet
street. These are means of the reported interval averages. They include
the rectangle tests, ranking and refresh decisions. Scene culling, collecting
the visible source IDs, issuing draws and filling textures are outside this
timer. The completed frame times below include those costs.

| 1080p walk | Completed ms/frame, off → on | GPU ms/frame, off → on | Frames with wall pages | Page fills |
| --- | ---: | ---: | ---: | ---: |
| Shop | 6.336 → 6.031 | 6.052 → 5.735 | 1,080/1,080 | 3 |
| Quiet street | 5.211 → 5.135 | 4.916 → 4.848 | 278/1,080 | 3 |

Each route used one paired run with the same fixed-step setup as
the prototype walks above, with `--no-zombies --profile` in both modes.
The cache ran first in each pair. The shop improved in all eight measured
blocks. The street difference is small enough to warrant caution. All
16 sampled depth hashes matched per route. Neither route looked down far
enough to request ground layers. The open-area 100,000-zombie control
submitted six million triangles per frame and matched the reference
capture exactly. It used no pages, so its six-round median change from
12.183 to 11.659 ms is an indication of timing variability. These gameplay
and crowd runs preceded the final change to ground filtering. No ground
page was active in them.

### Fixed views with live ground detail

The final version keeps grain, fine surface normals, thin metal ribs and
concrete joints at camera resolution. On the downward view the first
adaptive build cached the fine ground texture too. Its mean absolute RGB
channel error was 4.39 levels out of 255. Keeping grain and normals live
reduced it to 0.40, at the cost of some speed. The industrial close-up
averaged 0.25 levels of error, with a maximum of seven.

| 1080p cameras | Ordinary ms/frame | Adaptive ms/frame | Time saved |
| --- | ---: | ---: | ---: |
| Five town views | 4.285 | 4.128 | 3.7% |
| Five wall close-ups | 7.053 | 6.642 | 5.8% |
| Road looking down 34° | 3.689 | 3.365 | 8.8% |
| Pavement looking down 70° | 3.709 | 3.129 | 15.7% |
| All 12 views | 5.426 | 5.140 | 5.3% |

The 34° view is also in the five town views. Average the per-camera
medians over three 72-frame rounds after 60 warmup frames per camera.
One launch per mode, adaptive first, on the same GPU with the 1 km
distant cache enabled. In a separate readback check all 12 full-resolution
depth buffers matched byte for byte. The check used eight warmup frames,
and its RGB images matched each mode's timed captures. The four views that
did not use a page had identical color across modes. In particular, the
old-house camera was about 40 cm from a two-sided wall, so it stayed live.

The benefit varies with the view, and material
filtering and page transitions still merit testing in longer moving scenes.
The 25 samples make a cheap estimate of how much a wall covers, but just
one layer per draw can limit reuse on facades with many small planes.

## Opaque zombie shader

In a separate test, the [opaque forward shader](visibility-buffer-2026-12-13.md)
reduced GPU time on two crowded 1080p walks. Means use three ordinary
launches and two shader launches per route on the same GPU. No world-space
cache was enabled in these comparisons. Pass `--no-world-shading-cache`
in both modes to reproduce them with the current viewer.

| Route | GPU ms, ordinary → opaque | Completed ms, ordinary → opaque | Identical color and depth samples |
| --- | ---: | ---: | ---: |
| Street | 5.669 → 5.254 | 6.327 → 6.026 | 16/16 |
| Parked cars | 5.251 → 4.760 | 5.795 → 5.454 | 10/10 |

The shader ran on every frame of both routes. It is now the default for
eligible daylight zombies in both applications. The renderer checks
materials once at setup and records stains when it builds the early draw
list. In this experiment a stain or unsupported material sent the whole
early group back to ordinary shading. The [mixed crowd follow-up](mixed-crowd-shading-2026-12-13.md)
limits that fallback. Fading and wounded actors retain their usual passes. Use
`--no-opaque-crowd` for the original viewer path.

In the integration check the default shader ran on all 1,080 frames of
the 100-zombie street walk. Compared with `--no-opaque-crowd`, mean GPU
time went from 5.696 to 5.163 ms and completed frame time from 6.412 to
5.854 ms. All 16 sampled scene color and depth hashes matched. The final
presented screenshots differed by at most one level per 8-bit channel.

## Reproducing the reference views

The following command measures the ordinary renderer with the viewer's
building finishes. Append the six extra camera lines to the standard input
and select the same 12 views as the study. The additional cameras use the
current published map coordinates.

```bash
cmake --build build --target benchmark_render_wins -j4
mkdir -p build/benchmarks
run=$(mktemp -d build/benchmarks/materials-XXXXXXXX)
sed '4,9s/trial-/study-/' tests/outdoor_views.txt > "$run/views.txt"
cat tests/world_shading_views.txt >> "$run/views.txt"
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json "$run/views.txt" shaders "$run/reference" \
  3 72 study- --throughput --distant-cache --building-appearance --1080p
```

Omit `--building-appearance` to reproduce the raw map setup. The switch
changes render attributes during setup after geometry queries. To compare
the adaptive version, change the output directory from `"$run/reference"`
to `"$run/adaptive"` and append `--world-shading-cache` to the last command.
