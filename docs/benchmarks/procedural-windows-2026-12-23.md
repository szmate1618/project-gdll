# Procedural windows on the Gödöllő map

The OpenGL viewer and multiplayer client now use **36.81 MiB less GPU buffer
space** for the same map. Completed frame rates were effectively unchanged
on the Radeon 660M. All 28 fixed views matched the mesh renderer byte for
byte in RGB, with identical depth hashes and geometry counters.

## What changed

At upload, the [encoder](../../src/window_quads.cpp) replaces each eligible
pair of window triangles with a 36-byte record. It stores position bounds,
two normal components and the six original corner choices, including UVs.
The [vertex shader](../../shaders/window.vert) reconstructs the six vertices
in order. The sorted transparent pass preserves the original draw order,
materials, frame textures and building transforms.

If a primitive cannot be represented exactly, it keeps its original mesh.
Buildings with opened or broken leaves use the existing dynamic glass and
shard paths. This change leaves the asset, collision data, saves, networking
and Vulkan experiment untouched.

## GPU memory

The map supplied 269,619 openings across 9,818 window primitives. All fit.
The [benchmark](../../tests/benchmark_render_wins.cpp) reads `GL_BUFFER_SIZE`
before timing, counting each shared vertex and index buffer once. Subtracting
the two mesh totals isolates the displaced window geometry.

| Source geometry | Mesh bytes | Procedural bytes | Saving |
|---|---:|---:|---:|
| Other mesh data | 155,909,346 | 155,909,346 | 0 |
| Window geometry | 48,309,444 | 9,706,284 | 79.9% |
| Total | 204,218,790 | 165,615,630 | 18.9% |

This saves 38,603,160 bytes. The totals cover source scene buffers only.
They exclude textures, render targets, derived building batches, actors,
vegetation and streamed replacements.

As a separate check, Linux DRM allocations averaged 513.96 MiB for the mesh
runs and 470.73 MiB for procedural glass. We sampled `/proc/PID/fdinfo`
every 150 ms, summed VRAM, GTT and CPU memory once per DRM client and
averaged the two process medians for each mode. This broader figure includes
driver allocations and varies with sampling and allocation granularity.
The integrated GPU shares system memory. These figures overlap the buffer
counts above.

## Frame rates

Linux Release build, AMD Radeon 660M, Mesa 24.2.8 radeonsi, hidden 1280×720.
FPS is 1,000 divided by mean completed milliseconds per frame. The tests
wait for GPU completion and exclude display swaps.

| Fixed views | Mesh ms | Procedural ms | Mesh FPS | Procedural FPS | FPS change |
|---|---:|---:|---:|---:|---:|
| All 28 | 3.4709 | 3.4754 | 288.1 | 287.7 | −0.13% |
| 8 window close-ups and streets | 4.0532 | 4.0599 | 246.7 | 246.3 | −0.17% |
| 10 other town and road views | 2.6947 | 2.7048 | 371.1 | 369.7 | −0.37% |
| 10 forest, clearing and aerial views | 3.7813 | 3.7783 | 264.5 | 264.7 | +0.08% |

Four launches of the same benchmark used mesh, procedural, procedural and
mesh in that order. Each view ran three rounds with 60 warmup frames and
96 timed frames per round, or 16,128 timed frames per mode. Animation
advanced at 60 Hz. Building appearance and the world shading cache were on.
The fixed views omit simulation, the HUD and the distant scenery cache.
The four overall means were 3.4877, 3.4680, 3.4827 and 3.4542 ms. Reversing
the order reversed the small difference between adjacent runs.

### First-person gameplay

| Apartment street | Mesh ms | Procedural ms | Mesh FPS | Procedural FPS | FPS change |
|---|---:|---:|---:|---:|---:|
| Intact, no zombies | 3.8195 | 3.7861 | 261.8 | 264.1 | +0.88% |
| Intact, 100 zombies | 3.7387 | 3.7220 | 267.5 | 268.7 | +0.45% |
| 5,000 broken leaves, 100 zombies | 3.8515 | 3.8334 | 259.6 | 260.9 | +0.47% |

These are separate Release viewers built before the change at `3c71eaea`
and with procedural glass enabled. We ran each case four times in the same
order as the fixed views, reversing that order for the damaged case.
Each launch ran 120 settling frames and eight blocks of 24 warmup and 96
timed frames at a fixed 60 Hz simulation step. Timing includes simulation,
rendering and the HUD. All 16 pre-HUD RGBA and depth samples per launch,
camera positions, draw counts, cache activity and actor counts matched
within each case.

The unobstructed walk covered 30.76 m during timed frames. With zombies,
the player was quickly surrounded and covered 5.65 m. The damaged save
affected 41 buildings, including 1,302 broken leaves within 40 m of spawn.
The small gameplay differences are within 1% on this machine.

The [open 100,000-zombie control](../../tests/benchmark_zombie_crowd.cpp)
rendered 10 draws and 6 million triangles with an identical capture.
Six rounds of 64 frames averaged 209.8 FPS before and 213.5 FPS after.
This scene contains no windows, so the change here illustrates run-to-run
variation.

## Reproducing the comparison

Use the prepared map and a Release build. The map SHA-256 for these runs was
`b84d6b2f57961a57b028faa76eed0833368c3a86038844b7cf794a7e349bd6d7`.

```bash
cmake --build build --target benchmark_render_wins -j4
mkdir -p build/benchmarks
trial=$(mktemp -d build/benchmarks/procedural-windows-XXXXXXXX)
cat tests/outdoor_views.txt tests/window_views.txt > "$trial/views.txt"
for run in mesh1 procedural1 procedural2 mesh2
do
  set --
  case "$run" in mesh*) set -- --mesh-windows ;; esac
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json "$trial/views.txt" shaders "$trial/$run" \
    3 96 all --throughput --building-appearance --world-shading-cache "$@"
done
```

In each output directory add `scene_mesh_bytes` and `window_quad_bytes`
from `metadata.txt`. Compare the PPMs, `depth_sha256` entries and
`geometry.csv` before averaging `completed_ms_per_frame` in `throughput.csv`.

For gameplay, follow the [window fixture instructions](../BENCHMARKS.md#breakable-windows-and-settled-glass)
with a fresh copy of the viewer, window save and doodad path per launch.
Use `0.sav` or `5000.sav`, and pass `--no-zombies` in place of both zombie
options for the unobstructed walk. Average the third field of `WALK_BLOCK`.

```bash
"$dir/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 1080 \
  --windowed --resolution 1280x720 --no-audio --no-birds --time-of-day 13 --day-length 0 \
  --spawn -681 -357 --benchmark-walk -50 --zombie-count 100 --zombie-radius 100 \
  --doodad-save "$dir/doodads.json" --window-save "$dir/0.sav" --screenshot "$dir/frame.ppm"
./build/benchmark_zombie_crowd assets/zombies/models "$dir/crowd"
```
