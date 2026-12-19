# Distant scrub near Gödöllő · 19 December 2026

The experiment keeps the [mapped scrub](../../assets/crops/README.md#mapped-plant-cover)
patchy. The viewer builds groups once at load time. Each member overlaps
the same central crown. Chains of touching bushes cannot grow into a solid
patch across a clearing. Isolated bushes still use their original cards.
The 35 m switch uses distance to the block bounds. The polygons are a
visual approximation and have no collision or line-of-sight effect.
Pass `--scrub-clumps` to enable this option in the standalone viewer.
The measurements below predate [depth-first daytime scrub](near-scrub-2026-12-19.md).
Current comparison runs use that shader for both shrub modes.

After integration, three rounds of 72 frames per mode on the full map
at 1080p with the new daylight shader saved 0.023 ms on the hillside,
0.054 ms at the oblique angle and 0.142 ms overhead. These are differences
of median GPU round means. The small gains and the visible change in
silhouette are why distant clumps remain optional.

## Measurement

A Release build ran on the Radeon 660M with Mesa 24.2.8 at 1920 × 1080.
The test used the same map, water, building appearance, adaptive terrain,
world shading cache, sky and 1 km distant cache in every mode. Ground fog
and the optional stationary vegetation cache were off. The isolated map
contained all 19 cover records from the complete layer and no farmland.
All three modes kept the assets resident.

Each round rotated the layer off, original cards and clumps. Each mode
warmed up for 60 frames. Static views used six rounds of 96 measured
frames each. Moving views used three rounds of 240 frames at 4 m/s east
on a deterministic 60 Hz timeline. Timings are median round means in
milliseconds per frame. The harness excludes AI, physics, player updates,
audio and presentation. It measures the entire GPU frame.

| View | Layer off | Cards | Eight sides | Change vs cards | GPU p95 cards → clumps | Grouped bushes → clumps |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Near | 1.780 | 3.056 | 3.053 | −0.003 | 3.121 → 3.104 | 0 → 0 |
| Stream | 1.759 | 2.318 | 2.240 | −0.078 | 2.474 → 2.380 | 1,594 → 412 |
| Above stream | 2.426 | 3.027 | 3.008 | −0.018 | 3.482 → 3.436 | 1,015 → 269 |
| Oblique | 2.135 | 2.383 | 2.358 | −0.024 | 2.396 → 2.383 | 2,396 → 631 |
| Straight down | 1.699 | 2.137 | 1.960 | −0.177 | 2.155 → 1.971 | 489 → 127 |
| Hillside | 2.641 | 2.755 | 2.718 | −0.037 | 2.775 → 2.751 | 201 → 55 |
| Moving near | 1.843 | 2.499 | 2.512 | +0.012 | 3.100 → 3.107 | |
| Moving by stream | 1.560 | 2.126 | 2.018 | −0.107 | 2.259 → 2.168 | |
| Moving above stream | 2.420 | 3.028 | 3.006 | −0.023 | 3.531 → 3.490 | |

Changes use unrounded times. The 95th percentile pools individual frames.
CPU render changes ranged from −0.007 to +0.010 ms. CPU and GPU work
overlap. The close camera drew the same three cards for all 373 bushes and
its two captures were byte-identical. Both shrub modes used the same
adaptive resolution throughout the fixed tests. Disabling the layer in the
close view also changed terrain from full to half resolution, so that
difference includes terrain work.

## Findings

The strongest results were the stream and straight-down views. The clumps
won every round at both poses and while moving by the stream. Other results
were small and varied by round. The opaque shader skips the leaf cutout
test and allows early depth rejection. This is a plausible explanation for
the savings. The harness does not measure fragment invocations. Submitted
scrub triangles actually rose from 1,700 to 1,738 overhead and from 7,178
to 7,286 by the stream, with one extra draw per view. Geometry counts use
the steady frames in rounds 2–6. The first stream capture also refreshed
the distant cache, bringing that frame to 1,968 bushes in 510 clumps.

An offline footprint check on the seven mapped patches found 6,039 of
11,414 bushes eligible for 1,586 clumps of three to nine bushes. Gaps
between groups remain visible. Individual outlines are visibly angular
from above. A slanted view can show extra greenery where a single
upright card looked thin. The transition at 35 m can still pop.

A second fixed-view run used 16 sides. It rounded the outlines, but the
overhead saving fell to 0.146 ms and oblique scrub grew to 14,064 triangles,
with a 0.029 ms slowdown in that view. The optional switch uses eight
sides. The original card path remains the default with `--crops`.

## Controls

On the complete map the cards and clumps produced identical RGB captures
in 19 of 20 checks, including both forest interiors, the old-forest 100 m
and unrestricted views, clearing, aerial, street, hedge, reeds and all
eight night cases. The daylight stream view changed as expected. These
single-round checks tested appearance only. The separate open-area
100,000-zombie control rendered every actor in 10 draws and six million
triangles each frame at 1280 × 720. Its GPU median was 4.593 ms and p95
was 5.881 ms across 384 frames. This synthetic scene has no scrub.

## Reproduce

Use the [plant cover setup](plant-cover-2026-12-18.md#reproduce) to prepare
the scratch map with water and an empty farmland source. With `dir` still
pointing to the scratch directory, run the following from the repository root.

```sh
cat tests/cover_views.txt tests/scrub_views.txt > "$dir/scrub-views.txt"
./build/benchmark_render_wins "$dir/godollo.glb" output/trees.instances.json \
  output/osm/forest_patches.json "$dir/scrub-views.txt" shaders "$dir/fixed" 6 96 cover-scrub- \
  --compare-scrub-clumps --water --1080p --distant-cache --building-appearance --world-shading-cache
./build/benchmark_render_wins "$dir/godollo.glb" output/trees.instances.json \
  output/osm/forest_patches.json tests/cover_views.txt shaders "$dir/walk" 3 240 cover-scrub- \
  --compare-scrub-clumps --terrain-walk --water --1080p --distant-cache --building-appearance --world-shading-cache
sed -n '7p' tests/cover_views.txt > "$dir/controls.txt"
sed -n '2p;7,10p' tests/terrain_material_views.txt >> "$dir/controls.txt"
sed -n '2p;4p;6p' tests/cover_views.txt >> "$dir/controls.txt"
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json "$dir/controls.txt" shaders "$dir/full" 1 16 all \
  --compare-scrub-clumps --water --1080p --distant-cache --building-appearance --world-shading-cache
./build/benchmark_zombie_crowd assets/zombies/models "$dir/crowd"
.venv/bin/python tools/summarize_render_benchmark.py "$dir/fixed"
.venv/bin/python tools/summarize_render_benchmark.py "$dir/walk"
```

The `near_bushes`, `far_bushes`, `merged_bushes`, `clumps` and
`scrub_triangles` columns in `geometry.csv` count submitted work.
The `coverage.csv` file records the adaptive terrain choice per frame.
Screenshots are captured from the starting pose of each view.
