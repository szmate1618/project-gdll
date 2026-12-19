# CPU optimization experiments for crowds and interiors

We tested five ideas against `98445e1` and integrated the multiplayer
activation bitset and dense visibility flags. A follow-up integrated
[faster interior navigation](#integrated-navigation) and measured it
against the build with both crowd changes. The tests used GCC 14.2,
C++17 Release (`-O3 -DNDEBUG`), a Ryzen
5 7535HS and its integrated Radeon 660M with Mesa 24.2.8. The server,
standalone CPU tests and graphics benchmarks ran separately.

## Integrated crowd changes

These runs compare the original Release binaries with a rebuild of the
viewer and server containing both crowd changes, before the navigation work.

| Workload | Original | Integrated | Launches per build |
|---|---:|---:|---:|
| Four clients, 100,000 zombies, mean ms/tick | 10.628 | 9.641 | 4 |
| Same ticks, p95 ms/tick | 12.549 | 11.711 | 4 |
| Four clients, 100 zombies, mean ms/tick | 2.763 | 2.739 | 2 |
| CPU visibility, 100,000 densely placed, ms/frame | 0.401 | 0.172 | 4 |
| CPU visibility, 53,000 spread out with 1,000 movers, ms/frame | 0.181 | 0.180 | 4 |
| Open field, 100,000 idle, completed ms/frame | 6.222 | 5.066 | 4 |
| Open field, 100,000 moving, completed ms/frame | 22.393 | 21.720 | 2 |
| Open field, 100 wounded among 100,000, completed ms/frame | 6.393 | 5.448 | 2 |
| Street walk, 100 nearby, completed ms/frame | 3.292 | 3.313 | 2 |

The [four-client test](../BENCHMARKS.md#breakable-windows-and-settled-glass)
used 5,000 broken windows, overlapping players and 240 measured ticks per
launch after 120 warmup ticks. At 100,000 zombies, each updated launch beat
every original launch. Simulation dropped from 8.244 to 7.147 ms while
replication rose from 2.367 to 2.477 ms. No measured tick exceeded 16.67 ms.
All tick counters and byte counts matched. A separate instrumented run
matched the original trial's final actor and behavior state dump exactly.

We also timed candidate gathering alone for 100,000 actors placed uniformly
in a 1 km radius disk. With four players near its center, gathering 1,840
unique IDs took 352 µs before and 24 µs after. Separating the players
by at least 700 m produced 7,315 IDs in 405 and 36 µs respectively. Four
empty searches took about 10 µs in both builds. These are medians of four
launches, each using the median of 12 alternating batches of 64 searches
on logical CPU 2. The sorted ID lists matched. The test excludes AI,
movement and replication, which can cost more for separated players.

The [CPU visibility benchmark](../../tests/benchmark_zombie_visibility.cpp)
ran four rounds of 30 warmup and 120 measured frames per launch on logical
CPU 2. The table includes updates and queries. The other cases changed by
less than 0.001 ms, including the idle spread and separated groups.
Counts and checksums matched across all runs.

The [open field](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
used fresh copies of each executable, balancing launch order within each
four-run block. Each launch averaged six rounds of 64 measured frames after 32
warmup frames at 1280 × 720, including the final GPU drain. Idle frame
time fell 18.6% (161 to 197 FPS). With every actor moving the saving was
3.0% (45 to 46 FPS). Simulation and transform preparation still took
11.33 ms per moving frame. Draw counts, triangle counts and captures
matched in each scenario, including the final moving frame.

The [street walk](../BENCHMARKS.md#first-person-gameplay-walk) showed no
clear change. The two launch ranges overlapped, with 33.5 visible zombies
on average. All four 1,080-step runs matched on the route, scene counts
and 16 color and depth samples. The final images including the HUD differed
by at most one level per 8-bit channel, including across controls.

## Multiplayer activation experiment

**Use a bitset to combine activation candidates.** This saved 1.08 ms per
tick with four overlapping players and 100,000 outdoor zombies. All four
launches beat their paired controls. The 95th percentile fell by 1.11 ms.

The baseline queried the first player, then all players including the first
again. Each query sorted IDs, followed by a combined sort and deduplication.
The [new code](../../src/zombie_behavior.cpp) visits the [grid buckets](../../src/zombie_spatial_index.cpp)
once per player and sets a bit for each candidate. Enumerating set bits in
ascending ID order preserves processing priority. All exact distance and
eligibility checks still run. At 110,000 slots including reserves, the
reusable bitset takes 13,752 bytes. The single-player entry path stays unchanged.

| Four players, 5,000 broken windows | Mean ms/tick | p95 ms/tick | Simulation ms | Replication ms |
|---|---:|---:|---:|---:|
| Control | 10.786 | 12.911 | 8.308 | 2.462 |
| Activation bitset | 9.708 | 11.798 | 7.224 | 2.467 |
| Cached behavior order | 10.802 | 12.892 | 8.251 | 2.534 |
| Flat slot table | 10.782 | 12.692 | 8.301 | 2.464 |
| Cached order and flat slots | 10.738 | 12.733 | 8.210 | 2.512 |
| All three | 9.602 | 11.622 | 7.184 | 2.402 |

The [window benchmark](../BENCHMARKS.md#breakable-windows-and-settled-glass)
used fresh saves from the published map. Four simulated clients shared
the street spawn. The benchmark includes snapshot scheduling and encoding
and excludes socket transport. All variants used the same executable with
independent switches. The control had all three off. Each variant ran four
times with two orders and their reversals. Means and pooled nearest-rank
p95s cover ticks 121–360, or 960 measured ticks per variant. None exceeded
16.67 ms after warmup. The control launch means spanned 10.60–10.97 ms.

Two paired repeats of the control and all three changes gave 8.90 versus
7.79 ms/tick at 100,000 with intact windows and 2.78 versus 2.73 ms/tick
at 100 zombies with broken windows. Player overlap and population density
matter. Four separated players could give different results.

Across all 32 launches, each fixture produced identical per-tick counts
and encoded byte lengths. The final transforms, locomotion flags and clocks,
removal and attack flags, behavior IDs, states and targets checked by the
probe also matched. Packet contents were not compared byte for byte.

## Behavior order and lookup

**Keep the current pool for this workload.** The cached order only rebuilds
after creation or removal. The flat table maps stable actor IDs to a 32-bit
slot plus one, with zero for absent actors. Swapping the last entry into a
vacated slot updates its mapping. The table grows to the largest ID seen.
Covering all 110,000 IDs would take 440,000 bytes before spare capacity.

The last tick had 5,508 candidates and 3,465 active IDs, already in sorted
order. A separate test on logical CPU 2 replayed the active IDs through
membership checks, sorting and lookup with fixed membership. The scattered
case remapped IDs across 100,000 slots in the same insertion order. Each
number is a median across four launches of 17 timed batches of 48 iterations.

| CPU microseconds per iteration | Control | Cached order | Flat slots | Both |
|---|---:|---:|---:|---:|
| Recorded IDs | 32.7 | 16.0 | 28.0 | 11.5 |
| Scattered IDs | 68.1 | 42.2 | 40.3 | 15.1 |

Even the two changes together saved only 0.021 ms on the recorded IDs.
The full server runs do not establish a separate gain beyond the bitset.

## Dense visibility and displayed poses

**The visibility change was the strongest rendering improvement.** The
[open-field benchmark](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submitted all 100,000 actors at 1280 × 720. With idle actors, the visibility
trial reduced completed frame time by 17.8%, from 163 to 198 FPS. All four
visibility launches beat the fastest control. The mean CPU render time
fell from 5.79 to 4.71 ms.

| Completed ms/frame | Stock | Visibility flags | Pose array | Both |
|---|---:|---:|---:|---:|
| Idle | 6.132 | 5.041 | 6.053 | 4.999 |
| All moving | 22.979 | 22.737 | 21.833 | 21.649 |
| 100 wounded | 6.307 | — | — | 5.411 |
| Street walk, 100 nearby actors | 3.328 | — | — | 3.355 |

The original [visibility query](../../src/zombie_visibility.cpp) appended
records, then wrote a byte per ID and emitted sorted records for dense
results. The experiment wrote the bytes during traversal and emitted
records once. When a group had a common camera, sun and flashlight result,
including the camera region check, every member got the same byte.
Intersecting groups kept individual tests. The observed size of the
previous result only selected the algorithm. It had to reach 4,096 and
5% of the population. The trial uses the x86 SSE2 path.

The [renderer](../../src/zombie_renderer.cpp) also tried storing frame,
clip and blend pointer together in a layer-owned array. It replaced the
prefetch 20 actors ahead. To keep standalone actor copies usable, the
prototype retained inline fallback storage and moved the attack clock
into padding. Each actor still occupied 480 bytes. The array cost an
additional 2.4 MB for 100,000 actors. Idle timings overlapped the control
range. In the moving trial, most of the apparent improvement came from
transform preparation, which went from 6.96 to 5.92 ms with the array.
That stage precedes pose publication.

Each launch ran six rounds of 32 warmup and 64 measured frames, including
the final GPU drain. We used fresh executable copies to vary
[code placement](crowd-code-pages-2026-12-19.md). The idle comparison
used four launches per variant in balanced order. The moving comparison
used two per variant in opposite orders. Wounded and street tests
compared stock with both changes in ABBA order. Crowd captures, including
the final moving frame, matched byte for byte within each scenario.
Idle and moving used 10 draws and 6 million camera triangles. The
wounded case used 30 draws and 6,184,100 camera triangles.

The [street walk](../BENCHMARKS.md#first-person-gameplay-walk) used
1,080 fixed steps at noon with audio disabled. Each launch averaged the
eight completed blocks. The crowd blocked most movement. The player
traveled 4.50 m during timed intervals and saw 33.5 actors on average.
Both combined launch means fell within the stock range of 3.27–3.39 ms.
Positions, draw counts and 16 scene color and depth samples matched.
The final images including the HUD differed by at most one level per
8-bit channel, including between the two stock launches.

### Switching both features in one executable

A second build kept both selection loops, both visibility paths and the
same 480-byte actor layout in one executable. It switched paths before
warmup, holding transform update code and actor addresses fixed within
each process. Four launches rotated through the four combinations so
each ran once at every round position. The [stage timers](../../src/frame_stage_profile.hpp)
measured six rounds of 64 frames per combination per workload. The
timers overlap, so their times should be read separately.

On the idle overview, visibility flags alone reduced the query from
1.462 to 0.463 ms. Traversal fell from 1.251 to 0.354 ms and sorting
from 0.205 to 0.098 ms. Completed frames improved in all four launches,
by 0.86 to 1.15 ms. The pose array alone ranged from a 0.45 ms gain
to a 0.45 ms loss.

| Same executable, ms/frame | Inline control | Visibility flags | Pose array | Both |
|---|---:|---:|---:|---:|
| Idle, completed | 6.297 | 5.222 | 6.275 | 4.943 |
| Moving, completed | 22.520 | 21.883 | 22.357 | 21.742 |
| Moving, visibility query | 2.788 | 2.289 | 2.855 | 2.267 |
| Moving, transform preparation | 6.335 | 6.329 | 6.033 | 6.014 |
| Moving, selection and pose publication | 7.259 | 7.185 | 7.367 | 7.363 |

With all actors moving, the pose array alone won one launch and lost
three. Its average advantage shrank from 1.15 to 0.16 ms. Visibility
flags alone won three of four launches. Both together won all four
against the inline control, but adding the array to flags alone won only
two. All 24 end-of-round captures matched within each workload. The
moving captures also matched the independent builds.

**Keep the inline pose storage.** The extra allocation and
changes to pose ownership would need a more consistent payoff, especially
with multiple renderers and hit detection reading the same displayed pose.

## Interior streaming

**Caching recently evicted plans helped repeat visits.** First entry still
needs plan generation and navigation graphs. The collision tree accounted
for too little of that cost to justify a second level of spatial indexing here.

The [floorplan layer](../../src/floorplan_layer.cpp) loaded six buildings
at the damaged street spawn. One experiment retained a collision tree per
building and rebuilt an index over resident bounds. Another kept up to 16
evicted plans and reinstalled their doors on entry. With both enabled the
cache retained each plan's collision tree too. All versions evicted live
doors and rebuilt [navigation graphs](../../src/house_navigation.cpp).

| Mean time in `FloorplanLayer::update`, ms | Control | Per-building trees | Plan cache | Both |
|---|---:|---:|---:|---:|
| First load, six buildings | 144.29 | 144.20 | 144.76 | 143.70 |
| Return after full eviction | 144.01 | 144.02 | 58.17 | 57.46 |
| Remove one of six | 0.211 | 0.039 | 0.201 | 0.028 |
| Add that building back | 24.13 | 23.98 | 9.76 | 9.57 |

Each variant started with fresh door reservations and a new floorplan
layer four times on logical CPU 2. Each run included three full returns.
Then the test pinned all six buildings with no observers and removed and
restored each in turn. These 24 partial changes per direction per variant
exclude visible mesh assembly. Building sizes varied considerably. The
median add took 7.69 ms in the control and 2.46 ms with cached plans.

On first load, candidate selection, generation and door installation took
86.61 ms, publishing collision and render geometry took 0.43 ms, and
building the graphs took 57.21 ms. These are parts of the floorplan update.
The first simulation frame in the viewer includes additional work. On a
cache hit, rebuilding navigation still took 57.53 ms. A production cache
would need a memory budget and measurements of how often real routes
return before eviction. This experiment measured forced hits.

All variants matched on indexed triangle geometry, door IDs, graph node
counts and draw counts. A grid of 1,024 probe positions also matched on
ground heights, sight rays, surface hit positions and capsule contact sets.
**The tree split changed the order of equal-depth contacts.** Callers that
stop at the first contact could observe this difference. The plan cache
alone preserved the observed order.

### First entry in gameplay

The [damaged street walk](../BENCHMARKS.md#breakable-windows-and-settled-glass)
used fresh copies of the 5,000-window fixture, 100,000 outdoor zombies,
360 fixed steps and two measured blocks per launch. Each variant ran twice.

| Viewer | First simulation frame, ms | Completed ms/frame after settling |
|---|---:|---:|
| Stock | 192.03 | 7.65 |
| Plan cache | 189.83 | 7.88 |
| Plan cache and per-building trees | 189.53 | 7.77 |

The instrumented builds loaded six interiors at spawn and one more on
approach. They had no cache hits. The 3.53 m of timed movement, scene counts
and four color and depth samples matched across all six launches. Final
images varied by at most one level per channel. The first simulation frame
remained expensive, and neither change improved steady frame time here.

### Follow-up on navigation and floorplan generation

We timed the individual graph builds inside the [floorplan update](../../src/floorplan_layer.cpp)
at the same spawn. Each load built nine trial graphs to check whether
candidate layouts connected every room to an entrance. These took 78.37 ms
inside generation. Building the six resident graphs took another 57.89 ms.
Together the two stages accounted for 93% of the 146.07 ms update.
The 56-room building `building_way_533539728_0` alone cost 89.16 ms across
both stages. Generation outside graph construction took 9.10 ms.

The trial graphs use the candidate structure for ground support. Resident
graphs use the live collision world after door installation. We kept both
checks and tested two changes in [the geometry routines](../../src/house_navigation_geometry.cpp).
The first skips repeated endpoint checks when linking waypoints already
validated against the same walls and openings. The second skips exact
distance tests for wall and obstacle edges outside the segment's bounding
box expanded by the 0.35 m clearance and 0.01 m rounding margin.

| Six buildings, mean ms | Validate candidates | Build resident graphs | Whole update |
|---|---:|---:|---:|
| Control | 78.37 | 57.89 | 146.07 |
| Reuse endpoint checks | 33.49 | 23.88 | 67.07 |
| Reject distant edges | 63.95 | 47.11 | 120.86 |
| Both, separate build | 16.67 | 11.38 | 37.73 |

Each build ran six loads on logical CPU 2 with full eviction between loads.
The first and last loads of the combined trial took 37.99 and 37.65 ms.
All six resident graphs matched the control on every load, including
node positions, kinds, storeys, door IDs, edge destinations, lengths and
waypoints.

On the damaged street we compared the viewer with both crowd changes
against the navigation prototype. Two launches per build in ABBA order
reduced the first frame's simulation time from **190.83 to 78.80 ms**.
The two settled blocks averaged 7.71 and 7.62 ms/frame respectively.
Both builds produced the same movement, scene counts and four color and
depth samples. Final images differed by at most one level per channel.
The primary benefit here is reducing the entry hitch. It still exceeds
the 16.67 ms budget for 60 FPS.

### Integrated navigation

We rebuilt the Release viewer, client and server with both navigation
changes. The control already included the multiplayer activation bitset
and dense visibility flags. A probe linked to each build timed the whole
`FloorplanLayer::update` call without the per-stage timers above. Each
launch loaded the six buildings from the damaged street, evicted them all
and reloaded them five times. We used ABBA order on logical CPU 2.

| Six buildings, ms | Before | After |
|---|---:|---:|
| First load, mean of two launches | 143.66 | 36.64 |
| Full reload, mean of ten returns | 143.65 | 36.66 |
| Mean of all 12 loads | 143.66 | 36.66 |

This saved 74.5% of the update time without retaining evicted plans.
The recorded graph nodes, edges and waypoints matched the control on all
12 loads. Both builds still validate candidate floorplans and build fresh
navigation graphs against the live collision world.

On the [damaged street](../BENCHMARKS.md#breakable-windows-and-settled-glass),
first-frame simulation fell **57.0%**, from 188.99 to 81.34 ms. The
remaining hitch still exceeds a 60 FPS frame budget. After warmup, the
averages were 7.60 and 7.61 ms/frame with overlapping launch ranges.
We ran two 360-step walks per build in ABBA order with 100,000 zombies
and 5,000 broken windows. The last control restarted after an interruption
during asset loading. Only complete runs contributed timings. The routes,
scene counts and four scene color and depth samples matched across all
four launches. Final captures including the HUD differed by at most one
level per 8-bit channel, including across controls.

The [open field](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
with 100,000 idle zombies averaged 5.05 ms/frame before and 5.08 after.
The ranges overlapped across two launches per build. All four captures
matched byte for byte, with 10 draws and six million camera triangles.

### Reusing walking spaces during streaming

The next change targets the moment an interior becomes resident. On this
street, nearby broken windows cause six buildings to load on the first
frame. Approaching a newly opened building or returning after eviction can
trigger the same work later. Buildings that stay resident keep their graph.
The outdoor zombie navmesh is independent of these changes.

We compared isolated Release builds based on `702423a`, with default GCC
settings and both ThinLTO and PGO off. Each ran the same
[`benchmark_windows interiors` command](../BENCHMARKS.md#breakable-windows-and-settled-glass)
on logical CPU 2 with a fresh copy of the 5,000-window fixture. The timer
covers the entire `FloorplanLayer::update` call. Each launch loaded the six
buildings once and then evicted and reloaded them five times. We ran all
five variants in forward and reverse order, then repeated the control
and combined builds in ABBA order.

| Variant | Loads | Mean ms per six buildings | Time saved |
|---|---:|---:|---:|
| Control | 24 | 36.57 | — |
| Try the ideal room center before sorting alternatives | 12 | 33.19 | 9.3% |
| Reuse validated walking spaces alone | 12 | 30.44 | 16.8% |
| Center change plus fewer path checks and waypoint copies | 12 | 32.22 | 11.9% |
| All changes | 24 | 26.05 | 28.8% |

The first load averaged 36.76 ms before and 26.19 ms after. Returns after
full eviction averaged 36.54 and 26.03 ms. All 84 loads produced the same
fingerprint for room-center assignments, nodes, edges, lengths and ordered
waypoints. The [streaming tests](../../tests/test_building_sections.cpp)
also compare resident graphs with freshly constructed graphs. The
[walking-space tests](../../tests/test_house_navigation_space.cpp) check
that changing the floor support or removing the entrance still changes
reachability when the same geometry is reused.

We added the one- and 50-window fixtures and then repeated all three
cases under low background load (2–3% system CPU use before launch).
Each repeat used ABBA order with two launches per build. All graph
fingerprints matched the original for the corresponding fixture.
The table gives mean times for the ten returns after eviction per build
in the quieter series. Layouts differ, so the savings vary by building.

| Broken windows | Buildings loaded | Before, ms | After, ms | Time saved |
|---:|---:|---:|---:|---:|
| 1 | 1 | 2.72 | 1.85 | 32.1% |
| 50 | 3 | 25.45 | 17.73 | 30.3% |
| 5,000 | 6 | 36.60 | 26.09 | 28.7% |

Including initial loads, the quieter six-building runs averaged 37.48
and 26.97 ms. Both builds had one initial load about 10 ms slower than
the other. The 10.51 ms mean saving agrees with the original 10.52 ms.

We also timed individual `HouseNavigationRoom::path` calls in a synthetic
14 × 9 m room with two rectangular obstructions. Each build ran four times
on logical CPU 2 in ABBA then BAAB order. After one warmup batch per case,
the median cost per query was as follows.

| Route | Calls per batch | Before, µs | After, µs |
|---|---:|---:|---:|
| Clear straight line | 65,536 | 0.24 | 0.24 |
| Detour with room-local obstructions | 4,096 | 24.15 | 12.13 |
| Same detour with precomputed links across an open seam | 4,096 | 2.54 | 2.40 |

These are individual room queries. The cost of a full zombie update also
depends on how often it needs a route. A separate comparison across 48
synthetic layouts returned identical paths for all 24,384 queries,
including 5,788 detours. Each segment passed the public clearance check.

#### Effect on the first gameplay frame

We ran the damaged street walk at 1280 × 720 with 100,000 zombies in a
1,000 m radius, 1,000 parked cars and 5,000 broken windows. Each build
ran four times in ABBA then BAAB order. Each launch used a fresh save
copy and 240 fixed steps. The walk time covers the last 96 frames,
including GPU completion. The first frame excludes startup and map loading.

An initial series overlapped other work on the machine. First-frame
simulation ranged from 77.91 to 96.87 ms before and 66.68 to 67.55 ms
after, with medians of 80.66 and 67.18 ms. Both builds averaged 9.87 ms
per completed walk frame. We repeated the full series with the same
executables after a pause. System CPU utilization immediately before
each repeat was 2.2–3.5%. The table covers only the quieter series.

| Time in ms | Before, mean | After, mean | Before, median | After, median |
|---|---:|---:|---:|---:|
| First-frame simulation | 78.56 | 65.23 | 78.99 | 65.15 |
| First-frame CPU rendering | 1,468.06 | 1,463.33 | 1,466.93 | 1,460.80 |
| First-frame total CPU work | 1,546.72 | 1,528.66 | 1,545.16 | 1,526.61 |
| Completed walk frame | 7.66 | 7.57 | 7.64 | 7.58 |

First-frame simulation fell **17.0%**. Individual launches took 76.29–79.98
ms before and 64.17–66.47 ms after. Rendering still dominated the hitch,
so total first-frame CPU work fell only 1.2% on average. Walk times
overlapped at 7.59–7.77 and 7.42–7.71 ms/frame. These runs give no clear
evidence of an ongoing frame rate improvement. All 16 walks matched on
the route, scene counts and pre-HUD color and depth samples at frames
120 and 123. Final captures with the HUD differed from the first control
by at most one level per 8-bit channel, including between controls.

The Release viewer, client and server built successfully. All 35 focused
tests passed, including multiplayer floorplans, furnishing, room navigation
and zombie investigation. The published map generated eight interiors from
21 entrance probes.

#### Why the first render takes over a second

We timed the render interval in [the viewer](../../src/main.cpp) in an
isolated diagnostic build. Each row represents one launch with the
optimized navigation code. The elapsed time includes graphics waits.
The thread column counts only CPU time spent running on the main thread.

| First render | Elapsed ms | Main thread CPU ms |
|---|---:|---:|
| Standard street, 1,000 cars | 1,496 | 619 |
| Same settings with `--no-cars` | 381 | 36 |
| Cars with explicit GPU waits around their warmup | 1,467 | 609 |
| Cars without `--frame-profile`, 720 frames | 1,460 | 604 |

On the first frame, [vehicle preparation](../../src/vehicle_visibility.cpp)
visits every new instance. The [vehicle renderer](../../src/vehicle_renderer.cpp)
loads each distinct model once. The standard run spent 596 ms in setup,
including 433 ms [verifying and loading](../../src/vehicle_lod.cpp) four
levels of detail for each of 18 models. Setup took 0.03 ms on frame two.
The [first render](../../src/renderer.cpp) also exercises the newly
uploaded meshes in a 1 × 1 viewport. Calling `glFinish` immediately before
and after these warmup draws took 2 and 479 ms respectively. That moved
waiting time out of later passes. These timings overlap the effect of
removing cars and do not identify individual driver operations.

With CSV profiling off, the next 719 frames had a median CPU render time
of 3.15 ms and a maximum of 17.47 ms during a benchmark image readback.
There was a separate **107 ms preparation wait on frame three** in
[`GpuTimer::begin`](../../src/gpu_timer.cpp). With profiling on, the
wait occurred in [`FrameProfile::beginGpu`](../../src/frame_profile.cpp)
immediately before it. The wait disappeared in the car-free run. The
timings locate where the thread blocked without identifying which earlier
draw caused it. These tests cover repeated camera turns on one street.
A new renderer or previously unseen vehicle model can incur setup again.

## Verification scope

The crowd changes passed 51 focused tests,
including overlapping players, word boundaries, dense-to-empty views,
camera region clipping and independent light masks. The 100,000-zombie
loopback test received 18 of the 20 required late-client snapshots on its
first run. It passed three isolated repeats with 20, 21 and 21. The test
uses simulated packet loss, disables perception and runs headless, so
it skips both optimized paths. We left the threshold unchanged.
The visibility tests also passed with the scalar scan forced.

The navigation integration passed 36 focused tests covering floorplans,
room connections, zombie movement and investigation, multiplayer interiors
and rendering. A separate run on the published map generated eight
interiors from 21 entrance probes. The [clearance tests](../../tests/test_house_navigation_space.cpp)
exercise blocked endpoints, 34 and 36 cm clearances and detours around
local cutouts in both original and transformed rooms.

The scratch builds passed 14 focused zombie simulation and animation
tests, the visibility test, and the renderer tests for each graphics
variant. The combined interior changes passed the floorplan tests on
the published map, multiplayer floorplans, ground physics, collision
boxes and zombie movement. These checks cover the sampled cases.
The experimental implementations have not undergone a full regression
run or a long multiplayer session.
