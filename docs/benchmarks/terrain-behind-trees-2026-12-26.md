# Terrain behind trees, 2026-12-26

Moving the existing nearby tree depth pass ahead of direct daylight terrain
reduced completed frame time by **9.8% and 11.0%** on two 1080p forest
walks with eight zombies. The gain held in both launch orders and through
full turns. All **194 paired scene samples** from the gameplay and map
benchmarks matched in color and depth. The clearing and street walks
were slightly slower on average.

## What changed

The [renderer](../../src/renderer.cpp) already shades deferred terrain
after drawing trees. Nearby actors can switch the renderer to direct
terrain, where the GPU used to shade ground before it knew which leaves
would hide it. In dense woods the [tree renderer](../../src/tree_renderer.cpp)
already draws nearby alpha-tested cards into depth before their color pass.
The default `shading` order now moves only that depth draw ahead of the
direct ground draw. Both draws reuse one tree selection, including the
same poses, wind and level of detail.

The existing bias puts the temporary leaf depth slightly farther away.
The original color draws still decide ties at roots, walls and actor feet.
Transparent holes still expose the ground. Sparse views gain no extra
passes. Adaptive coverage queries, half-resolution targets and deferred
terrain retain their previous order and inputs.

A separate 480-frame east forest run used `GL_FRAGMENT_SHADER_INVOCATIONS_ARB`
around just the direct terrain draw. Across 276 paired measured frames with
returned counters, terrain shader invocations fell from **903,043 to 518,623**
per frame (**42.6%**). Tree visibility, triangle counts and draw counts
matched throughout, with 25 tree calls per measured frame on average.
All 120 additional color and depth samples matched. These instrumented
runs are excluded from the timings below.

## First-person gameplay

Compared Release builds before (`73e57921`) and after on Linux with GCC
14.2 (`-O3 -DNDEBUG`), Ryzen 5 7535HS, integrated Radeon 660M, Mesa 24.2.8
and OpenGL 4.6. Both used the same generated map (SHA-256
`b84d6b2f57961a57b028faa76eed0833368c3a86038844b7cf794a7e349bd6d7`),
trees, forest patches and default 1,000 m adaptive scenery cache.
The viewer ran hidden with a fixed 60 Hz simulation, noon lighting,
no audio and a fresh settings directory. The windy route forced tree
wind with weather off.

Each route ran twice per build in opposite launch orders. After 120
settling frames, each block warmed up for 24 frames and measured 96
completed frames including the final GPU drain. East used eight blocks
per launch and the others used six. Distance is the sum of measured
travel per launch. Visible counts are means. Times are milliseconds
per completed frame. The final column counts paired blocks with lower
frame time after the change.

| Route, spawned | Travel | Visible | Before launches | After launches | Means before → after | Change | Faster blocks |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| East forest 1080p, 8 | 2.44 m | 7.54 | 5.931, 5.931 | 5.327, 5.377 | 5.931 → 5.352 | −9.8% | 16/16 |
| West forest 1080p, 8 | 17.18 m | 5.05 | 6.085, 6.094 | 5.457, 5.385 | 6.090 → 5.421 | −11.0% | 12/12 |
| Windy east 720p, 100 | 1.82 m | 48.77 | 4.121, 4.838 | 4.887, 4.016 | 4.479 → 4.452 | −0.6% | 6/12 |
| Street 1080p, 100 | 1.42 m | 43.00 | 4.674, 4.763 | 4.760, 4.746 | 4.718 → 4.753 | +0.7% | 5/12 |
| Clearing 1080p, 8 | 21.97 m | 3.89 | 5.113, 5.283 | 5.405, 5.190 | 5.198 → 5.298 | +1.9% | 5/12 |

CPU stages and asynchronous GPU times overlap. Presentation includes the
drain and skips swap in the hidden window. All values below are in ms
before → after. GPU percentiles use available samples only.

| Route | CPU simulation | CPU preparation | CPU render | Presentation | GPU mean / p95 / p99 | GPU samples |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| East | 1.224 → 1.261 | 1.720 → 1.099 | 2.175 → 2.253 | 0.788 → 0.718 | 5.633 / 8.65 / 10.55 → 5.060 / 8.00 / 10.01 | 1510 → 1518 |
| West | 1.197 → 1.210 | 2.082 → 1.589 | 1.901 → 1.887 | 0.894 → 0.721 | 5.767 / 8.47 / 12.83 → 5.144 / 8.01 / 13.44 | 1122 → 1117 |
| Windy | 1.880 → 1.916 | 0.181 → 0.189 | 2.357 → 2.292 | 0.049 → 0.042 | 3.975 / 7.75 / 12.12 → 3.890 / 7.77 / 11.29 | 1152 → 1152 |
| Street | 1.676 → 1.684 | 0.555 → 0.521 | 1.775 → 1.833 | 0.699 → 0.699 | 4.403 / 7.23 / 9.06 → 4.422 / 7.22 / 9.46 | 1146 → 1147 |
| Clearing | 0.977 → 0.986 | 1.670 → 1.700 | 1.797 → 1.870 | 0.728 → 0.727 | 4.932 / 7.87 / 10.91 → 5.029 / 7.88 / 11.71 | 1131 → 1125 |

GPU means fell by 0.57–0.62 ms in the two 1080p forests. West GPU p99
rose by 0.61 ms. CPU work p95/p99 fell from 9.81/14.61 to 8.86/12.33 ms
in the east and 9.97/29.45 to 8.59/28.25 ms in the west. Long frames
remain, especially during preparation in the west. The street and clearing
results changed direction between launch pairs.

