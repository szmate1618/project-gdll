# OSM crop fields on Radeon 660M

On this 1280 × 720 run, the [crop prototype](../../assets/crops/README.md)
added **0.53 ms looking along maize rows and 0.65 ms looking across them**.
The outside camera 41.6 m from the nearest planted edge added **0.05 ms**.
The canopy covers most of the aerial view and costs more there even with
zero close strips. At the viewer's 1920 × 1080 render resolution the
interior cost rose to **1.05–1.48 ms** and the outside cost to **0.09 ms**.
These are differences in GPU time for the whole render.
They include any work saved by hiding scenery behind the crops.

## Fixed views at 1280 × 720

Release build, AMD Radeon 660M integrated graphics, Mesa 24.2.8, OpenGL 4.6
core. The [harness](../../tests/benchmark_render_wins.cpp) alternated the
same renderer off/on, then on/off, for four rounds per view. Both modes
used the same trees, forests, camera, sky, haze, shadow settings, building
appearance, world shading cache and 1 km distant cache. Ground mist was off
for visibility in the lower fields. The layer stayed resident in both cases.
These measurements exclude startup, presentation, AI, physics and audio.

Each mode used 60 warmup frames per round followed by 96 timed frames.
The animation clock advanced at 60 Hz with a 15 Hz cache refresh. The
asynchronous GPU timer allowed four outstanding frames. The table gives
the median of four round means in milliseconds, with GPU p95 across 384
frames per mode. CPU render includes driver stalls and overlaps GPU work.
Differences use unrounded inputs. Small deltas can fall within run variation.

| Camera | GPU off | GPU on | Added GPU | GPU p95 off → on | CPU render off → on | Strips |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Along maize rows | 1.388 | 1.913 | +0.525 | 2.097 → 3.018 | 0.837 → 0.939 | 103 |
| Across maize rows | 1.039 | 1.692 | +0.652 | 1.324 → 2.051 | 0.340 → 0.357 | 103 |
| Road edge, 4.6 m | 1.201 | 1.234 | +0.033 | 1.384 → 1.503 | 0.287 → 0.300 | 18 |
| Southwest edge, 4.8 m | 1.237 | 1.458 | +0.221 | 1.438 → 1.688 | 0.356 → 0.360 | 23 |
| Beneath trees, 4.3 m | 1.786 | 1.917 | +0.131 | 2.361 → 2.590 | 0.693 → 0.764 | 21 |
| Outside maize, 41.6 m | 1.128 | 1.174 | +0.046 | 1.296 → 1.481 | 0.259 → 0.303 | 0 |
| Above maize, 98 m high | 1.161 | 1.618 | +0.457 | 1.314 → 1.774 | 0.154 → 0.202 | 0 |
| Along sunflowers | 1.486 | 1.611 | +0.125 | 1.978 → 2.165 | 0.701 → 0.753 | 111 |
| Along wheat | 1.223 | 1.512 | +0.289 | 1.486 → 1.799 | 0.283 → 0.320 | 162 |

Distances are horizontal to the nearest edge of the prepared southeast
maize polygon, OSM way 273235530. Both inside poses are 186 m from it.
Each strip uses two joined quads. On a frame reusing cached distant scenery
the maize interior submitted three crop draws, one instanced row batch and
two column batches. The outside pose used only the latter two. Refresh
frames also draw the more distant fields. Counters in `geometry.csv` include
those extra draws when the sampled frame refreshed the cache.

In preliminary two-round trials of the forward renderer, moving the cutouts
ahead of town shading reduced the added GPU time across rows from 1.44 to
0.81 ms. All nine enabled captures matched byte for byte across draw orders.
The final field measurements above include the subsequent grid-edge fix.
The earlier, full 29-view run measured +0.50/+0.71 ms along/across maize
and +0.09 ms outside. Controls in that run included the 100 m old forest
(+0.001 ms), unrestricted forest (+0.034), clearing (+0.006), aerial
(−0.003) and town (+0.010). The separate open 100,000-zombie control
submitted all actors in ten calls and six million triangles, with 4.559 ms
GPU, 6.008 ms GPU p95 and 6.065 ms CPU render over six 64-frame rounds.
That synthetic control has no farmland.

## Same fixed views at 1920 × 1080

The extra time across maize rows rose by a factor of 2.27 with 2.25 times
as many pixels. This is consistent with screen coverage and overlapping
cutouts dominating the added cost in this view. The camera, strip counts,
rounds, cache cadence and lighting were unchanged.

