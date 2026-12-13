# Compact surfaces for the live scene

The standalone viewer's `--surface-buffer` switch enables a daylight rendering
experiment. It replaces the default opaque zombie specialization.
Use it without `--opaque-crowd`, `--visibility-buffer` or `--world-shading-cache`.

Across both street routes and eleven active map views, the extra pass
increased average frame time. Halving the storage cost also failed to
produce a repeatable gain.

## What changes

The camera selects fully opaque, unwounded zombies and opaque dogs, then
draws them, the live opaque town (terrain, buildings, roads and water) and
opaque vehicle parts to one `RG32UI` image. Nearer fragments replace more
distant ones in the usual depth test. The depth texture is shared with the
scene and, when enabled, ambient occlusion. There is no triangle table or
per-frame copy of animated geometry.

Each screen pixel gets eight additional bytes. One 32-bit word stores
three 10-bit square-root encoded color channels, an unlit flag and a flag
for already shaded water. The second stores the two 10-bit coordinates of
an octahedral normal, 10 bits for actor saturation and two flags identifying
actors and detailed grass. The renderer evaluates base textures, wall
finishes, road detail and stains during rasterization. Water retains its
interpolated flow phases and reflections.

A fullscreen triangle reads depth and the winning record, reconstructs
world position, and applies lighting, shadows, fog, actor eyesight and
grass detail. A clear depth sample leaves the background alone. Vegetation,
interiors, glass, wounds, fading characters, other effects and the single
distant image keep their own passes. They can still cover those shaded
pixels. Night, local flashes, wet asphalt reflections, forest range clipping
and the enabled scenery atlas use the ordinary path. The switch leaves
simulation, animation rates and distant refresh policy unchanged.

At 1920 × 1080 the extra image occupies 15.8 MiB. Writing and reading
one record for every pixel would move 31.6 MiB per frame before depth,
overdraw, compression and caching. That is a size calculation. Actual
memory traffic was not measured.

## Method

The GPU was an integrated AMD Radeon 660M with Mesa 24.2.8. Timed runs
were sequential. Completed frame time includes waiting for queued GPU
work at the end of each timed block and excludes presentation. The
asynchronous GPU timer overlaps CPU work. Adding those two times would
double count part of the frame.

The 1080p street walk uses 1,080 fixed steps at 60 Hz. The averages exclude
the first 120 frames and the first 24 frames of each subsequent 120-frame
block. Each launch contributes eight equally weighted blocks. Each mode's
results are the mean across its launches. The camera positions and scene
depth hashes matched at all 16 checkpoints before the HUD. The final
1920 × 1200 screenshot includes the HUD.

## Street results

| Renderer | Launches | Completed ms/frame | GPU ms/frame | Mean absolute channel error out of 255 |
| --- | ---: | ---: | ---: | ---: |
| Ordinary | 3 | 6.327 | 5.669 | Reference |
| Eight-byte shared surface | 3 | 6.617 | 5.855 | 0.067 |
| Four-byte development variant | 2 | 6.421 | 5.676 | 0.889 |
| [Opaque forward crowd](visibility-buffer-2026-12-13.md) | 2 | 6.026 | 5.254 | Identical scene hashes |

With eight bytes, completed time increased by 4.6% and GPU time increased
by 3.3%. Individual ordinary runs ranged from 6.153 to 6.612 ms and
eight-byte runs from 6.582 to 6.668 ms. The smaller variant essentially
tied ordinary GPU time. The simpler forward shader for opaque characters
was fastest on this route. It preserved all 16 scene color hashes.

The eight-byte screenshot had 249 pixels with a channel error over one
level, 18 over four levels and a maximum error of 11 levels. The four-byte
test used a single `R32UI` image with square-root RGB565, two six-bit
normal coordinates, four flags, clamped color and default actor saturation.
It had 35,232 pixels over four levels and a maximum error of 14. Only
the eight-byte version is included in the viewer.

The [earlier crowd experiment](visibility-buffer-2026-12-13.md) deferred
the character palette lookup. A separate development run tried that
shortcut in the shared buffer as well. Textured actors stored two 15-bit
texture coordinates and assumed a single palette, ordinary tints and no
stains or alpha masks. Completed time was 6.456 ms and GPU time was
5.656 ms in one launch. This also showed no clear advantage over the
ordinary renderer.

### Submission and coverage

The regular log counts frames with submissions from all four groups. It
also reports specialized terrain and building batch draws, opaque vehicle
draws and actor triangles. These counters measure the draw list. A submitted
draw can be completely hidden.
On the crowded street all four groups submitted work on 1,080 of 1,080
frames, including 67,877,618 actor triangles in total. The camera submitted
two vehicle draws per frame.

A separate untimed instrumented run tagged the generating pass in the
unused saturation bits of non-actor records. It read back the record
and shared depth at frame 120, every 120 frames thereafter and three
frames after each checkpoint when available. Coverage is the share of
all 1080p pixels immediately before lighting. Later forward geometry
and the HUD can cover these samples. Readback is absent in timed runs.

