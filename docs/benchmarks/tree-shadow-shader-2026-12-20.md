# OpenGL 3.3 tree shadows on Radeon 660M

**Reuse the tree program for static shadow casters.** At 1280 × 720
with wind disabled, this reduced completed frame time by 11.0% at rest
in dense woods and 9.2% on a first-person walk. Changing weather already
uses the wind-enabled tree program. The tests with wind showed no
repeatable improvement. Turning off tree shadows skips this work entirely.

## What changed

Previously, static cards cast shadows using the general scene program.
[Tree shadow submission](../../src/renderer_shadows.cpp) now binds the
existing tree program for both sun and flashlight maps, including when
wind is compiled out. This program already knows that the geometry is
instanced, unlit and alpha masked. The [vertex](../../shaders/basic.vert)
and [fragment](../../shaders/basic.frag) shaders use the same shadow
switch for static and wind-animated instance records. The indexed camera
program, crop materials and GPU-selected depth program retain their
specializations. The change needs no new program, buffer or map data.

A separate depth-only program was also tested. It averaged 2.704 ms in
the two static interiors, compared with 2.688 ms for reuse. In the 100 m
old-forest view it changed two of 1,048,576 light-space depth values on
frame zero even though the camera screenshot matched. We dropped that
variant. All comparisons below use the shared program.

## OpenGL 3.3 map results

Times are milliseconds per completed frame. Each camera contributes the
median of its block means. Group rows weight each camera equally. The last
column counts pairs in which the shared program finished faster.

| Camera | Previous | Shared | Time change | Faster |
| --- | ---: | ---: | ---: | ---: |
| East forest | 2.966 | 2.670 | −10.0% | 6/6 |
| West forest | 3.072 | 2.705 | −11.9% | 6/6 |
| Both interiors, full turns | 3.154 | 2.888 | −8.4% | 8/8 |
| Both interiors, 1920 × 1080 | 5.359 | 5.081 | −5.2% | 12/12 |
| Both interiors, wind | 2.792 | 2.790 | −0.1% | 5/12 |
| Old forest, 100 m | 4.268 | 4.104 | −3.8% | 6/6 |
| Old forest, unrestricted | 3.393 | 3.101 | −8.6% | 6/6 |
| Clearing | 2.237 | 2.136 | −4.5% | 6/6 |
| Aerial | 3.348 | 3.308 | −1.2% | 4/6 |
| Five town views | 1.935 | 1.928 | −0.3% | 18/30 |
| Street, full turn | 2.050 | 2.031 | −0.9% | 4/4 |
| Night forest, flashlight shadows | 4.971 | 4.846 | −2.5% | 4/4 |
| Night town, flashlight shadows | 2.682 | 2.676 | −0.3% | 3/4 |

The map trials used a temporary build of the [render benchmark](../../tests/benchmark_render_wins.cpp)
with the [outdoor cameras](../../tests/outdoor_views.txt) and derived
old-forest and flashlight views. All programs were prepared before timing.
The three-program trials used all six orders. Two-program trials alternated
order. Each block warmed up for 60 frames, waited for the GPU, then
timed submission through the final GPU fence. Fixed views ran six pairs
of 80 frames, flashlight views four pairs of 64, and turns four pairs of
240 at 90°/s. Animation and scenery time advanced in 1/60 s steps.
Simulation, readbacks and presentation were outside these render timings.

The comparisons covered the camera image, camera depth and the complete
1024 × 1024 sun or flashlight depth target. The test read the light
target at the end of the caster pass during untimed replay. It checked
frames 0 and 3, plus frames 20 through 220 at 20-frame intervals on
turns. All 73 pairs of original and updated samples matched exactly, including
tree detail counts, triangles and sun casters.

## Viewer results

The integrated builds replayed the same [forest walk](../BENCHMARKS.md#first-person-gameplay-walk)
with ordinary collision, simulation and HUD. The two pairs for each
condition used opposite launch orders. Each launch settled for 120
frames, then ran four blocks of 24 warmup and 96 measured frames.
The camera traveled 15.39 m during the measured frames. These runs
omitted actors to keep the route unobstructed. All 32 color and depth
samples and four final screenshot pairs matched. The paired blocks also
agreed on camera position, distance, sun casters and scenery-cache activity.

| Forest walk | Previous | Shared | Time change | Faster blocks |
| --- | ---: | ---: | ---: | ---: |
| No wind | 3.340 ms | 3.031 ms | −9.2% | 8/8 |
| Full wind | 2.998 ms | 3.006 ms | +0.3% | 4/8 |

The [open 100,000-zombie control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
took 5.008 ms per frame, the median of six 64-frame rounds. Each round
submitted all actors, ten draws and six million camera triangles. This
control contains no vegetation.

## OpenGL 4.3 retest

The [earlier GPU selection trial](dense-forest-gpu-2026-12-20.md) showed
a 7.9% saving without wind when static CPU-selected trees used the general
scene shader for shadows. Comparing both paths in one OpenGL 4.3 context,
the two windless forest interiors averaged 2.788 ms with CPU selection
and 2.851 ms with GPU selection (+2.2%). GPU selection was active for
every timed adaptive frame and lost all 12 pairs. Color, depth and tree
counts matched. Keep the CPU selector as the default.

## Repeat the viewer check

Hardware was a Ryzen 5 7535HS with integrated Radeon 660M on Linux,
Mesa 24.2.8 radeonsi, Release builds. The map used nearest-filtered
polygonal cards, full terrain materials, building appearance, world
shading cache, terrain horizon and sun receiver culling, and the 1 km
scenery cache. Tests used 1280 × 720 unless marked otherwise.

Use separate built executables and matching shader directories from
before and after the change. The example uses two source directories
named by `BEFORE` and `AFTER`. Run from the project root on Mesa with
an accessible hardware display. Add `--tree-wind` to both builds for
the second condition.

```bash
mkdir -p build/benchmarks
run=$(mktemp -d build/benchmarks/tree-shadow-XXXXXXXX)
for source in "$BEFORE" "$AFTER"; do
  cmake --build "$source/build" --target godollo_viewer -j4
done
for name in old1 shared1 shared2 old2; do
  source=$AFTER
  if [[ $name == old* ]]; then source=$BEFORE; fi
  cp "$source/build/godollo_viewer" "$run/$name"
  MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 \
    "$run/$name" output/godollo.glb --shader-dir "$source/shaders" \
    --hidden --fixed-step --frames 600 --windowed --resolution 1280x720 \
    --time-of-day 13 --day-length 0 --no-weather --no-audio --no-zombies \
    --no-birds --no-dogs --distant-scene-cache --spawn 2354.35 -1250.22 \
    --benchmark-walk 180 --doodad-save "$run/$name.json" --window-save "$run/$name.sav" \
    --screenshot "$run/$name.ppm" > "$run/$name.log" 2>&1 || break
done
```