| Camera | GPU off | GPU on | Added GPU | GPU p95 off → on | CPU render off → on |
| --- | ---: | ---: | ---: | ---: | ---: |
| Along maize rows | 2.343 | 3.392 | +1.049 | 3.397 → 4.568 | 0.965 → 0.986 |
| Across maize rows | 1.854 | 3.333 | +1.478 | 2.345 → 3.886 | 0.383 → 0.444 |
| Road edge, 4.6 m | 2.220 | 2.241 | +0.021 | 2.429 → 2.644 | 0.301 → 0.338 |
| Southwest edge, 4.8 m | 2.040 | 2.440 | +0.400 | 2.394 → 2.859 | 0.395 → 0.426 |
| Beneath trees, 4.3 m | 2.962 | 3.168 | +0.206 | 3.852 → 4.177 | 0.880 → 0.871 |
| Outside maize, 41.6 m | 2.015 | 2.101 | +0.086 | 2.270 → 2.512 | 0.270 → 0.301 |
| Above maize, 98 m high | 2.311 | 3.238 | +0.926 | 2.527 → 3.495 | 0.177 → 0.214 |
| Along sunflowers | 2.608 | 2.879 | +0.272 | 3.375 → 3.692 | 0.755 → 0.856 |
| Along wheat | 2.326 | 2.841 | +0.515 | 2.719 → 3.299 | 0.322 → 0.378 |

## First-person walk at 1280 × 720

The standalone viewer ran off, on, on, off from the same spawn with fixed
steps at noon. Each replay settled for 120 frames, then walked forward and
back while looking 24 degrees either side of the row direction. The four
120-frame blocks exclude their first 24 frames each. The recorded endpoints
matched in all four replays, with 15.32 m of travel in measured intervals.
There were 768 measured frames per mode. These runs used the usual ground
mist and HUD with zombies, audio playback and forest props disabled.

Mean completed frame time from `WALK_BLOCK` rose from **1.958 to 2.516 ms**
(+0.558 ms). Corresponding mean GPU time rose from 1.868 to 2.412 ms,
GPU p95 from 4.143 to 4.492 ms and mean CPU render from 1.301 to 1.582 ms.
The walk includes rebuilding rows as the camera moves. It used the build
immediately before the perimeter fix. The final field run verified that
the fix left both interior captures unchanged.

## Reproduce

Run from the repository root with the published map, OSM vegetation, zombie
assets and a hardware display. The harness writes local PPM captures, raw
profiles, counters and metadata. The first camera in the combined file is
also used to derive the night forest controls.

```sh
.venv/bin/python tools/prepare_crops.py
cmake -S . -B build
cmake --build build --target benchmark_render_wins benchmark_zombie_crowd godollo_viewer -j4
dir=$(mktemp -d build/crop-run-XXXXXXXX)
cat tests/outdoor_views.txt tests/crop_views.txt > "$dir/views.txt"
for filter in field- all; do
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json "$dir/views.txt" shaders "$dir/$filter" 4 96 "$filter" \
    --compare-crops --distant-cache --building-appearance --world-shading-cache
  .venv/bin/python tools/summarize_render_benchmark.py "$dir/$filter"
done
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json "$dir/views.txt" shaders "$dir/fullhd" 4 96 field- \
  --compare-crops --1080p --distant-cache --building-appearance --world-shading-cache
.venv/bin/python tools/summarize_render_benchmark.py "$dir/fullhd"
./build/benchmark_zombie_crowd assets/zombies/models "$dir/open-100k"
.venv/bin/python tools/summarize_render_benchmark.py "$dir/open-100k"
cp build/godollo_viewer "$dir/"
for name in off1 on1 on2 off2; do
  flag=''
  case "$name" in on*) flag='--crops' ;; esac
  "$dir/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 600 \
    --windowed --resolution 1280x720 --time-of-day 12 --day-length 0 \
    --no-audio --no-zombies --no-doodads --spawn 1743.107 1625.182 \
    --benchmark-walk -149.983 --frame-profile "$dir/$name.csv" \
    --screenshot "$dir/$name.ppm" $flag > "$dir/$name.log" 2>&1
done
```

The [camera file](../../tests/crop_views.txt) records positions in viewer
X/Y/Z metres and angles in degrees. The map SHA-256 begins `b8226a9e5708`
and the prepared layer SHA-256 begins `23e9ab61c5df`.
