# Gödöllő plant cover · 18 December 2026

The [eight cameras](../../tests/cover_views.txt) test three reedbed views,
two hedge views and three scrub views. This comparison isolated the 19
new [mapped features](../../assets/crops/README.md#mapped-plant-cover).
A scratch copy of the town had an empty farmland source. All 19 prepared
records matched the corresponding records in the complete layer exactly.
The two modes share the town, water, buildings, trees and forests. Both
keep the plant assets resident.

These snapshot measurements predate [depth-first daytime scrub](near-scrub-2026-12-19.md).
The commands below use the current shrub shader. The crop comparison
keeps terrain colour at full resolution on both sides.

## Fixed views at 1920 × 1080

AMD Radeon 660M, Mesa 24.2.8, Release build, default terrain shading order,
building appearance, world shading cache, sky and 1 km distant cache enabled.
Ground fog and the optional stationary vegetation cache were off. The
`--water` switch loaded the published companion and fitted banks before
placing vegetation. Animation and scenery used the deterministic 60 Hz
timeline. Each view alternated the order of the two modes for four rounds,
with 60 warmup frames and 72 measured frames per mode per round.

Times are milliseconds per frame, using the median of the four round
means. GPU p95 uses the 288 individual frames per mode. CPU render and GPU
times overlap. This harness excludes movement, AI, physics, audio and
presentation.

| Camera | GPU off | GPU on | GPU change | GPU p95 off → on | CPU render off → on |
| --- | ---: | ---: | ---: | ---: | ---: |
| Inside Úrréti-nád | 3.508 | 2.904 | −0.604 | 3.613 → 2.905 | 0.367 → 0.380 |
| Lake bank | 3.537 | 3.377 | −0.160 | 3.589 → 3.409 | 0.301 → 0.308 |
| Above reeds | 3.281 | 3.030 | −0.251 | 3.406 → 3.118 | 0.327 → 0.322 |
| Along hedge | 4.250 | 3.960 | −0.290 | 4.450 → 4.181 | 0.408 → 0.426 |
| Across street | 4.119 | 4.135 | +0.016 | 4.556 → 4.555 | 0.607 → 0.657 |
| Near scrub | 3.873 | 4.054 | +0.181 | 3.940 → 4.153 | 0.219 → 0.252 |
| Stream banks | 2.844 | 3.115 | +0.270 | 3.025 → 3.247 | 0.285 → 0.300 |
| Above scrub | 3.329 | 3.630 | +0.301 | 3.749 → 4.026 | 0.532 → 0.569 |

Negative values mean the entire frame finished faster. The renderer writes
plant depth before terrain shading, so a dense hedge or reedbed can save
more work behind it than its own draw costs. The across-street change is
small enough to treat as a wash. The scrub clumps cover less screen area
and still add work. These are measurements of these cameras on one GPU.

The reed interior used 38 instanced strips, the bank 18 and the overhead
view zero. Hedges took two calls per view. Scrub used one multi-draw per
view. A separate detail comparison used the complete layer and the
original raw town benchmark without water. Three cards per bush at all
distances cost 0.315, 0.521 and 0.591 ms over bare in the near, stream
and overhead views. Selecting a single card for blocks beyond 35 m reduced
those differences to 0.258, 0.327 and 0.363 ms. Nearby bushes keep all
three cards. Distant patches can thin out or pop as a block changes axis.

With the complete layer and water enabled, the 10, 15 and 20 m vegetation
cache settings matched the reference colour and depth on both refresh and
reuse across 37 camera cases. Six views actually used the cache and the rest
took the normal eligibility fallback. The night town controls were completed
in a separate invocation after the combined run stopped.

The open 100,000-zombie control submitted 100,000 characters, 10 draws and
6 million triangles each frame at 1280 × 720. Its median round mean was
4.502 ms GPU and its p95 was 5.947 ms over 384 frames. This synthetic control
contains no plant layer.

## Reproduce

Run from the repository root with the published map, water companion,
tree and zombie assets, cached OSM extract and a working hardware display.
The scratch copy keeps the main layer intact during isolated timings.

```sh
.venv/bin/python tools/prepare_crops.py
cmake -S . -B build
cmake --build build --target benchmark_render_wins benchmark_zombie_crowd -j4
dir=$(mktemp -d build/plant-cover-XXXXXXXX)
cp output/godollo.glb output/water.glb "$dir/"
printf '%s\n' '{"type":"FeatureCollection","features":[],"attribution":"No farmland in this comparison"}' > "$dir/empty.geojson"
.venv/bin/python tools/prepare_crops.py --map "$dir/godollo.glb" --input "$dir/empty.geojson"
cat tests/outdoor_views.txt tests/crop_views.txt tests/cover_views.txt > "$dir/views.txt"
./build/benchmark_render_wins "$dir/godollo.glb" output/trees.instances.json \
  output/osm/forest_patches.json "$dir/views.txt" shaders "$dir/timing" 4 72 cover- \
  --compare-crops --water --1080p --distant-cache --building-appearance --world-shading-cache
.venv/bin/python tools/summarize_render_benchmark.py "$dir/timing"
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json "$dir/views.txt" shaders "$dir/checks" 1 12 all \
  --compare-vegetation-cache --water --1080p --distant-cache --building-appearance --world-shading-cache
./build/benchmark_zombie_crowd assets/zombies/models "$dir/open"
.venv/bin/python tools/summarize_render_benchmark.py "$dir/open"
```
