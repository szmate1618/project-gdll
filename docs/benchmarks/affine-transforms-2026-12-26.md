# Affine transforms and game performance on Radeon 660M

The largest improvement came when the player pulled the trigger. In the
crowded street, CPU work on frames with a pistol shot fell from 11.06 to
7.69 ms. Over the whole run, including frames between shots, completed
frame time fell 2.46%. Walking without firing showed little change.
Reusing transforms accounts for most of the savings in hit queries.
In a [follow-up replay](affine-breakdown-2026-12-26.md),
reuse alone saved 1.26 ms per zombie target search. Faster multiplication
of the remaining bone matrices saved only a few microseconds.

## Game measurements

The control was unmodified `master` at `22d79b83cdb44b4e15788854257e5de508503454`.
Both builds used GCC 14.2, C++17, Release `-O3 -DNDEBUG`, GLM 1.0.1, no
LTO, PGO or global AVX flags, and the same prepared Gödöllő map and actors.
The machine had a Ryzen 5 7535HS and integrated Radeon 660M running Mesa
24.2.8 with OpenGL 4.6. All scenes ran at 1280 × 720. The display was
hidden and audio disabled. The machine was shared, so small changes can
reflect other work, driver scheduling and clock speed.

The [walk harness](../../src/gameplay_walk.hpp) ran the actual viewer with
the default 1,000 m distant scenery cache. Each launch advanced 1,080 fixed
1/60 s steps at noon. After 120 settling frames, eight blocks each skipped
24 frames and timed 96, including simulation, rendering, HUD and a final
GPU drain. These are completed frame times without a display swap. The FPS
equivalent is 1,000 divided by mean ms/frame. Runs alternated control first
and optimized first. Negative time changes are faster.

| Route | Pairs | Control ms | Optimized ms | FPS equivalent | Time change | Changes by launch pair |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Street, 8 zombies | 4 | 3.500 | 3.447 | 285.7 → 290.1 | −1.52% | −4.02%, −1.43%, −0.33%, −0.32% |
| Same street, 100 zombies and 8 dogs | 2 | 4.815 | 4.821 | 207.7 → 207.4 | +0.13% | +0.36%, −0.09% |
| Forest, 8 zombies | 2 | 3.761 | 3.764 | 265.9 → 265.7 | +0.10% | +3.67%, −3.40% |
| Crowded street with 12 pistol shots | 4 | 6.543 | 6.382 | 152.8 → 156.7 | −2.46% | −2.98%, −0.81%, −2.63%, −3.40% |

On the ordinary street the optimized build won 18 of 32 blocks, and the
median block changed from 3.171 to 3.169 ms. The two later pairs each saved
about 0.011 ms. Treat the observed 1.5% mean as a small, variable result.
The crowded and forest timings were effectively flat.

With no firing, all 64 block endpoints, travel distances and visible zombie
counts matched. Each launch covered 26.71 m on the street, 1.05 m in the
crowd and 2.44 m in the forest during timed frames. The last two routes
involved very little travel. All 128 pre-HUD depth samples and 126 color
samples matched. Both color differences were on the ordinary street, where
repeat controls also varied. Mean town calls differed by at most 0.042 per
frame in a block. There were no reported GL errors.

### Pistol shots in the crowded street

Each launch fired twice per block for six blocks and then continued
walking for two blocks. The optimized build finished 25 of the 32 blocks
faster. Each launch covered 2.16 m during timed frames. The table below
isolates the 48 successful shot frames per build. The intervals overlap.

| Mean per firing frame | Control ms | Optimized ms | Time change | Faster shots | p95 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Weapon update | 5.34 | 2.80 | −47.5% | 42/48 | 9.74 → 5.31 |
| Simulation including weapons | 8.29 | 5.21 | −37.1% | 43/48 | 13.42 → 9.58 |
| Total CPU work | 11.06 | 7.69 | −30.5% | 43/48 | 15.35 → 13.09 |

