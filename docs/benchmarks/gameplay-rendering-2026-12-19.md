# Rendering while walking in Gödöllő

Two changes helped on a Radeon 660M. The renderer can now use adaptive
terrain colour when a few distant zombies draw first. In dense woodland it
can also reject hidden leaves before shading them. Neither changes actor
selection, simulation, collision, view distance or the camera depth format.

## Final gameplay results

These are complete walks with the original and final renderers in
separate launches. Times are milliseconds per frame. The last column
counts matched blocks with lower elapsed time.

| Route | Before | After | Change | GPU p95 before → after | Faster blocks |
| --- | ---: | ---: | ---: | ---: | ---: |
| Forest, 1080p | 8.151 | 6.018 | −26.2% | 11.369 → 9.382 | 12/12 |
| Clearing, 1080p | 5.362 | 4.425 | −17.5% | 8.174 → 7.562 | 10/12 |
| Light street, 1080p | 4.896 | 4.156 | −15.1% | 7.606 → 6.805 | 12/12 |
| Forest, 720p | 4.714 | 3.646 | −22.7% | 7.820 → 6.132 | 12/12 |

All 96 sampled depth images on the four walks matched. The ground
used half-size material shading on every timed forest and street frame
and on two-thirds of the clearing frames. In the final 1080p forest
and clearing captures the largest
channel changes were 7 and 1 out of 255. In the street capture 0.021%
of pixels changed by more than 8 levels, with a peak of 58 on ground
seen through a fence. These results describe the tested outdoor routes
on one integrated GPU. They do not predict gains in a packed crowd.

## What ran

The control was the Release renderer at `17c0c8d5`, using Mesa 24.2.8,
the published town, default graphics, a 1 km adaptive scenery cache,
1,000 parked vehicles and 1,152 birds. The hidden viewer ran at noon with
audio off and a fixed 1/60 s simulation step. The walks included the HUD,
AI, physics, streaming and rendering. Startup and the first 120 frames
were excluded.

Each walk had 12 blocks of 120 frames. The first 24 frames in each block
allowed for image checks and warmup. [GameplayWalk](../../src/gameplay_walk.hpp)
drains the GPU at the boundaries of the remaining 96 frames. The primary
number is the mean elapsed milliseconds per completed frame across those
1,152 frames. GPU p95 comes from separate asynchronous timestamps. It
includes scenery refreshes. Neither measure predicts displayed FPS with
VSync on.

The light routes used eight zombies placed ahead of the player. A local
benchmark copy of the viewer shifted only the placement centre by 54 m
forward and 9 m sideways at the initial yaw. This kept opaque actors in
view while allowing movement. The packed street used the ordinary
100-zombie spawn centred on the player. About 34 were visible and the
crowd limited travel to 4.7 m, compared with 46 m on the light street.
The same simulation blocks were compared within each route.

| Route | Spawn X, Z in metres | Initial yaw |
| --- | --- | ---: |
| Forest | 2354.35, −1250.22 | 180° |
| Clearing | 2991.82, −507.753 | −135° |
| Street | −526.465, 296.095 | −90° |

## Five experiments

The scratch viewer rotated treatments across launches so each treatment
saw each block once. Negative changes mean less time per frame.

| Experiment at 1920 × 1080 | Route | Control → trial (ms) | Change |
| --- | --- | ---: | ---: |
| Direct adaptive terrain | Light street | 4.883 → 4.160 | −14.8% |
| Direct adaptive terrain | Forest | 8.174 → 7.012 | −14.2% |
| Masked tree depth with bias | Forest | 8.174 → 7.165 | −12.3% |
| Both together | Forest | 8.174 → 5.997 | −26.6% |
| Masked tree depth with bias | Clearing | 5.357 → 4.961 | −7.4% |
| Wider scenery capture | Light street | 4.849 → 4.643 | −4.3% |
| Wider scenery capture | Forest | 8.215 → 7.903 | −3.8% |
| Opaque zombie depth with bias | Packed street | 4.851 → 4.481 | −7.6% |
| Shorter wall weathering range | Packed street | 4.932 → 4.993 | +1.2% |

**Ground.** The previous automatic order kept full-resolution ground as
soon as one opaque zombie drew early. The renderer now estimates their
combined screen fraction by projecting one square metre per actor and
adding those areas, including overlap. Below 10%, it can measure the
direct terrain draw with the [existing adaptive query](adaptive-terrain-2026-12-19.md).
The query counts the work this draw actually does, including ground
that roads or walls cover later. The same 20% and 12% thresholds select
half-size material shading. At 1280 × 720 this saved 11.2% in the forest
(4.731 → 4.202 ms). Keeping the original camera depth test against
actors avoids a second equal-depth draw over their feet. The smaller
material target can soften grass. Use `--terrain-material full` in the
standalone viewer for consistent full-resolution colour.

