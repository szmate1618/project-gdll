# Zombie activation reuse and the shadow caster trial

**Keep standalone zombie activation reuse.** It avoided 99.5% of the
activation searches on Gray–Scott Corridors. Frame time fell from 4.410 to
4.381 ms on average, with ten of twenty blocks faster. The query savings
are repeatable. A frame-rate gain remains uncertain.

The shadow experiment saved about 4 µs in isolated queries, but the
combined build took longer per frame on that route. The production
renderer retains its previous light queries.

## What changed

The [single-player activation search](../../src/zombie_behavior.cpp) looks for
zombies within 100 m of the player. The [spatial index](../../src/zombie_spatial_index.cpp)
stores the sorted IDs for the rectangle of 20 m cells that covers that search.
The list stays valid until a rectangle edge changes cell or an ID enters or
leaves the rectangle. Moving between two included cells preserves the sorted
list. Moving across the boundary invalidates it even if both cells remain
occupied. Births, removals and resets follow the same rule.

The simulation checks eligibility and 3D distance every step. A player can
cross the 100 m threshold without crossing a cell edge. Multiplayer still
forms the union of all players' candidates with a bitset. Replication has its
own cache of occupied cell keys and reads live bucket membership.

The [shadow selection](../../src/renderer_shadows.cpp) trial applied the existing
[motion limits](frustum-reuse-2026-12-21.md) to the static scene and the
[authored tree bounds](../../src/tree_renderer.cpp). The sun and flashlight
had separate histories. The view position served as a numerical anchor.
Each light's current projection supplied the clipping planes. This retained
casters behind the camera and followed changes in receiver coverage, range
and patch detail. The renderer still drew the shadow maps whenever needed.

## Setup

The control was `1d1da41c`. The builds used separate Release executables
with matching headers and isolated profiles and saves on a Ryzen 5 7535HS
and integrated Radeon 660M, Mesa 24.2.8, OpenGL 4.6. Each viewer run used
`--hidden --fixed-step --frames 1320 --resolution 1280x720 --day-length 0`.
The [walk protocol](../BENCHMARKS.md) advances the simulation at 60 Hz
and stops the day/night clock. These runs used the normal distant cache.

| Route | Spawn X, Z in m | Walk yaw | Time and population |
|---|---|---:|---|
| [Gray–Scott Corridors](../../scenarios/gray-scott-corridors/scenario.toml) | −700, 300 | −142.5° | 13:00, 53,000 outdoor zombies, 10,000 dormant slots and 500 dogs |
| Street | −526.465, 296.095 | −90° | Noon, 100 zombies within 150 m |
| Street, flashlight | Same street | −90° | Midnight, flashlight shadows on, same population |
| Close to houses | −687, −357 | −50° | Noon, 100 zombies within 100 m |
| Forest | 2354.35, −1250.22 | 180° | Noon, 100 zombies within 150 m |

Gray–Scott ran fullscreen with a 1920 × 1200 GUI and OpenAL null output.
The other walks used windowed mode and disabled audio. Compare versions
within each route.

## Final build with activation reuse alone

The final comparison used the original light queries and no timing probes.
Two launches per build reversed the order and contributed 1,920 timed
frames per route and build. After 120 settling frames, each of ten blocks
had 24 warmup and 96 timed frames. GPU completion bracketed the interval.

| Route | Completed ms before → after | Change | Faster blocks | CPU simulation ms |
|---|---:|---:|---:|---:|
| Gray–Scott | 4.410 → 4.381 | −0.67% | 10/20 | 2.420 → 2.393 |
| Street | 2.536 → 2.540 | +0.13% | 9/20 | 1.394 → 1.397 |

The two Gray–Scott comparisons were 4.344 → 4.373 and 4.477 → 4.389 ms.
The median paired block took 0.16% less time. This variation is large
compared to the work saved by the activation query. Both routes matched
on movement, counters and all 80 pre-HUD color and depth sample pairs.
The final images including the HUD differed by at most one 8-bit channel value.