Weapon update time fell by 36–61% across the four pairs. All sampled
camera positions, travel distances, actor counts, shot frames and ragdoll
counts matched. All 64 pre-HUD color and depth pairs also matched. Two
earlier exploratory pairs had random severed-part motion and produced
different images even between control launches. The table uses only runs
with both shot spread and severed-part motion seeded identically.

One large hitch remained in both builds. On the frame immediately after the first shot,
preparation alone took 609–614 ms on the control and 595–617 ms on the
optimized build. The full-run averages include this frame. The timing
identified the stage. A [follow-up investigation](first-shot-2026-12-26.md)
isolated the cause and measured the fix.

### Where frame time went

The frame profiles below report milliseconds from control to optimized.
CPU simulation, preparation and rendering are means. CPU work includes
other CPU tasks and excludes the separate presentation interval. GPU
samples are asynchronous and overlap the CPU. Percentiles use individual
frames within the timed blocks. Missing GPU samples are omitted.

| Scene | Simulation | Preparation | CPU rendering | CPU work | GPU | Presentation |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Street | 0.927 → 0.928 | 0.531 → 0.521 | 1.688 → 1.666 | 3.147 → 3.116 | 3.267 → 3.232 | 0.342 → 0.322 |
| Crowded | 2.426 → 2.448 | 0.236 → 0.242 | 2.020 → 2.014 | 4.684 → 4.705 | 3.988 → 3.961 | 0.120 → 0.105 |
| Forest | 1.267 → 1.262 | 0.289 → 0.284 | 2.122 → 2.145 | 3.679 → 3.692 | 3.448 → 3.419 | 0.071 → 0.062 |
| Gunfire | 2.765 → 2.667 | 1.452 → 1.434 | 2.215 → 2.168 | 6.433 → 6.270 | 5.639 → 5.538 | 0.097 → 0.095 |
| Idle 100k | 0.003 → 0.004 | 0.002 → 0.002 | 5.526 → 5.574 | 5.530 → 5.579 | 3.957 → 3.941 | 0.000 → 0.000 |
| Moving 100k | 5.265 → 5.260 | 7.685 → 6.461 | 10.790 → 10.587 | 23.740 → 22.307 | 8.552 → 8.536 | 0.000 → 0.000 |

| Scene | CPU work p95/p99 | GPU p95/p99 | Valid GPU samples |
| --- | ---: | ---: | ---: |
| Street | 5.48/14.73 → 5.37/12.39 | 6.32/12.75 → 6.28/12.52 | 3062 → 3065 |
| Crowded | 8.99/11.10 → 8.88/10.64 | 7.56/11.67 → 7.40/12.31 | 1535 → 1536 |
| Forest | 6.53/9.24 → 6.72/10.11 | 6.68/10.12 → 6.58/10.13 | 1536 → 1536 |
| Gunfire | 10.04/23.25 → 9.63/23.60 | 8.84/21.69 → 8.76/20.87 | 3072 → 3071 |
| Idle 100k | 10.07/11.14 → 10.11/11.18 | 5.70/5.93 → 5.74/5.96 | 1536 → 1536 |
| Moving 100k | 24.38/25.04 → 22.87/23.75 | 16.75/18.44 → 17.18/18.46 | 1536 → 1536 |

## Controls

The [20 outdoor views](../../tests/outdoor_views.txt) used three rounds of
48 frames per view in one launch per build. The mean was 2.760 → 2.765 ms
(+0.18%). All 20 RGB images and depth hashes matched exactly, as did
camera settings and geometry counts. This control includes forest interiors,
a clearing, an aerial view, streets, night lighting and a vehicle.

