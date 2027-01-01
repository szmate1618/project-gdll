# Standard rendering benchmarks

Benchmark **source code is tracked in Git** under `tests/benchmark_*.cpp`, with
optional CMake targets. `tools/summarize_render_benchmark.py` is the tracked,
dependency-free CSV report generator. Run commands from the repository root.
These programs are opt-in experiments, not timing assertions in CTest.
The CMake targets require `GD_VIEWER` and `BUILD_TESTING` (enabled by default).

The [game performance investigation](benchmarks/game-performance-2026-12-26.md)
compares distant scenery settings, terrain shading order, zombie collision
queries and server physics worker counts on the same machine.

The [affine transform measurements](benchmarks/affine-transforms-2026-12-26.md)
cover fixed-step walks, pistol shots, the open crowd and the
`benchmark_actor_transforms` CPU benchmark for hit queries and ragdoll skinning.
The [bone transform breakdown](benchmarks/affine-breakdown-2026-12-26.md)
separates reuse from faster multiplication and compares packed 4×3
storage with the current 4×4 layout.
The [first-shot investigation](benchmarks/first-shot-2026-12-26.md) follows
the stall on the first pistol shot through the daylight and actor shaders.
The [combat follow-up](benchmarks/combat-hitches-2026-12-26.md) measures
the first stained actor, severed mesh and open wound in the same replay,
including the cost of preparing those draws during loading.
The [first wind gust](benchmarks/wind-debris-2026-12-27.md) explains the
later frame 874 stall, benchmark readbacks and variation between launches.
The [nearby crowd depth pass](benchmarks/crowd-depth-2026-12-27.md) explains
the earlier street and forest hitches and measures them with instant replay on.
The [first flashlight shadow](benchmarks/flashlight-casters-2026-12-30.md)
compares the house, truck and sunset routes when multiplayer starts with
dormant zombies. It measures the loading cost separately from gameplay.
The [painted town comparison](benchmarks/merged-rendering-2026-12-27.md)
measures the merged renderer against master at matched and default shadow
resolutions with ambient occlusion off and on.
The [outdoor lighting comparison](benchmarks/outdoor-light-2026-12-27.md)
measures the cost of the new palette and haze in daylight and at dusk,
with Cached detail and 3072 shadows held fixed.
The [canopy lighting comparison](benchmarks/canopy-light-2026-12-27.md)
measures the subsequent foliage, ground, sky and haze changes on five
gameplay routes and isolates tree shading with six fixed cameras.
The [foliage detail comparison](benchmarks/foliage-detail-2026-12-27.md)
measures the optimized tree masks and all four Cosmetic detail levels
against that preview, including RGB and depth checks.
The [residential lane comparison](benchmarks/residential-lane-2026-12-27.md)
checks the first furniture draw, wall overdraw and long frames during the
same walk with ambient occlusion off and on.
The [daylight tree shader comparison](benchmarks/daylight-trees-2026-12-27.md)
measures Cosmetic detail Off at 1080p with 1024 and 3072 sun shadows
and ambient occlusion off and on.
The [Cached and Full comparison](benchmarks/daylight-tree-detail-2026-12-28.md)
repeats those settings with canopy shading and checks the rendered colours
and depth against the general tree shader.
The [daylight tree weather and lighting trials](benchmarks/daylight-tree-weather-2026-12-30.md)
measure Low detail, changing weather, extra lights and a separate experiment
with cached wall and ground materials.
The [distant wall lighting comparison](benchmarks/distant-wall-normals-2026-12-28.md)
measures frame times, load time and GPU storage on the Máriabesnyő wheat
field and Gödöllő town routes with ambient occlusion off and on. It covers
both the shading fix and the compact building buffers.

