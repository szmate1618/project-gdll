# Dense forest GPU tree selection on Radeon 660M

**Keep CPU selection as the default.** Across two forest interiors at
1280 × 720, GPU selection reduced frame time by 7.9% with wind disabled.
With wind enabled it increased frame time by 3.0% at rest and 4.3% on
full turns. Changing weather normally uses the wind shaders. A separate
shadow shader test below explains why the wind setting matters.

The [OpenGL 3.3 follow-up](tree-shadow-shader-2026-12-20.md) changed
the default shadow shader for static trees. With that change, GPU tree
selection took 2.2% longer across the same two windless interiors.
The results below use the earlier baseline.

## What the viewer does

The standalone [viewer](../VIEWER.md) accepts `--gpu-trees`. It keeps
the OpenGL 3.3 context request. If the driver supplies OpenGL 4.3 or
higher and the map fits the buffer and dispatch limits, the viewer prepares
the [compute selector](../../src/gpu_trees.cpp) once. The benchmark map
has 181,385 instances. The extra 80-byte selection records alone occupy
13.8 MiB, plus space for IDs, block counts, scratch and commands. These
allocations persist in town too. The default and multiplayer paths skip these allocations.

The selector queries the existing patch and tree spatial indexes in a
96 m cube around the camera. It counts intersecting bounds from detailed
patches, including shrubs. The ordinary street tree group is excluded.
It enters GPU selection at 160 instances and returns to the CPU below
128. These are experimental cutoffs. The two interior cameras had about
250 instances in this region, the clearing about 23 and the five town
views zero in an initial scan. Counting in all directions keeps the
selection stable during turns. A first version based on the camera
frustum switched twice during each 360° turn.

In eligible daylight frames, the CPU rejects whole blocks. The
[compute shader](../../shaders/scenery_trees.comp) selects individual
instances, chooses full trees or side and top cards, preserves 8 m depth
bands, and fills indirect commands for the camera, masked depth pass and
sun. The same choice applies to distant captures. Switching only changes
the instance ID buffer bindings. There is no CPU readback to decide what
to draw. The viewer stays on the CPU for unsupported views and features.

## Completed render frames

These measurements use 1280 × 720 unless specified. Each camera contributes
the median of its block means in milliseconds per frame. Group figures weight
each camera equally. The last column gives the change in elapsed time.

| View | CPU | Adaptive | Change |
| --- | ---: | ---: | ---: |
| East forest, no wind | 2.971 | 2.770 | −6.8% |
| West forest, no wind | 3.093 | 2.817 | −8.9% |
| Old forest, 100 m, no wind | 4.251 | 4.184 | −1.6% |
| Old forest, unrestricted, no wind | 3.376 | 3.178 | −5.9% |
| East forest, wind | 2.682 | 2.802 | +4.5% |
| West forest, wind | 2.816 | 2.859 | +1.5% |
| Old forest, 100 m, wind | 4.078 | 4.215 | +3.4% |
| Old forest, unrestricted, wind | 3.109 | 3.214 | +3.4% |
| East forest, wind and turn | 2.834 | 2.966 | +4.7% |
| West forest, wind and turn | 2.937 | 3.054 | +4.0% |
| Leaving the forest, wind | 2.685 | 2.743 | +2.2% |
| Entering the forest, wind | 2.646 | 2.722 | +2.9% |
| Clearing, wind | 2.160 | 2.173 | +0.6% |
| Aerial, wind | 3.319 | 3.317 | −0.1% |
| Five town views, wind | 1.958 | 1.954 | −0.2% |
| Street, wind and turn | 2.043 | 2.043 | 0.0% |

GPU selection won 12 of 12 fixed interior pairs without wind, one of
12 with wind and zero of eight turns with wind. The fixed forest views
and turns used GPU selection throughout each adaptive block. The
clearing, aerial and town controls stayed on the CPU. Small differences
there include run-to-run variation and the density check.

Both [forest-edge routes](../../tests/dense_tree_views.txt) move east at
4 m/s at constant eye height. Each made exactly one switch in each of
four timed rounds. When leaving, 128 of 240 frames used GPU selection.
When entering, 179 of 240 did. Resetting the selector on each rewind
prevents an earlier pass through a route from affecting its starting state.

At 1920 × 1080 with wind, the fixed east and west views averaged
5.030 ms on the CPU path and 5.072 ms on the adaptive path (+0.8%).
GPU selection won three of 12 pairs.

## Isolating the shadow cost

The [earlier test](gpu-scenery-2026-12-20.md) compared complete rendering
paths. On the standard path, static trees cast shadows with the general
scene shader. Wind switches them to the dedicated tree program. The GPU
path uses the indexed tree depth shader in both cases. This means the
no-wind comparison changes both selection and the shadow shader.

Two temporary builds tested the same two fixed forest interiors with
six paired rounds each. At the time of this test, both changes were
confined to the temporary builds.

* With wind, keeping CPU shadow selection and moving only the camera
  passes to the GPU still increased mean frame time from 2.736 to 2.813 ms.
* Without wind, allowing the ordinary tree program to handle shadows
  on the CPU-selected path changed the result to 2.816 ms for CPU
  selection and 2.899 ms for GPU selection. This test enabled the
  `uShadowPass` uniform for non-indexed cards even without `TREE_WIND`
  and used the existing tree program in the shadow pass. Both interior
  screenshots matched the original CPU reference.

The no-wind gain disappeared with that change. This led to the focused
OpenGL 3.3 test linked above. These measurements do not separate the time of each
compute dispatch from the cost of the indirect draws.

## Standalone viewer

