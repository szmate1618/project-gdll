# Visibility buffer and opaque crowd shading

The viewer and multiplayer client now default to opaque forward shading
for eligible early daylight zombies. The standalone viewer retains the
original shader as `--no-opaque-crowd` and the triangle-ID experiment as
`--visibility-buffer`. These choices leave simulation, animation selection,
shadow casting and distant scenery refreshes unchanged.

## What the two passes do

Consider three actors in a line, farthest drawn first. The ordinary shader
may light the same pixel three times as each closer surface passes the depth
test. A GPU can already skip work when a closer surface was drawn first.

* `--visibility-buffer` writes the closest triangle's number into a 32-bit
  image at each covered pixel. The early draw keeps the scene's actual depth
  attachment. OpenGL transform feedback saves the three animated corners of
  every submitted triangle, including those later hidden. A fullscreen pass
  looks up the winning triangle, intersects the camera ray with it and
  interpolates the normal, palette coordinates and color. The ordinary
  daylight lighting and fog code then runs once per covered pixel. Buildings
  and other later draws can still cover that pixel.
* `--opaque-crowd` shades the same early list directly. The renderer already
  separated fading actors and wounds. The comparison shader also omits alpha
  tests, body stain patterns, forest clipping and inactive local lights. The
  GPU can reject hidden samples early without a separate ID image. A closer
  actor drawn last can still cause repeated lighting.

Both modes keep the usual draw order and fall back for night lighting,
active local lights, indoor sun occlusion and restricted forest views.
Masked materials and body stains still disqualify the whole triangle-ID
capture. The forward shader now handles these with
[ordered batches](mixed-crowd-shading-2026-12-13.md).
Fading and wounded actors keep their existing later passes. A scene
without early actors exercises neither experiment.

The ID version also requires a shared texture with matching filtering and
wrapping, or untextured materials. The ten shipped characters share a
palette. Reduced meshes can span multiple palette colors within a single
triangle, so the lookup uses interpolated UVs. The ID image costs 7.91 MiB
at 1920 × 1080. The corner stream costs 144 bytes per submitted triangle,
capped at 32 MiB or the device's texture buffer limit. The trial falls back
before drawing if the whole list cannot fit. No records cross back to the CPU.

## Reproducing the street walk

Use the same map, assets, display and saved graphics settings for all runs.
The command below isolates the executable from existing saved preferences.
Run the modes sequentially and inspect the active frame counts in the logs.

```bash
cmake --build build --target godollo_viewer -j4
mkdir -p build/benchmarks
suite=$(mktemp -d build/benchmarks/visibility-XXXXXXXX)
cp build/godollo_viewer "$suite/"
ln -s "$PWD/assets" "$suite/assets"
for mode in reference opaque-crowd visibility-buffer repeat; do
  flags=(--no-opaque-crowd)
  case "$mode" in
    opaque-crowd|visibility-buffer) flags=("--$mode") ;;
  esac
  run="$suite/$mode"
  "$suite/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 1080 \
    --resolution 1920x1080 --time-of-day 12 --day-length 0 --no-audio \
    --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 100 --zombie-radius 150 \
    --shader-dir shaders --no-world-shading-cache "${flags[@]}" --frame-profile "$run.csv" \
    --doodad-save "$run-doodads.json" --screenshot "$run.ppm" > "$run.log" 2>&1 || exit 1
done
```

## Results on a Radeon 660M

The tests used Mesa 24.2.8 and the Release build. Completed frame times
include simulation and GPU completion. Each walk reports the mean of eight
`WALK_BLOCK` times after settling for 120 frames and excluding 24 warmup
frames per 120-frame block. GPU timestamps cover the same timed rows of
the frame profile. CPU and GPU work can overlap.

| 1080p street walk | Completed ms/frame | GPU ms/frame | Matching scene colors | Matching depth |
| --- | ---: | ---: | ---: | ---: |
| Ordinary, first run | 6.345 | 5.673 | Reference | Reference |
| Opaque forward | 6.187 | 5.313 | 16/16 | 16/16 |
| Triangle IDs | 6.470 | 5.768 | 0/16 | 16/16 |
| Ordinary, repeat | 6.517 | 5.715 | 16/16 | 16/16 |

Both experiments ran on all 1,080 frames and submitted 67,877,618 triangles
through the early pass. Recording the animated triangle corners alone wrote
8.63 MiB per frame on average. Camera positions matched. Against the mean of the
two ordinary runs, opaque forward saved 0.381 ms of GPU time (6.7%) and
0.244 ms per completed frame (3.8%). It beat the corresponding reference
average in all eight GPU blocks and seven completed-frame blocks. Triangle
IDs cost an extra 0.074 ms on the GPU. Their completed time fell between
the two ordinary runs. This test gives no reason to switch to triangle IDs.

The scene comparisons use exact hashes before the HUD. A small change
anywhere fails a whole image. In the final 1920 × 1200 presentation capture
with triangle IDs, 22 pixels differed by more than one 8-bit color step,
with a maximum difference of six. The opaque forward capture and the
ordinary repeat each had one such pixel in the HUD area. Results here
apply to this route and GPU. A different crowd density or CPU load can
change the effect on completed frame time.

### Additional experiments

These were separate development measurements. The viewer switches above
are the two retained crowd experiments.

* **Crowd overlap.** An isolated 6 × 8 grid of 48 animated actors on a flat
  field used a fixed camera, no shadows or simulation and six alternating
  rounds. Each round warmed up for 16 frames and timed 96 frames through
  GPU completion. At 1.5 m and 720p the median went from 1.394 to 1.715 ms
  with triangle IDs. A preliminary opaque-only shader went from 1.399 to
  1.039 ms. A separate 8-byte buffer that stored palette coordinates,
  compressed normals and approximate distance went from 1.405 to 1.016 ms.
  This last approach is a compact form of deferred shading. It changes color
  and needs extra handling for untextured and nonstandard materials.
  The ID version also lost at 4 and 30 m and at all three 1080p distances.
* **Static terrain.** A separate map prototype read a permanent vertex
  table and existing index buffers, avoiding per-frame corner recording.
  It wrote terrain triangle IDs and used stencil to exclude pixels replaced
  by closer opaque buildings and roads. The mean across the shop, facade,
  industrial, road and street views rose from 2.080 to 2.283 ms. The road
  view alone went from 1.794 to 2.218 ms. The test used two 64-frame rounds
  of the 720p map benchmark with the distant cache enabled. Most differences
  were small, but 586 clearing pixels differed by more than one 8-bit level.
  The prototype also changed the depth attachment to include stencil, so
  these timings include that cost.

### Default rendering checks

The default build matched the original RGB captures in all 20 standard map
views and in the open-field 100,000-zombie control. The mean across map views
was 3.572 ms before and 3.603 ms after (one 32-frame round with the distant
cache). The open-field median went from 11.388 to 10.992 ms over six rounds,
with 100,000 actors and six million triangles each frame. These checks cover
the original benchmark path. Neither benchmark activates the early crowd,
so the timing variation does not measure a gain from either trial.
