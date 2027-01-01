# Indoor sunlight after the depth prepass

The upstairs Máriabesnyő monastery walk averaged **7.59 ms per completed
frame with the original shader and 4.79 ms with the lookup**. This saved
2.80 ms (37%) with the [floorplan depth prepass](floorplan-depth-2027-01-01.md)
enabled throughout. These are uncapped standalone viewer measurements.
The multiplayer client was built, but live multiplayer, replay recording
and VSync were outside the timing comparison.

The depth pass rejects hidden surfaces. Daylight shading still tests the
visible ones against 26 exterior and four courtyard edges at the monastery,
or 35 edges at the palace. The [lookup](../FLOORPLANS.md#indoor-sunlight)
skips the loop wherever a whole texel is known to be indoors.

## Upstairs walk

Linux Release, GCC 14.2 (`-O3 -DNDEBUG`), Ryzen 5 7535HS, Radeon 660M,
Mesa 24.2.8, OpenGL reversed depth, 1280 × 720. Both variants used the same
executable with the working-tree renderer changes on the sources in
`80b3d8f9`. The control loaded the original `basic.frag` through
`--shader-dir`. Both variants built the texture before timing. Disabling
sampling in the modified shader alone would overstate the improvement
because it changes the compiled shader even with the lookup turned off.

The local [walk fixture](floorplan-depth-2027-01-01.md#upstairs-walk) pinned
the monastery and started the walking controller upstairs after vehicle
placement, with 51 of 77 interior panels open and the flashlight on. The
ordinary viewer spawn arguments alone place the player at ground level.
The fixture used the prepared Máriabesnyő map and these viewer arguments
with separate profiles, doodad saves and screenshots per run.

```text
--hidden --fixed-step --frames 600 --windowed --resolution 1280x720
--time-of-day 12 --day-length 0 --no-audio --no-replay
--spawn -262.994 3.431 --benchmark-walk -7 --zombie-count 100 --zombie-radius 100
```

Order was original, lookup, lookup, original. After 120 settling frames,
four blocks per run each used 24 warm-up and 96 measured frames. The
[walk](../BENCHMARKS.md#first-person-gameplay-walk) covered 14.95 measured
metres per run. Block endpoints, draw and actor counts, eight sampled
colour and depth hashes per run and the final HUD screenshots matched.

| Metric | Original | Lookup |
|---|---:|---:|
| Completed frame means per run, ms | 7.616, 7.563 | 4.788, 4.782 |
| GPU samples from 768 timed frames | 762 | 768 |
| GPU mean, ms | 7.13 | 4.42 |
| GPU p95, ms | 9.94 | 6.55 |
| GPU p99, ms | 10.85 | 9.10 |
| GPU samples above 16.67 ms | 0 | 0 |
| Mean CPU simulation, ms | 1.01 | 0.97 |
| Mean CPU preparation including waits, ms | 3.61 | 1.43 |
| Mean CPU rendering, ms | 1.70 | 1.58 |

CPU and GPU intervals overlap. The hidden window skipped swaps. Presentation
time included the queue drain after each block and had a median of 0.003 ms
in both variants. Busy asynchronous timer slots skipped samples.

## Fixed cameras and setup

The isolated map views used six rounds of six warm-up and 28 timed frames
each. The table shows medians of the round GPU medians in milliseconds.
The palace used closed doors. The two small house fixtures used six
alternating rounds with eight warm-up and 48 timed frames each.

| View | Original | Lookup build |
|---|---:|---:|
| Monastery West walk | 5.57 | 3.71 |
| Cell 5 | 5.81 | 3.48 |
| Rear walk | 5.56 | 3.03 |
| West walk at night | 3.29 | 3.24 |
| Open courtyard | 3.35 | 3.32 |
| Grassalkovich Palace ceremonial hall | 6.30 | 3.39 |
| Gizella wing corridor | 7.27 | 4.27 |
| Rectangular house, no texture | 1.47 | 1.45 |
| Six-sided house | 1.79 | 1.73 |

All fixed captures matched the original shader. Switching sampling off
and on in the new shader also produced identical RGB and depth in 270
monastery and 108 palace comparisons. Each view covered six directions,
three depth modes and the starting, closed and open door states.

Across 25 builds per map, median CPU classification took 0.207 ms at the
monastery and 0.224 ms at the palace, excluding upload. A separate prototype
test repeatedly uploaded a new 64 KiB mask during rendering. Direct uploads
sometimes waited for earlier work, with total setup reaching 8.44 ms.
Using a temporary pixel unpack buffer kept median build and submission
time at 0.33 and 0.29 ms respectively. This test did not time cold startup.

## Open crowd control

The [open 100,000-zombie case](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
used the same launch order, with 384 measured frames per launch. All
100,000 actors were submitted in ten draws with six million triangles.
Captures matched. GPU means were 3.13 and 3.12 ms, p95 was 4.34 and
4.37 ms, and p99 was 4.60 and 4.62 ms. CPU work averaged 4.66 and
4.63 ms. No meaningful change was evident in this scene without buildings.

## Regression checks

```bash
cmake -S . -B build
cmake --build build -j4 --target test_interior_sun_mask test_floorplan_renderer test_shadow_renderer test_building_renderer
ctest --test-dir build -R '^viewer_interior_sun_mask$' --output-on-failure
# Hardware OpenGL display required for the following checks.
./build/test_floorplan_renderer
./build/test_shadow_renderer
./build/test_building_renderer
```