The [gameplay walk](../BENCHMARKS.md#first-person-gameplay-walk) used the
east forest at 1280 × 720, full wind and fixed midday lighting. Each pair
replayed the same 600 frames, once per selection mode. We reversed launch
order for the second pair. Each launch had 120 settling frames and four
blocks of 24 warmup plus 96 timed frames. The table gives mean milliseconds
per completed frame over eight blocks per mode. It includes simulation,
collision, rendering and the HUD. Hidden windows skipped presentation.

| Zombies | Distance in timed frames per launch | CPU | Adaptive | Change |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 15.39 m | 3.026 | 3.130 | +3.4% |
| 24 | 1.20 m | 3.326 | 3.466 | +4.2% |
| 100 | 0.87 m | 3.380 | 3.487 | +3.2% |

Nearby zombies blocked most of the movement on the two populated routes.
Only the first row represents an unobstructed walk. Compare modes within
a row. Each population produces a different camera path.

## Checks and measurement conditions

* All 107 map comparisons agreed exactly on RGB, depth, full trees, side
  and top billboards, triangle counts and sun casters. Of these, 62 paired
  a GPU-selected frame with a CPU-selected frame. The others checked CPU
  fallback. Fixed samples cover frames 0 and 3. Motion checks add frames
  20 through 220 at intervals of 20.
* Across the six viewer pairs, all 48 color and depth samples and all
  six final screenshots matched. Each block also matched on position,
  distance and visible zombies. The viewer fell back with OpenGL limited to
  3.3 and `--gpu-trees` requested. All eight sample pairs and the final
  screenshot on the unobstructed route matched the 4.3 CPU run.
* Nine focused tree, forest and occlusion tests passed with OpenGL 4.3.
  The forest renderer test passed again on 3.3. The unrestricted GPU
  scenery and tree card comparisons also passed smoke tests.
* The [100,000-zombie control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
  took 5.049 ms per frame on 3.3, the median of six 64-frame rounds.
  Every round submitted all 100,000 actors, ten draws and six million
  camera triangles. This open field has no trees.

Linux Release build on a Ryzen 5 7535HS with integrated Radeon 660M,
Mesa 24.2.8 radeonsi. Both selection modes shared the same OpenGL 4.3
context per map run. Fixed views ran six pairs of 80 frames. Turns and
drifts ran four pairs of 240 frames. Each block had 60 warmup frames and
an untimed GPU fence. The timed interval includes the density check,
submission and final completion fence. It excludes loading, readback,
simulation and presentation. The clock advances at a fixed 60 Hz. A turn
covers 360° at 90°/s. The trial uses default polygon cards, nearest tree
filtering, the 1 km distant cache, building appearance, world shading
cache, full-resolution terrain materials, horizon culling and sun receiver
culling. The measurements cover one GPU and driver.

## Reproduce

Run from the repository root with the prepared map and a hardware
display. The version overrides below apply to Mesa.

```bash
cmake --build build -j4 --target benchmark_render_wins benchmark_zombie_crowd godollo_viewer
mkdir -p build/benchmarks
run=$(mktemp -d build/benchmarks/dense-trees-XXXXXXXX)
head -4 tests/outdoor_views.txt > "$run/wood.txt"
tail -5 tests/outdoor_views.txt > "$run/town.txt"
sed -n '1p;2p;9p' tests/outdoor_views.txt > "$run/turn.txt"
map=(output/godollo.glb output/trees.instances.json output/osm/forest_patches.json)
options=(--throughput --compare-dense-trees --distant-cache --building-appearance --world-shading-cache)
(
  export MESA_GL_VERSION_OVERRIDE=4.3 MESA_GLSL_VERSION_OVERRIDE=430
  measure_forest() {
    local views=$1 out=$2
    shift 2
    ./build/benchmark_render_wins "${map[@]}" "$views" shaders "$run/$out" "$@" "${options[@]}"
  }
  measure_forest "$run/wood.txt" still 6 80 all
  measure_forest "$run/wood.txt" wind 6 80 all --tree-wind
  measure_forest "$run/town.txt" town 6 80 trial- --tree-wind
  measure_forest "$run/turn.txt" turn 4 240 trial- --turn --tree-wind
  measure_forest tests/dense_tree_views.txt edge 4 240 edge- --terrain-walk --tree-wind
  measure_forest "$run/wood.txt" high 6 80 trial-osm --tree-wind --1080p
)
MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 \
  ./build/benchmark_zombie_crowd assets/zombies/models "$run/crowd"
```

The viewer copy isolates built-in graphics defaults from saved preferences.
For the 24-zombie runs replace `--no-zombies` with
`--zombie-count 24 --zombie-radius 200`. For 100 use
`--zombie-count 100 --zombie-radius 100`. Give each population its own
directory. The populated runs used CPU, GPU, GPU, CPU order.

```bash
game=$(mktemp -d "$run/walk-XXXXXXXX")
cp build/godollo_viewer "$game/"
for name in gpu1 cpu1 cpu2 gpu2; do
  extra=()
  if [[ $name == gpu* ]]; then extra=(--gpu-trees); fi
  MESA_GL_VERSION_OVERRIDE=4.3 MESA_GLSL_VERSION_OVERRIDE=430 \
    "$game/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 600 \
    --windowed --resolution 1280x720 --time-of-day 13 --day-length 0 \
    --no-weather --tree-wind --no-audio --no-birds --no-dogs --distant-scene-cache \
    --doodad-save "$game/$name.json" --window-save "$game/$name.sav" \
    --screenshot "$game/$name.ppm" --spawn 2354.35 -1250.22 --benchmark-walk 180 \
    --no-zombies "${extra[@]}" > "$game/$name.log" 2>&1 || break
done
```
