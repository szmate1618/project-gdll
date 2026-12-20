# GPU tree selection and building occlusion on Radeon 660M

**GPU tree selection helped in dense woods. Keep the existing renderer for
town views.** Across the two forest interiors the tree trial reduced completed
frame time by 10.9% with the distant cache enabled and 5.6% with it disabled.
It won all 16 paired rounds across the two cache settings. It also helped in
the old forest with both distance policies. The clearing and aerial results
were much smaller.

In the five town views GPU tree selection increased frame time by 4.6% with
the cache enabled and 4.4% with it disabled. GPU building culling also
increased frame time, by 7.4% and 9.2% respectively. The ordinary renderer
remains the default. Neither experiment requires a change to the map.

## Fixed views

Milliseconds per completed frame, lower is better. Each camera contributes
the median of four block means. Group results weight each camera equally.
Percentages are changes in elapsed time from the standard renderer with the
same cache setting.

| Camera | Distant cache | Standard | GPU trees | GPU buildings | Both |
| --- | --- | ---: | ---: | ---: | ---: |
| Two forest interiors | Off | 4.122 | 3.890 (-5.6%) | 4.374 (+6.1%) | 4.152 (+0.7%) |
| Two forest interiors | On | 3.329 | 2.967 (-10.9%) | 3.481 (+4.6%) | 3.124 (-6.1%) |
| Five town views | Off | 2.329 | 2.431 (+4.4%) | 2.542 (+9.2%) | 2.664 (+14.4%) |
| Five town views | On | 1.921 | 2.009 (+4.6%) | 2.063 (+7.4%) | 2.110 (+9.8%) |
| Nine outdoor views | Off | 2.954 | 2.965 (+0.4%) | 3.157 (+6.9%) | 3.182 (+7.7%) |
| Nine outdoor views | On | 2.452 | 2.417 (-1.4%) | 2.572 (+4.9%) | 2.518 (+2.7%) |

The nine [outdoor cameras](../../tests/outdoor_views.txt) include the two
forest interiors, an aerial view, a clearing and five town views. The
additional old-forest controls and the town camera derived by the harness
are reported separately. The derived camera reproduces the street position
on this map.

The uncached street shows why counting rejected objects can be misleading.
The GPU tested 10,536 building ranges, rejected 418 outside the viewport
and 9,188 behind depth, skipping 162,144 triangles overall. Frame time
still rose from 2.354 to 2.752 ms. With the cache enabled it tested only
643 ranges on a refresh and 1,660 on a reuse frame. Building the tile
depths, testing the ranges and submitting finer indirect commands still cost
time. These measurements cover the combined cost of those steps, including
the switch to a depth texture.

## Turning through 360 degrees

The turning cameras start at the east forest and street poses.
Each timing block covers a full rotation. Warmup ends 90° from the
original heading.

| Camera | Distant cache | Standard | GPU trees | GPU buildings | Both |
| --- | --- | ---: | ---: | ---: | ---: |
| Forest turn | Off | 3.589 | 3.396 (-5.4%) | 3.695 (+2.9%) | 3.472 (-3.3%) |
| Forest turn | On | 3.392 | 3.162 (-6.8%) | 3.481 (+2.6%) | 3.254 (-4.1%) |
| Street turn | Off | 2.216 | 2.310 (+4.2%) | 2.463 (+11.1%) | 2.558 (+15.4%) |
| Street turn | On | 2.089 | 2.173 (+4.0%) | 2.189 (+4.8%) | 2.290 (+9.6%) |

The tree trial was faster on every forest turn and slower on every street
turn. Combining the trials retained part of the forest saving but gave up
time compared with tree selection alone.

## Verification

All 300 comparisons against the standard path matched exactly in RGB,
depth, full-detail trees, side and top cards, tree triangle count and sun
caster count. Fixed views were checked on frames 0 and 3. Turning views
added headings at 30° intervals through 330°. These checks include cache
refresh and reuse wherever available. The road, aerial and 100 m old-forest
views did not activate the distant cache at the original heading.