| Route | Samples | Terrain | Buildings | Other town including roads | Vehicles | Characters | Clear depth |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Street | 17 | 10.61% | 16.54% | 0.76% | 0.00% | 50.73% | 21.37% |
| Parked cars | 11 | 7.29% | 3.92% | 12.90% | 0.99% | 43.31% | 31.60% |

No vehicle samples survived on the original street at the sampled times.
The second route starts near Szabadság út facing parked vehicles. It submitted
all four groups on all 720 frames. Nine of eleven samples had pixels
from every group, with vehicles reaching 1.88% of the screen. The
instrumented runs matched their timed counterparts at all sampled scene
color and depth checkpoints.

In two timed launches per mode on the parked-car route, completed time
rose from 5.774 to 6.002 ms (+3.9%) and GPU time from 5.230 to 5.320 ms.
Both runs used identical camera positions and matched the reference
depth hashes at all ten checkpoints. The final image had mean absolute
channel error 0.060, with 65 pixels exceeding four levels.

## Additional measurements

* **Map views.** The 20 cameras ran at 1280 × 720 with the distant cache
  enabled for two rounds of 64 frames after warmup. The figures average
  per-view medians across the eleven active views and two launches per
  renderer. The ordinary renderer
  took 3.232 ms and the shared buffer took 3.693 ms (+14.3%). Every
  active view got slower. The shop, facade, industrial, road and street
  subset went from 2.083 to 2.502 ms. Only 472 pixels across the eleven
  images changed by more than one level. The eight night views and one
  range-limited forest view used ordinary shading and matched exactly.
  With the switch off, all twenty images matched the pre-change binary.
  A separate four-byte run took 3.636 ms across the eleven active views
  (+12.5%) and also lost on every one.
* **Open field with 100,000 zombies.** The renderer submitted all six
  million camera triangles in ten draws in both modes. Standalone
  launches varied considerably, so the benchmark also ran six paired
  rounds with alternating order, 32 warmup frames and 64 measured
  frames per mode. Median completed time went from 12.656 to 12.474 ms.
  Each renderer won three rounds. The median of round-average GPU
  times went from 6.184 to 6.266 ms. The largest image difference was
  one color level. With CPU render time around 12 ms and no consistent
  winner, this case provides little evidence for a speedup.
* **Overlapping actors.** A separate development scene used 48 animated
  actors in a 6 × 8 grid on flat ground with no shadows or simulation.
  Six alternating rounds each warmed up for 16 frames and timed 96
  through GPU completion. At 1.5 m, median time rose from 1.367 to
  1.600 ms at 720p and from 2.504 to 2.893 ms at 1080p. At 4 m the
  1080p result was 2.073 to 2.587 ms. At 30 m it was 1.583 to 2.386 ms.
  The extra fullscreen work was most costly relative to the ordinary
  path with small, distant characters.

## Recommendation

Keep the shared buffer off by default. The depth test already rejects
many hidden fragments, particularly with nearby characters drawn early.
Base textures, wall finishes and road detail still cost work before
visibility is settled. A second pass then reads the winning surface and
depth even on screens with little overlap. These are plausible costs
behind the results. The measurements do not separate bandwidth from
shader execution time. The [forward zombie shader](world-space-shading-2026-12-13.md#opaque-zombie-shader)
subsequently became the gameplay default.

## Reproduce the retained modes

Run from the repository root with the generated map, prepared assets and
a hardware OpenGL display. The copy of the viewer starts with clean graphics
preferences. Each launch has its own output files.

```bash
cmake --build build --target godollo_viewer benchmark_render_wins benchmark_zombie_crowd -j4
mkdir -p build/benchmarks
suite=$(mktemp -d build/benchmarks/unified-surfaces-XXXXXXXX)
cp build/godollo_viewer "$suite/"
ln -s "$PWD/assets" "$suite/assets"
for mode in ordinary surface-buffer opaque-crowd; do
  flags=(--no-opaque-crowd)
  if [[ "$mode" != ordinary ]]; then flags=("--$mode"); fi
  run="$suite/$mode"
  "$suite/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 1080 \
    --resolution 1920x1080 --time-of-day 12 --day-length 0 --no-audio \
    --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 100 --zombie-radius 150 \
    --shader-dir shaders --no-world-shading-cache "${flags[@]}" --frame-profile "$run.csv" \
    --doodad-save "$run-doodads.json" --screenshot "$run.ppm" > "$run.log" 2>&1 || exit 1
  if [[ "$mode" != opaque-crowd ]]; then
    if [[ "$mode" == ordinary ]]; then flags=(); fi
    ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
      output/osm/forest_patches.json tests/outdoor_views.txt shaders "$run-map" \
      2 64 all --throughput --distant-cache "${flags[@]}" || exit 1
  fi
done
./build/benchmark_zombie_crowd assets/zombies/models "$suite/open" --compare-surfaces
```

For the parked-car route use `--frames 720`, `--spawn -766.7 64.9`
and `--benchmark-walk 151` in a fresh directory. Compare modes in reverse order
on repeat launches. Inspect `WALK_BLOCK`, `WALK_SAMPLE` and the final
submission summary in the logs. The map and open-field comparisons write
`throughput.csv` in their respective output directories.