The [open crowd](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
used four alternating pairs of launches. Each ran six rounds of 32 warmup
and 64 timed frames. Every timed frame submitted all 100,000 actors in 10
camera draws with 6 million triangles. All before/after captures matched.

| Open crowd | Control ms | Optimized ms | Mean time change | Changes by launch pair | Faster rounds |
| --- | ---: | ---: | ---: | --- | ---: |
| Idle | 5.879 | 5.942 | +1.07% | +4.79%, +0.10%, +0.20%, −0.67% | 12/24 |
| All moving | 24.019 | 22.595 | −5.93% | −5.30%, −6.72%, −6.37%, −5.29% | 24/24 |

The moving case translates every actor and turns half of them without
navigation or active AI. The largest change was in CPU preparation, which
fell by 1.22 ms. The measured transform-only update loop in
[`Renderer::updateZombies`](../../src/zombie_renderer.cpp) stayed unchanged
and these actors use shared baked animation. The timing difference repeated
for these binaries, but the experiment does not identify AVX as its cause.
The idle case split evenly by round. Its first pair accounts for most of
the mean slowdown.

## Actor CPU work

[The focused benchmark](../../tests/benchmark_actor_transforms.cpp) calls
the game's shot, melee and ragdoll code on a 25-bone dog and 34-bone
ZombieFemale_A. Each process warms up for two rounds and times eight more,
pinned to logical CPU 4. Four pairs of launches gave 32 matched rounds.
The mean time per operation includes hit selection and pose preparation.
Ragdoll timing starts after eight physics steps and holds the bodies fixed.
It measures updating the skin, excluding the physics solver.

| Operation | Calls per round | Control µs | Optimized µs | Mean time change | Range across four pairs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Dog shot trace | 512 | 27.91 | 15.20 | −45.5% | −46.7% to −44.0% |
| Zombie shot trace | 128 | 104.09 | 54.87 | −47.3% | −48.4% to −46.9% |
| Zombie melee query and sweep | 64 | 219.21 | 117.63 | −46.3% | −47.0% to −45.4% |
| Zombie ragdoll skin | 4,096 | 1.350 | 1.065 | −21.1% | −25.2% to −15.7% |

All 32 rounds were faster for each operation and the corresponding
checksums matched. These are isolated costs for one target. The game also
checks visibility, weapon state, occlusion and other potential targets.

### How much did AVX contribute?

A scratch build ran both implementations in the same executable to keep
code layout fixed. The test added an environment check to the one-time
CPU feature check to force the fallback in alternating launches. It used
the same pinning, warmups and four pairs as above. Each palette round
called `applyInverseBinds` 100,000 times on the rig's reference pose and
reused the output buffer. Each result was first checked against GLM.

| Work | Portable | AVX | Mean time change |
| --- | ---: | ---: | ---: |
| 25-bone dog palette | 72.4 ns | 47.4 ns | −34.6% |
| 34-bone zombie palette | 111.7 ns | 77.9 ns | −30.2% |
| Full dog shot | 14.95 µs | 15.06 µs | +0.76% |
| Full zombie shot | 55.10 µs | 54.91 µs | −0.34% |
| Full zombie melee query | 116.43 µs | 116.39 µs | −0.04% |
| Ragdoll skin | 1.095 µs | 1.057 µs | −3.44% |

Both palette sizes and ragdoll skinning improved in 32 of 32 rounds.
For a shot, the palette is only tens of nanoseconds of a query that takes
tens of microseconds. Most of the query improvement was already present
with portable math and reuse. Comparing two separately linked binaries
gave noisier results for dog shots (+3.4% with AVX), so the small
differences in the full query timings are inconclusive.

## What changed

- [Affine products](../../src/affine_transform.hpp) omit the fourth
  coefficient only when the right matrix has bottom row `0 0 0 1`.
  They keep all four lanes of the left matrix, including nonuniform scales,
  reflection and shear. Translation and quaternion rotation can be built
  directly. Projection matrices and arbitrary inverses keep general math.
- [Skinning](../../src/skinning_palette.cpp) computes a matrix per bone
  once for a pose and shares it across affected vertices and wound regions.
  GCC and Clang on x86 can process two columns per AVX vector, selected at
  runtime per palette. Other targets use the portable affine loop. The
  [loader](../../src/animated_model.cpp) validates the inverse binds.
- Melee triangles share a frame and its inverse. Ragdolls reuse inverses
  from activation, refreshing them if the reference moves. Vehicle panels
  share their world transform across meshes in a draw pass.

## Verification

The 60 focused CPU and integration tests passed, including map walking,
mesh hits, ragdoll reference shifts and vehicle placement. Nine hardware
OpenGL tests and the standalone dog renderer check passed. The
[affine test](../../tests/test_affine_transform.cpp) also passed with
undefined-behavior checks and separately with the portable fallback
compiled alone on x86. It covers offset storage, in-place operation,
reflection, shear, collapsed bases and a non-affine left operand. Numeric
equality allows signed zero to differ. Other processors, Windows and
multiplayer tick times were outside this measurement.

## Reproduction

Use separate Release builds for the control and this revision. Use the
same prepared assets, shaders and map for both. In each build run from
the source root with a fresh output directory per launch. The reference
map, tree and forest SHA-256 prefixes were `b84d6b2f5796`, `61ad0d611438`
and `142a91d52084`. Keep default graphics preferences beside each executable.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DGD_VIEWER=ON -DBUILD_TESTING=ON
cmake --build build -j8 --target godollo_viewer benchmark_zombie_crowd benchmark_render_wins
mkdir -p build/benchmarks
out=$(mktemp -d build/benchmarks/affine.XXXXXXXX)
measure_walk() {
    local name=$1
    shift
    ./build/godollo_viewer output/godollo.glb --hidden --fixed-step --frames 1080 \
      --windowed --resolution 1280x720 --time-of-day 12 --day-length 0 --no-audio \
      --doodad-save "$out/$name.json" --window-save "$out/$name.sav" \
      --screenshot "$out/$name.ppm" --frame-profile "$out/$name.csv" \
      --zombie-radius 150 "$@" > "$out/$name.log" 2>&1
}
measure_walk street --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 8
measure_walk crowded --spawn -526.465 296.095 --benchmark-walk -90 --zombie-count 100 --dog-count 8
measure_walk forest --spawn 2354.35 -1250.22 --benchmark-walk 180 --zombie-count 8
./build/benchmark_zombie_crowd assets/zombies/models "$out/idle"
./build/benchmark_zombie_crowd assets/zombies/models "$out/moving" --moving
./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
  output/osm/forest_patches.json tests/outdoor_views.txt shaders "$out/views" 3 48 all \
  --throughput --building-appearance --world-shading-cache --distant-cache
```

For the focused timings, copy just the new benchmark source and its three
CMake target lines to the control before building it. Each executable must
link against its own revision's libraries.

```bash
cmake --build build -j8 --target benchmark_actor_transforms
taskset -c 4 ./build/benchmark_actor_transforms > "$out/actors.log"
```

For the extra gunfire run, use temporary copies of both builds with the
same small input script. In `src/main.cpp`, initialize
`viewer::ShotInaccuracy shotInaccuracy{12345};` and add the following
immediately after the `walk->input` call.

```cpp
if (walk && frameCount >= 120 && frameCount < 840)
    app.weapons.trigger(frameCount % 120 == 36 || frameCount % 120 == 66);
```

In `src/zombie_dismemberment.cpp` seed the generator in `severRandom()`
with `45678u` for both runs. In the `fireWeapons` lambda, take a
`glfwGetTime()` reading immediately before `updateWeapons` and another on
entering its success branch. Record the zero-based frame number, elapsed
time and active ragdoll count. Run the crowded walk command above with
fresh output paths. Frame numbers in the profile CSV start at one.
Join samples by the CSV `frame` field since asynchronous GPU queries can
write them out of order. All input and seed changes were confined to the
comparison builds.
