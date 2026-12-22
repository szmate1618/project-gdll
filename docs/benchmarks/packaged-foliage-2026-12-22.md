# Mapped foliage in the town client · 22 December 2026

Across six moving cameras, the [mapped plants](../../assets/crops/README.md)
added **0.164 ms per GPU frame at 720p** and **0.320 ms at 1080p** on a
Radeon 660M. The biggest change came from walking along maize rows
(+0.466 and +0.976 ms). On the town street the moving difference was
+0.009 ms at either resolution, smaller than the variation between runs.

The six routes deliberately favour plants. Each gets the same weight.
They measure rendering alone, so these averages cannot predict a typical
game's FPS. CPU and GPU times overlap. Loading, networking, AI, physics,
audio, the HUD and presentation are outside the timed section.

## Moving at 4 m/s east

Each path spans 12 m over three seconds at a fixed camera height. Values
are milliseconds per frame. Off keeps the existing trees, forests and water.
On adds the complete mapped layer with distant scrub clumps and the default
daylight shrub shader. The mean CPU render increase across these paths was
0.026 ms at 720p and 0.023 ms at 1080p.

| View | GPU 720p off → on | Δ 720p | GPU 1080p off → on | Δ 1080p | GPU p95 1080p off → on | CPU Δ 1080p |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Town street | 1.508 → 1.517 | +0.009 | 2.824 → 2.833 | +0.009 | 3.574 → 3.693 | +0.017 |
| Sunflowers | 0.849 → 1.100 | +0.252 | 1.592 → 2.138 | +0.546 | 2.521 → 3.189 | +0.035 |
| Along maize rows | 0.751 → 1.218 | +0.466 | 1.312 → 2.288 | +0.976 | 2.667 → 3.767 | +0.041 |
| Reedbed bank | 1.553 → 1.517 | -0.036 | 2.951 → 2.900 | -0.052 | 3.037 → 2.953 | +0.001 |
| Roadside hedge | 1.356 → 1.416 | +0.060 | 2.550 → 2.676 | +0.126 | 2.801 → 3.018 | +0.033 |
| Streamside scrub | 0.789 → 1.020 | +0.230 | 1.500 → 1.814 | +0.314 | 1.639 → 2.001 | +0.011 |

## Fixed cameras

The mean GPU increase across the 14 views was 0.141 ms at 720p and 0.310 ms
at 1080p. The corresponding mean CPU render increases were 0.021 and 0.024 ms.

| View | GPU 720p off → on | Δ 720p | GPU 1080p off → on | Δ 1080p | GPU p95 1080p off → on | CPU Δ 1080p |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Grass by road | 0.839 → 0.842 | +0.003 | 1.631 → 1.644 | +0.013 | 1.649 → 1.654 | +0.009 |
| Forest interior | 1.761 → 1.766 | +0.005 | 3.081 → 3.094 | +0.013 | 4.252 → 4.426 | +0.002 |
| Town street | 1.338 → 1.379 | +0.042 | 2.510 → 2.551 | +0.041 | 3.386 → 3.438 | +0.028 |
| Wheat | 0.754 → 0.975 | +0.221 | 1.458 → 1.882 | +0.424 | 1.948 → 2.443 | +0.050 |
| Sunflowers | 0.831 → 1.008 | +0.178 | 1.545 → 2.050 | +0.505 | 2.487 → 3.065 | +0.048 |
| Along maize rows | 0.770 → 1.201 | +0.431 | 1.359 → 2.243 | +0.885 | 2.694 → 3.818 | +0.037 |
| Across maize rows | 0.635 → 0.990 | +0.356 | 1.149 → 1.942 | +0.793 | 1.773 → 2.592 | +0.039 |
| Above maize | 0.757 → 0.898 | +0.141 | 1.443 → 1.733 | +0.290 | 1.746 → 2.017 | +0.008 |
| Maize edge | 0.869 → 0.875 | +0.007 | 1.618 → 1.727 | +0.109 | 1.979 → 2.258 | +0.026 |
| Inside reedbed | 1.229 → 1.273 | +0.044 | 2.160 → 2.358 | +0.198 | 2.291 → 2.365 | +0.047 |
| Reedbed bank | 1.649 → 1.575 | -0.074 | 3.022 → 2.891 | -0.131 | 3.062 → 2.905 | +0.021 |
| Roadside hedge | 1.338 → 1.523 | +0.185 | 2.612 → 2.866 | +0.253 | 2.830 → 3.145 | +0.008 |
| Near scrub | 0.852 → 1.132 | +0.279 | 1.620 → 2.207 | +0.588 | 1.650 → 2.237 | +0.000 |
| Streamside scrub | 0.942 → 1.099 | +0.157 | 1.631 → 1.997 | +0.366 | 1.787 → 2.182 | +0.018 |