The fixed outdoor and open crowd controls used the [same settings](#fixed-views-and-open-crowd)
as the combined experiment. All 20 outdoor captures, geometry and view
records matched the original control. Mean time across views was
2.499 → 2.502 ms. The 100,000-actor control averaged 4.579 → 4.648 ms
(+1.52%). The two launch pairs went in opposite directions, 4.436 → 4.677
and 4.722 → 4.620 ms. Both screenshots and all 24 rounds' actor, draw and
triangle counts matched.

## Query costs in the combined experiment

These are mean CPU microseconds over the last 1,200 of 1,320 fixed steps
in separate instrumented launches. Activation includes collecting and sorting
the list on misses. Exact eligibility checks and grid maintenance occur
outside that timer. The shadow column adds the scene and tree queries for
the active light. Neither includes drawing. All 6,600 steps per build
matched on counts and ordered ID hashes for each of the three queries.
The timer itself was significant on the shortest paths. An empty door
selection took roughly 1.2 µs including timing overhead.

| Route | Activation before → after, µs | Shadow selection before → after, µs |
|---|---:|---:|
| Gray–Scott Corridors, sun | 23.97 → 1.41 | 38.40 → 33.95 |
| Street, sun | 3.86 → 1.22 | 20.24 → 17.38 |
| Street, flashlight | 3.86 → 1.17 | 21.03 → 17.85 |
| Close to houses, sun | 3.74 → 1.21 | 23.97 → 20.41 |
| Forest, sun | 3.66 → 1.27 | 33.54 → 33.65 |

In a second diagnostic, both paths ran in the same process, alternating
which shadow query ran first. All candidate vectors compared equal, including
ordering. Mean combined shadow selection saved 4.36 µs in Gray–Scott, 3.99 µs
in the forest and 3.77 µs by flashlight. The forest result depended on the
measurement method. The new history vectors used 605–643 KiB per exercised
light, roughly 448–482 KiB more than the previous plane hints for those
indexes. This estimate uses vector capacity and excludes allocator overhead.
Additional detailed forest patches can grow the histories over a longer walk.

Activation reused its list on 1,194 of the 1,200 measured Gray–Scott steps
and all 1,200 on each of the forest and flashlight walks. To include the
cost of invalidation, a CPU replay initialized the occupied cells from the
first search and fed both index implementations the same movement and
query events. Gray–Scott made 1,225,846 grid updates over the timed steps.
The median of 12 runs per build, alternating order after two warmup pairs,
went from 10.77 to 8.23 µs per step. All 12 pairs were faster. The forest
went from 0.51 to 0.22 µs and the flashlight street from 0.55 to 0.25 µs.
The replay keeps index data hot and omits the rest of the game. Its
absolute times are not comparable to the single-query timers above.

## Completed frames in the combined experiment

The combined build enabled activation and shadow reuse together. The
ordinary builds used the same walk protocol without extra probes. Each
pair covered the same steps. Both launch orders were equally represented.
The CPU columns give mean times in ms from the matching frame profiles.

| Route | Completed ms before → after | Change | Faster blocks | CPU simulation ms | CPU render ms |
|---|---:|---:|---:|---:|---:|
| Gray–Scott | 4.412 → 4.515 | +2.35% | 15/40 | 2.418 → 2.450 | 1.768 → 1.833 |
| Street | 2.559 → 2.502 | −2.24% | 11/20 | 1.390 → 1.383 | 1.093 → 1.046 |
| Forest | 3.076 → 3.069 | −0.22% | 10/20 | 1.457 → 1.490 | 1.357 → 1.358 |

With the control first, Gray–Scott took 4.544 → 4.540 and 4.430 → 4.418 ms.
With the changed build first it took 4.352 → 4.606 and 4.322 → 4.498 ms.
The street launches also disagreed on direction. The median paired street
block improved by 0.42%. The forest was effectively even. Positions, counters
and all 160 pre-HUD color and depth sample pairs matched. The final images
including the HUD differed by at most one 8-bit channel value.

### Separating the effects on Gray–Scott

One diagnostic executable switched queries every 120 frames, before each
24-frame warmup. Four launches rotated through the four combinations so
each combination covered every block once. The movement hooks were present
in all four modes. This isolates the query choice from differences in
executable layout. Each mode contributed ten timed blocks.

| Enabled | Completed ms | CPU simulation ms | CPU render ms | GPU ms |
|---|---:|---:|---:|---:|
| Neither | 4.394 | 2.410 | 1.762 | 2.992 |
| Activation | 4.313 | 2.366 | 1.725 | 2.960 |
| Shadow selection | 4.439 | 2.433 | 1.779 | 3.007 |
| Both | 4.627 | 2.496 | 1.891 | 3.076 |

Both changes together won only three of ten matched blocks against neither.
Turning on shadow reuse won seven of twenty comparisons across the two
activation settings. Timing varied even in the simulation and GPU stages.
These results do not establish the cause of the slowdown. The small
isolated saving and additional storage gave little reason to keep the
shadow change.

### Fixed views and open crowd

The [fixed outdoor benchmark](../../tests/benchmark_render_wins.cpp) used
20 views with building appearance, distant caching and world shading on,
60 warmup frames and one 48-frame throughput round per view. Mean completed
time was 2.499 → 2.502 ms. All captures, geometry counts and view records
matched byte for byte.

The [open crowd control](../../tests/benchmark_zombie_crowd.cpp) drew all
100,000 actors, ten draws and six million triangles each round. Two launches
per version reversed the order, with six rounds of 32 warmup and 64 timed
frames each. Mean completed time was 4.645 → 4.517 ms. Both pairs of
captures matched byte for byte. This fixed crowd leaves the observer outside
activation range and does not model movement on the Gray–Scott route.

## Active doors

The [door blocker search](../../src/zombie_door_collision.cpp) saw no active
doors on the original street, forest and Gray–Scott walks. The closer route
had 12 active doors and averaged 145 candidate visits per step. Four doors
had empty searches and no actor reached a door sweep. Selection took 3.65
and 3.95 µs per step in the two builds. The door algorithm is unchanged.

A separate CPU experiment took the nearest 12, 128 and 512 map panels to
the close spawn. It held door and actor positions fixed, with 100 scattered
actors and then one or sixteen additional actors per panel. The dense cases
are stress tests. Each row gives median selection time in µs over 600 steps
after 30 warmup steps. Three implementations ran in all six orders and
returned identical ordered blocker IDs. Timing includes the final sort and
deduplication and excludes creation and movement of physics bodies.

| Doors | Actors | Blockers | Current | Live buckets | Precomputed candidates |
|---:|---:|---:|---:|---:|---:|
| 12 | 100 | 0 | 1.89 | 1.96 | 1.40 |
| 12 | 112 | 11 | 1.89 | 1.96 | 1.40 |
| 12 | 292 | 120 | 4.33 | 3.77 | 2.86 |
| 128 | 100 | 1 | 7.05 | 8.52 | 1.89 |
| 128 | 228 | 97 | 9.64 | 11.10 | 2.86 |
| 128 | 2,148 | 1,280 | 84.44 | 84.44 | 53.43 |
| 512 | 100 | 1 | 21.37 | 27.17 | 2.44 |
| 512 | 612 | 404 | 44.77 | 57.76 | 11.45 |
| 512 | 8,292 | 5,057 | 438.91 | 382.10 | 319.17 |

Visiting live buckets directly avoids the per-door sort but often costs
more in sparse scenes. Precomputation assumes free maintenance and still
checks each candidate against the door sweep. A moving population would
require tracking membership changes, streamed doors and resets. The small
cost on the ordinary walk makes this a low priority. A session with
hundreds of persistently active doors would warrant another look.
