# Crop overdraw and a 10–20 m vegetation cache

The biggest win inside maize came from drawing fewer overlapping cutouts.
In the two 1920 × 1080 interior views, the extra GPU time fell from
**1.05–1.48 ms to 0.28–0.31 ms**. That is the difference between enabling
and disabling crops within each run. The [original run](crop-fields-2026-12-18.md)
used the same cameras, hardware and settings. The optional vegetation image
cache was off for these field measurements.

## Fields at 1920 × 1080

AMD Radeon 660M integrated graphics, Mesa 24.2.8, OpenGL 4.6, Release.
The [benchmark](../../tests/benchmark_render_wins.cpp) alternated the
layer off/on and on/off over four rounds, each with 60 warmup frames and
96 timed frames per mode. It advances the clock at 60 Hz with the wide
1 km cache at 15 Hz. Both modes keep the crop assets resident. Values are
milliseconds for the whole render, using the median of round means and
the 95th percentile of all timed GPU samples. Deltas use unrounded inputs.
Negative values include work saved by covering the ground. CPU time can
include driver waits and overlaps GPU work.

| View | GPU bare | GPU crops | Added | GPU p95 bare → crops | CPU bare → crops | Strips |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Along maize | 2.457 | 2.763 | +0.306 | 3.919 → 3.927 | 1.253 → 1.286 | 49 |
| Across maize | 1.873 | 2.151 | +0.278 | 2.357 → 2.651 | 0.517 → 0.536 | 49 |
| Road edge, 4.6 m | 2.225 | 2.004 | −0.222 | 2.442 → 2.358 | 0.474 → 0.693 | 18 |
| Southwest edge, 4.8 m | 3.353 | 3.249 | −0.104 | 4.300 → 4.437 | 1.479 → 1.451 | 23 |
| Under trees, 4.3 m | 2.949 | 3.153 | +0.204 | 3.877 → 6.960 | 1.401 → 1.838 | 21 |
| Outside maize, 41.6 m | 2.039 | 2.155 | +0.116 | 3.854 → 3.984 | 0.427 → 0.827 | 0 |
| Above maize, 98 m high | 2.282 | 1.975 | −0.306 | 2.581 → 3.067 | 0.434 → 0.470 | 0 |
| Along sunflowers | 2.590 | 2.417 | −0.173 | 3.400 → 3.277 | 1.007 → 1.036 | 53 |
| Along wheat | 2.304 | 2.071 | −0.233 | 2.669 → 2.523 | 0.430 → 0.565 | 162 |

The outside view cost about the same as before (+0.086 ms previously).
The higher p95 under the trees warrants caution. An integrated GPU shares
power and memory bandwidth with the CPU. Short runs and small differences
are sensitive to background load.

## What changed

* Three rows per side reduced the interior from 103 to 49 strips including
  the backing. Two exposed bare ground. Wheat, elevated views and field
  boundaries keep more rows. The renderer reuses sampled rows in overlapping
  cells and uploads instance buffers only on changes of snapped position.
* Solid middles on every strip produced horizontal bands. Tall strips
  within 1.1 m laterally retain their cutouts. Behind them, shaded leaf
  samples fill the middle and allow early depth rejection. This costs
  three instanced draws per daylight row batch. In a three-round pilot,
  this change took the along/across views from 3.04/2.48 to 2.60/2.19 ms.
* Drawing opaque canopies ahead of terrain took an aerial maize pilot
  from 2.94 to 1.94 ms. The top material skips alpha discard in daylight.
* A texture trial queried all mip levels on the GPU. The six full RGBA
  textures occupied 50,311,032 bytes. Full-size BC1/BC3 used 9,468,304.
  Half dimensions used 12,562,424 uncompressed or **2,375,296 bytes**
  compressed. Frame times were close. The smaller textures trade visible
  pixelation for memory savings. The trial used mip 1 as the source, while
  the loader uses an alpha-weighted box filter to avoid a GPU readback.

## Stationary vegetation