These differences include the renderer's response to the plants. In both
resolutions, the moving maize and sunflower views switched from half to full
terrain colour resolution when plants were enabled. The same change appeared
in all six fixed field views, inside the reeds and near the scrub. The reedbed
bank was slightly faster with plants. Leaves can write depth early and hide
more expensive surfaces behind them.

## Method and reproduction

Release build on AMD Radeon 660M, Mesa 24.2.8, OpenGL 4.6. Daytime, sky on,
ground fog off, nearest vegetation texels and mip levels, trilinear crop
roofs, adaptive terrain colour, 1 km distant cache, building appearance and
world shading cache enabled. The full town had 20 field records, nine hedges,
three reedbeds and seven scrub patches with 11,414 shrubs.

The [renderer benchmark](../../tests/benchmark_render_wins.cpp) keeps the
layer resident and rotates three modes through the same poses in each of
three rounds. The tables compare `-bare` and `-clumps`. The middle mode
`-cards` retains individual distant bushes. Each mode warms up for 60 frames
before measuring 96 fixed or 180 moving frames on a deterministic 60 Hz
timeline. GPU timestamps cover the whole rendered scene. Each entry uses
the median of three round means. Deltas use unrounded times. The 95th
percentile pools the 288 fixed or 540 moving frames per mode and view.

The separate [open crowd control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submitted 100,000 zombies, 10 draws and 6 million triangles every frame.
At 720p it measured 3.114 ms GPU and 4.262 ms GPU p95 over 384 frames.
This synthetic scene has no mapped vegetation.

Use the published Gödöllő map with its water, trees, forests and prepared
`osm/crops.json`. The commands select cameras from the existing
[terrain](../../tests/terrain_material_views.txt), [field](../../tests/crop_views.txt)
and [cover](../../tests/cover_views.txt) lists.

```bash
cmake --build build --target benchmark_render_wins -j4
mkdir -p build/benchmarks
dir=$(mktemp -d build/benchmarks/mapped-foliage-XXXXXXXX)
{
  sed -n '1p;7p;10p' tests/terrain_material_views.txt
  sed -n '1,6p' tests/crop_views.txt
  sed -n '1p;2p;4p;6p;7p' tests/cover_views.txt
} | awk '{$1=NR-1; $2="trial-"$2; print}' > "$dir/fixed.txt"
grep -E 'town-street|sunflower-along|corn-along|reeds-bank|hedge-near|scrub-stream' \
  "$dir/fixed.txt" > "$dir/walk.txt"
for resolution in 1080 720; do
  size=()
  if [ "$resolution" = 1080 ]; then size=(--1080p); fi
  for path in fixed walk; do
    frames=96
    motion=()
    if [ "$path" = walk ]; then frames=180; motion=(--terrain-walk); fi
    output="$dir/$path-$resolution"
    ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
      output/osm/forest_patches.json "$dir/$path.txt" shaders "$output" 3 "$frames" trial- \
      --compare-scrub-clumps --water --distant-cache --building-appearance \
      --world-shading-cache "${size[@]}" "${motion[@]}"
    .venv/bin/python tools/summarize_render_benchmark.py "$output"
  done
done
```