The [Clang, ThinLTO and profile-guided optimization measurements](benchmarks/clang-thinlto-2026-12-19.md)
cover the street walks, first frame, open crowd, CPU visibility, multiplayer
ticks and viewer link times. See [the build instructions](VIEWER.md#optional-cached-thinlto-on-linux)
to enable cached ThinLTO or [train a Linux distribution profile](VIEWER.md#linux-distribution-with-thinlto-and-pgo).
The [LLVM BOLT comparison](benchmarks/bolt-2026-12-28.md) measures the
additional effect of reordering the linked ThinLTO + PGO binaries on the
same workloads and a forest walk excluded from training.

Vegetation now defaults to nearest texels and nearest mip levels, including
shadow alpha masks. Record the filtering mode when comparing new runs with
historical results. For authored filtering, benchmark harnesses can call
`Renderer::setTreeNearestFiltering(false)`; the game uses
`--no-tree-nearest-filtering`.

Raw timings, screenshots and generated reports belong under
`build/benchmarks/<case-or-run-name>/`, which is ignored by Git. Older local
results remain in `build/forest_perf/`, `build/hiz_perf_final/` and
`build/undergrowth-*.csv`; several older one-off forest harnesses exist only in
`build/forest_perf/` and are not tracked. Do not delete those historical artifacts.

For renderer optimizations, retain the applicable map views (forest interiors,
100 m old-forest cutoff, clearing, aerial and town) **and run the open 100,000-zombie
case below**. A claim about typical gameplay should additionally use a repeatable
gameplay route, with the same AI/physics/audio workload before and after.

The [crowd and interior experiments](benchmarks/crowd-and-interiors-2026-12-19.md)
compare multiplayer activation, behavior lookup, visibility flags, displayed
pose storage and the cost of streaming six interiors. The
[navigation comparison](benchmarks/crowd-and-interiors-2026-12-19.md#integrated-navigation)
isolates the effect of waypoint and wall checks on first entry.

## Server ticks with active ragdolls

The [December Box3D upgrade](benchmarks/box3d-december-2026-12-30.md)
compares the two solver revisions, including pose repeatability, mesh memory
and changes in melee settling time.

The [Box3D comparison](benchmarks/box3d-server-2026-12-19.md) measures the
authority with four stationary players and sustained ragdoll motion. The
[follow-up](benchmarks/ragdoll-followup-2026-12-19.md) compares four and
six workers with up to 800 active ragdolls, including shared pose encoding.
Build with `GD_MULTIPLAYER` and `BUILD_TESTING` enabled. Use a fresh CSV per run.

```bash
cmake --build build --target benchmark_server_ragdolls -j4
mkdir -p build/benchmarks
dir=$(mktemp -d build/benchmarks/ragdolls-XXXXXXXX)
for workers in 1 2 4 6; do
  GD_PHYSICS_WORKERS=$workers ./build/multiplayer/benchmark_server_ragdolls \
    output/godollo.glb 200 "$dir/200-$workers.csv"
done
```

Replace 200 with the desired count, including 0 for an idle control.
Omit `GD_PHYSICS_WORKERS` to test the automatic worker count. Each run
knocks down the outdoor population and applies a staggered torso impulse
to each rig every 30 ticks. Sleep and continuous collision remain enabled.
Check `awake_ragdolls` and compare `pose_sha256`, `poses` and `bytes` for
matching ticks across runs with the same population.

Use ticks 121–360 for timing. `total_ms` covers command submission,
`World::step` and scheduled snapshot and pose encoding with immediate
receipts. `box3d_ms` is part of `simulation_ms`. The benchmark excludes
map loading, setup, fixture impulses, pose hashing, sockets and pacing.
For Box3D's individual stage timers, configure with
`-DGD_BOX3D_DETAILED_PROFILE=ON` and rebuild. The default `OFF` retains
`box3d_ms`. Use the same setting when comparing worker counts.

The [torso rope benchmark](benchmarks/zombie-torso-chain-2026-12-23.md)
measures the cost of five linked segments and four ball joints per opened
torso, including the effect on multiplayer snapshots.

## Breakable windows and settled glass

The [window benchmarks](benchmarks/window-caches-2026-12-18.md) compare
the [original window implementation](benchmarks/window-cost-2026-12-18.md)
with cached collision, settled glass and simpler zombie movement on a dense
apartment street. They also cover the open 100,000-zombie control,
four simulated multiplayer clients and the cost of loading the same
interiors through doors or windows. The [interior loading follow-up](benchmarks/interior-loading-2026-12-18.md)
measures the current placement distance and initial settling sounds with
100,000 zombies on the same street. The [snapshot comparison](benchmarks/snapshot-scheduling-2026-12-18.md)
separates the cost of selecting zombies from the effect of spreading
four players' updates across three ticks.
The optional target requires `GD_MULTIPLAYER`.
Use a fresh output directory for each fixture set. Copying the viewer there
keeps graphics preferences beside the regular executable out of the comparison.

```bash
cmake -S . -B build
cmake --build build --target benchmark_windows godollo_viewer -j4
dir=build/benchmarks/window-cost
./build/multiplayer/benchmark_windows fixtures output/godollo.glb "$dir"
cp build/godollo_viewer "$dir/"
"$dir/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 360 \
  --resolution 1280x720 --no-audio --no-birds --time-of-day 13 --day-length 0 \
  --spawn -681 -357 --benchmark-walk -50 --zombie-count 100 --zombie-radius 100 \
  --doodad-save "$dir/doodads.json" --window-save "$dir/5000.sav" \
  --frame-profile "$dir/walk.csv"
./build/multiplayer/benchmark_windows server output/godollo.glb \
  "$dir/5000.sav" 100 "$dir/server.csv"
```

Swap in `0.sav`, `1.sav`, `50.sav`, `500.sav` or `far.sav` (5,000 distant
leaves). For the large town population, pass `--zombie-count 100000` and
`--zombie-radius 1000` to the viewer and `100000` to the server benchmark.
For a clear walk, replace both viewer zombie arguments with `--no-zombies`.
Use distinct CSV paths. The walk fixes the furnishing seed to match the server. Average
the third field of the two `WALK_BLOCK` lines for completed ms/frame, then
divide 1,000 by that mean for FPS. On the server, keep the first 120 ticks
separate for loading and initial replication. Average `total_ms` over ticks
121–360. The CSV counts encoded bytes across all four peers before transport.
The `server` mode uses the live three-slot snapshot schedule with a fixed
clock. Use `server-batched` with the same arguments and a new CSV path to
send all four updates every third tick with the same visibility code.
The `peers_sent` column records the number of snapshots built on each tick.
Both modes send 320 snapshots during the measured 240 ticks. Compare mean
and p95 tick costs, and count ticks over 16.67 ms.
The `boxes` column counts ordinary crates. `ground_items` includes furniture,
loose objects and the initial items already present on an intact street.
Compare it with the intact run to isolate the items added by furnishing.
In the current build, the street spawn loads structures through the broken
windows but stays beyond the 3 m furnishing distance. Repeat the walk with
`--spawn -687 -357` to test a closer approach. Give each run its own copy
of the window save if changing the state of any panes.

To [measure interior loading](benchmarks/crowd-and-interiors-2026-12-19.md#reusing-walking-spaces-during-streaming)
without rendering or simulating a crowd, copy the freshly generated fixture
and run the CPU benchmark from the same directory as the commands above.

```bash
cp "$dir/5000.sav" "$dir/interiors.sav"
./build/multiplayer/benchmark_windows interiors output/godollo.glb \
  "$dir/interiors.sav" "$dir/interiors.csv"
```

Each launch times one initial `FloorplanLayer::update` and five returns
after full eviction. Map loading, eviction and graph fingerprinting are
outside the timer. Compare `interiors` and `graph_sha256` between builds
before comparing `update_ms`. The benchmark also checks that the graph
stays identical across reloads within each run.

Radial placement fills the nearest safe positions first. Raising
`--zombie-radius` alone can leave those positions unchanged. To spread the
same population across the map, use the same viewer command and replace
both zombie arguments with `--scenario "$dir/spread.toml"`. Keep the player
spawn and walk arguments. Repeat with `count = 10000` for the smaller case.

```toml
version = 9
seed = 42

[zombies.residents]
count = 100000
movement = "idle"
```

## Crop field cost

The [packaged foliage comparison](benchmarks/packaged-foliage-2026-12-22.md)
measures the complete layer at 720p and 1080p across 14 fixed views and
six moving paths, with the original trees, forests and water present.

The [mapped cover comparison](benchmarks/plant-cover-2026-12-18.md) uses
[reed, hedge and shrub cameras](../tests/cover_views.txt). Pass `--water` to
load the published water surfaces and graded banks before vegetation.

`--compare-scrub-clumps` rotates three modes through the same cameras with
adaptive terrain shading. It compares the bare scene, individual shrubs
and distant clumps. Both shrub modes use the default daylight shader.
The [scrub comparison](benchmarks/scrub-clumps-2026-12-19.md)
adds [three distant views](../tests/scrub_views.txt) and a moving pass.

`--compare-scrub-near` alternates the original and default daylight shaders
over [five close views](../tests/scrub_near_views.txt). Adding
`--compare-scrub-clumps` to that command holds the distant clumps on
for both modes. The [near scrub measurements](benchmarks/near-scrub-2026-12-19.md)
include fixed views, movement and the standalone viewer.

The [OpenGL 3.3 vegetation trials](benchmarks/plant-silhouettes-2026-12-20.md)
measure tighter geometry for mapped scrub, field rows, reeds, hedges and
distant trees, a distance cutoff for forest shrub outlines and a smaller
grass candidate list.

`benchmark_render_wins --compare-crops` alternates the optional layer off
and on at the same poses. The [field cameras](../tests/crop_views.txt)
cover the rows, field edge, distant columns and overhead view. See the
[commands, walk and measurements](benchmarks/crop-fields-2026-12-18.md).
With the same inputs, `--compare-vegetation-cache` keeps crops enabled and
cycles live rendering and 10, 15 and 20 m vegetation caches. It checks full
colour and depth on both refresh and reuse in the first round. See the
[overdraw and cache trials](benchmarks/crop-overdraw-2026-12-18.md).

## Forests and buildings before terrain

`benchmark_render_wins --compare-terrain-order` rotates through the previous
`normal` order and five ways to draw objects before terrain. Use six rounds to
sample each order in every timing slot. In a separate run, use
`--compare-terrain-shading --distant-cache` to alternate between the
original `normal` baseline and the current `shading` default.
Omit `--distant-cache` to test [early tree depth with direct terrain](benchmarks/terrain-behind-trees-2026-12-26.md).
The `early_tree_depth` column marks frames that moved nearby leaf masks.
The benchmark writes colour and depth comparisons to `terrain-order.csv`
for two frames of each view, including capture and reuse when the scenery
cache is active. With `--turn --throughput` it also samples eleven more
headings spaced 30 degrees apart. The [report and commands](benchmarks/terrain-order-2026-12-18.md) combine
the [outdoor cameras](../tests/outdoor_views.txt) with [overhead and
angled views](../tests/terrain_order_views.txt).

## Adaptive terrain shading

`benchmark_render_wins --compare-adaptive-terrain` rotates full, half and
adaptive ground colour across the [daylight cameras](../tests/terrain_material_views.txt).
Use three rounds with `--distant-cache` to exercise the live pass.
`--water` loads the published water companion. Add `--terrain-walk` to move
east at 4 m/s or `--terrain-sweep` to tilt up and back. The benchmark
records visible terrain and shading decisions in `coverage.csv` and checks
full-resolution depth at the starting pose on two frames per view.
Other comparison modes in this harness hold terrain at full resolution
to isolate their changes. See the [commands and results](benchmarks/adaptive-terrain-2026-12-19.md).

The [gameplay rendering trials](benchmarks/gameplay-rendering-2026-12-19.md)
measure adaptive ground colour with early actors, a masked tree depth pass,
crowd depth, wider scenery captures and simpler wall shading on moving routes.

## Ground detail cost

`benchmark_terrain_grass` compares all [ground detail](../assets/terrain/README.md)
disabled/enabled using the same scene and camera. The `ground-detail-v3`
case includes surface shading, road shoulders and directional grass. Warmup excludes
the initial field capture, and the stationary camera never triggers a refresh.
The benchmark alternates order across four rounds, measures 64 frames per
mode after warmup, and collects asynchronous GPU queries with at most four
renders in flight. CPU timing excludes query draining and presentation. It
writes per-frame `samples.csv`, camera/GPU metadata and `off.ppm` / `on.ppm`.
The synthetic view is a nearby green field. Map views include town geometry and
shadows but omit trees, actors and simulation. The grass lookup runs in the
terrain draw, so the two modes can have identical draw counts.

```bash
cmake --build build --target benchmark_terrain_grass -j4
./build/benchmark_terrain_grass --synthetic build/benchmarks/terrain-grass/synthetic
# Supply camera coordinates in the selected map's runtime east/up/south metres:
./build/benchmark_terrain_grass output/godollo.glb build/benchmarks/terrain-grass/map X Y Z YAW PITCH
```

The [earlier Radeon 660M measurements](benchmarks/terrain-grass-2026-11-14.txt)
cover the original grass texture alone.
The [overhead grass comparison](benchmarks/overhead-grass.md) measures the
extra tile for steep viewing angles against the 16 directional views alone.
It covers Cached and Full, with live ambient occlusion off and on.
The [grass, cloud and particle measurements](benchmarks/portable-shaders-2026-12-20.md)
isolate the former tuft draw and compare complete frames with and without rain.
The [road edge and foundation comparison](benchmarks/road-edges-2026-12-27.md)
measures baked gravel, moss and compacted grass placement with ambient
occlusion off and on, including two fixed-step walks and the open crowd.
The [Off shader comparison](benchmarks/cosmetic-off-2026-12-27.md) uses the
same gameplay routes to compare runtime checks with specialized shaders.
The [material warm-up comparison](benchmarks/cache-warmup-2026-12-27.md)
separates shader linking, the first visible frame after a change and
long frames during a fixed-step walk with Cached selected.

## Required case: `zombies-open-100k-v1`

The [OpenGL shader comparison](benchmarks/shader-instructions-2026-12-20.md)
includes Radeon machine instruction counts, this crowd with idle and moving
actors, and 20 fixed map views.
The [distant zombie geometry trials](benchmarks/distant-zombies-2026-12-21.md)
compare smaller index formats, triangle strips and simpler animated bodies.
They also measure combining the ten character types on Gray–Scott Corridors.

This is a rendering stress case using all ten actual zombie characters and their
three prepared mesh LODs. It builds a synthetic, flat **1,200 x 1,200 m** field in
memory, places exactly **100,000 zombies** with the normal deterministic placement
code within a 500 m radius, and frames the whole crowd. It neither reads nor
regenerates the town or changes `config.json`.

The normal mesh/animation LOD policy stays enabled. Zombie distance culling is
disabled, and **every measured frame must submit all 100,000 instances**. A run
fails if that invariant is broken or any required character/LOD is missing. The
overview normally chooses the lowest mesh LOD for the entire crowd; its exact
LOD, triangle and draw counts are recorded. This is not a full-detail geometry
benchmark and does not represent 100,000 active AI pursuers.

Resolution is 1280x720. Animation follows the same deterministic 60 Hz timeline
on every round, including stable per-character phase offsets. Ground fog and haze
are disabled for an inspectable capture. Ordinary sun shadows remain enabled;
camera framing can put the crowd outside shadow range, and actual shadow LOD
counts are recorded rather than assuming those actors cast shadows.

CPU simulation timing runs the real idle-zombie behavior update with an observer
outside activation range. CPU preparation times `Renderer::updateZombies()`;
CPU rendering includes visibility, LOD selection, instance streaming and draw
submission. Audio, player movement and dynamic rigid-body physics are absent.

The [water gameplay comparison](benchmarks/water-crowd-2026-12-19.md) shows
how changing the placement of compiled code affected this case, even with
identical captures and draw counts. A [code page experiment](benchmarks/crowd-code-pages-2026-12-19.md)
also reproduced the slowdown at fixed addresses. [Grouping the pose
fields](benchmarks/crowd-code-pages-2026-12-19.md#keeping-the-pose-fields-together)
reduced the worst selection times on the test machine. When evaluating
small CPU changes, compare several independently placed copies of each build.

```bash
cmake -S . -B build
cmake --build build --target benchmark_zombie_crowd -j4
./build/benchmark_zombie_crowd assets/zombies/models build/benchmarks/zombies-open-100k
.venv/bin/python tools/summarize_render_benchmark.py build/benchmarks/zombies-open-100k
```

Use a hardware OpenGL 3.3 context with display access. Assets stay local and are
not redistributed; see [zombie asset setup](../assets/zombies/README.md) if the
original characters or LODs are missing. No online download occurs in this case.

Add `--moving` for `zombies-open-100k-moving-v1`. Every fixed step changes
the render transform and clock of all 100,000 actors. Half turn as they
translate. The camera, geometry checks and idle behavior update are the same
as in the standard case. The scripted movement bypasses AI, pathfinding and
collision resolution. It exercises replication bounds, renderer preparation
and visibility group refits. The benchmark writes `moved.ppm` after the last
timed frame in addition to the initial capture.

Use `--moving-count N` in place of `--moving` to update just the first N
stable actor IDs each tick. The full population remains visible. Counts
between 1 and 99,999 select `zombies-open-100k-mixed-v1`. The two endpoints
select the existing idle and moving scenarios.

See the [moving crowd comparison](benchmarks/zombie-camera-selection-2026-12-13.md#moving-characters)
for the measured cost and street walk checks.

Add `--compare-streaming` to alternate ordinary uploads and direct writes to a
persistently mapped buffer in the same process. It requires OpenGL 4.4 or
`GL_ARB_buffer_storage` and an ordinary camera list. It works with `--moving`
or a partially wounded population. The harness checks the mapped count every
frame, records CPU stage times and saves matching views before timing and at
the end of the first round. See the [Radeon 660M results](benchmarks/zombie-instance-streaming-2026-12-20.md).

Add `--compare-gpu-crowd` to compare standard rendering with an OpenGL 4.3
compute and indirect draw prototype. The three variants rotate through every
order. `gpu` publishes current poses for hit queries and `gpu-only` skips
that feedback to measure the cost of rendering alone. Use intact actors
and the ordinary camera pass. Both idle and `--moving` are supported.
The benchmark checks every frame's commands after timing and tests all
four mesh levels with a second camera. See the [GPU crowd measurements
and limitations](benchmarks/zombie-gpu-crowd-2026-12-20.md).

Use `--compare-gpu-updates` instead to compare CPU rendering, the original
GPU inputs and updates to changed GPU records. Both GPU variants publish
current poses. The stage logs include `uploaded_actors_per_frame` and the
benchmark checks single-actor edits and multiple updates before a draw.
See the [mixed crowd trials](benchmarks/zombie-gpu-crowd-2026-12-20.md#partial-actor-updates).

Optional `--wounded N` selects the separate `zombies-open-100k-wounded-v1`
control. It gives the first N stable actor IDs a nonempty all-zero vertex mask,
exercising wound rendering and the normal full-detail wounded mesh policy
without removed surfaces or physics. The other actors retain their normal LODs;
all 100,000 must still render. This measures a mixed render workload, not injury
simulation. `--shadow-resolution N` overrides the sun-map size for matched
historical comparisons; omitting it retains the renderer default. Both settings
and actual geometry counts are recorded in metadata. For example:

```bash
./build/benchmark_zombie_crowd assets/zombies/models build/benchmarks/zombies-mixed-100k --wounded 100
```

The normal renderer produces six baseline rounds, each with 32 warmup frames and
64 measured frames. On the Hi-Z experimental branch, the same executable also
alternates baseline and `tree-hiz` rounds. **Hi-Z currently affects only vegetation**;
this case has no trees, so its pyramid and vegetation tests are skipped. It is a
crowd regression control, not evidence of zombie occlusion-culling benefit.

The executable prints population, draw and triangle counts per round and writes:

- `*-round-N.csv`: per-frame GPU, CPU render, simulation, preparation, other CPU
  and presentation timings in milliseconds.
- `metadata.txt`: versioned scenario settings, GPU/driver, camera, actual render
  counts and input model/LOD-manifest SHA-256 fingerprints.
- `baseline.ppm` and, where applicable, `tree-hiz.ppm`: captures at the same pose.

The summarizer prints a timing report and writes `report.txt` and `summary.csv`.
It reports GPU, CPU render and CPU non-render medians, 95th percentiles and the
median of round averages. Missing GPU measurements are excluded and counted;
they are never reported as zero. Startup/loading costs are outside frame timers.

GPU timestamps are collected asynchronously. The harness caps work in flight
and polls/drains queries outside measured CPU sections. No window presentation or
VSync is timed, so results measure render cost, **not end-to-end FPS**. CPU render
includes driver stalls. GPU and CPU overlap; do not add them. Run comparisons
sequentially with the same hardware/settings and without other GPU workloads.
GPU clock, temperature and background load can still introduce variation.

Recorded example: [Radeon 660M, 2026-10-20](benchmarks/zombies-open-100k-2026-10-20.txt).
This is a dated example, not a performance threshold for other machines.
The [pre-bird historical-build comparison](benchmarks/zombies-open-100k-before-birds-2026-10-28.txt)
reruns the exact parent of bird-flock introduction against the current renderer.
The [October 24 build comparison](benchmarks/zombies-open-100k-oct24-2026-10-28.txt)
reruns the last October 24 commit against the October 28 renderer.
The [October 19 renderer comparison](benchmarks/zombies-open-100k-oct19-2026-10-28.txt)
backports only the harness and matches the historical 2048-square sun map.
The [wound shader and severed-resource controls](benchmarks/zombies-open-100k-render-controls-2026-10-28.txt)
test two causes of that gap with four current-renderer variants and identical captures.
The [production healthy/wounded shader split](benchmarks/zombie-wound-shader-split-2026-10-28.txt)
compares the implemented draw partition against the original renderer in healthy
and mixed 100,000-actor cases.
The [October 19/20 source and retained-binary audit](benchmarks/zombie-oct19-oct20-same-session-2026-10-28.txt)
separates revision dates from measurement dates and reruns the saved October 20
executable alongside the October 19 rebuild and current renderer at matched settings.
The [FP16 animation storage comparison](benchmarks/zombie-animation-fp16-2026-10-29.txt)
checks memory, pose accuracy, native captures and matched healthy/mixed/corridor
timings while retaining FP32 CPU poses and live bone palettes.
The [animation layout trials](benchmarks/zombie-animation-layouts-2026-12-21.md)
compare paired samples, shared position tracks, per-vertex and per-triangle
normals, flashlight captures and memory on a connected client.
The [client texture measurements](benchmarks/client-textures-2026-12-21.md)
isolate the effects of releasing upload data and sharing identical zombie
textures, including the 100,000-zombie world.
The [prepared asset measurements](ASSET_COMPRESSION.md#client-measurements)
compare the same game with source assets and with offline BC3 and Zstandard.
The [instance upload investigation](benchmarks/zombie-instance-uploads-2026-10-29.txt)
separates allocation requests from written bytes, measures upload CPU cost, and
compares visible-capacity, combined-upload and frozen-record reuse controls.
The [compact render-state and shared idle-timing comparison](benchmarks/zombie-render-state-2026-10-29.txt)
separates the two CPU changes, checks exact poses and includes a control where
all 100,000 actors' animation state changes every step.
The [pose-publication and squared-distance experiment](benchmarks/zombie-pose-publication-lod-2026-10-29.txt)
retains conditional camera-pose writes after a completed-throughput check;
the squared-distance LOD policy showed no consistent additional benefit.
The [camera record reuse comparison](benchmarks/zombie-camera-selection-2026-12-13.md)
measures how much of the selection loop goes into assembling camera draws
and checks the result when all actors receive new animation times.

## Interpreting GPU time under CPU load

On the tested Radeon 660M integrated GPU, heavy CPU simulation increased GPU
elapsed time for unchanged rendering. A matched 1,600-zombie scenario measured
4.16 ms with movement frozen and 14.58 ms with movement running; final captures
were pixel-identical. Artificial CPU computation reproduced much of the increase,
while an equal-length sleep had a substantially smaller effect. Independent GPU
timestamps confirmed it. See the [controlled results and diagnostic protocol](benchmarks/cpu-gpu-overlap-2026-10-22.txt).

For gameplay comparisons, keep CPU workload and CPU/GPU overlap comparable as
well as camera, geometry and render settings. GPU elapsed time includes stalls
and reflects clock/scheduling conditions; it does not establish increased shader
or animation work. A CPU optimization can change GPU timings indirectly. This
effect was measured on one hardware/driver combination; shared power/clock
behavior is a hypothesis, not an isolated root cause or a universal GPU rule.
Use asynchronous timing in production. Completion waits and frozen simulation
are diagnostic controls that change the workload, not proposed performance fixes.

The [battery-powered torso shader and physics controls](benchmarks/torso-cost-2026-10-23.txt)
isolate wound shader and cavity costs, record a substantial timing change with
the same reported power profile, and include a real-asset ragdoll settling probe.

## Other tracked benchmark programs

| Case | Source / target | Output |
| --- | --- | --- |
| Map vegetation Hi-Z A/B/C, experimental branch | `tests/benchmark_tree_hiz.cpp` / `benchmark_tree_hiz` | Per-frame CSVs and captures; common summarizer supports its round files |
| Frustum plane hints and continuous reuse | `tests/benchmark_visibility.cpp` / `benchmark_visibility` | [Six scenes, three camera motions, optional horizontal range](VISIBILITY_BENCHMARK.md) with CPU query timings and exact ordered visibility checks |
| Undergrowth contact detection | `tests/benchmark_undergrowth.cpp` / `benchmark_undergrowth` | CSV timings on stdout; microseconds per update |
| Healthy tree trunk/canopy geometry A/B | `tests/benchmark_tree_card_split.cpp` / `benchmark_tree_card_split` | Alternating original/split rounds, geometry counts, asset split metrics and captures |
| Sun shadow-map resolution | `tests/benchmark_shadow_resolution.cpp` / `benchmark_shadow_resolution` | 2048² versus 1024² or `--local-sun` for all three settings with receiver culling. Captures and CPU/GPU timings for the sun pass and whole frame. |
| Grenades with/without tree contacts | `tests/benchmark_grenade_trees.cpp` / `benchmark_grenade_trees` | CSV stage timings on stdout; microseconds per update |
| Minimap road overlay | `tests/benchmark_minimap_roads.cpp` / `benchmark_minimap_roads` | HUD-only baseline/roads CSV, CPU/GPU medians and geometry metadata |
| Map render submission and disabled lights | `tests/benchmark_render_wins.cpp` / `benchmark_render_wins` | Day/night map views, flashlight and driving controls; CPU/GPU CSVs, captures and counts |
| Changed zombie render preparation | `tests/benchmark_zombie_render_preparation.cpp` / `benchmark_zombie_render_preparation` | CPU-only preparation of 100,000 changed walk/run actors; published-pose checks and capture |
| Zombie visibility blocks | `tests/benchmark_zombie_visibility.cpp` / `benchmark_zombie_visibility` | CPU-only maintenance/query CSVs, exact visibility checks and result checksums |
| Zombie LOD image quality | `tests/benchmark_zombie_lod_quality.cpp` / `benchmark_zombie_lod_quality`, `tools/analyze_zombie_lod_quality.py` | Matched poses and views, native color/depth captures, silhouette metrics and interactive report |

The [rejected zombie-local eyesight blur experiment](benchmarks/zombie-blur-2026-11-12.txt)
records sparse, dense, and 100k comparisons at 720p/1080p. Its prototype was
removed after measurement; local source/patch archives remain with the raw results.

The earlier [fixed unsorted transparency experiment](benchmarks/zombie-distance-fade-2026-11-12.txt)
is archived locally with its results. It has been replaced by the shared
[player eyesight policy](PLAYER_ATTRIBUTES.md); the fixed-rule benchmark targets
and comparison flag are no longer active.

### Zombie LOD image quality

This opt-in capture compares the original characters, current LOD1/2/3 and
scratch 35%, 25%, 15% and 10% triangle candidates. Production assets and
`lods.json` are not replaced. All ten characters are sampled from eight yaw
angles and eight phases of idle, walk and run at 12 m and 35 m forward depth.
Those are the normal-FOV entry distances for LOD1 and LOD2. The camera is level
at 1.65 m; all variants share the original asset's 1.8 m normalization.
The optional `--family far` preparation compares LOD3 at 80, 120 and 180 m,
using the active LOD3, 5/3/2% candidates and a finer 10% control. The automatic
meshoptimizer candidates use the historical LOD3 0.16 simplification error limit.

```bash
cmake -S . -B build
cmake --build build --target zombie_mesh_simplify benchmark_zombie_lod_quality -j4
.venv/bin/python tools/prepare_zombie_lod_comparison.py \
  --output build/benchmarks/zombie-lod-quality/assets
./build/benchmark_zombie_lod_quality \
  build/benchmarks/zombie-lod-quality/assets/manifest.json \
  build/benchmarks/zombie-lod-quality/captures shaders
.venv/bin/python tools/analyze_zombie_lod_quality.py \
  build/benchmarks/zombie-lod-quality/captures/samples.csv
```

For the far comparison, pass `--family far` to preparation and use a separate
output directory. Its manifest supplies the three capture distances; the capture
program records the actual current LOD and animation rate from the public policy.

The hardware-GL capture uses the normal baked-animation loader and basic
shaders, authored sRGB materials and default sunlight. Shadows, scene geometry,
fog and postprocessing are absent. Integer-aligned crops (192-square near,
64-square far) preserve the pixel scale of the normal 1280x720, 60-degree vertical
projection. Native color images have no antialiasing; separate depth masks use
four-times linear sampling for
subpixel silhouette comparisons. All meshes use the same displayed stepped
pose, isolating geometry changes from animation-rate changes.

The analyzer requires local NumPy, Pillow and SciPy. It writes an interactive
`analysis/report.html`, per-character contact sheets, per-view metrics and
aggregate CSV/JSON. Boundary distances are symmetric nearest silhouette-edge
distances in native scene pixels; masks are not registered or realigned.
Color errors cover foreground pixels rather than empty background. The report
also records native color coverage and missing reference pixels, which help
identify thin features lost when distant geometry is rasterized. Candidates are
also compared with the current LOD. The eight-pose cycle is a visual
inspection aid, not a full-rate playback or transition test. Neither an image
metric nor an exploratory half-pixel budget establishes human indistinguishability.
This measures appearance and geometry counts, not end-to-end frame-time gains.

Recorded comparison: [LOD1/LOD2 image quality, 2026-10-28](benchmarks/zombie-lod-quality-2026-10-28.txt).
The [LOD3 quality and 100k controls](benchmarks/zombie-lod3-quality-2026-10-28.txt)
cover 80/120/180 m, finer and coarser controls, native coverage loss and a
matched four-process rendering comparison.

The one-character open-column prototype is generated with
`tools/prepare_zombie_prism_lod.py --output build/benchmarks/zombie-prism-lod/assets/ZombieMale_C-open-prisms.glb`
(run with `.venv/bin/python`). It fits ten uncapped triangular columns to the
existing rig: 60 triangles and 60 shared vertices, with source colors baked to
vertex colors. The source rig/animation bytes remain intact. Lower columns
approximate hand/sole extents; no separate hands, feet or end caps are added.
Its comparison variant is `prism`; RGB differences include the approximate
material/color representation, so inspect silhouette and proportions separately.
The torso uses the median of brighter neutral mid-torso texture samples to
retain this character's off-white vest; limb and head colors use nearby samples.

For a LOD4 distance survey, a comparison manifest can set additional camera
conditions (defaults remain level elevation and zero pixel offset):

```json
"capture": {
  "family": "lod4-distance",
  "distances_m": [80, 100, 120, 140, 160, 180, 200, 240, 280, 320],
  "elevations_degrees": [-15, 0, 15],
  "pixel_offsets": [[0, 0], [0.5, 0], [0, 0.5], [0.5, 0.5]]
}
```

Distance is eye-to-aim distance about `(0, 1.65, 0)`. Positive elevation raises
the camera; positive pixel offsets shift the projected figure right/down in
native scene pixels, including when drawing the supersampled mask. Animation
rate follows the nominal distance, so the 80 m reference is forced to LOD3/5 Hz
at every elevation. Production selection instead measures actor-bound-center
distance. These modest elevations do not validate top-down views.

With `original`, `lod3` and `prism` records, analyze this extended CSV using
`tools/analyze_zombie_lod4_distance.py captures/samples.csv` (with `.venv/bin/python`).
It pairs all camera conditions, measures the LOD3-to-prism switch as well as
original-reference quality, and writes per-view metrics, summaries, a native-size
comparison and a same-pose A/B blink. The fixed geometric budgets and native
visibility guard are exploratory; color/shading changes are reported separately.
The sampled poses and blink do not establish continuous-motion acceptability.
Distances beyond the default 180 m cutoff require extended/unlimited draw distance.
The [white-vest LOD4 distance survey](benchmarks/zombie-lod4-distance-2026-10-29.txt)
records 23,040 matched views: the proxy fits the original reasonably at 160-180 m,
but no tested distance through 320 m passes the current-LOD3 switch budgets.
The revised vest color, coverage mismatch and native raster dropout are recorded
separately; runtime LOD policy remains unchanged.

A direct LOD3 replacement is a different comparison: use the existing LOD2 as
the transition reference at 80 m. A capture record may specify `"animation_hz": 10`
to force the LOD2 predecessor's stepped rate, while records without an override
share the nominal-distance rate (5 Hz at 80 m). Zero selects the default policy.
The focused `tools/analyze_zombie_prism_lod3.py` compares the earlier sampled
colors and off-white vest with current LOD3, including matched-pose LOD2 and
separate 10-to-5 Hz sampled transition comparisons. It also reports RGB errors
on a common foreground support so color rankings use the same pixels.
The [80 m comparison of both prism colorings](benchmarks/zombie-prism-lod3-80m-2026-10-29.txt)
records 2,304 matched views. The prism is a promising direct LOD3 replacement
for the tested character, with improved original silhouette overlap and fewer
triangles, while LOD2 transition metrics show a mixed quality tradeoff. Earlier
colors fit the full original better on aggregate; off-white fits LOD2 better
than the earlier proxy coloring. Neither result establishes a global default.

The `slim` prism profile narrows both torso rings by 15% in width/depth without
changing their axial height. It scales only the four terminal hand/foot rings
by 0.7 about their wrist/ankle joints, including terminal overhang; elbow/knee
rings, upper limbs and head stay fixed. With two rings per lower segment, this
changes the taper toward the smaller tip. Both profiles retain 60 vertices,
60 triangles and open ends. Vertex colors are frozen between corresponding
standard/slim variants; normals are recomputed for the new geometry.

```bash
.venv/bin/python tools/prepare_zombie_prism_lod.py --profile slim --color sampled \
  --output build/benchmarks/zombie-prism-slim/assets/ZombieMale_C-prism-slim-original-colors.glb
.venv/bin/python tools/prepare_zombie_prism_lod.py --profile slim --color white-vest \
  --output build/benchmarks/zombie-prism-slim/assets/ZombieMale_C-prism-slim-white-vest.glb
```

The 80 m analyzer accepts a complete additional pair of `prism_slim_original`
and `prism_slim_white` records. It adds paired standard-to-slim improvement
counts and per-angle summaries. Its common RGB support then includes all eight
variants, so compare color rankings within that report rather than mixing its
absolute RGB values with the earlier six-variant report.
The [Prism Slim comparison](benchmarks/zombie-prism-slim-2026-10-29.txt) records
both new color variants, 2,304 matched 80 m views and a separate 12 m inspection.
Median silhouette overlap improves from standard 0.727 to slim 0.756; projected
area improves from 115.8% to 101.5% of original. The report retains thin-pixel
losses, transition tradeoffs and per-angle results alongside those improvements.

`--profile slim2` starts from `slim` and changes only the two upper rear torso
corners. Their separation shrinks another 15% about their midpoint, and both
move down by 10% of the original fitted torso height along its axis. The source
faces +Z: the unchanged single +Z corner is at the front, and the edited pair
is at the rear. The upper rim becomes tilted; no cap or vertex is added. The
same `sampled` and `white-vest` color options apply, with frozen vertex colors.
The analyzer accepts `prism_slim2_original` / `prism_slim2_white` records together
with the Slim 1 baseline pair, and adds paired Slim 2-versus-Slim 1 comparisons
by angle, clip and elevation. All ten variants share one common RGB support.
The [Prism Slim 2 comparison](benchmarks/zombie-prism-slim2-2026-10-29.txt) records
2,304 matched views and a separate 12 m inspection. Median original-relative
overlap falls from Slim 1's 0.756 to 0.750, with losses strongest from the front
and rear. Lowering the rear edge also exposes a neck gap in some poses. Slim 1
remains the better overall fit in this experiment; both Slim 2 color variants
are retained for review.

Slim 1 is now the active LOD3 for all ten types; the normal asset-preparation
command retains valid LOD1/2 and regenerates Slim 1 LOD3. The [rollout and matched
100k benchmark](benchmarks/zombie-prism-slim1-rollout-2026-10-29.txt) records the
ignored backup copy, per-type color policy, conservative LOD bounds and four
old/new/new/old processes. CPU render median falls 15.82 to 12.90 ms; GPU median
falls 12.31 to 8.15 ms, with all 100,000 actors and ten draws retained.

### Zombie visibility blocks

The [zombie cache-locality audit](benchmarks/zombie-locality-2026-12-21.md)
compares two orders for rebuilding group bounds, tests CPU prefetch hints
and measures collision and steering data layouts on recorded movement.

```bash
cmake --build build --target benchmark_zombie_visibility -j4
mkdir -p build/benchmarks/zombie-visibility
./build/benchmark_zombie_visibility build/benchmarks/zombie-visibility/timings.csv
./build/benchmark_zombie_visibility build/benchmarks/zombie-visibility/phases.csv --profile
```

This CPU-only synthetic benchmark needs no map, assets or display. Cases cover
53,000 spread actors with either zero or 1,000 movers, a fully visible dense
100,000-actor crowd, and 1,000 actors separated by large distances. Each case
restarts four rounds with 30 warmup and 120 measured frames on the same fixed
60 Hz timeline. Movers cross fine-cell boundaries during measurement.

CSV rows report per-round mean milliseconds for index updates, queries and their
combined cost. Queries include dirty-bound refitting; setup, pose arithmetic,
result consumption and correctness checks are outside timers. First and final
measured frames must match a full-population oracle for exact IDs, pass masks
and ordering. Every measured frame contributes to a result checksum for
baseline/candidate comparisons. Optional `--profile` adds coarse refit,
traversal/test and sorting timings; use default runs for performance comparisons.
This isolates visibility CPU cost; the required real-asset open 100k case above
remains the rendering regression control.

Recorded comparison: [visibility blocks, 2026-10-28](benchmarks/zombie-visibility-blocks-2026-10-28.txt).
The [sort-removal experiment](benchmarks/zombie-visibility-no-sort-2026-10-29.txt)
compares query savings against downstream instance preparation and full rendering;
the source-ID sort remains enabled after the experiment.
The [radix comparison](benchmarks/zombie-visibility-radix-2026-10-29.txt)
preserves the same ordered IDs and pass masks, using radix passes for larger
result lists and comparison sorting for small ones.

When the previous result contains at least 4,096 actors and at least 5% of
the population, traversal writes fresh camera, sun and flashlight flags into
one byte per actor slot. Scanning the bytes emits records in source order.
The scan uses SSE2 where available and a scalar loop elsewhere. With a small
or fresh output buffer, traversal appends records and chooses between sorting
and a byte scan using the current result count. The `sort_ms` stage includes
the scan. See the [original adaptive ordering measurements](benchmarks/adaptive-zombie-ordering-2026-12-13.md)
and the [direct flag measurements](benchmarks/crowd-and-interiors-2026-12-19.md#integrated-crowd-changes).

### Minimap road overlay

```bash
cmake --build build --target benchmark_minimap_roads -j4
./build/benchmark_minimap_roads output/godollo.glb build/benchmarks/minimap-roads
```

This hardware-GL test draws only the shared HUD at 1280x720, with its 108x108
pixel minimap covering 300 m. It alternates baseline and road-overlay order over
four rounds, each with 512 warmup and 512 measured frames. Both modes follow the
same 100 m radius circle around the loaded map origin on a fixed 60 Hz timeline.
Road preparation and upload happen outside frame timers. `metadata.txt` records
the GPU/driver, preparation time, triangle/cell counts and static buffer bytes;
`frames.csv` contains per-frame CPU/GPU times and `report.txt` their medians.
The road mode includes its 4× MSAA pass, resolve and compositing; target
allocation occurs during warmup. An optional third argument selects a HUD
directory, so a saved control executable can use its matching RML/CSS/shaders
when comparing renderer versions.

CPU time covers `Hud::draw`; asynchronous GPU queries cover the HUD pass.
Query collection, completion waits and presentation are outside CPU timing.
The 3D scene, simulation, audio and VSync are absent, so these results isolate
HUD cost and cannot establish a gameplay FPS change. Very small GPU differences
can be dominated by clock/scheduling variation; inspect round consistency before
attributing a difference to roads.

### Other benchmark inputs

The map Hi-Z case takes `MAP TREES FORESTS CAMERA_FILE OUTPUT_DIRECTORY`.
Camera-file lines are `INDEX NAME eye X Y Z yaw DEGREES pitch DEGREES` in runtime
meters. Keep the matching camera file with a run's results: those coordinates
belong to that map/frame, and must not be reused blindly for another dataset.

The tree-card split case uses the same five arguments as the map Hi-Z case:

```bash
cmake --build build --target benchmark_tree_card_split -j4
./build/benchmark_tree_card_split output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json build/forest_perf/billboard-views.txt \
  build/benchmarks/tree-card-split
.venv/bin/python tools/summarize_render_benchmark.py build/benchmarks/tree-card-split
```

Supply a camera file for your map (the example refers to an existing local
capture). The harness adds grounded old-forest views with/without the 100 m limit
and a town view derived from scene geometry. It requests OpenGL 3.3, alternates
six rounds of 64 frames per mode, and bounds outstanding GPU queries outside CPU
timers. Mode 0 uses original cards; mode 1 uses the preuploaded split index range.
CPU simulation measures a fixed collision/undergrowth route; no AI, audio or
dynamic physics runs. Image analysis and all asset preparation are outside frame
timers. Run the standard zombie case as a separate regression control.

Recorded example: [tree-card split on Radeon 660M, 2026-10-20](benchmarks/tree-card-split-2026-10-20.txt).

The sunlight shadow-resolution case uses the same five map/camera arguments:

```bash
cmake --build build --target benchmark_shadow_resolution -j4
./build/benchmark_shadow_resolution output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json build/forest_perf/billboard-views.txt \
  build/benchmarks/shadow-resolution
.venv/bin/python tools/summarize_render_benchmark.py build/benchmarks/shadow-resolution
```

By default the benchmark uses the historical full light volume with mode 0
at 2048² and mode 1 at 1024². Append `--local-sun` after the output directory
to enable the viewer's receiver culling and run 3072², 2048² and 1024² as
modes 0, 1 and 2. Use a fresh directory for each run. All six orders of
the three sizes run once. `geometry.csv` includes the sun tree caster count.
See the [3072² study](benchmarks/sun-shadow-3072-2026-12-27.md) for matched
OpenGL and Vulkan commands.

The sunlight projection snaps to each target's actual texel grid. Nearest
tree filtering, card splitting, shadow distance, coverage, source geometry
and simulation are held fixed. The harness adds old forest and town cameras
when available and two flashlight controls with sunlight inactive and the
flashlight target at 1024². Six rounds of 64 frames follow warmup. Target
allocation and warmup fences run outside timers. Full-frame GPU timestamps and
the full sunlight-pass elapsed queries are asynchronous; waits/presentation
are outside render timers. `sun-shadows.csv` reports per-round average GPU/CPU
time for map clearing and every sunlight caster category, plus sample counts.
Night controls have zero sunlight-pass samples because that pass does not run;
their total-frame timestamps must still all be present. CPU shadow timing
includes query bookkeeping. Run the standard 100,000-zombie control separately.

Recorded example: [sunlight map resolution on Radeon 660M, 2026-10-20](benchmarks/sun-shadow-resolution-2026-10-20.txt).

## Isolated renderer comparisons

### Experimental distant scenery cache

See [behavior and limitations](DISTANT_SCENE_CACHE.md). The optional benchmark
alternates disabled/enabled rounds within one process at 1280x720, using the
same map, vegetation, sunlight shadows, camera poses and deterministic 60 Hz
presentation input. It covers stationary views, walking at 1.5 m/s while turning
40 degrees/s, and turns at 180 degrees/s. It retains the supplied forest/clearing/aerial
views, adds grounded old-forest views with/without the 100 m cutoff, a derived
town view, and a clear-atmosphere overview exposing scenery beyond 1 km.

```bash
cmake --build build --target benchmark_distant_scene benchmark_zombie_crowd -j4
./build/benchmark_distant_scene output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json build/forest_perf/billboard-views.txt \
  shaders build/benchmarks/distant-scene-map 3 128 all
.venv/bin/python tools/summarize_render_benchmark.py build/benchmarks/distant-scene-map
./build/benchmark_zombie_crowd assets/zombies/models build/benchmarks/distant-crowd-off --distant-cache 0
./build/benchmark_zombie_crowd assets/zombies/models build/benchmarks/distant-crowd-on --distant-cache 1
```

After the output directory, optional arguments specify rounds, frames per
round, view substring filter and cache mode. The default `rectangle` keeps
the historical fixed cadence. Append `atlas` after the view filter to compare
the live renderer to independently refreshed groups. Use separate output
directories for the two modes. `cache-frames.csv` includes active and refresh
flags, capture and live draw counts, and the number of atlas groups displayed,
updated and drawn live due to missing or stale tiles. Inspect
refresh and reuse frames separately as well as average cost and p95. Matching
first-round captures show the same final simulated pose, after the same number
of frames; image readbacks and query-drain waits are outside timing. AI, physics,
audio, GUI and presentation are absent in the map case, so it measures render
cost rather than gameplay FPS. Run GPU workloads sequentially.

Recorded earlier tiled scenery comparison: [Radeon 660M, 2026-11-02](benchmarks/distant-scene-cache-2026-11-02.txt),
including the empty-view bypass, turn patches and the 100,000-zombie control.
The [single-rectangle comparison](benchmarks/distant-rectangle-2026-11-02.txt)
measures its simpler replacement against preserved tiled binaries, with gap
repair and depth publication intentionally removed. Captures await user review.
The [chunk multi-draw follow-up](benchmarks/distant-chunk-multidraw-2026-11-02.txt)
preserves those images while reducing API submissions; it includes repeated
before/after averages and p95 values, including cases without a timing gain.
The [daytime town motion comparison](benchmarks/town-motion-2026-12-09.md)
uses `4 240 town`, repeats the runs in reverse order and separates cache
refreshes from intervening frames. Join timing and draw data by frame ID
within each round and mode because asynchronous queries can finish out of order.
The [uncached daytime follow-up](benchmarks/town-typical-2026-12-09.md)
compares the same walk with completed frames at four fixed town cameras.
The [scenery layering study](benchmarks/scenery-layers-2026-12-12.md)
compares adaptive refresh, wider captures and independent distance bands,
including the effect of water terrain patches on gameplay visibility.
The [runtime impostor study](benchmarks/runtime-impostors-2026-12-12.md)
compares on-demand images of individual buildings and groups of scenery
with the current and wider captures. It includes a movement threshold
sweep, image comparisons and matched gameplay walks.
The [hierarchy and SIMD follow-up](benchmarks/atlas-hierarchy-2026-12-12.md)
measures variable group sizes and isolates CPU visibility costs with the
cache disabled, the single image and the prototype atlas.
The [cached visibility experiment](benchmarks/cached-visibility-2026-12-12.md)
tests how much work remains when the camera searches only for live
geometry, including a version for the existing single-image cache.
The [integrated renderer check](benchmarks/cached-visibility-2026-12-12.md#integrated-renderer-check)
covers both modes in the viewer and the 1 km atlas overview.

### Other isolated renderer comparisons

```bash
cmake --build build --target benchmark_render_wins benchmark_zombie_render_preparation -j4
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json build/forest_perf/billboard-views.txt \
  shaders build/benchmarks/render-wins-map 1 128 all
./build/benchmark_zombie_render_preparation shaders build/benchmarks/render-wins-preparation
```

The map case accepts `MAP TREES FORESTS CAMERAS SHADERS OUTPUT [ROUNDS=1]
[FRAMES=96] [CASE_FILTER=all]`. Camera files use the format described above;
they must match the published map. The case adds grounded old-forest and town
views, plus forest/town nighttime controls with the flashlight off, on without
shadows, on with shadows, and suppressed while driving with shadows enabled.
The optional filter matches a substring such as `night` or `town`. Use
`flashlight-shadows` to isolate the two views with active flashlight shadows.
Vegetation retains its normal nearest filtering, polygonal tree cards and distance
policy. The benchmark excludes AI, audio, player updates and dynamic physics.
Animation input follows a fixed 60 Hz timeline.
Warmup completion, bounded asynchronous query draining and captures are outside
the CPU render timer. Per-view CSVs record GPU and CPU render milliseconds;
metadata records input/shader fingerprints, cameras and draw counts.

Use `--throughput` for elapsed milliseconds per completed render frame. Each
round waits for warmup to finish, times a block of renders including the final
GPU fence, and writes the result to `throughput.csv`. Add `--distant-cache`
to enable the 1 km scenery cache on the same fixed 60 Hz timeline.
For ordinary map runs, `--sun-receiver-culling` enables the viewer's sun
query and raster limits. The `--compare-outdoor` trial controls that setting
itself. The
[live terrain and building comparison](benchmarks/live-town-2026-12-12.md)
uses `tests/outdoor_views.txt` to include five daytime street-level cameras.

For the [procedural window comparison](benchmarks/procedural-windows-2026-12-23.md),
run the same cameras with and without `--mesh-windows` in separate processes.
Include `--building-appearance` for frame textures and per-view depth hashes.
`metadata.txt` reports the OpenGL buffer sizes for ordinary scene meshes
and procedural window records separately. Add them for the total source
geometry upload. The query runs before any timed draws.

Use `--compare-gpu-scenery --throughput` to compare the original renderer,
GPU tree selection, GPU building occlusion and both trials together on
OpenGL 4.3. This comparison keeps the previous trunk split and full-width
canopies for all variants to reproduce the original measurements.
Use a multiple of four rounds to balance order. The comparison
uses daylight views with full-resolution terrain materials, terrain horizon
and sun receiver culling. Add `--distant-cache` for the adaptive 1 km cache
or `--turn` for a 90°/s turn. The harness writes `gpu-scenery.csv` with
tree levels, shadow counts, skipped building geometry and exact color and
depth checks outside the timed blocks. See the [Radeon 660M scenery
results](benchmarks/gpu-scenery-2026-12-20.md).

Use `--compare-dense-trees --throughput` to compare CPU selection and the
standalone viewer's adaptive `--gpu-trees` path on OpenGL 4.3. Use an even
number of rounds to balance order. Both paths use the default card shapes.
Add `--tree-wind` for full wind, `--turn` for 90°/s or `--terrain-walk` for
a 4 m/s eastward camera drift. Use [the edge cameras](../tests/dense_tree_views.txt)
for the latter. `geometry.csv` counts GPU frames and path changes during
each timed block. After timing, the comparison checks all tree levels,
color-pass triangles, sun casters, color and depth. The triangle column in
`tree-cards.csv` includes the depth prepass, whose size can differ between
CPU and GPU selection. See the
[dense forest results and commands](benchmarks/dense-forest-gpu-2026-12-20.md)
and the [retest with the OpenGL 3.3 tree shadow shader](benchmarks/tree-shadow-shader-2026-12-20.md).

The [tree visibility study](benchmarks/tree-visibility-reuse-2026-12-20.md)
measures how many trees stay visible across frames, compares fixed frustum
layers with per-branch movement limits, and tests early tree depth at night.
The [foliage depth study](benchmarks/foliage-depth-2026-12-21.md) measures
nearby card ordering and the depth pass inside the old-forest cutoff.
The [forest edge study](benchmarks/adaptive-foliage-2026-12-21.md) compares
nearby counts, distance weighting and projected coverage for deciding when
to draw that pass in open views.
The [pole and railing comparison](benchmarks/poles-railings-2026-12-21.md)
measures town submission costs with shared pole meshes and distant railing
masks, including the draws used to refresh the scenery cache.
The [shared frustum study](benchmarks/frustum-reuse-2026-12-21.md) measures
the building camera hierarchy, moving zombie blocks and the geometry feeding
the distant scenery cache. The [activation and shadow study](benchmarks/activation-shadows-2026-12-21.md)
compares standalone zombie searches, sun and flashlight caster queries and
completed frames, with a separate check of active doors.

The [draw submission study](benchmarks/draw-submission-2026-12-20.md)
compares OpenGL 4.3 indirect draws in the full map benchmark and a separate
native Vulkan replay of the opaque building and ground geometry.
The [Vulkan material study](benchmarks/vulkan-materials-2026-12-20.md)
tests terrain shading rates, texture indexing, mesh shaders and asynchronous
tree preparation on the 1080p terrain cameras. Its
[live viewer comparison](benchmarks/vulkan-materials-2026-12-20.md#live-vulkan-scene-viewer)
measures full-rate and 2×2 terrain shading with shadows and presentation in
town and forest scenes.

Use `--compare-tree-cards --throughput` for the previous trunk split, tighter
rectangles and the default polygon outlines. Both fitted modes use a
[cropped rectangle on distant top cards](benchmarks/plant-silhouettes-2026-12-20.md#distant-trees).
The split mode retains the original top card. Add `--gpu-trees` to repeat each shape
with GPU selection in the same process on OpenGL 4.3. Use six rounds for
either tree comparison. Run `--compare-shrub-cards --throughput` separately
in multiples of four rounds to isolate tree outlines, shrub outlines and
both together. Each comparison accepts `--tree-wind`, `--turn` and
`--distant-cache`. The untimed `tree-cards.csv` records tree levels, sun
casters, triangles and changes in color and depth relative to the split
cards. Strong pixels have at least one RGB channel change of 16 or more
on the 0–255 scale. See the [card outline measurements and commands](benchmarks/forest-card-outlines-2026-12-20.md).

Add `--building-appearance` to prepare facade weathering, roofs and window
finishes as the viewer does. The default still loads the raw map for
comparison with earlier measurements. See the [world-space shading
study](benchmarks/world-space-shading-2026-12-13.md) for additional
close-up cameras. Add `--world-shading-cache` to either render benchmark to test the
[adaptive material cache](benchmarks/world-space-shading-2026-12-13.md#adaptive-cache).
The viewer enables it by default. Pass `--no-world-shading-cache` for direct
shading or `--world-shading-cache` to force it on even if disabled in Graphics.
With `--profile`, the
`world shading selection` line times CPU ranking separately from drawing.
The exit log reports candidates, frames using pages and page fills.

For a separate opaque-ordering diagnostic, supply all three optional positional
values and append `--profile`. This also writes `opaque-sort-stages.csv` with
per-round mean CPU milliseconds for opaque source-ID sorting and the measured
call count. Warmup, GPU waits, transparent sorting and drawing are outside this
stage. Keep these diagnostic runs separate from default rendering comparisons.
The [opaque town ordering comparison](benchmarks/town-source-order-radix-2026-10-29.txt)
records the radix experiment, all standard map-view controls and the 100k case.
The [tree and town ordering comparison](benchmarks/tree-town-order-2026-12-14.md)
covers SIMD tree depth bands and adaptive bitsets for opaque draws, including
the full gameplay walk and cached and uncached map views.
The [fixed-night alternating control](benchmarks/town-night-sort-control-2026-10-29.txt)
uses both sorters in one renderer and adds GPU timestamps after gathering to
investigate the earlier nighttime intervals separately from CPU sort cost.
The [completed-frame throughput control](benchmarks/town-night-throughput-2026-10-29.txt)
removes per-frame timing and sampling, and includes GPU completion at each
block's end in its wall-clock result.
The [static town shader comparison](benchmarks/town-shader-2026-11-02.txt)
checks the third basic-program variant, matching captures and crowd controls,
and records charger-connected and battery-only comparisons after initially
confounded timings. Its daytime-town improvement does not repeat on battery.
The [in-process town follow-up](benchmarks/town-shader-in-process-2026-11-02.txt)
alternates both paths inside one renderer, measures completed frames separately
from CPU/GPU phase diagnostics, and records the switching/setup cost. It finds
consistent flashlight-town gains on AC and battery; daytime AC results remain mixed.
The [opaque batch-list trial](benchmarks/town-batch-list-2026-11-02.txt) reduced
sorting entries but added more preparation work than it saved; that trial was
withdrawn while retaining its source-order regression and phase measurements.
The [direct roof visibility trial](benchmarks/direct-roof-visibility-2026-11-02.txt)
queries existing roof batches before emitting source IDs. Its alternating battery
control finds a 4.4% daytime-town gain, mixed flashlight results and unchanged
forest throughput; captures and source/draw counts match. Its AC follow-up is
mixed in all three views, limiting the performance claim to the battery workload.
The [direct distant-wall trial](benchmarks/direct-wall-visibility-2026-11-02.txt)
extends that selection to walls and unambiguous facade alternatives. On AC it
reduces town CPU gathering by about 72-73% and improves completed flashlight-town
frames by 9.3% (16/16 faster pairs); daytime remains mixed and forest is 0.34%
slower, below its 1% practical threshold. Geometry and draw counts are unchanged.
The [master integration comparison](benchmarks/town-batch-master-port-2026-11-02.txt)
measures the combined shader and direct roof/wall visibility port against
`48de753`, including the current distant rectangle and multi-draw chunk path.
On the tested AC-powered Radeon 660M, completed render cost falls by 8-29% across
four views with the cache both off and on; all 24 paired captures are identical.
These static rendering results do not measure full-game simulation or networking,
or separate the contributions of the two changes.

The [fixed exterior and ground chunk comparison](benchmarks/fixed-exteriors-ground-chunks-2026-11-18.md)
includes the in-game shop camera at two resolutions, standard map views, town
turns, isolated camera and sun triangle counts, and the 100,000-zombie control.
The [cross-cell building comparison](benchmarks/building-cell-multidraw-2026-11-18.md)
measures the next change against that implementation, including completed town
and shop frames with the distant cache off and on.
The [tree shader and flashlight comparison](benchmarks/tree-shader-flashlight-2026-12-09.md)
measures forest and town rendering, then isolates ground culling inside the
flashlight shadow pass.
The [daytime town comparison](benchmarks/daytime-town-2026-12-09.md) measures
the daylight shader and culling of fences and railways at four fixed cameras,
then checks motion with the distant cache off and on.

The preparation case uses a synthetic animated four-vertex marker, with 100,000
instances split between walking and running. Every fixed step changes only
locomotion time through `markAnimationClockChanged(id)`. The benchmark checks
that all 100,000 updates take the clock-only path. It times
`Renderer::updateZombies()` alone, excluding caller
updates, spatial bounds changes, drawing and file output. Eight rounds alternate
visible and hidden camera controls; each has 16 warmup and 128 measured updates.
Both controls update the same actors. Final published-pose checksums and a
visible capture verify the submitted result. Diagnostic GPU completion waits
occur outside the measured CPU loops. This isolates preparation arithmetic;
the standard real-asset crowd case remains the rendering regression control.
The [animation clock comparison](benchmarks/zombie-camera-selection-2026-12-13.md#separate-animation-clock-updates)
also measures completed frames with changing walk and run clocks.

For A/B comparisons, retain each executable with its matching shaders and build
all header-dependent consumers together. Alternate baseline/candidate process
order across repeated pairs; avoid concurrent builds or GPU workloads. Treat
external process runs as the independent samples. These cases measure render
cost and preparation stages, not gameplay FPS.

Recorded comparison: [three isolated render changes on Radeon 660M,
2026-10-26](benchmarks/render-wins-2026-10-26.txt).

## Outdoor rendering experiments

Use `--compare-outdoor` for six modes in the same process. Each block runs
the original renderer (`off`), terrain horizon (`horizon`), restricted sun
receivers (`sun`), late terrain shading (`deferred`), horizon and sun together
(`both`), or all three (`all`). Six rounds balance order and preceding mode.
The map harness records the raw scene color and depth differences plus
candidate batch rejections, selected sun trees and late shading activation
in `outdoor.csv`. Any difference fails the run. Timed blocks exclude readback.
The crowd case checks the normal population and saves each mode's capture.

```bash
cmake --build build --target benchmark_render_wins benchmark_zombie_crowd -j4
mkdir -p build/benchmarks
trial=$(mktemp -d build/benchmarks/outdoor-XXXXXXXX)
map=output/godollo.glb
trees=output/trees.instances.json
forest=output/osm/forest_patches.json
views=tests/outdoor_views.txt
./build/benchmark_zombie_crowd assets/zombies/models "$trial/crowd" --compare-outdoor
tail -5 "$views" > "$trial/town.txt"
head -4 "$views" > "$trial/forest.txt"
for group in town forest; do
  ./build/benchmark_render_wins "$map" "$trees" "$forest" "$trial/$group.txt" shaders \
    "$trial/$group" 6 96 trial- --compare-outdoor --throughput
done
./build/benchmark_render_wins "$map" "$trees" "$forest" "$views" shaders \
  "$trial/turn" 6 240 trial-street --compare-outdoor --throughput --turn
./build/benchmark_render_wins "$map" "$trees" "$forest" "$views" shaders \
  "$trial/old" 6 96 old-forest-100m --compare-outdoor --throughput
./build/benchmark_render_wins "$map" "$trees" "$forest" "$views" shaders \
  "$trial/check" 1 4 all --compare-outdoor --throughput
./build/benchmark_render_wins "$map" "$trees" "$forest" "$views" shaders \
  "$trial/cache" 1 4 trial-street --compare-outdoor --throughput --distant-cache
```

With `--turn` the camera turns 90 degrees per second at fixed position and
pitch. The 60 warmup frames precede the timed frames on the same 60 Hz
timeline. A 240-frame block covers one rotation. The separate image check
compares 12 headings per view. Use matching rounds and views for paired
timing differences. See the [Radeon 660M results](benchmarks/outdoor-rendering-2026-12-10.md).

## Mapped water and terrain shading

`benchmark_water_terrain` compares the same material with late terrain shading
forced off, forced on and selected automatically. It uses five fixed cameras
on the published Gödöllő map. A final shader directory adds a previous-material
control with direct terrain. Keep the terrain textures available in `assets`
beside each shader directory.

```bash
cmake --build build --target benchmark_water_terrain godollo_viewer -j4
mkdir -p build/benchmarks
trial=$(mktemp -d build/benchmarks/water-terrain-XXXXXXXX)
mkdir "$trial/reference"
git archive 2a68c73 shaders | tar -x -C "$trial/reference"
ln -s "$PWD/assets" "$trial/reference/assets"
./build/benchmark_water_terrain output/godollo.glb output/water.glb shaders \
  "$trial/fixed" "$trial/reference/shaders"
```

`samples.csv` records GPU time, town draw count and the active terrain mode for
each frame. `captures.csv` records color and depth hashes at the same animation
time. The benchmark checks the three current modes for exact image agreement.
For coverage measurements, pass a diagnostic shader directory and
`--captures-only` in place of the reference. The recorded comparison includes
the camera coordinates, water companion fingerprint, and walking results.
[Radeon 660M water benchmarks](benchmarks/water-terrain-2026-12-11.md).

## Cached terrain horizon

Use `--compare-cached-horizon SETTINGS --throughput` to test a saved
graphics profile with distant scenery enabled. Pass the application's
`settings.toml` path. The harness reads the scene
resolution, cache distance, shadow casters, detail and ambient occlusion
preferences. It does not update the profile.

This harness uses fixed 15 Hz refresh. At 60 simulated frames per second,
the cache refreshes every fourth frame.
The benchmark checks this cadence and compares four modes in balanced order.
`off` uses the original cache, `capture` tests ridges only on refreshes,
`reuse` skips distant building batches only on intervening frames and
`both` enables both changes. Use multiples of four rounds and four frames.
The first round also compares color and depth on a fresh and a reused frame.
Use views with distant scenery throughout the measurement.
The harness loads the base map. For a water-patched map, use the
[gameplay walk](#first-person-gameplay-walk) with the adjacent `water.glb`
and compare against `--no-terrain-horizon`. The [water and building
checks](benchmarks/scenery-layers-2026-12-12.md#water-and-building-checks)
report capture draw counts and image comparisons.
See the [250 m and 500 m gameplay and rendering results](benchmarks/cached-horizon-2026-12-10.md).

```bash
cmake --build build --target benchmark_render_wins -j4
mkdir -p build/benchmarks
trial=$(mktemp -d build/benchmarks/cache-horizon-XXXXXXXX)
sed -n '1p;4p;9p' tests/outdoor_views.txt > "$trial/routes.txt"
for app in viewer multiplayer; do
  profile=build/userdata/settings.toml
  if [ "$app" = multiplayer ]; then profile=build/multiplayer/userdata/settings.toml; fi
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json "$trial/routes.txt" shaders "$trial/$app" 8 120 trial- \
    --compare-cached-horizon "$profile" --throughput
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json "$trial/routes.txt" shaders "$trial/$app-turn" 4 240 trial-street \
    --compare-cached-horizon "$profile" --throughput --turn
done
```

## First-person gameplay walk

The [streetlight startup comparison](benchmarks/streetlights-2026-12-27.md)
crosses sunset in the first timed block with 100 active zombies. It
reports the peak frame time at sunset separately from later performance.

The standalone viewer can replay movement through the normal player
controller and collision system. `--benchmark-walk YAW` takes the central
heading in degrees. It requires `--spawn X Z --hidden --fixed-step` and
`--frames` equal to 120 settling frames plus one or more 120-frame blocks.
The player holds forward for four seconds, then backward for four seconds
and repeats, looking 24 degrees to either side. Objects and actors can
block movement. Check the recorded distance before interpreting a route.

The example copies the built executable into a fresh directory so the
viewer uses built-in graphics defaults. To test a saved graphics profile,
copy its settings file into a `userdata` subdirectory next to the executable
and omit `--windowed --resolution 1280x720`. Compare the normal run to
`--no-terrain-horizon` alone to keep shadows identical. Use separate
doodad saves for independent runs.

```bash
cmake --build build --target godollo_viewer -j4
mkdir -p build/benchmarks
game=$(mktemp -d build/benchmarks/outdoor-game-XXXXXXXX)
cp build/godollo_viewer "$game/"
walk() {
  name=$1
  shift
  "$game/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 1080 \
    --windowed --resolution 1280x720 --time-of-day 12 --day-length 0 --no-audio \
    --doodad-save "$game/$name-doodads.json" --screenshot "$game/$name.ppm" \
    "$@" > "$game/$name.log" 2>&1
}
for run in off-1 on-1 on-2 off-2; do
  set -- --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 100 --zombie-radius 150
  case "$run" in off-*) set -- "$@" --no-terrain-horizon --no-sun-receiver-culling ;; esac
  walk "street-$run" "$@" || break
done
```

Each block starts with an untimed check of scene color and depth before
overlays. When caching is active, a second check follows three frames later.
With adaptive refresh, either sample can use an earlier capture.
`WALK_SAMPLE` reports the zero-based frame number and the two
SHA-256 hashes. After 24 warmup frames the viewer waits for the GPU,
times 96 complete game frames and drains the GPU again. The timed interval
includes simulation, preparation, rendering, overlays and HUD. Hidden
windows skip display swap. The readback and logging happen outside it.

`WALK_BLOCK` gives the zero-based block number, completed milliseconds per
frame, final camera X/Y/Z, horizontal metres traveled in the timed frames,
then per-frame means for town draws, building batches rejected by terrain,
trees selected for sun shadows and visible zombies. In blocks with GPU tree
selection the shadow count is unavailable (`-1`) to avoid timed readbacks.
`WALK_GPU_TREES` reports the block number and number of timed frames using
GPU selection for those blocks. Pair the same block
and run number with the switches off and on. Check positions, actor counts
and hashes before interpreting differences. `WALK_CACHE` reports the block
number, cache distance in metres, frames with an active cache, refresh count
and total capture draw calls for that timed interval. Divide the last value
by the refresh count for calls per capture. See the [direct gameplay results](benchmarks/outdoor-gameplay-2026-12-10.md).

Use `--no-predictive-scenery` and `--predictive-scenery` with the same
single-image cache distance to isolate [turn prediction](DISTANT_SCENE_CACHE.md#predicting-turns).
Hold `--gpu-queue-limit` constant across the pair. Compare driver scheduling
(`0`) with `1`, `2` or `3` outstanding frames in separate launches.
Fence waits contribute to `cpu_other_ms`, `cpu_work_ms` and completed block
time. A hidden walk cannot measure input-to-display latency.
The [three-frame queue comparison](benchmarks/gpu-queue-2026-12-21.md)
shows why the placement centre and actual distance traveled matter even
when the zombie count, spawn and movement inputs match.
The [adaptive queue experiment](benchmarks/adaptive-gpu-queue-2026-12-21.md)
compares hidden runs with real buffer swaps and explains why queue timings
can change even with VSync off.

`WALK_TERRAIN` gives the block number, frames using late terrain shading and
timed frame count. To measure small GPU differences during the same walk, add
`--frame-profile FILE` and replay both `--benchmark-terrain-order 0` and
`--benchmark-terrain-order 1`. Terrain alternates every 12 frames. Order 0
starts with it off and order 1 starts with it on. The frame profile numbers
frames from one, while the walk numbers them from zero.

### Ambient occlusion

The [ambient occlusion study](benchmarks/temporal-ao-2026-12-14.md) compared
spatial sampling and temporal reprojection in two 1080p gameplay walks,
the standard map views and the open crowd. Both applications use four spatial
samples per live estimate. For walk comparisons, specify
`--ambient-occlusion baked-only|baked-cars|balanced|full` or set
`graphics.ambient_occlusion_quality` in the benchmark executable's saved
settings. Record the [quality level](VIEWER.md#settings) and include a nearby
vehicle when measuring Baked + Cars. With no nearby cars it skips both passes.

#### Balanced depth and filtering

On a Radeon 660M with Mesa 24.2.8, the previous and updated Balanced
settings both used four taps at 480 × 270 for a 1920 × 1080 frame.
Across 12 map cameras with Cached detail and 3072 shadows, GPU timestamps
around the AO draws averaged 1.590 ms before, 1.476 ms with just the
fixed-offset filter, 1.225 ms with just half-size depth preparation and
1.115 ms with both changes. Each variant ran four rounds of 12 warmup and
16 timed frames per camera in alternating order. The extra depth image
uses 1.98 MiB. In the aerial view beyond the 35 m cutoff, preparing it
increased AO time from 0.654 to 0.717 ms.

Separate launches in both orders gave the following completed frame times.
The open crowd results went in opposite directions between runs.

| Workload | Previous Balanced | Updated Balanced | Faster blocks |
| --- | ---: | ---: | ---: |
| 12 map views at 1080p | 10.697 ms | 10.275 ms | 44 of 48 |
| Fixed-step walk at 1080p, no zombies | 8.612 ms | 7.656 ms | 8 of 8 |
| Open area with 100,000 idle zombies at 720p | 5.246 ms | 5.421 ms | 5 of 12 |

For motion checks, compare identical 60 Hz camera moves past a parked car,
chain-link fence, building and dense trees. Over 120 frames each, the
updated filter softened thin edges. Reprojecting matching surfaces showed
less frame-to-frame variation at the fence and slightly more around the
car. The car view retained 99.3% of its total AO darkening. No tagged
foliage pixels received AO. All 36 map captures at the other three slider
settings matched their previous versions byte for byte.

### Crowded street rendering trials

The viewer and multiplayer client enable center overlay clipping, adaptive
scenery refresh, early opaque crowd drawing and cached terrain shading by
default. Adaptive refresh only applies when the scenery cache is active. The standalone
viewer accepts one `--street-trial NAME` override at a time. Use
`--street-trial control` to disable all five trials. Any other name runs
only that trial. No switch is written to graphics preferences.

| Name | Change |
| --- | --- |
| `clip-overlay` | Scissor the small center overlay in normal view, leaving the full viewport and zoom draws intact. |
| `adaptive-scenery` | Use projected motion of the cached rectangle's corners to decide when to refresh. |
| `early-crowd` | Draw fully opaque, unwounded zombies before live terrain. Fading actors and wound geometry keep the late pass. |
| `cached-terrain` | Use the daylight terrain shader for eligible terrain in the distant capture and live foreground, including automatic late shading of covered ground. |
| `cache-hud` | Reuse a padded road image on the minimap, skip unchanged bar properties and defer repeated item discovery and binding while the gameplay drawers are hidden. |

To compare the combined defaults against control, use the walk below
without `--benchmark-street-order`. Run each profile four times, adding
`--street-trial control` to the first and fourth launches. Give each
launch its own output prefix and doodad save.

For individual comparisons, use `--benchmark-street-order` with the gameplay
walk. Each run selects a single trial per block before warmup and logs
`WALK_TRIAL block name`. The first order visits indices 0, 1, 5, 2, 4, 3,
with control at 0 and the other trials in table order. Each subsequent
order adds its offset modulo six. Use all six orders so every trial sees
every simulation interval once. A multiple of six blocks per launch also
balances changes in load between launches.

```bash
cmake --build build --target godollo_viewer -j4
mkdir -p build/benchmarks
suite=$(mktemp -d build/benchmarks/street-XXXXXXXX)
for app in viewer multiplayer; do
  mkdir -p "$suite/$app/userdata"
  cp build/godollo_viewer "$suite/$app/"
done
cp build/userdata/settings.toml "$suite/viewer/userdata/"
cp build/multiplayer/userdata/settings.toml "$suite/multiplayer/userdata/"
for order in 0 3 1 4 2 5; do
  for app in multiplayer viewer; do
    run="$suite/$app/r$order"
    "$suite/$app/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 3000 \
      --time-of-day 12 --day-length 0 --no-audio --spawn -526.465 296.095 \
      --benchmark-walk -90 --zombie-count 100 --zombie-radius 150 \
      --benchmark-street-order "$order" --frame-profile "$run.csv" \
      --doodad-save "$run-doodads.json" --screenshot "$run.ppm" > "$run.log" 2>&1 || exit 1
  done
done
```

Group the logs by profile and block, then compare each trial with the
control for that block. For the one-based frame CSV, block `b` includes
timed rows `145 + 120*b` through `240 + 120*b`, inclusive. Sort by frame
number because GPU results can arrive out of order. See the
[crowded street measurements](benchmarks/crowded-street-2026-12-10.md).

For the [triangle-ID visibility buffer and opaque forward comparison](benchmarks/visibility-buffer-2026-12-13.md),
use `--no-opaque-crowd` for the original shader, `--opaque-crowd` for the
gameplay default and `--visibility-buffer` for the triangle-ID experiment.
Use one mode per run. Check the reported active frame and triangle counts
before interpreting the timings. The crowd must be drawn early for either
specialization to run.

On a second route facing parked cars, the opaque forward shader also
reduced GPU time. See the [two-route comparison](benchmarks/world-space-shading-2026-12-13.md#opaque-zombie-shader).
The [mixed crowd comparison](benchmarks/mixed-crowd-shading-2026-12-13.md)
measures how much of that gain survives when some actors have body stains.
The [crowd overdraw comparison](benchmarks/crowd-overdraw-2026-12-21.md)
measures drawing nearby actors into depth before the opaque forward pass.
`ZombieRenderStats::cameraTriangles` and the zombie draw count include the
extra depth draws. `depthTriangles` is the part of that total drawn only for
depth. The visible count and per-level counts still count each actor once.

The [parked vehicle occlusion study](benchmarks/vehicle-occlusion-2026-12-21.md)
measures how much time skipping hidden cars could save on Gray–Scott
Corridors and on a street with cars close to the camera.

For the [shared compact surface experiment](benchmarks/unified-surfaces-2026-12-13.md),
use `--surface-buffer` on its own with the viewer, map benchmark or open crowd
benchmark. The viewer reports which groups submitted geometry. The open
crowd benchmark also accepts `--compare-surfaces` to alternate between the
ordinary renderer and the surface buffer in one process.

### Occlusion of the cached background

Use the crowded street recipe above with a new output directory and replace
`--benchmark-street-order` with `--benchmark-occlusion-order`. The current
gameplay defaults stay enabled. Six orders rotate the unmodified cache
(`off`) and five cumulative stages (`walls`, `merged`, `surfaces`, `bvh`,
`adaptive`). Each switch takes effect at the next refresh during warm-up.
Switching off invalidates a background captured with a foreground mask.
`WALK_OCCLUSION` records block number and totals for covered tiles, pruned
BVH nodes, rejected draw ranges and adaptive bypasses. A missing line
means all four counts were zero. Nodes and surviving leaf ranges measure
different levels of work. Compare `WALK_CACHE` for actual draw calls.
Use `--scenery-occlusion` or `--scalar-scenery-occlusion` without rotation
for continuous full-algorithm walks.

For fixed map cameras, run `benchmark_render_wins` with
`--compare-scenery-occlusion SETTINGS --throughput`, optionally with
`--turn`. Supply a settings file with a graphics section and a nonzero
cache distance. This compares the same adaptive cache with and without
foreground occlusion and verifies both color and depth on capture and reuse.
See the [measured street and control runs](benchmarks/scenery-occlusion-2026-12-10.md).
The [CPU cost follow-up](benchmarks/scenery-occlusion-cost-2026-12-11.md)
compares both renderer revisions and a traversal-only control at 250 m and 500 m.

## Camera occlusion in town and inside buildings

`benchmark_camera_occlusion` compares ordinary rendering, nearby opaque map
geometry as occluders, and occlusion restricted to the player's current
building. It uses the published Gödöllő map, two furnished interiors, moving
cameras, and an opening shop door. Each trial uses the same camera path and
lighting. Six rounds exercise all six orders of the three modes. Each timing
block waits for GPU completion at both ends. A separate pass compares the RGB
and depth buffers at eight camera poses per view.

```bash
cmake --build build --target benchmark_camera_occlusion benchmark_zombie_crowd -j4
./build/benchmark_camera_occlusion output/godollo.glb output/trees.instances.json output/osm/forest_patches.json build/benchmarks/occlusion-direct 6 96 0 all --full-view-only
./build/benchmark_camera_occlusion output/godollo.glb output/trees.instances.json output/osm/forest_patches.json build/benchmarks/occlusion-cache 6 96 500 all --full-view-only
./build/benchmark_zombie_crowd assets/zombies/models build/benchmarks/occlusion-crowd --compare-occlusion --full-view-only
```

The four arguments after the map output directory select the round count, measured frames per
block, distant-cache distance in metres (zero disables it) and a view-name
substring or `all`. The map benchmark writes block timings, mean town draw
calls, mean visible trees and coverage counts to `blocks.csv`. The poses,
image differences and captures are in the same directory. These commands exercise the
whole-wall policy, which requires an opaque indoor surface to cover the screen. Omit `--full-view-only` to compare the partial-coverage experiment.
The benchmark's off mode corresponds to `--no-indoor-wall-occlusion` in the
game. See the [full-game timings and open-field crowd control on Radeon 660M](benchmarks/camera-occlusion-2026-11-18.md).

The [indoor depth comparison](benchmarks/floorplan-depth-2027-01-01.md)
measures a separate camera pass. Keep its setting the same in both variants
when measuring portal culling. The [indoor sunlight comparison](benchmarks/interior-sun-mask-2027-01-01.md)
measures the additional saving from caching footprint containment with that
pass enabled.

### Connected-room portal culling

Compare culling off, the whole-wall policy, and the gameplay default with
`--connected-portals`. The last mode builds its portal graph from the loaded
model and floorplan when a view qualifies. The camera benchmark includes a
shop and two family houses with a sight line through an interior door and
an exterior window. One house repeats the same camera path with the door leaf
swung towards and away from the player. The `graph_frames` column counts frames that used a portal
visibility result. Pair `whole` and `connected` by camera and round.

```bash
trial=$(mktemp -d build/benchmarks/connected-portals-XXXXXXXX)
map=output/godollo.glb
trees=output/trees.instances.json
forests=output/osm/forest_patches.json
cmake --build build --target benchmark_camera_occlusion benchmark_zombie_crowd -j4
./build/benchmark_camera_occlusion "$map" "$trees" "$forests" "$trial/direct" 6 96 0 all --connected-portals
./build/benchmark_camera_occlusion "$map" "$trees" "$forests" "$trial/cache" 6 96 500 all --connected-portals
./build/benchmark_zombie_crowd assets/zombies/models "$trial/crowd" --connected-portals
```

The [connected-room report](benchmarks/connected-room-portals-2026-11-18.md)
also gives completed game-frame times and CPU preparation and traversal costs.

### Baked shop portals and sidewalk visibility

The graph trial compares the whole-wall policy with each baked prototype on
the same frames. Export the live shop surfaces and camera batch bounds before
baking. This requires NumPy and Shapely 2.1 with constrained triangulation.

```bash
cmake --build build --target benchmark_camera_occlusion benchmark_zombie_crowd -j4
trial=$(mktemp -d build/benchmarks/visibility-graphs-XXXXXXXX)
map=output/godollo.glb
trees=output/trees.instances.json
forests=output/osm/forest_patches.json
./build/benchmark_camera_occlusion "$map" "$trees" "$forests" "$trial" 1 1 0 all --export-visibility
OPENBLAS_NUM_THREADS=1 .venv/bin/python tools/bake_visibility_trial.py "$trial/geometry.json" "$trial/bake.json"
./build/benchmark_camera_occlusion "$map" "$trees" "$forests" "$trial/direct" 6 96 0 all --visibility-graphs "$trial/bake.json"
./build/benchmark_camera_occlusion "$map" "$trees" "$forests" "$trial/cache" 6 96 500 all --visibility-graphs "$trial/bake.json"
./build/benchmark_zombie_crowd assets/zombies/models "$trial/crowd" --visibility-graphs "$trial/bake.json"
```

`graph_frames` counts frames where the experimental policy supplied a visibility
result. Pair completed times by view and round in `blocks.csv`. The geometry
export includes adjacent pole and guardrail layers when present. The trial
checks the map fingerprint and street batch layout on load. See the
[shop and street results](benchmarks/visibility-graphs-2026-11-18.md).

## Scenario movement CPU microbenchmark

```bash
cmake --build build --target benchmark_zombie_scenario_motion -j4
./build/benchmark_zombie_scenario_motion
```

Use a Release build. This headless fixture advances 1,600 preplanned actors over
32,768 sloping terrain triangles and 16,384 navmesh polygons, at 60 Hz for 120
steps in each of five trials. It measures route following, guarded physical
movement and final navmesh validation. Setup is excluded. The output includes
reused segment-check counts and a final-position checksum.

This isolates the scenario movement pipeline; it excludes perception,
spatial/render updates, crowd, trees, live props and rendering. It is not a
whole-viewer CPU/GPU benchmark or a prediction of real-map frame times.

## Real-map zombie update substeps

The viewer's existing `--profile` now prints milliseconds and query calls per
zombie update for ground queries, capsule contact queries, navmesh segment
coverage, Detour velocity selection and spatial membership updates. The total
covers only `ZombieLayer::updateBehavior()`, excluding weapons and audio from
the older broad `behavior` timer. Stage times are exclusive; the remainder
includes other navigation/behavior work and timer overhead. Detailed clocks
are disabled without `--profile`.

The contact breakdown now separates candidate refresh, triangle, trunk, door
and prop work; ground separates static geometry and props. Parent stage lines
contain self-time: sum their children to obtain inclusive contact/ground totals.
Door candidate and overlap counters distinguish broad-phase work from actual
collisions.

The remaining update work is also split into behavior dispatch, scenario route
control, navigation control, path following, steering trunk lookup/refresh,
body movement, crowd sweeps, root locomotion pose and render notifications.
These parent lines remain exclusive. Headless CSVs include crowd move, neighbor,
budget-stop and empty-sector bypass counts. The [route/crowd/pose evaluation](benchmarks/zombie-route-efficiency-2026-10-24.txt)
records selected changes, trajectory checks and actual viewer measurements.
The [distant traveler evaluation](benchmarks/zombie-distant-travel-2026-10-24.txt)
compares navigation fast paths, physical contact-region proofs and reduced-rate
travel with swept geometry. The selected approach has a full-movement control.
The [sleep fast-forward measurement](benchmarks/sleep-fast-forward-2026-11-06.txt)
records the separate sleep-only approximation, the 30× target, 60 m wake checks,
and a matched short real-map world-update comparison.
The [overlap recovery and route-progress follow-up](benchmarks/zombie-overlap-recovery-2026-10-24.txt)
measures 60-second trajectories, separates ground geometry from other contacts,
and compares periodic correction against the retained movement model.
The [route-progress and remaining movement experiments](benchmarks/zombie-route-progress-2026-10-24.txt)
measure corner reconnection, stationary-update skips and rejected ground/facing/
longer-segment alternatives, including per-actor stall comparisons.
The [December route recovery check](benchmarks/zombie-route-recovery-2026-12-10.md)
revisits the earlier 23 IDs and compares current corner, displacement and
raised-railing recovery with identical scenario routes.
The [ground-support/contact sharing experiment](benchmarks/zombie-ground-support-2026-10-24.txt)
records a rejected small-gain prototype and the unchanged ground-query policy.
See the [contact and ground evaluation, 2026-10-24](benchmarks/zombie-contact-efficiency-2026-10-24.txt)
for the measured decisions and viewer limitations.

For viewer movement comparisons, add `--fixed-step --frames N` to advance the
simulation by exactly 1/60 s each frame. Without that diagnostic flag, the viewer
uses wall-clock delta, so faster runs cover a different amount of simulated time.
`--animation-time` freezes the render animation input, not the simulation clock.
Compare longer trajectories and actor-by-actor progress/stalls too: a short-run
speedup or one final overlap snapshot can miss accumulating failures.

`godollo_viewer --frame-profile FILE` saves asynchronous per-frame GPU and CPU
CSV timings independently of `--profile`, allowing viewer comparisons without
fine-query clocks. Rows may arrive out of frame order; filter warmup by `frame`.
GPU timings can be NaN when unavailable. CPU submission/preparation can include
driver waits, so those columns are not pure arithmetic costs.

For repeatable headless measurements of the current scenario:

```bash
cmake --build build --target benchmark_zombie_updates -j4
./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/test-horde/scenario.toml build/benchmarks/zombie-update-substeps
```

Optional trailing `SPAWN_X SPAWN_Z` chooses the stationary player's position;
a following `full` or `optimized` selects the scenario movement model.
Mixed idle/travel scenarios are supported. A final `--activate-nearest N` starts
the nearest N zombies investigating the observer's position, providing a
repeatable active-pursuit workload without a recorded gameplay session. Normal
perception and attack transitions still run. The setup is outside timing and is
repeated after every population reload. Omit it for ordinary scenario activation.
The [pursuit collision-cache comparison](benchmarks/zombie-chase-cache-2026-11-03.txt)
records a controlled 450-actor investigation workload and movement equivalence.
The [walker update comparison](benchmarks/zombie-walker-updates-2026-12-09.md)
measures typical and slow ticks for the horde and mixed investigation workloads.
The benchmark uses the shared scene loader with vegetation, static geometry,
doors and live-prop collision queries. It alternates three detailed and three
control runs, reloading the seeded population each time. Each run warms up for
60 steps and measures 300 at 60 Hz. It verifies identical final poses and no
runtime path requests. Rendering, audio, networking and physics advancement
are excluded; this is a static-scene zombie update measurement.

For repeating routes, use [walker-patrol](../scenarios/walker-patrol/scenario.toml)
with a distant observer (for example `-526 296 optimized --steps 11999 --rounds 1`)
to keep player perception from interrupting the patrols. `metadata.txt` reports
`preplanned_legs` and `waypoint_bytes` before movement. `routes.csv` lists each
walker's first target. The benchmark checks the search count against all legs
planned at startup, including circular returns. The [patrol checks](benchmarks/zombie-walker-patrol-2026-12-28.md)
cover the sample and compare the existing one-way horde before and after the change.

For long-session diagnosis, append `--steps 72000 --rounds 1` to measure twenty
simulation minutes after the one-second warmup. A single round is detailed;
multiple rounds retain alternating control/detailed runs and final-pose checks.
Traveler diagnostics separate direct full movement, fallback entry and cooldown
updates, attribute fallback causes, and distinguish conservative scene rejection
from an actual blocking contact. Full-solver inclusive time and its coverage
time overlap the ordinary stage timings. See the
[twenty-minute fallback investigation](benchmarks/traveler-fallbacks-2026-11-04.txt).

`--warmup-steps N` selects an unmeasured fixed-step warmup (default 60), allowing
an aged scenario to be timed without profiling its entire history. Optional
`--profile-block-steps N` alternates unprofiled/profiled blocks inside detailed
rounds; zero retains the default continuous profiling. A 61-step block avoids
locking the sample to the 6-step navigation and 16-step fallback cycles. CSV
`detailed` identifies each frame's actual profiling mode. Navigation steering
counts are cumulative; difference them over a measurement window. `routes.csv`
records original traveler starts/goals. `window-start.csv` records their positions,
locomotion clocks and active routes immediately before the first measured round.
Compare this with final poses and the route status and locomotion clocks in
`quality.csv` to count stalls over the measured window. The per-step CSV also
counts accepted crowd stops and slides in profiled frames.
The `crowd_reused_cells` and `crowd_uncached_cells` columns count fine-grid
cell lookups served by a sector table or by hashing respectively. Both
include empty cells. Empty-sector skips and long sweeps iterating the entire
occupied-cell map do not perform these lookups. The separate
`crowd_neighbor_checks` column counts the actual body tests.
The [cell reuse study](benchmarks/crowd-cell-reuse-2026-12-13.md) covers
packed movement, sparse crowds and the two town scenarios.
The [shared collision query comparison](benchmarks/game-performance-2026-12-26.md#zombie-collision-queries)
checks contact order and movement alongside update and gameplay timings.
The [distant fallback cadence benchmark](benchmarks/traveler-nav-cadence-2026-11-04.txt)
records an aged control/cached comparison, route progress and collision limits.
The startup and aged windows, a rejected slope shortcut and a 1,500-zombie
viewer replay are covered in the [crowd queue comparison](benchmarks/traveler-crowd-2026-11-19.md).

Raw CSVs and scene/timer metadata go in the requested output directory. Report
both control and detailed totals to reveal instrumentation overhead. On x86-64
with GCC-compatible intrinsics, an invariant counter is calibrated on one CPU;
query samples that migrate CPUs are omitted and counted. Other platforms or
failed calibration use `steady_clock`. Counter calibration and setup are
excluded from the measurements. For controlled Linux comparisons, `taskset -c
0` pins the benchmark to CPU 0; choose an allowed CPU for the host. The viewer
does not change CPU affinity. Fine-grained timers can be expensive when the
host's clock source requires slow reads; do not treat heavily perturbed stage
times as normal execution costs.

Measured example: [1,600-zombie real-map substeps, 2026-10-23](benchmarks/zombie-update-substeps-2026-10-23.txt).

The [53,000-actor corridor visibility investigation](benchmarks/corridor-zombie-visibility-2026-10-27.txt)
separates pursuit from traveler simulation and records an 80-second matched
camera-distance rejection comparison, with unchanged final captures.

Cumulative optimization results: [contact and coverage experiments, 2026-10-24](benchmarks/contact-coverage-first-four-2026-10-24.txt).
The real-map harness now also saves `final-poses.bin` for exact cross-version
final-pose comparisons, and CSVs include certified-region reuse/build counters.

For differential collision experiments, build `capture_collision_queries` and
run `./build/capture_collision_queries /tmp/collision.bin`. Compare captures
from two builds on the same platform with `cmp`: the fixture exercises 48,000
capsule contacts and 96,000 cached/uncached ground queries, including slopes,
edges and large world coordinates. The explicit-field binary is a local test
artifact, not a portable runtime format.

The separate `validate_zombie_travel` target performs untimed real-map quality
checks for 600 steps: physical contacts, padded contacts, navmesh containment,
coordinate-precision-aware speed bounds, ground offsets and crowd separation.
It does not run alongside timing measurements. An optional final-pose capture
checks a saved variant against the same scene without advancing it.
The validator reads the full capture, including reserved interior slots,
and reports movement checks for the scenario travelers only.

```bash
cmake --build build --target validate_zombie_travel -j4
./build/multiplayer/validate_zombie_travel output/godollo.glb \
  scenarios/test-horde/scenario.toml build/benchmarks/travel-quality optimized -526.465 296.095
```

The X/Z arguments are fixture coordinates for the current map, not generic map
centers. Physical contacts use zero skin; padded contacts are reported separately.
The quality case uses current collision queries after each update, with fixed
prop/door poses and no physics advancement. It is not an exhaustive guarantee
for moving props, different maps or every terrain/obstacle configuration.

## Terrain-surface and camera-depth experiment

The render harness accepts `--compare-depth` and `--1080p`. The comparison runs
24-bit conventional, 32-bit float conventional and 32-bit float reversed camera
depth on identical geometry. Each round rotates the three modes; allocation,
60-frame warmup and captures remain outside measurement. CPU visibility, draw
order, lighting and shadow formats are unchanged. Without `--1080p` the scene
is 1280x720; with it, 1920x1080. No larger scene target is used by this experiment.

```bash
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json build/forest_perf/billboard-views.txt \
  shaders build/benchmarks/terrain-depth-1080 6 128 all --compare-depth --1080p
.venv/bin/python tools/summarize_render_benchmark.py build/benchmarks/terrain-depth-1080
```

For the standard 100,000-zombie control, `--depth-mode 0`, `1`, or `2` chooses
24-bit conventional, 32-bit float conventional, or 32-bit float reversed depth.
Its scene resolution stays 1280x720. `--compare-depth` instead rotates all three
modes within each of six rounds on one loaded population/context. Untimed GPU
fences finish warmup; `throughput.csv` records completed block time per frame,
including CPU simulation/preparation/render, query scheduling and the final GPU
drain. Presentation and VSync are excluded. Use this matched control when
separate-process GPU elapsed results disagree on integrated hardware.
Select the same mode and assets when
comparing revisions; record the actual mode from metadata.

The real-map headless `benchmark_zombie_updates` accepts a trailing
`--collide-overlays` to include the new fitted road/path/railway meshes in the
collision world. The default excludes them. Use the same regenerated map,
scenario, seed, observer and travel mode in both runs. CSVs report ground and
contact stages separately; metadata includes owned collision allocation bytes.
Compare the control runs for total cost and the instrumented runs for attribution.
Expect small height/pose differences between variants; require each to preserve
ground support, blocker clearance and navmesh coverage independently.

```bash
./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/test-horde/scenario.toml build/benchmarks/terrain-no-overlays
./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/test-horde/scenario.toml build/benchmarks/terrain-with-overlays --collide-overlays
```

Run measured GPU/CPU cases sequentially after generation, compilation and other
heavy work have finished. Background CPU work can affect this integrated GPU.

Recorded experiment: [terrain surfaces and reversed depth, 2026-11-01](benchmarks/terrain-surfaces-reversed-z-2026-11-01.txt).

The [master integration measurements, 2026-11-02](benchmarks/reversed-z-master-integration-2026-11-02.txt)
cover the current distant rectangle/multi-draw implementation, a 100,000-zombie
control, and a longer repeat of the initially worse stationary-overview tail.
They retain mixed per-case and per-round results rather than claiming a uniform
performance improvement.
