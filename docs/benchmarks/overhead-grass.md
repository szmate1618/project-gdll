# Grass when looking down

The [terrain shader](../../shaders/basic.frag) formerly chose among 16 side
views using the horizontal direction to each fragment. Those directions
diverge around the point under the camera. Suppressing the blades at that
point left a soft centre surrounded by radial streaks.

The [baker](../../tools/bake_grass_views.cpp) now makes one additional
512 × 512 overhead tile of the same patch. The shader blends it in from
40° to 70° below the horizon, measured per fragment. Only this band needs
both samples. The overhead tile costs 0.33 MiB of BC5 storage with mipmaps
on top of the original 5.33 MiB. It stays resident across quality changes.
The existing [grass coverage and distance fade](../../assets/terrain/README.md#directional-grass)
still apply.

## Map cameras

The comparison starts with the directional renderer at `5c2c58bc`. Both versions use
the exact same side atlas. The machine had a Ryzen 5 7535HS, integrated
Radeon 660M and Mesa 24.2.8. Both builds used GCC 14.2, Release,
`-O3 -DNDEBUG`, 1920 × 1080, 3072 sun shadows, adaptive terrain and
nearest tree filtering. AO off means Baked Only and AO on means Full.
Startup and presentation are excluded.

Three close views exercise the new tile. Two use the clearing at world
X/Z (2991.82, −507.753), 1.7 m above the surface. One looks straight
down and one looks 55° down at yaw −135°. The third looks straight down
from 5 m at the roadside (−725, 255.2). The values below are milliseconds
per rendered frame across these three views, weighted equally.

| Detail | AO | GPU mean before → after | Paired change range | GPU p95 | GPU p99 | CPU submission mean |
| --- | --- | --- | --- | --- | --- | --- |
| Cached | Off | 2.438 → 2.464 | +0.017 to +0.045 | 2.701 → 2.693 | 2.721 → 2.707 | 0.238 → 0.268 |
| Cached | On | 6.484 → 6.420 | −0.309 to +0.063 | 6.911 → 6.925 | 6.952 → 7.033 | 0.377 → 0.437 |
| Full | Off | 2.542 → 2.560 | −0.0002 to +0.029 | 2.775 → 2.758 | 2.801 → 2.804 | 0.224 → 0.259 |
| Full | On | 6.631 → 6.521 | −0.360 to +0.100 | 7.034 → 6.977 | 7.102 → 7.012 | 0.392 → 0.365 |

Each camera and setting used four paired launches with alternating order.
Each launch warmed 32 frames per view and timed 40 with four asynchronous
`GL_TIME_ELAPSED` queries. CPU submission and GPU time overlap. The camera
benchmark excludes simulation and HUD. The 55° view with AO off added
0.037 ms on Cached and 0.030 ms on Full. AO-on results varied too much
between launches to establish a speedup.

The same runs included the roadside at 40 m, the grassy road, clearing,
close grass and town street. Cached with AO off additionally covered the
rest of the [map cameras](../../tests/terrain_material_views.txt) and both
old-forest ranges. Across all 17 cameras in that mode, the mean GPU time
went from 4.675 to 4.686 ms. Draw counts, terrain resolution and coverage
matched in all 6,560 paired frames. The 40 m image matched byte for byte
in every setting tested. Separate checks also matched at 80 m and with
Low at 5 m.

## Moving through the transition

To isolate the shader from variation between application launches, a
second test used two renderers in the same process, with identical textures
and either the previous or new shader. Both rendered the green plane from
[the ground detail benchmark](../../tests/benchmark_terrain_grass.cpp)
at native 1080p with one draw. The camera moved 2 cm east and 3 cm north
per frame at a height of 1.7 m while the view tilted from 40° to 70° down.
This tests a screen full of grass without game simulation or trees.

Each setting used ten pairs of 40 frames after 16 warmup frames per
sequence. The order alternated. Values are GPU milliseconds per frame.

| Detail | AO | Mean before → after | Paired change range | p95 | p99 |
| --- | --- | --- | --- | --- | --- |
| Cached | Off | 3.889 → 3.828 | −0.092 to −0.009 | 3.992 → 3.861 | 4.021 → 3.869 |
| Cached | On | 7.708 → 7.704 | −0.011 to +0.008 | 7.753 → 7.744 | 7.770 → 7.769 |
| Full | Off | 4.325 → 4.269 | −0.081 to −0.009 | 4.423 → 4.305 | 4.435 → 4.323 |
| Full | On | 8.181 → 8.180 | −0.011 to +0.015 | 8.222 → 8.218 | 8.235 → 8.232 |

On this plane, the new shader was slightly faster in all ten pairs with
AO off. That benefit did not carry over to the real map, which chose
half-resolution terrain for the three steep views. With AO enabled the
two shaders were within 0.005 ms of each other on average.

## Walking

The [fixed-step clearing walk](../BENCHMARKS.md#first-person-gameplay-walk)
used Cached at noon, two pairs in opposite order, 600 simulated frames per
launch and four timed blocks of 96 frames. This measures completed frames
including player movement and HUD, with audio, zombies and swaps disabled.
The normal walking camera looks mostly forward. Each launch covered
15.05 m in the timed blocks. Camera positions, draw and actor counts,
terrain and cache statistics and all sampled depth hashes matched.
Six of eight sampled colour images matched in each pair.

| AO | Before ms/frame | After ms/frame | FPS before → after | Paired changes in ms |
| --- | --- | --- | --- | --- |
| Off | 5.405 | 5.402 | 185.0 → 185.1 | −0.021, +0.015 |
| On | 7.914 | 7.952 | 126.4 → 125.8 | −0.001, +0.076 |

Use the matching executable, shaders and assets from each version.
Run from the repository root with a fresh destination for each launch.
Use `baked-only` and `full` for `ao`.

```bash
mkdir -p build/benchmarks
out=$(mktemp -d build/benchmarks/grass-walk-XXXXXXXX)
cp build/godollo_viewer "$out/"
ao=baked-only
"$out/godollo_viewer" output/godollo.glb --shader-dir "$PWD/shaders" \
  --hidden --fixed-step --frames 600 --windowed --resolution 1920x1080 \
  --time-of-day 12 --day-length 0 --no-audio --no-zombies \
  --spawn 2991.82 -507.753 --benchmark-walk -135 --cosmetic-detail cached \
  --ambient-occlusion "$ao" --sun-shadow-resolution 3072 \
  --doodad-save "$out/doodads.json" --window-save "$out/windows.json" \
  --screenshot "$out/end.ppm" > "$out/walk.log" 2>&1
```

## Open crowd control

The [standard 1280 × 720 case](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submitted 100,000 actors, ten crowd draws and six million crowd triangles
in each of 1,536 measured frames per build. Four pairs ran in alternating
order. Each launch measured six rounds of 64 frames. All paired screenshots
matched. The camera is well beyond the 21 m grass range.

Mean completed frame time went from 5.014 to 5.037 ms. The four paired
changes were +0.034, +0.112, +0.005 and −0.058 ms. The median round went
from 4.887 to 5.018 ms. Most of the median difference appeared in CPU
rendering. The variation between pairs makes attribution to grass uncertain.

| Stage | Median round mean in ms | Frame p95 in ms | Frame p99 in ms |
| --- | --- | --- | --- |
| CPU simulation | 0.0032 → 0.0033 | 0.0052 → 0.0052 | 0.0062 → 0.0058 |
| CPU preparation | 0.0015 → 0.0015 | 0.0020 → 0.0020 | 0.0024 → 0.0024 |
| CPU rendering | 4.616 → 4.722 | 6.217 → 6.779 | 8.774 → 8.483 |
| GPU | 3.110 → 3.127 | 4.357 → 4.340 | 4.681 → 4.563 |

The stress test excludes presentation. The fixed camera and tilt timings
used local measurement harnesses. The [tracked terrain benchmark](../BENCHMARKS.md#ground-detail-cost)
compares all ground detail on and off and therefore measures a wider set
of effects.