**Trees.** An initial equal-depth colour pass saved 19% in the forest
but changed 3 of 24 sampled colour images. Moving the preliminary depth
slightly away from the camera allows the ordinary strict comparison to
choose the original winner on ties. The revised tree-only trial matched
all 24 colour and depth samples on each of the forest and clearing walks.
The integrated version reuses the visible batches, vertex code, wind and
alpha masks for both draws. A separate depth program keeps a runtime
branch out of the normal colour shader. The extra pass is limited to live indexed
daylight views with at least 2,048 visible instances and at least 32
full-detail roots within 80 m. Counting full-detail instances alone
slowed the aerial view by 26% because some distant shrubs have no
billboard. Shadow maps, distant captures, the atlas, cached vegetation
and clipped forest views skip the extra pass.

**Held back.** A wider capture reduced forest refreshes from 300 to 96,
but used 50% more capture pixels and raised p95 CPU work from 14.52 to
15.61 ms. The packed street zombie pass broke even at 720p (3.005 →
3.008 ms) and GPU p95 rose from 4.80 to 5.55 ms. Fading wall detail
over 24–40 m instead of 48–100 m changed the street images and saved
no time. These three trials stayed outside the game.

## Fixed views and open crowd

The final renderer matched all 22 fixed map screenshots byte for byte.
Mean GPU time across those cameras went from 4.481 to 4.388 ms (−2.1%).
The three cameras using the extra tree pass averaged 13.0% less GPU time.
The other 19 averaged 1.1% more. The largest increase was 0.154 ms on
the fixed street camera. The two short rounds cannot establish a precise
cost for small changes, particularly on [shared CPU and GPU power](cpu-gpu-overlap-2026-10-22.txt).

| Fixed view at 1080p | Before GPU ms | After GPU ms | Tree draws before → after |
| --- | ---: | ---: | ---: |
| East forest | 6.940 | 6.136 | 9 → 18 |
| West forest | 7.235 | 6.098 | 9 → 18 |
| Old forest, unrestricted | 7.973 | 7.028 | 9 → 18 |
| Old forest, 100 m cutoff | 7.691 | 7.861 | 8 → 8 |
| Aerial forest | 6.278 | 6.368 | 5 → 5 |
| Clearing | 3.457 | 3.498 | 9 → 9 |
| Street | 3.284 | 3.438 | 6 → 6 |

The open control rendered 100,000 zombies, 10 draws and 6 million camera
triangles on every round. Mean completed frame time went from 5.302 to
5.088 ms. Neither optimisation targets this workload, so treat that
difference as run variation. The eight focused renderer tests also cover
coplanar tree masks with wind, distant cards, GL state, camera depth and
the transition between small and foreground actors.

## Repeating the checks

Use separate output directories and a consistent build for each revision.
The [fixed cameras](../../tests/terrain_material_views.txt) also produce
derived old-forest, town and night views. Each round warms up for 60
frames before collecting asynchronous GPU timestamps. The open crowd
control uses the standard six rounds.

```bash
cmake --build build --target godollo_viewer benchmark_render_wins benchmark_zombie_crowd -j6
mkdir -p build/benchmarks
out=$(mktemp -d build/benchmarks/gameplay-XXXXXXXX)
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json tests/terrain_material_views.txt shaders \
  "$out/map" 2 56 all --1080p --water --distant-cache --building-appearance --world-shading-cache
./build/benchmark_zombie_crowd assets/zombies/models "$out/open"
./build/godollo_viewer output/godollo.glb --hidden --fixed-step --frames 1560 \
  --windowed --resolution 1920x1080 --time-of-day 12 --day-length 0 --no-audio \
  --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 100 --zombie-radius 150 \
  --doodad-save "$out/props.json" --window-save "$out/windows.sav" \
  --frame-profile "$out/frames.csv" --screenshot "$out/street.ppm"
```

The last command runs the packed street with the current renderer.
Change the resolution to `1280x720` for the lower-resolution comparison.
For the light walks, use the route coordinates and yaw above and set
`--zombie-count 8`. In a scratch build of each revision, pass the following
placement centre to `loadZombieLayer` in the ordinary spawn branch of
[`main.cpp`](../../src/main.cpp). Keep the player spawn unchanged.

```cpp
const auto theta = glm::radians(*options.benchmarkWalkYaw);
const auto placement = center + glm::vec2(54 * std::cos(theta) - 9 * std::sin(theta),
                                          54 * std::sin(theta) + 9 * std::cos(theta));
```

Compare `WALK_BLOCK` times and positions and the two pre-HUD `WALK_SAMPLE`
hashes per block. The experiment switches and placement offset were local
to the measurement builds. Normal game launches use ordinary spawns.
