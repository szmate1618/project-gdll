# Road edges and foundation weathering, 2026-12-27

On the open street the [ground changes](../../assets/terrain/README.md)
cost **0.30 ms per frame with ambient occlusion off and 0.42 ms with it on**
over the previous game. The original proposal cost 1.50 and 1.45 ms on the
same route. At 1080p the optimized version recovered 80% and 71% of that
extra time, respectively.

The base is revision `134e6988`. The proposal was a temporary renderer
experiment. It evaluated three gravel layers, erosion and wall growth per
pixel and submitted 32 additional grass candidates per square metre. The
optimized renderer bakes the patterns once per scene and refreshes the
road and building masks and root lists with the 64 m local ground field.
Eight slots per square metre reduce extra candidate vertices from 551,520
to 137,880 in a field containing roads or buildings. Ordinary meadow grass
keeps its existing slot. The additional texture storage is about 11.7 MiB.
Individual pebbles, growth patches and tuft density differ from the proposal.

## Completed frames

All three versions ran on a Ryzen 5 7535HS with integrated Radeon 660M,
Mesa 24.2.8, AC power and the performance profile. The builds used GCC 14.2
in Release mode with `-O3 -DNDEBUG`. Shadow resolution was 3072². Hidden
windows skip display swap. Each frame time is the mean over two launches in
opposite orders. FPS is the reciprocal of the mean time.

| Scene | AO | Base ms | Proposal ms | Optimized ms | Added vs base | Optimized FPS | Saved vs proposal |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Clear street | off | 6.705 | 8.205 | 7.008 | +0.303 ms | 142.7 | +1.197 ms |
| Clear street | on | 8.983 | 10.429 | 9.408 | +0.424 ms | 106.3 | +1.021 ms |
| Crowded street | off | 6.843 | 7.312 | 7.032 | +0.189 ms | 142.2 | +0.280 ms |
| Crowded street | on | 8.912 | 9.511 | 9.197 | +0.285 ms | 108.7 | +0.314 ms |
| Open 100k | off | 6.354 | 6.194 | 6.365 | +0.011 ms | 157.1 | -0.171 ms |
| Open 100k | on | 6.385 | 6.172 | 6.473 | +0.088 ms | 154.5 | -0.301 ms |

Both 1920×1080 routes used the same prepared Gödöllő map, spawn and heading,
one fixed 1/60 s simulation step per frame, a frozen sun and no audio. The
viewer retained adaptive terrain and ordinary material caching. The first
120 frames settled the scene. The next four blocks each warmed up for 24
frames and timed 96 completed frames including simulation, preparation and
rendering. That gives 768 timed frames per version per AO setting.

The clear route travelled 15.39 m during timed blocks. With 100 zombies,
the player covered only 1.37 m before being surrounded. This second route
spends most of its time looking at actors. Movement, camera endpoints and
actor counts matched by block. The eight sampled colour and depth checks
repeated within each version. The visual changes intentionally alter
samples across versions.

