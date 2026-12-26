# Game performance on Radeon 660M, 2026-12-26

**First check F12 → Graphics → Distant scenery.** The multiplayer profile
tested here had it disabled. Selecting **1000 m** with **Predict turns** on
and **Use texture atlas** off reduced mean completed frame time by **14–18%**
in three paired walks. New profiles already use this setting. On a dedicated
server with hundreds of moving ragdolls, try six physics workers on this CPU.
The [terrain follow-up](terrain-behind-trees-2026-12-26.md) measures the
change to nearby tree depth in the viewer and multiplayer renderer.

## What changed at 720p

These are milliseconds per completed frame with the multiplayer graphics
settings in the standalone viewer. The first three timings use **+Objects**
shadows. The last uses **Buildings** at 1000 m.

| Route | Disabled | 1000 m | 250 m | 1000 m, Buildings | Town draws/frame, disabled → 1000 m |
|---|---:|---:|---:|---:|---:|
| Street, 8 zombies | 4.97 | 4.20 | 4.17 | 3.46 | 110 → 72 |
| Street, 100 zombies | 4.95 | 4.25 | 4.07 | 3.79 | 112 → 73 |
| Forest, 8 zombies | 5.42 | 4.46 | 4.25 | 3.64 | 95 → 13 |

The 1000 m setting won all 24 paired blocks. Block medians went from
4.10 to 3.45, 4.78 to 4.22 and 5.04 to 4.11 ms respectively. Positions,
distances and visible actor counts matched. The first route covered 26.71 m.
Nearby actors limited the other two to 1.44 and 2.44 m. Those measure crowded
views with turns and little forward movement.

At 1000 m, 43 of 48 scene color samples and 45 depth samples matched
disabled caching exactly. At 250 m the counts fell to 20 and 16.
[Reusing distant color](../DISTANT_SCENE_CACHE.md) approximates parallax
and can briefly leave gaps on turns. The extra benefit at 250 m was small.
Buildings-only shadows visibly brightened the forest and actors and changed
all 48 color samples. Keep +Objects for the closest match.

Mean times in ms for disabled → 1000 m. CPU and GPU intervals overlap.
The last column includes the end-of-block wait for GPU completion in a
hidden window. There is no swap or VSync wait.

| Route | CPU simulation | CPU preparation | CPU render | GPU mean | GPU p95 / p99 | Presentation |
|---|---:|---:|---:|---:|---:|---:|
| Street, 8 | 0.93 → 0.91 | 1.15 → 1.16 | 2.55 → 1.73 | 4.31 → 3.66 | 7.15 / 22.34 → 6.70 / 14.81 | 0.26 → 0.38 |
| Street, 100 | 1.81 → 1.88 | 0.23 → 0.23 | 2.82 → 2.03 | 4.12 → 3.72 | 7.11 / 11.86 → 6.72 / 10.66 | 0.09 → 0.09 |
| Forest, 8 | 1.43 → 1.32 | 0.37 → 0.46 | 3.55 → 2.34 | 4.83 → 4.00 | 7.90 / 10.97 → 6.96 / 9.03 | 0.05 → 0.33 |

CPU work p95 fell on all three routes. Its p99 rose from 33.42 to 36.04 ms
on the lighter street and 11.13 to 13.24 ms in the forest. Diagnostic
timers found long waits in [frame profiling](../../src/frame_profile.cpp)
itself. These runs establish a throughput gain. Visible frame pacing and
input latency still need a separate test.

The unmodified viewer confirmed the gain with one launch per route and
setting, then a repeat in reverse order without CSV profiling. The 1000 m
cache won 23/24 blocks in each comparison. With profiling off, means went
from 4.88 to 4.31 ms on the lighter street, 5.78 to 3.80 ms in the crowd
and 5.28 to 4.34 ms in the forest. The larger crowd gain in separate
launches is a reason to treat the exact percentage as workload dependent.

### Rendering controls

The [outdoor cameras](../../tests/outdoor_views.txt) used three rounds of
48 frames per setting after 60 warmup frames per round. Among 20 fixed
views, the two forest interiors went from 4.36 to 3.21 and 3.96 to 3.19 ms,
the clearing from 2.78 to 1.89, aerial from 3.97 to 3.34 and town from
2.76 to 2.20. The 100 m old-forest view was unchanged at 3.68 ms. These
are renderer-only checks. Camera definitions matched, and live tree and
town draw counts changed with the cache as expected.