The 720p crowd result is inconclusive, with a possible slowdown. To check
the large launch variation, a diagnostic build alternated the depth order
every 120 frames for ten blocks, reversing the starting order across four
launches. Each order covered 1,920 measured frames. All scene samples
matched. The existing pass ran on every measured frame. Moving it earlier
averaged 4.572 ms versus 4.457 ms (+2.6%) and was faster in two of ten
block positions. Mean GPU time rose from 3.923 to 3.969 ms and CPU
simulation from 1.920 to 1.971 ms. The two experiments disagree on the
sign of the change.

## Scene checks

- All 128 gameplay pairs matched at the pre-overlay color and depth
  checkpoints. Camera endpoints, distances, visible actors, cache refreshes
  and final tree and zombie geometry matched. One 96-frame block each
  varied in total town draws in the west (722–736) and clearing (3818–3820).
  The west baseline itself varied from 723 to 725.
- To check adaptive transitions independently of query timing, a separate
  diagnostic drained the GPU every frame and sampled every sixth frame
  plus each block end. All 126 pairs per route matched in color, depth
  and material resolution in both the west and clearing. The number of
  half-resolution frames and coverage queries also matched.
- Final screenshots include the [HUD](../../src/gui/hud.cpp), whose backdrop
  fades with presentation time. Small differences in the HUD reached two
  channel levels out of 255. Repeating the unchanged build also produced
  differences of one level. The scene comparisons above exclude overlays.
- The [tree depth test](../../tests/test_tree_depth_renderer.cpp) checks
  masked holes, a coplanar wall, fewer passing samples, unchanged tree
  submissions and exact color and depth with conventional 24-bit,
  conventional 32-bit and reversed 32-bit depth. The
  [actor test](../../tests/test_actor_eyesight.cpp) covers a near actor
  and the transition to adaptive shading. All 13 focused tests passed.
  No GL errors were observed.

## Map and open-field controls

The [outdoor cameras](../../tests/outdoor_views.txt) used the same binary
with `normal` and `shading` in alternating order, no distant cache and
1080p output. Each order warmed up for 60 frames, with two rounds of 48
measured frames for each fixed view and 240 for each full turn. All 40
fixed and 26 turning color and depth pairs matched. Geometry matched too.

| Camera | Normal ms | Shading ms |
| --- | ---: | ---: |
| East forest | 5.736 | 5.139 |
| West forest | 5.926 | 5.159 |
| Clearing | 4.393 | 4.314 |
| Unrestricted old forest | 6.562 | 5.759 |
| Mean of the 16 fixed views without an early pass | 5.379 | 5.365 |
| East forest turn | 5.524 | 4.879 |
| West forest turn | 5.734 | 5.094 |

The [100,000-zombie control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
has no trees. Four pairs of 720p launches alternated order, each with
six rounds of 64 frames. All 100,000 actors used LOD 3 in ten draws
and six million triangles. All four capture pairs matched. Frame time
rose from 5.912 to 5.991 ms (+1.3%, slower in three pairs). Launch
means ranged from 5.890–5.923 and 5.867–6.068 ms respectively.
Mean CPU simulation, preparation and render times were 0.00352, 0.00163
and 5.560 ms before and 0.00348, 0.00167 and 5.625 ms after.
GPU mean/p95/p99 went from 4.018/5.73/6.04 to 4.054/5.78/6.15 ms,
with 1,536 samples per build and no presentation. The early tree draw
never ran here. No performance claim extends to other GPUs, display
swap or multiplayer networking.

## Reproduce

From the repository root, build each revision separately with the same
Release configuration. Keep each executable in a new directory without a
saved graphics profile. Use fresh output names on each launch. Reverse
the order on repeat. See the [walk protocol](../BENCHMARKS.md#first-person-gameplay-walk)
for block timing and image hashes. The temporary shader counters and
synchronized diagnostic reads are excluded from these commands.

```bash
cmake --build build -j4 --target godollo_viewer benchmark_render_wins \
  benchmark_zombie_crowd test_tree_depth_renderer test_actor_eyesight
mkdir -p build/benchmarks
dir=$(mktemp -d build/benchmarks/tree-depth-XXXXXXXX)
cp build/godollo_viewer "$dir/"
measure_tree_walk() {
  local name=$1 size=$2 frames=$3
  shift 3
  "$dir/godollo_viewer" output/godollo.glb --windowed --hidden --fixed-step \
    --frames "$frames" --resolution "$size" --no-audio --day-length 0 \
    --time-of-day 12 --zombie-radius 150 --doodad-save "$dir/$name.json" \
    --window-save "$dir/$name.sav" --frame-profile "$dir/$name.csv" \
    --screenshot "$dir/$name.ppm" "$@" > "$dir/$name.log" 2>&1
}
measure_tree_walk east 1920x1080 1080 --spawn 2354.35 -1250.22 --benchmark-walk 180 --zombie-count 8
measure_tree_walk west 1920x1080 840 --spawn -2715.12 2366.71 --benchmark-walk -105 --zombie-count 8
measure_tree_walk windy 1280x720 840 --spawn 2354.35 -1250.22 --benchmark-walk 180 --zombie-count 100 --no-weather --tree-wind
measure_tree_walk street 1920x1080 840 --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 100
measure_tree_walk clearing 1920x1080 840 --spawn 2991.82 -507.753 --benchmark-walk -135 --zombie-count 8

./build/benchmark_zombie_crowd assets/zombies/models "$dir/crowd"
```

Run the map comparisons with the updated benchmark. The `early_tree_depth`
column in `terrain-order.csv` indicates whether nearby masks ran early.

```bash
measure_tree_map() {
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json tests/outdoor_views.txt shaders "$@" \
    --throughput --building-appearance --world-shading-cache --compare-terrain-shading --1080p
}
measure_tree_map "$dir/fixed" 2 48 all
measure_tree_map "$dir/turn" 2 240 trial-osm --turn
```