The separate [open 100k case](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
used a 1280×720 field with no streets or houses. All 100,000 idle actors
were submitted in ten calls and six million triangles. Each launch timed
six rounds of 64 frames after 32 warmup frames per round.
The control images matched across versions for each AO setting. Relative
to the base, the optimized build added 0.01 ms with AO off and 0.09 ms
with it on. The sign of both differences reversed between launches. This
CPU-limited case shows no consistent cost from the new surfaces.

## Direct material close-ups

The first ten views reproduce the original preview at 1920×1080, with
full-resolution terrain, trees, water and crops, without actors, HUD or
material pages. The last six are controls. Each number is the mean elapsed
time in milliseconds over four warm rounds of 32 frames. Each pair is AO
off / on. The base and proposal use the earlier same-machine capture runs.
The optimized run used the same cameras, lighting, vegetation and draw
counts, with AO order alternating by camera and round. These runs exclude
initial pattern generation and field updates while walking.

Across the ten preview cameras the added cost fell from 5.31 to 0.96 ms.
Road close-ups averaged 1.27 ms above the base and wall close-ups 0.58 ms.
The aerial and town controls were slightly slower than the proposal in
completed time. Those differences are small relative to round-to-round
variation. For example, with AO off the aerial rounds spanned 9.00–9.87 ms
for the proposal and 9.44–10.00 ms for the optimized version.

| Camera | Base off / on | Proposal off / on | Optimized off / on | Saved off / on |
| --- | ---: | ---: | ---: | ---: |
| 01 Park path | 7.81 / 9.88 | 13.44 / 15.50 | 9.36 / 11.18 | 4.08 / 4.32 |
| 02 Gravel bend | 8.44 / 10.64 | 14.47 / 16.79 | 9.76 / 12.11 | 4.71 / 4.69 |
| 03 Beneath the tree | 8.12 / 10.66 | 12.66 / 15.18 | 9.09 / 11.97 | 3.57 / 3.21 |
| 04 Palace grounds | 6.72 / 8.84 | 12.44 / 14.45 | 8.39 / 9.92 | 4.05 / 4.52 |
| 05 Residential street | 8.58 / 11.09 | 12.77 / 15.03 | 9.63 / 12.10 | 3.14 / 2.92 |
| 06 Dappled shade | 10.06 / 12.56 | 14.64 / 17.25 | 10.60 / 13.32 | 4.05 / 3.93 |
| 07 Ochre house | 9.68 / 12.13 | 13.01 / 15.33 | 9.87 / 12.65 | 3.14 / 2.68 |
| 08 Inside corner | 9.92 / 12.47 | 15.48 / 17.93 | 10.24 / 13.02 | 5.25 / 4.92 |
| 09 Worn plaster | 8.90 / 11.80 | 16.59 / 18.97 | 9.99 / 12.50 | 6.60 / 6.47 |
| 10 Roadside house | 9.42 / 11.81 | 15.65 / 18.15 | 10.23 / 12.83 | 5.41 / 5.32 |
| 100 m forest cutoff | 11.75 / 14.19 | 13.25 / 15.63 | 12.05 / 14.53 | 1.19 / 1.10 |
| Forest | 11.44 / 13.71 | 12.57 / 14.96 | 11.44 / 13.85 | 1.12 / 1.11 |
| Clearing | 7.45 / 8.86 | 8.15 / 9.48 | 7.91 / 9.23 | 0.24 / 0.25 |
| Aerial | 9.31 / 9.97 | 9.46 / 9.77 | 9.82 / 9.97 | -0.36 / -0.20 |
| Facade | 6.17 / 8.08 | 7.01 / 8.77 | 6.51 / 8.28 | 0.50 / 0.49 |
| Town | 7.59 / 9.94 | 7.74 / 10.02 | 7.96 / 10.21 | -0.22 / -0.19 |

## Close detail with material caching

The original experiment lost stone outlines when the whole shoulder
was stored in a material page. The optimized shader blends the gravel after
the page lookup. A separate AO-on check used the park path, gravel bend and
roadside house at −33° pitch, with the ground cache active. Corresponding
road crops in direct and cached 1080p captures differed by 0.20–0.40 on
average per 8-bit channel. The sum of horizontal and vertical mean absolute
differences between adjacent greyscale pixels was 1–2% higher with caching.
The inside-corner wall crop measured 5% lower. These are local sharpness
checks, separate from the timing runs.

The terrain and building tests also exercised neutral ground, overlapping
road coverage, rail exclusions, sloping foundations, cached walls and
disabling ground detail. They passed with the shaders in an extracted
Linux package outside the checkout.

## Timing detail

All times below are milliseconds. Simulation, preparation and render are
CPU intervals. Present measures the interval after the render call,
including end-of-block waits on the hidden walk. The crowd harness does
not present. GPU mean and percentiles use returned asynchronous samples
only. CPU and GPU intervals overlap. The last column counts GPU samples
longer than 16.67 ms.

| Scene | AO | Version | Run 1 | Run 2 | Sim | Prep | Render | Present | GPU | p95 | p99 | >16.67 / GPU samples |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Clear street | off | Base | 6.70 | 6.71 | 0.63 | 3.06 | 1.97 | 1.00 | 6.39 | 9.26 | 10.04 | 0 / 761 |
| Clear street | off | Proposal | 8.20 | 8.21 | 0.62 | 4.28 | 2.02 | 1.25 | 7.86 | 10.72 | 11.85 | 0 / 759 |
| Clear street | off | Optimized | 7.03 | 6.99 | 0.66 | 3.12 | 2.15 | 1.05 | 6.69 | 9.57 | 10.40 | 0 / 761 |
| Clear street | on | Base | 8.96 | 9.00 | 0.64 | 5.16 | 2.12 | 0.99 | 8.69 | 11.97 | 12.68 | 0 / 768 |
| Clear street | on | Proposal | 10.41 | 10.45 | 0.63 | 6.38 | 2.17 | 1.16 | 10.11 | 13.33 | 14.13 | 0 / 768 |
| Clear street | on | Optimized | 9.39 | 9.43 | 0.63 | 5.54 | 2.16 | 1.03 | 9.08 | 12.36 | 13.02 | 0 / 768 |
| Crowded street | off | Base | 6.90 | 6.79 | 1.94 | 1.51 | 2.39 | 0.98 | 6.47 | 9.42 | 16.06 | 7 / 767 |
| Crowded street | off | Proposal | 7.26 | 7.36 | 1.96 | 1.84 | 2.44 | 1.06 | 6.90 | 9.46 | 11.58 | 4 / 768 |
| Crowded street | off | Optimized | 7.03 | 7.04 | 2.01 | 1.54 | 2.48 | 0.97 | 6.61 | 9.58 | 13.63 | 6 / 766 |
| Crowded street | on | Base | 8.97 | 8.85 | 2.05 | 3.27 | 2.61 | 0.95 | 8.54 | 11.94 | 12.67 | 4 / 768 |
| Crowded street | on | Proposal | 9.51 | 9.51 | 1.95 | 3.94 | 2.54 | 1.04 | 9.13 | 12.68 | 13.95 | 2 / 768 |
| Crowded street | on | Optimized | 9.26 | 9.14 | 1.94 | 3.68 | 2.51 | 1.00 | 8.82 | 12.17 | 13.40 | 3 / 768 |
| Open 100k | off | Base | 5.97 | 6.74 | 0.00 | 0.00 | 5.99 | 0.00 | 3.75 | 5.59 | 6.29 | 0 / 768 |
| Open 100k | off | Proposal | 6.15 | 6.24 | 0.00 | 0.00 | 5.83 | 0.00 | 3.95 | 5.79 | 6.54 | 0 / 768 |
| Open 100k | off | Optimized | 6.33 | 6.40 | 0.00 | 0.00 | 5.97 | 0.00 | 3.88 | 5.73 | 7.75 | 0 / 768 |
| Open 100k | on | Base | 6.13 | 6.64 | 0.00 | 0.00 | 5.92 | 0.00 | 4.03 | 5.94 | 6.44 | 0 / 768 |
| Open 100k | on | Proposal | 6.21 | 6.13 | 0.00 | 0.00 | 5.72 | 0.00 | 4.03 | 5.98 | 6.31 | 0 / 768 |
| Open 100k | on | Optimized | 6.43 | 6.51 | 0.00 | 0.00 | 6.01 | 0.00 | 4.05 | 6.01 | 6.31 | 0 / 768 |

## Cosmetic detail slider

A separate check after linking foundation grime to facade wear compared
the four [cosmetic detail settings](../VIEWER.md#settings) in the same
Release executable. It used the sixteen 1080p cameras above plus the three
downward views at −33°. Each mode ran twice in rotated, reversed order,
with AO off and on. Each round timed 32 completed frames after warmup,
for 1,216 frames per mode and AO choice. Terrain shading ran at full
resolution. The camera, vegetation and shadow counts matched. Low and Off
skipped the grass draw. No vehicles, simulation, display swap or menu
switching time entered the measurements.

All times are milliseconds. Each pair is AO off / on. The GPU timer runs
asynchronously and overlaps CPU submission.

| Detail | Completed frame | CPU submission | GPU mean | GPU p95 | GPU p99 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Off | 7.64 / 9.84 | 1.70 / 1.67 | 6.24 / 8.14 | 9.57 / 11.83 | 12.15 / 12.29 |
| Low | 8.49 / 10.86 | 1.67 / 1.71 | 6.89 / 8.85 | 9.82 / 12.16 | 10.99 / 12.93 |
| Cached | 9.79 / 12.04 | 1.78 / 1.84 | 8.01 / 10.12 | 10.19 / 12.71 | 11.75 / 14.47 |
| Full | 9.85 / 12.02 | 1.70 / 1.75 | 8.04 / 10.10 | 10.30 / 12.58 | 12.12 / 14.42 |

Cached and Full were effectively tied. With AO off, the two round means
were 9.76 and 9.83 ms on Cached and 9.90 and 9.81 ms on Full. The adaptive
cache used wall pages in six views and ground pages in three. The largest
repeatable change with most of the paint and ground texture still visible
was the move to Low. That saved 1.30 ms with AO off and 1.18 ms with AO on.
The parked car comparison checked appearance separately.

In the 720p open field all eight configurations submitted 100,000 idle
zombies in ten draws with six million triangles. The captures matched.
Over six rounds of 64 frames each, mean frame times across the four
settings ranged from 6.26 to 6.57 ms with AO off and 6.39 to 6.77 ms with
AO on. Individual rounds overlapped across settings. The control showed
no consistent benefit from lowering surface detail.

To compare settings in the viewer on the route below, pass
`--cosmetic-detail off`, `--cosmetic-detail low`, `--cosmetic-detail cached`
or `--cosmetic-detail full`. The fixed-view measurements used a local
capture harness with `Renderer::setCosmeticDetail` and
`Renderer::setAmbientOcclusion` between warmup blocks.

## Repeat the routes

Use a separate Release build with matching shaders for each revision.
The original procedural proposal exists only in the local benchmark
harness. To repeat the [gameplay walk](../BENCHMARKS.md#first-person-gameplay-walk)
with the shipping viewer, run from the repository root with the usual
prepared map and vegetation. Repeat with the run order reversed.

```bash
cmake --build build --target godollo_viewer -j4
mkdir -p build/benchmarks
trial=$(mktemp -d build/benchmarks/ground-walk-XXXXXXXX)
mkdir "$trial/userdata"
cp build/godollo_viewer "$trial/"
for ao in false true; do
    cat > "$trial/userdata/settings.toml" <<SETTINGS
schema_version = 1
[graphics]
fullscreen = false
render_resolution = "1920x1080"
distant_scenery_meters = 1000
shadow_casters = "objects"
skip_highest_detail = false
scenery_atlas = false
predictive_scenery = true
gpu_queue_limit = 0
cosmetic_detail = "cached"
ambient_occlusion = $ao
[audio]
volume = 0.5
SETTINGS
    for route in clear crowded; do
        set -- --no-zombies
        if [ "$route" = crowded ]; then
            set -- --zombie-count 100 --zombie-radius 150
        fi
        name="$trial/$route-$ao"
        "$trial/godollo_viewer" output/godollo.glb --shader-dir "$PWD/shaders" \
            --sun-shadow-resolution 3072 --hidden --fixed-step --frames 600 \
            --windowed --resolution 1920x1080 --time-of-day 15.5 --day-length 0 \
            --no-audio --scrub-clumps --clouds --spawn 266.651 -654.739 \
            --benchmark-walk -86 "$@" --doodad-save "$name.json" \
            --window-save "$name.sav" --screenshot "$name.ppm" \
            --frame-profile "$name.csv" > "$name.log" 2>&1 || exit 1
    done
done
```