The [open crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submitted all 100,000 idle actors at LOD3 in 10 draws and 6 million triangles
per frame. The cache stayed inactive on this empty field even when enabled.
Captures were identical. Six 64-frame rounds per launch averaged 5.56 ms
disabled and 5.92 enabled. In reverse order the means were 5.72 enabled
and 5.81 disabled. The timing difference is inconclusive. In the first
control, median round means were 3.77 ms GPU, 5.20 CPU render and 0.005
CPU outside rendering.

## Terrain shading in woods

At 1080p, diagnostic GPU timestamps put vegetation and ground at 2.14 and
1.31 ms in the forest, 1.59 and 1.82 ms in the clearing. Each probe covered
384 timed frames. Drawing terrain depth first allows trees to cover pixels
before the expensive ground color pass. The [renderer](../../src/renderer_water.cpp)
already does this in some views. Drawing actors early can select direct shading
to preserve depth ties.

With the same full terrain material and 1000 m cache in both cases, the
unmodified viewer gave the following results. Each pair used six 96-frame
blocks. The two repeated routes reversed launch order.

| Route | Direct → deferred, ms/frame | Deferred faster | GPU mean, ms | GPU p95, ms |
|---|---:|---:|---:|---:|
| Forest | 5.800 → 5.355 | 12/12 | 5.48 → 5.08 | 8.30 → 7.98 |
| Street, 100 | 4.736 → 4.779 | 3/12 | 4.42 → 4.47 | 7.23 → 7.41 |
| Street, 8 | 5.098 → 5.075 | 4/6 | 4.82 → 4.77 | 7.72 → 7.39 |
| Clearing | 5.205 → 5.134 | 5/6 | 4.92 → 4.85 | 7.85 → 7.45 |

All 72 pre-HUD color and depth pairs matched. The forest saved 7.6% and
7.8% in separate runs. The crowded street lost 1.9% once and tied on repeat.
The [follow-up](terrain-behind-trees-2026-12-26.md) moves the existing
tree depth pass in dense woods and keeps the original terrain material
and [depth tests](../../src/renderer.cpp).

## Zombie collision queries

The [collision world](../../src/collision_world.cpp) now checks the
[shared physics world](../SIMULATION_QUERIES.md#capsule-contacts-with-movable-props)
once before searching props, ground items and vehicles. Only an empty
result skips the individual layers. The current layer poses, category
filters, contact order and first-blocker rules still apply. The test
includes the union of the box and vehicle capsule bounds because the
two calculations round the top coordinate differently.

### Release build comparison

| Fixed 60 Hz update | Mean, ms | p95, ms | p99, ms | Time saved |
|---|---:|---:|---:|---:|
| 1600 travelers | 1.464 → 1.292 | 2.44 → 2.21 | 2.79 → 2.55 | 11.8% |
| 53,000 actors, 1000 travelers, 450 activated | 2.455 → 2.244 | 3.37 → 3.18 | 3.91 → 3.69 | 8.6% |

Two launches per build and scenario used seed 42 on CPU 4. Each launch
ran four rounds of 976 measured ticks after 61 warmup ticks. Rounds 0 and
3 supplied the timings, giving 3904 samples per build and scenario. Round
means ranged from 1.42–1.49 to 1.28–1.30 ms in the horde and 2.40–2.50
to 2.14–2.32 ms in the mixed run. The two instrumented rounds confirmed
that the horde still averaged 1830.46 ground queries per tick. The two
individual box-layer searches per ground query fell to zero. With detailed
timers enabled, mean update time was 3.98 → 3.48 ms in the horde and
4.63 → 3.98 ms in the mixed scenario. The fixture loads vehicle placements
without spawning the server's cars, favoring empty queries. Near a possible
hit the extra overlap check costs time and saves no layer searches.

Routes, starting positions, final poses and quality CSVs matched byte for
byte. Per-tick movement, AI, crowd and navigation counters matched across
both builds. A separate local comparison fed 135,000 inputs to ground,
capsule and traveler queries. The results matched byte for byte, including
149,439 ordered contact callbacks, 8109 support hits and 51,060 blocked
segments. Cases included rotated compounds, large coordinates, moved and
held bodies, custom filter bits, aliased layers and different worlds. See
the [live object regressions](../../tests/test_ground_item_collision.cpp)
and [movement checks](../../tests/test_zombie_movement.cpp).

The [travel validator](../../tests/validate_zombie_travel.cpp) also ran
600 steps for all 1600 travelers. A temporary trace of foot positions,
support heights and maximum physical and padded contact depths matched
byte for byte across 960,000 samples. Both runs had zero physical
penetrations, crowd overlaps, speed violations or navmesh departures.
Both recorded one contact inside the 2 mm padding (actor 1319, frame 292)
and a maximum ground-height gap of 2.876 m (actor 1128, frame 404).

### Gameplay with the shared check

Mean milliseconds per frame on the same fixed-step routes, before → after.
The GPU and CPU overlap. Presentation includes the final GPU wait for each
hidden-window block. Each build supplied 1536 timed frames per route and
1536 finite GPU samples for the horde or 1534 for the street.

| Route | Completed | CPU simulation | CPU preparation | CPU render | GPU | Presentation |
|---|---:|---:|---:|---:|---:|---:|
| 1080p horde | 5.894 → 5.693 | 3.917 → 3.695 | 0.195 → 0.203 | 1.706 → 1.704 | 4.592 → 4.475 | 0.062 → 0.077 |
| 720p street, 100 | 4.555 → 4.413 | 2.056 → 2.046 | 0.281 → 0.228 | 2.077 → 2.062 | 3.909 → 3.741 | 0.127 → 0.068 |

With 1600 travelers offscreen, simulation time fell 5.7% (14/16 blocks)
and completed frame time fell 3.4% (11/16). Simulation p95/p99 went from
7.41/9.04 to 6.97/8.36 ms. The two launches averaged 5.85 and 5.94 ms per
completed frame before the change and 5.65 and 5.74 ms after.

The street averaged 43.6 visible zombies. Simulation improved in only
7/16 blocks and p95/p99 increased from 4.30/4.56 to 4.39/4.65 ms.
The street result is inconclusive given the variation in preparation,
GPU and presentation times. Both routes reproduced camera positions,
distances (30.67 m and 1.44 m), actor counts and all 48 paired pre-HUD
color and depth samples. The viewer reported no GL errors.

### Initial experiments

The original prototype rotated control, ground, contacts and both over
61-step blocks. The ground check alone saved 0.11–0.12 ms per update.
Both checks together won all 16 blocks in each scenario.
A separate parked-vehicle tile cache plus empty box checks saved just
2.6% in the horde and increased p99. Avoid the extra invalidation logic.

In four 1080p viewer walks with 1000 parked cars, 97.8% of the prototype
queries were empty. The 1600 travelers were offscreen. Over 16 paired
blocks per mode, simulation fell from 3.84 to 3.58 ms (p95 7.39 → 6.86,
p99 9.00 → 8.26). Completed frame time fell from 5.71 to 5.47 ms, with
12/16 wins. All runs matched camera positions, 30.67 m of motion, visible
counts and scene samples.

## Server physics

The [server fixture](../BENCHMARKS.md#server-ticks-with-active-ragdolls)
kept 600 ragdolls awake, with four stationary peers and 20 Hz replication.
Worker order was 4, 6, 6, 4. The automatic choice here is four including
the caller. Each run contributed ticks 121–360.

| Workers | Mean per run, ms/tick | Box3D mean, ms | Total p95 / p99, ms | Over 16.67 ms |
|---|---:|---:|---:|---:|
| 4 | 15.44, 15.93 | 6.76 | 16.55 / 17.16 | 18/480 |
| 6 | 14.40, 14.50 | 5.48 | 15.26 / 17.13 | 6/480 |

Awake counts, peer counts, poses, bytes and pose hashes agreed on all
360 ticks across runs. Six workers cut mean time by 1.23 ms and barely
changed p99. Test `GD_PHYSICS_WORKERS=6` for a dedicated server on
comparable hardware. Concurrent rendering, live sockets, pacing and
ordinary low-ragdoll play were outside this test.

## Reproduction

Base `b2fedf647776`, Linux, Ryzen 5 7535HS, Radeon 660M, Mesa 24.2.8,
OpenGL 4.6, GCC 14.2 Release (`-O3 -DNDEBUG`), nearest vegetation filtering.
The map SHA-256 was
`b84d6b2f57961a57b028faa76eed0833368c3a86038844b7cf794a7e349bd6d7`.
Both builds used the [movement benchmark](../../tests/benchmark_zombie_updates.cpp)
with a mutable model loader for the initial scene. The baseline predates
the shared overlap check. Stage probes, settings rotation and the initial
collision experiments used temporary builds.

Use the [fixed-step walk](../BENCHMARKS.md#first-person-gameplay-walk).
Exclude 120 settling frames and the first 24 of each 120-frame block.
Average `WALK_BLOCK` times, which include completion of 96 frames on the
GPU. For the settings table four launches rotated the four modes so each
occupied each block once, giving 768 timed frames per mode and route.
Percentiles use finite individual samples from the timed frames only.

```bash
cmake --build build -j4 --target godollo_viewer benchmark_render_wins \
  benchmark_zombie_crowd benchmark_server_ragdolls benchmark_zombie_updates \
  validate_zombie_travel
mkdir -p build/benchmarks
dir=$(mktemp -d build/benchmarks/game-check-XXXXXXXX)
mkdir -p "$dir/userdata"
cp build/godollo_viewer "$dir/"
cat > "$dir/userdata/settings.toml" <<'TOML'
schema_version = 1
[graphics]
fullscreen = true
render_resolution = "1280x720"
distant_scenery_meters = 0
shadow_casters = "objects"
skip_highest_detail = false
scenery_atlas = false
predictive_scenery = true
gpu_queue_limit = 0
world_shading_cache = true
ambient_occlusion = false
[audio]
volume = 0.5
TOML
measure_game_walk() {
  local name=$1
  shift
  "$dir/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 1080 \
    --windowed --resolution 1280x720 --time-of-day 12 --day-length 0 --no-audio \
    --zombie-radius 150 --doodad-save "$dir/$name.json" --window-save "$dir/$name.sav" \
    --screenshot "$dir/$name.ppm" "$@" > "$dir/$name.log" 2>&1
}
for mode in off on; do
  set --
  if [ "$mode" = on ]; then set -- --distant-scene-cache; fi
  measure_game_walk "light-$mode" --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 8 "$@"
  measure_game_walk "crowd-$mode" --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 100 "$@"
  measure_game_walk "forest-$mode" --spawn 2354.35 -1250.22 --benchmark-walk 180 --zombie-count 8 "$@"
done
grep '^WALK_BLOCK' "$dir"/*.log
```

For CPU/GPU intervals add `--frame-profile "$dir/$name.csv"`. For the
terrain comparison copy the viewer to a fresh directory without a settings
file, use 1920×1080, 840 frames and `--terrain-material full`, alternating
`--no-deferred-terrain` and `--deferred-terrain`. The clearing uses
`--spawn 2991.82 -507.753 --benchmark-walk -135 --zombie-count 8`.
The horde uses `--spawn 2258.579 2258.579 --benchmark-walk 45` with
`--scenario scenarios/test-horde/scenario.toml` in place of count and radius.
These 1080p runs used viewer startup defaults, including flashlight shadows
off. The saved 720p profile enabled them.

Run the controls one at a time in the same shell. Use fresh output
paths to repeat the crowd case in reverse order.

```bash
./build/benchmark_zombie_crowd assets/zombies/models "$dir/open"
./build/benchmark_zombie_crowd assets/zombies/models "$dir/open-cache" --distant-cache 1
for mode in off on; do
  set --
  if [ "$mode" = on ]; then set -- --distant-cache; fi
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json tests/outdoor_views.txt shaders "$dir/static-$mode" \
    3 48 all --throughput --building-appearance --world-shading-cache "$@"
done
for run in 4a 6a 6b 4b; do
  GD_PHYSICS_WORKERS=${run%?} ./build/multiplayer/benchmark_server_ragdolls \
    output/godollo.glb 600 "$dir/server-$run.csv"
done
taskset -c 4 ./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/test-horde/scenario.toml "$dir/horde" 2258.579 2258.579 optimized \
  --rounds 4 --steps 976 --warmup-steps 61
taskset -c 4 ./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/gray-scott-corridors/scenario.toml "$dir/mixed" -700 300 optimized \
  --activate-nearest 450 --rounds 4 --steps 976 --warmup-steps 61
./build/multiplayer/validate_zombie_travel output/godollo.glb \
  scenarios/test-horde/scenario.toml "$dir/validation" optimized 2258.579 2258.579
```

For the movement comparison use fresh output directories for each launch.
Run baseline, change, change, baseline for the horde. Reverse the two
builds for the mixed scenario. Compare `routes.csv`, `window-start.csv`,
`final-poses.bin` and `quality.csv` with `cmp`. Compare `cpu_update_ms`
only where `detailed` is zero.

For the collision walks, use a fresh directory **without** the settings
file above for each executable. Run the 1080-frame walk with frame profiling
and viewer defaults for both routes. Use the horde arguments above at
1920×1080 and the crowded street arguments at 1280×720. Alternate routes
with the horde first, using the same build order as the movement benchmarks
for the horde and the opposite order for the street.