The [100,000-zombie control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
took 5.147 ms per completed frame, the median of six 64-frame rounds.
Every frame submitted 100,000 actors, ten camera draws and six million
triangles. The control has no town or forest. The twelve focused renderer,
visibility and ordering tests passed with Mesa limited to OpenGL 3.3.

## Individual fixed cameras

| Camera | Distant cache | Standard | GPU trees | GPU buildings | Both |
| --- | --- | ---: | ---: | ---: | ---: |
| East forest | Off | 4.100 | 3.968 (-3.2%) | 4.252 (+3.7%) | 4.100 (-0.0%) |
| East forest | On | 3.268 | 2.939 (-10.0%) | 3.423 (+4.8%) | 3.111 (-4.8%) |
| West forest | Off | 4.145 | 3.812 (-8.0%) | 4.496 (+8.5%) | 4.204 (+1.4%) |
| West forest | On | 3.390 | 2.994 (-11.7%) | 3.540 (+4.4%) | 3.137 (-7.4%) |
| Aerial | Off | 3.968 | 4.045 (+2.0%) | 3.966 (-0.0%) | 4.048 (+2.0%) |
| Aerial | On | 3.436 | 3.435 (-0.0%) | 3.399 (-1.1%) | 3.458 (+0.7%) |
| Clearing | Off | 2.731 | 2.708 (-0.8%) | 2.992 (+9.6%) | 2.963 (+8.5%) |
| Clearing | On | 2.373 | 2.346 (-1.1%) | 2.472 (+4.2%) | 2.409 (+1.5%) |
| Shop | Off | 2.640 | 2.758 (+4.5%) | 2.795 (+5.8%) | 2.920 (+10.6%) |
| Shop | On | 2.264 | 2.335 (+3.1%) | 2.462 (+8.8%) | 2.479 (+9.5%) |
| Facade | Off | 1.969 | 2.097 (+6.5%) | 2.386 (+21.2%) | 2.578 (+30.9%) |
| Facade | On | 1.553 | 1.635 (+5.3%) | 1.705 (+9.8%) | 1.776 (+14.3%) |
| Industrial yard | Off | 2.720 | 2.827 (+3.9%) | 2.830 (+4.0%) | 2.935 (+7.9%) |
| Industrial yard | On | 2.293 | 2.404 (+4.8%) | 2.457 (+7.2%) | 2.523 (+10.0%) |
| Road | Off | 1.960 | 2.000 (+2.1%) | 1.948 (-0.6%) | 2.031 (+3.7%) |
| Road | On | 1.563 | 1.657 (+6.0%) | 1.616 (+3.4%) | 1.606 (+2.7%) |
| Street | Off | 2.354 | 2.472 (+5.0%) | 2.751 (+16.9%) | 2.857 (+21.4%) |
| Street | On | 1.929 | 2.013 (+4.3%) | 2.076 (+7.6%) | 2.165 (+12.2%) |
| Old forest, 100 m | Off | 4.498 | 4.336 (-3.6%) | 4.563 (+1.5%) | 4.411 (-1.9%) |
| Old forest, 100 m | On | 4.357 | 4.152 (-4.7%) | 4.428 (+1.6%) | 4.240 (-2.7%) |
| Old forest, unrestricted | Off | 4.538 | 4.447 (-2.0%) | 4.549 (+0.2%) | 4.458 (-1.8%) |
| Old forest, unrestricted | On | 3.667 | 3.357 (-8.4%) | 3.772 (+2.9%) | 3.481 (-5.1%) |
| Derived town | Off | 2.386 | 2.489 (+4.3%) | 2.747 (+15.1%) | 2.864 (+20.0%) |
| Derived town | On | 1.936 | 1.995 (+3.0%) | 2.060 (+6.4%) | 2.148 (+10.9%) |

## How the trials work

The standard path already uses spatial indexes, instanced tree cards and
shared building meshes. These trials keep those assets and the existing
vertex and fragment shaders. Both ran only in the benchmark for this test.
The [later dense forest trial](dense-forest-gpu-2026-12-20.md) adds an
opt-in tree selector to the standalone viewer and tests wind and movement.

- [Trees](../../src/gpu_trees.cpp) keep a coarse CPU test of active forest
  patches and blocks of up to 128 trees in spatial index order. The
  [compute shader](../../shaders/scenery_trees.comp) tests individual
  bounds against the camera or sunlight frustum. It selects full, side or
  top cards, preserves the existing 8 m depth bands and packs tree IDs
  into the instance buffer. It writes the instance counts for indexed
  indirect draws. Empty commands still cost submission time. The masked
  depth pass in dense woods uses the same IDs and the same density thresholds.
- [Buildings](../../src/gpu_buildings.cpp) keep the ordinary CPU cell
  selection, near detail policy and material order. The trial uses a
  sampleable depth attachment of the same precision as the original.
  After the initial part of the opaque list, a [depth
  pass](../../shaders/scenery_depth.comp) finds the farthest current depth
  in each 8 × 8 tile. A [second shader](../../shaders/scenery_buildings.comp)
  projects individual source bounds inside the remaining packed cells.
  It suppresses an indirect command when the bounds miss the viewport or
  are completely behind occupied tiles. It retains boxes crossing the
  near plane, ambiguous depth ties and large screen rectangles. Near
  building details, shadow geometry and distant building captures keep
  their ordinary draws.

The building trial starts collecting after one eighth of the remaining
opaque source list, provided the building prefix extends that far. This
is a heuristic for giving the depth test occluders without reordering
geometry. A view with no eligible cells skips both compute dispatches.
Splitting a batch here can add one draw call. Each surviving subrange
still uses the original vertex and index storage. Neither trial reads
back visibility to decide what to submit.

## Measurement

The [map benchmark](../../tests/benchmark_render_wins.cpp) ran on a Ryzen
5 7535HS with integrated Radeon 660M graphics, Linux Release build, Mesa
24.2.8 radeonsi limited to OpenGL 4.3 and GLSL 430. The 1280 × 720 daylight
views use nearest filtering, tree card splitting, normal distance policy,
building appearance, the world shading cache, full-resolution terrain
materials, terrain horizon and sun receiver culling. The scenery cache
switch controls only the adaptive 1 km distant image. Some views, such as
the downward road view, have no distant capture even with it enabled.

Each camera ran all four variants in the same process, with each variant
occupying each position once over four rounds. Each block had 60 warmup
frames, a GPU fence, then 96 fixed-view frames or 240 frames turning at
90°/s. Animation and scenery time advance in fixed 1/60 s steps.
Throughput includes the final GPU completion fence. It excludes setup,
captures, visibility readback, simulation, audio, HUD and presentation.
These are render timings on one machine. Small differences over four
rounds may reflect clock changes or shared CPU and GPU load.

## Reproduce

Run from the repository root with the published map. The Mesa overrides
limit the exposed versions on this machine. A GPU with OpenGL 4.3 or newer
can run the comparison without them.

```bash
cmake -S . -B build
cmake --build build --target benchmark_render_wins benchmark_zombie_crowd -j4
mkdir -p build/benchmarks
run=$(mktemp -d build/benchmarks/gpu-scenery-XXXXXXXX)
sed -n '1p;9p' tests/outdoor_views.txt > "$run/turn-views.txt"
map=(output/godollo.glb output/trees.instances.json output/osm/forest_patches.json)
options=(--throughput --compare-gpu-scenery --building-appearance --world-shading-cache)
(
  export MESA_GL_VERSION_OVERRIDE=4.3 MESA_GLSL_VERSION_OVERRIDE=430
  ./build/benchmark_render_wins "${map[@]}" tests/outdoor_views.txt shaders "$run/direct" 4 96 all "${options[@]}"
  ./build/benchmark_render_wins "${map[@]}" tests/outdoor_views.txt shaders "$run/cache" 4 96 all "${options[@]}" --distant-cache
  ./build/benchmark_render_wins "${map[@]}" "$run/turn-views.txt" shaders "$run/cache-turn" 4 240 trial- "${options[@]}" --turn --distant-cache
  ./build/benchmark_render_wins "${map[@]}" "$run/turn-views.txt" shaders "$run/direct-turn" 4 240 trial- "${options[@]}" --turn
)
./build/benchmark_zombie_crowd assets/zombies/models "$run/crowd"
```

See `throughput.csv` for elapsed time per completed frame, `geometry.csv`
for submitted draws and `gpu-scenery.csv` for the untimed checks. The
`outside` and `hidden` columns count distinct reasons for rejecting building
ranges. Tree draw counts include empty indirect commands.