The [cache](../DISTANT_SCENE_CACHE.md#stationary-vegetation) blits colour
and depth before drawing the live foreground. A forced 15 m, 15 Hz trial
with the earlier canopy order and unsplit rows raised GPU time from 3.04 to
4.00 ms along maize, 2.48 to 3.23 across it and 2.00 to 2.62 outside.
The overhead view went from 1.94 to 1.75. Even the forest behind a sunflower
field could trigger the cache while the nearest plants hid the trees.
The viewer therefore bypasses close crop rows and views with fewer than
2,000 submitted trees. The threshold is a heuristic from this map and GPU.

The following comparisons ran the final logic with crops enabled in all
modes. The four modes rotated in order over four rounds, each with 60 warmup
and 72 measured frames at 1920 × 1080. The near vegetation image refreshed
at 5 Hz in these still, windless views. Full colour and depth matched the
live reference on capture and reuse for all nine outdoor cameras. The street
stayed live at every setting.

| Camera | Live GPU | 10 m | 15 m | 20 m | GPU p95 live → 10 m | CPU live → 10 m |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Forest `4:2:0` | 7.534 | 6.788 | 7.346 | 7.489 | 8.939 → 9.117 | 1.588 → 1.419 |
| Forest `-6:-5:0` | 7.786 | 6.598 | 7.141 | 7.571 | 8.339 → 9.694 | 0.950 → 0.834 |
| Open clearing | 3.909 | 3.366 | 3.409 | 3.349 | 4.755 → 4.790 | 0.912 → 0.762 |
| Above forest | 6.420 | 1.497 | 1.507 | 1.498 | 6.492 → 6.356 | 0.267 → 0.178 |
| Town street | 3.543 | 3.474 | 3.507 | 3.513 | 4.259 → 4.224 | 0.919 → 0.803 |

At 10 m, the two forests drew 19 live trees each on reuse, down from
4,113 and 2,637. The 10 m radius saved the most in both interiors. The
slower 95th percentile in the second forest shows the cost of the refresh
frames. Leave the feature off for consistent frame pacing or when moving.
Active tree wind increases the refresh frequency to 15 Hz. The above
gains do not establish a speedup for windy scenes.

## Walking and controls

The 1280 × 720 maize walk ran four times in the standalone viewer in
off/on/on/off order. All runs used `--vegetation-cache 10`, with zero
captures and zero reuses. Each settled for 120 frames and then walked
forward and back over four 120-frame blocks. The first 24 frames of each
block are excluded. All four sets of block endpoints matched and measured
travel was 15.32 m per run. Ground mist and HUD were active. The viewer
ran without zombies, audio or forest props.

| Metric in ms, 768 frames per mode | Bare | Crops |
| --- | ---: | ---: |
| Completed frame mean | 2.271 | 2.298 |
| GPU mean | 2.019 | 2.074 |
| GPU p95 | 5.332 | 5.256 |
| CPU render mean | 1.560 | 1.547 |

The mean GPU increase was 0.055 ms. The two bare runs differed by 0.19 ms,
so treat this as a small cost within run variation. The earlier prototype
added 0.544 ms of mean GPU time in the same walk.

A separate viewer check used `--spawn 2354.35 -1250.22 --benchmark-walk 180`
with crops and the 10 m option. Over 120 settling and 120 walking frames,
the renderer recorded 10 captures, 110 reuses and 120 live frames.

The 29-view crop comparison at 1280 × 720 used two 64-frame rounds.
GPU changes included −0.045 ms in the 100 m old forest, +0.091 ms there
without the range limit, −0.066 ms in the clearing, −0.052 ms above the
forest and +0.052 ms on the town street. The two maize interior deltas
were +0.081 and −0.393 ms, with +0.076 ms outside. Across the rows,
the bare p95 reached 4.83 ms. Use the longer 1080p run for the main
comparison.

The separate `zombies-open-100k-v1` control drew all 100,000 actors in 10
calls and six million triangles. Six 64-frame rounds measured 4.420 ms GPU,
5.890 ms GPU p95 and 5.855 ms CPU render. That scene contains no vegetation.

## Reproduce

Follow the [original setup](crop-fields-2026-12-18.md#reproduce) to prepare
the layer, build the three targets and create the combined camera file in
`$dir`. Run one benchmark at a time with a hardware GL context.

```sh
render_fields() {
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json "$dir/views.txt" shaders "$@" \
    --distant-cache --building-appearance --world-shading-cache
}
render_fields "$dir/fullhd" 4 96 field- --compare-crops --1080p
render_fields "$dir/map" 2 64 all --compare-crops
render_fields "$dir/vegetation" 4 72 trial- --compare-vegetation-cache --1080p
render_fields "$dir/checks" 1 12 all --compare-vegetation-cache --1080p
./build/benchmark_zombie_crowd assets/zombies/models "$dir/open"
for name in fullhd map vegetation open; do
  .venv/bin/python tools/summarize_render_benchmark.py "$dir/$name"
done
```

For the walk, use the four `--benchmark-walk` invocations from the original
setup with `--vegetation-cache 10` in both modes. The viewer prints capture
and reuse counts on exit. The map benchmark writes the current frame's
cache status to `geometry.csv` and aborts on a colour or depth mismatch.
