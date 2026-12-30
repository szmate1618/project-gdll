# Box3D upgrade on 30 December 2026

The control used [September](https://github.com/erincatto/box3d/tree/f555ee42084e0b43cbffa863f40bff8117c08896)
with the existing game patches and the interim 2,048-triangle limit.
The trial used [December](https://github.com/erincatto/box3d/tree/804557eb957ae77454c33f09b34a23bd4ffb0708)
with the [updated extensions](../../patches/README.md). Both builds used
GCC 14.2 in Release mode on a Ryzen 5 7535HS running Linux, with detailed
stage timing off. These are headless measurements of the integrated game.
The solver, game adaptations and contact selection all changed together.

## Physics behavior

- In the [vehicle fixtures](../../tests/test_vehicle_handling.cpp), the largest
  ride-height difference over 18 configurations was 0.194 mm. Six low-speed
  turns differed in radius by at most 2 cm. The largest change in average
  rear-axle slip during turning or coasting was 0.009 m/s.
- In the [unobstructed punch](../../tests/test_melee.cpp), both hands took
  nine frames to strike and 33 frames to recover in both builds at 60 Hz.
  Measured reach changed from 0.7388 m to 0.7386 m. The game converts motor
  velocities to joint frame A and compensates for the change in reported
  normal impulse. Contacts and damage can still differ between builds.
- In the [hinge fixture](../../tests/test_door_config.cpp), a sustained 180 N
  push released the restraint in 41.00 s and 360 N took 36.27 s in both builds,
  for both opening directions. December fixed double counting in the axial
  torque readout. The restraint reference load changed from 100 N to 50 N.
- The [Máriabesnyő campaign](../../multiplayer/tests/campaign_encounters.cpp)
  exercised live deployment into Supply Run on the published map. Selection of
  a contiguous span for multi-leg routes is separate from mesh physics.

## Mesh memory

A captured fist and one 1,460-triangle bone mesh were replayed in a fresh
single-worker world for one 1/60 s step with four substeps. The September
build returned 114 manifolds for this pair and December returned eight.
Box3D's tracked allocation after that step fell from 860.11 MiB to 1.22 MiB
and returned to zero after teardown in both cases. This measures the test
world's allocated memory. The whole server process peaked near 923 MiB in
both builds in the 100-ragdoll test. The captured contact was a separate
experiment using a local mesh and transforms. The checked-in
[dense mesh test](../../tests/test_physics_ground.cpp) covers support at
opposite ends of a 1,568-triangle grid.

## Server tick measurements

The [server workload](../BENCHMARKS.md#server-ticks-with-active-ragdolls)
ran three times per build per population with four physics workers and four
stationary players. The order alternated between pairs. Each run warmed up for
120 ticks and measured the next 240. Times below are milliseconds, using
the median of three run means or three run p95 values. Ranges cover the
smallest and largest run means.

| Active rigs | Version | Box3D mean (range) | Box3D p95 | Full tick mean (range) | Full tick p95 |
| ---: | --- | ---: | ---: | ---: | ---: |
| 100 | September | 1.309 (1.277–1.316) | 1.485 | 3.582 (3.412–3.736) | 4.002 |
| 100 | December | 0.985 (0.985–1.032) | 1.067 | 3.121 (3.068–3.255) | 3.523 |
| 0 | September | 0.0030 (0.0030–0.0032) | 0.0034 | 0.328 (0.323–0.371) | 0.448 |
| 0 | December | 0.0016 (0.0015–0.0017) | 0.0020 | 0.317 (0.315–0.319) | 0.427 |

All 100 rigs stayed awake. Each build sent 32,000 poses per measured run
and no measured tick exceeded the 16.67 ms budget. The active case used
about 25% less physics time and 13% less whole-tick time. The difference
at idle was small. The server benchmark excludes sockets, rendering and
frame pacing. Other workspace edits were in progress between builds, so
these numbers describe these builds and workloads only.

At each population the pose hashes, pose counts and byte counts matched
on all 360 ticks across repeated runs of the same version. With 100 rigs
the two versions produced different pose hashes on every tick. The active
runs encoded 19,073,516 bytes in September and 19,077,692 in December over
the measured interval. These checks cover repeatability on this machine.
They do not establish cross-version or cross-platform determinism.

## Melee measurements

The [melee benchmark](../../tools/benchmark_melee_collision.cpp) ran
three alternating pairs with one `ZombieMale_E` and 120 steps per phase.
The table reports milliseconds per fixed step, summarized as above.

| Phase | September mean (range) | December mean (range) | September p95 | December p95 |
| --- | ---: | ---: | ---: | ---: |
| Repeated punches | 0.098 (0.098–0.114) | 0.063 (0.062–0.064) | 0.252 | 0.124 |
| After a 15 s wait | 0.020 (0.0195–0.0198) | 0.041 (0.041–0.042) | 0.020 | 0.049 |
| Fists disabled | 0.0059 (0.0059–0.0060) | 0.0256 (0.0256–0.0264) | 0.0063 | 0.0267 |

The last two phases cost about 0.02 ms more per step in December.
The benchmark pauses the behavior clock. In a separate check, this rig
was still awake after 15 seconds and asleep by 25 seconds. The CSV now
includes `awake_ragdolls` at each phase end so timing comparisons can
distinguish continued motion from sleeping. No sleep thresholds were changed.

## Reproduction

Build each revision in a separate directory and run from the project root.
Use the same prepared map, assets and worker count. With a Release build in
`build/`, repeat the commands for each pair with fresh CSV paths.

```bash
cmake --build build --target benchmark_server_ragdolls benchmark_melee_collision -j4
mkdir -p build/benchmarks
dir=$(mktemp -d build/benchmarks/box3d-XXXXXXXX)
for count in 100 0; do
  GD_PHYSICS_WORKERS=4 ./build/multiplayer/benchmark_server_ragdolls \
    output/godollo.glb "$count" "$dir/$count.csv"
done
GD_PHYSICS_WORKERS=4 ./build/benchmark_melee_collision \
  assets/zombies/models/ZombieMale_E.glb 1 120 > "$dir/melee.csv"
```
