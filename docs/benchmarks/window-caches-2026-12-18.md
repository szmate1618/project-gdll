# Window collision, settled glass and zombie movement

These runs predate the change to [load furnishings on approach](interior-loading-2026-12-18.md).
The follow-up repeats the 100,000-zombie street and server comparisons.

On the apartment street, the 5,000 nearest broken panes represent **six
loaded interiors**. The starting view had 1,302 broken leaves within 40 m
and 9,598 settled fragments. Each leaf of a double window counts separately.
The [before-windows baseline](window-cost-2026-12-18.md) used the same
street, 1280 × 720 resolution and fixed input. All street tests here use
the nearest-first crowd unless marked map-wide. The separate open-field
test draws every zombie with no active crowd simulation.

| Street version | 100 zombies FPS | 100,000 zombies FPS | Server ms/tick at 100 | Server ms/tick at 100,000 |
|---|---:|---:|---:|---:|
| Before breakable windows | 270.5 | 144.8 | 2.44 | 14.44 |
| Intact, cached build | 270.7 | 146.8 | 2.45 | 13.40 |
| 5,000 broken, first implementation | 66.6 | 10.1 | 11.31 | 111.79 |
| 5,000 broken, two caches | 178.7 | 54.0 | 3.27 | 24.46 |
| 5,000 broken, caches and simpler zombie movement | **182.0** | **59.7** | **3.15** | **23.19** |

These are steady measurements. A player arriving at many previously
broken windows can still encounter a long first frame. The server runs
four simulated players with snapshot encoding and no network transport.

## What changed

* [Collision](../../src/window_collision.cpp) keeps the cut triangles of each
  detailed wall. Character contacts, melee and rigid bodies reuse the same
  triangles. Opening or closing a hole invalidates that wall. Swinging an
  already open leaf updates the moving frame without changing the hole.
  The cache drops walls outside every observer's detail range. Bounds tests
  skip cut triangles and frame rails outside the contact query.
* [Glass](../../src/window_shards.cpp) keeps a vertex range per nearby
  broken pane. Another pane crossing the 40 m boundary can change the
  index list without repeating the landing queries for settled neighbors.
  Floor streaming refreshes panes within reach of the changed floors.
  The [renderer](../../src/window_renderer.cpp) updates changed vertex
  ranges and retains the original transparent draw order in one draw.
  The impact record still determines the fragments when you return.
* [Standing zombie movement](../../src/collision_world.cpp) and passing
  clearance use the original wall triangles with the doorways already
  cut. A separate grid contains only leaves swung into rooms, including
  the rails of broken ones. Closing the leaf removes it from this grid.
  When any changed window could accommodate the body's height, movement
  conservatively uses detailed geometry again. Player collision, shots,
  sight, hand attacks and rigid bodies retain their detailed queries.

## Standing zombie movement in the game

The final movement change includes passing clearance, checks the swung
panels, and keeps normal door behavior. With 100,000 zombies and 5,000
nearby breaks I ran the new build, the previous cached build twice, then
the new build again. All sampled color and depth hashes, player positions
and visible zombie counts matched. The comparison includes the inward
hinges and indoor latches in both builds.

| Version on the damaged street | FPS | Both launches, ms/frame | CPU simulation ms/frame | First simulation frame ms |
|---|---:|---|---:|---:|
| 100,000 zombies, cached | 53.7 | 18.52, 18.73 | 13.11 | 550 |
| 100,000 zombies, cached plus simpler movement | 59.7 | 16.63, 16.88 | 11.43 | 551 |
| 100 zombies, cached plus simpler movement | 182.0 | 5.50, 5.48 | 2.41 | 528 |

Simpler movement saved **1.87 ms/frame** in the large crowd. The average
frame still took 16.76 ms, just over the 16.67 ms budget for 60 FPS.
The smaller crowd saved about 0.10 ms compared with the earlier cached
measurements. The loading stalls remain.

The four-player server also ran twice on the same fixtures. The 100,000
case fell from the cached 24.46 to **23.19 ms/tick** (23.26 and 23.13).
Simulation averaged 14.92 ms, replication 8.25 ms and p95 was 40.93 ms.
Ordinary ticks averaged 15.15 ms and snapshot ticks 39.28 ms. Of 480
measured ticks, 221 exceeded 16.67 ms, including all 160 snapshot ticks.
With 100 zombies the mean was **3.15 ms/tick** and p95 was 5.33 ms. In
both cases the per-tick encoded bytes, window batches, loaded interiors and
box counts matched the cached build across all 360 ticks of both runs.

## Doors, windows and interior contents

[Floorplan streaming](../FLOORPLANS.md#streaming-and-multiplayer) starts
when a player comes within 20 m of an exterior door open over 0.1 radian,
or within 20 horizontal metres of an open or broken window. Shooting from
afar alone cannot load the rooms. Rendering ends beyond 30 m from the
building. Supporting floors can stay in physics much longer.

To compare doors and windows on the same street, a temporary harness
selected the nearest door and nearest leaf on each of the four buildings
with both in 20 m of the spawn. The pairs of door and leaf IDs on this
map were 967/79382, 1046/83790, 1047/84176 and 16240/422204. Each run
started with either the doors open 80° in their allowed direction, the
windows open 80° inward, or those panes broken with their frames closed.
The controls kept everything closed and either let interiors stream normally
or used `FloorplanLayer::pinBuildings` to load those same four buildings.
One diagnostic skipped `InteriorObjects::furnish` to isolate the structure.
All cases used 100,000 nearest-first zombies. The test measures what
happens after opening, excluding the player's action and any slamming noise.

| 100,000 zombies on the same street | FPS | Both launches, ms/frame | First simulation frame ms | Server ms/tick |
|---|---:|---|---:|---:|
| Closed, no interiors | 146.9 | 6.85, 6.77 | 8 | 13.61 |
| Closed, four interiors, furnishings disabled | 142.0 | 6.95, 7.14 | 135 | 13.96 |
| Closed, furnished, physical impacts inaudible to AI | 115.0 | 8.74, 8.65 | 221 | — |
| Closed, furnished, normal hearing | 81.1 | 12.28, 12.38 | 222 | 16.46 |
| Four doors open | 81.1 | 12.33, 12.34 | 221 | 16.77 |
| Four window leaves open | 80.5 | 12.53, 12.33 | 225 | 16.85 |
| Four window leaves broken | 81.0 | 12.27, 12.43 | 221 | 16.68 |

The four empty interiors cost about 0.2 ms/frame over the closed street
once loaded. Adding the contents without sending physical impact noises
to AI cost a further **1.65 ms/frame**. Normal hearing added **3.64 ms/frame**
in this encounter. The hearing diagnostic kept the same four buildings
loaded and their contents physical. It skipped the viewer's dispatch of
`PhysicsImpacts::takeNoises()`. This affects all physical impacts, so it
does not identify the individual props making noise. Furnishing and AI
hearing remain enabled in the game.

The open-door, open-window, broken-window and furnished closed-building
runs loaded the same buildings. They also matched player positions and
visible zombie counts. The empty and quiet runs matched the original
player path instead. The extra cost includes the resulting change in
crowd behavior. This test cannot predict a fixed FPS cost per door.
For the server, furnishing the four closed buildings added **2.50 ms/tick**
over their empty structures. Most of the penalty was already present
before adding a single opening to the furnished control.

### What stayed in memory

The [furnishing step](../../src/interior_objects.cpp) runs after the
floorplan update on the server and in standalone play. The game places
furniture, appliances and small objects in the physical ground-item
collection. The separate box layer holds ordinary crates. The server
benchmark now records both counts. With four simulated players, the
original two ground items were present at startup in each case.

| Server case | Loaded buildings | New household items | Crates | Interiors retained with only item support |
|---|---:|---:|---:|---:|
| Four doors open | 4 | 180 | 22 | 4 |
| Nearest 5,000 panes broken | 6 | 240 | 36 | 5 |

These are direct counts from separate runs. Three complex buildings in
the four-door case each received 60 objects, including chairs, beds,
refrigerators, lamps and mugs. The six-building case added one more such
building. Counts were unchanged from tick 1 to 360. At tick 360 the probe
removed all observers and mission pins, then ran the floorplan update
with only `GroundItems::appendPhysicsSupportPositions`. The final column
shows the remaining collision interiors. Passing no support points on the
next update let all of them unload. Settled glass supplies no support points.

These buildings had no individually streamed flats. In prefab blocks, a
flat is [furnished on demand](../FURNITURE.md) for a player on the same
storey, inside it or in sight of its entrance approach within 3 m
(6 m if open). The game attempts at most two new flats per update.

## Street results after the two caches

The [first implementation](window-cost-2026-12-18.md) and the cached build
use the [same saves, camera inputs and timings](../BENCHMARKS.md#breakable-windows-and-settled-glass).
The table gives completed FPS, both new launches in ms/frame and CPU
simulation time. The frame timings include rendering and simulation together.
All four sampled color and depth pairs per launch matched the corresponding
original walk. Positions and mean visible zombie counts matched within each
case. Across cases, crowd contact changes the player's path.

| Outdoor zombies | Broken panes | Original FPS | Cached FPS | Cached ms/frame, both runs | Simulation ms/frame, original → cached |
|---:|---|---:|---:|---:|---:|
| 0 | 5,000 nearby | 130.3 | 234.3 | 4.22, 4.32 | 1.34 → 1.34 |
| 100 | Intact | 271.3 | 270.7 | 3.70, 3.69 | 1.20 → 1.22 |
| 100 | 5,000 distant | 271.9 | 269.8 | 3.73, 3.69 | 1.20 → 1.20 |
| 100 | 50 nearby | 175.7 | 202.7 | 4.97, 4.90 | 2.73 → 1.95 |
| 100 | 500 nearby | 95.6 | 182.1 | 5.52, 5.47 | 7.30 → 2.35 |
| 100 | 5,000 nearby | 66.6 | 178.7 | 5.61, 5.58 | 11.08 → 2.52 |
| 100,000 | Intact | 144.7 | 146.8 | 6.77, 6.85 | 3.43 → 3.33 |
| 100,000 | 5,000 nearby | 10.1 | 54.0 | 18.48, 18.55 | 92.31 → 13.03 |

With 100 zombies, 5,000 local breaks cost **1.90 ms/frame** over intact
before the movement change. With 100,000 they cost **11.71 ms/frame**. Most of the latter difference
is simulation. The packed street still falls short of a 16.67 ms frame.
Distant damage stayed within 0.02 ms/frame of intact in the 100-zombie walks.

Cold entry still stalls. The first simulation frame with 100 zombies took
1.6 ms intact and 206, 356 and 525 ms with 50, 500 and 5,000 nearby panes
already broken. With 100,000 zombies and 5,000 breaks it took 552 ms.
This includes preparing nearby interiors and physics. The fixture starts
with settled glass and does not measure a single gunshot or simultaneous
break animations.

## What zombie count changes

The [radial spawner](../../src/zombie_placement.cpp) takes the nearest
safe positions first. In the 100,000-zombie street test about 3,400 had
active behavior entries and the renderer drew about 3,824 on average with
5,000 breaks. Only nearby actors issue contacts against the damaged walls.
These measurements used detailed collision for all nearby actors.
Shards have no colliders or AI. More zombies can also change the number
of fragments entering view by obstructing the player's movement.

The [movement solver](../../src/zombie_movement.cpp) checks for blocking
surfaces before accepting a step or sliding along a wall. It shares the
world's capsule collision code with other actors. A normal
[generated window](../../src/building_details.py) starts 0.9 m above the
floor and is 1.2 m high. An upright [zombie](../../src/zombie_crowd.hpp)
is 1.8 m tall and can step up 0.3 m. The sill therefore stops a walker
whether or not the glass is present. An inward-swinging frame can still
block a walker inside. Sight and hand attacks can reach through an opening that
the whole body cannot pass. Those use separate queries.

An open or broken pane within 20 m can also trigger
[interior loading](../../src/floorplan_layer.cpp). The difference between
intact and damaged streets includes the extra collision geometry, contents,
visibility and the resulting crowd behavior.

Increasing the nearest-first population from 10,000 to 100,000 added
90,000 zombies farther out. It left the number of wall queries on the
damaged street **exactly the same**. The counters below include all
consumers of the detailed collision triangles, including rigid bodies.
Sight rays test the aperture separately. Counter runs are excluded from FPS.

| Nearest-first population | Requests in 192 frames | New triangle cuts | Changed pane ranges for glass |
|---:|---:|---:|---:|
| 0 | 142 | 24 | 267 |
| 100 | 8,986 | 0 | 10 |
| 10,000 | 179,726 | 72 | 10 |
| 100,000 | 179,726 | 72 | 10 |

The 10,000 runs used 300 m and 1,000 m search limits. Both limits produced
identical sampled images, movement, visible counts and wall query counts.
The 100,000 case drew more zombies despite identical wall query counts.
The 72 new cuts in each crowded walk represent 0.04% of the requests.

The [map-wide placement](../BENCHMARKS.md#breakable-windows-and-settled-glass)
uses seed 42, normal perception and initially idle zombies. Player spawn,
walking input, damage and graphics stay the same. The placement changes
which actors are visible and how freely the player can walk. The table
compares whole encounters. A slower or faster encounter does not isolate
the cost of an individual zombie.

| Population | Placement | Intact FPS | 5,000 breaks FPS | Added ms/frame | Mean zombies drawn with breaks |
|---:|---|---:|---:|---:|---:|
| 10,000 | Nearest first | 161.4 | 57.8 | 11.11 | 2,587 |
| 10,000 | Map-wide | 271.8 | 217.1 | 0.93 | 3 |
| 100,000 | Nearest first | 146.8 | 54.0 | 11.71 | 3,824 |
| 100,000 | Map-wide | 235.7 | 183.9 | 1.20 | 62 |

With the same 100,000 population placed map-wide, damaged-wall requests
fell from 936 to 21 per frame. With 10,000 spread across the map there
were 12 requests per frame. Both map-wide walks updated the same 267 leaf
ranges as the empty street. The packed walks updated only 10 as the crowd
stopped the player.

### Collision and sight costs

Separate instrumented walks on the cached build used the same 100,000
zombies and 192 measured frames. These are inclusive times from calibrated
cycle counters, excluding samples that migrated between CPU cores. The
timers add overhead. For example, movement and passing both call the contact
solver, so their times overlap. The FPS comparisons use uninstrumented builds.

| Work per frame | Intact calls | Broken calls | Intact ms | 5,000 broken ms |
|---|---:|---:|---:|---:|
| Capsule contact queries | 511 | 1,923 | 0.67 | 4.84 |
| Zombie movement | 232 | 928 | 0.52 | 4.11 |
| Passing clearance | 158 | 510 | 0.38 | 2.25 |
| Sight observations | 82 | 87 | 0.20 | 1.54 |
| Ground support queries | 327 | 1,575 | 0.16 | 1.24 |

The contact cost includes props, doors, walls and streamed interiors.
Of the 4.84 ms in contacts, walking used 2.55 ms and passing used 2.23 ms.
One sight observation can cast several rays. The scene received 82 sight
rays per frame intact and 221 with damage. A separate experiment treating
windows as opaque only for zombie vision took 17.70 and 17.60 ms/frame
with damage, about 0.87 ms faster than the cached game.

The heavy workload starts early in the encounter. During the first 0.54 s,
130 generic impact noise events reached zombie hearing candidates with six
loaded interiors, compared with zero intact. Muting playback leaves AI hearing
active. In one diagnostic with only the physics impact noise feed disabled,
the damaged walk made 234 movement calls and 520 contact queries per frame.
The crowd also let the player walk farther. This measures a different
encounter and is evidence that hearing contributes to the cost. The game
still sends impact noises to zombies. Loose glass never enters those queries.

### First experiment with solid walls for zombie walking

A temporary build used the uncut source wall and skipped sash contact for
`ContactPolicy::zombie` capsule queries. All benchmark windows were closed.
It retained the independent sight rays, attack queries, crowd passing-space
checks, interiors, player collision and glass. A separate trace attributed
589 of 936 detailed wall queries per frame to this movement policy in the
100,000-zombie street. At 100 zombies the count was 10 of 47.

In a separate comparison with 100,000 zombies and 5,000 local breaks, this
change saved **0.88 ms/frame**. The cached build took 18.77 and 18.43 ms
(53.8 FPS), the simplified one 17.90 and 17.55 ms (56.4 FPS). Player
positions, zombie draw counts and sampled depth matched. The color sample at
frame 123 varied between two hashes in the regular build. Both hashes also
occurred in the original implementation's runs. The diagnostic remains
outside gameplay because it would ignore protruding open panels as well.

The separate [open-field control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
submits all 100,000 idle models without buildings or crowd simulation.
It measured 6.269 ms/frame before caching and 6.148 after (159.5 and
162.7 FPS). Both builds produced identical captures. The 0.12 ms difference
in a scene without windows gives little evidence of a performance change.
Each build ran twice in reverse order on the second pass, with six rounds
of 32 warmup and 64 measured frames per launch.

## Cost of settled fragments

The diagnostic build returned at the start of `Renderer::drawWindowShards`.
It kept the broken windows, loaded floors, furniture and collisions. The
player's measured positions and zombie draw counts matched the normal runs.

| Zombies | With glass ms/frame | Pass skipped ms/frame | Difference | Original difference |
|---:|---:|---:|---:|---:|
| 0 | 4.269 | 4.211 | 0.058 | 3.52 |
| 100 | 5.597 | 5.546 | 0.051 | 0.63 |

These remaining differences are small relative to run variation. With 100
zombies the two launches with glass skipped took 5.419 and 5.673 ms/frame.
During the clear walk, the list of visible leaves still changed on 85 of
192 measured frames. Previously each change rebuilt all 10,208–10,818
pieces. The new trace recorded **267 leaf ranges** written in total across
those 192 frames, with up to 150 in one frame when interior support changed.

## What if the frame breaks too?

A separate prototype kept the painted frame on the intact quad. A hit,
including on the painted edge, removed the entire struck leaf, its four
collision rails and its grip. The same eight fragments covered the full
quad, or the full half for a double. The neighboring half could still open
and break independently. The simulation kept the cut wall, streamed rooms
and indoor landings. The regular game still leaves the frame operable.

The basic prototype still queried the grid of edited leaves for moving
panels. A second version counted intact open leaves and skipped the panel
search for movement and sight whenever that count was zero. That condition
held throughout this fixture. Having an intact window open elsewhere
would disable this shortcut. These comparisons used the closest 5,000
broken leaves throughout.

| Zombies | What remains after a break | FPS | Both runs ms/frame | CPU simulation ms/frame | First simulation frame ms |
|---:|---|---:|---:|---:|---:|
| 100 | Movable frame | 179.2 | 5.51, 5.65 | 2.47 | 526 |
| 100 | Clear opening, skip empty search | 184.6 | 5.34, 5.49 | 2.27 | 376 |
| 100,000 | Movable frame | 54.4 | 18.36, 18.37 | 12.93 | 553 |
| 100,000 | Clear opening | 58.6 | 16.96, 17.19 | 11.62 | 399 |
| 100,000 | Clear opening, skip empty search | 61.4 | 16.29, 16.27 | 10.89 | 396 |

This series reran the cached control alongside the prototypes. Movement,
visible counts and sampled depth matched. The two clear-opening versions
also matched each other's sampled colors. In the packed street, losing
the frames saved 1.29 ms/frame and skipping the search saved another
0.79 ms/frame. CPU simulation accounted for almost all the difference.
With 100 zombies the combined difference was 0.16 ms/frame. The larger
reduction in first-entry work reflects a neighborhood that is already
broken when loaded.

## Multiplayer authority

The [server workload](../../tests/benchmark_windows.cpp) placed four
stationary players together and ran the real authority, including snapshot
construction and encoding at 20 Hz. Each run used 120 warmup ticks and
240 measured ticks at 60 Hz. No socket traffic, network delays or client
rendering are included. Replication time is averaged over all ticks.
The p95 column averages the two runs' 95th percentiles.

| Zombies | Nearby breaks | Original ms/tick | Cached ms/tick | Simulation | Replication | Cached p95 | First tick |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 100 | 0 | 2.46 | 2.45 | 2.05 | 0.39 | 3.53 | 1.9 |
| 100 | 50 | 4.30 | 3.04 | 2.21 | 0.83 | 4.94 | 201 |
| 100 | 5,000 | 11.31 | 3.27 | 2.29 | 0.97 | 5.44 | 506 |
| 100,000 | 0 | 13.47 | 13.40 | 6.36 | 7.02 | 27.94 | 17 |
| 100,000 | 5,000 | 111.79 | 24.46 | 16.20 | 8.24 | 42.62 | 598 |

With 100 zombies every measured tick fit the 16.67 ms budget. With 100,000
and 5,000 nearby breaks, **310 of 480** measured ticks exceeded budget.
Ticks without snapshots averaged 16.39 ms and send ticks 40.59 ms. Even
intact, those send ticks averaged 26.99 ms. The packed, damaged street
cannot sustain 60 Hz in this test.

The cached runs matched the original encoded byte counts, window batches,
loaded interiors and box counts tick by tick. Each peer received the full
5,000 break records in the first 40 snapshots and zero more over the next
240 ticks. With 100,000 zombies, steady payloads averaged 49.7 kB per peer
per send intact and 85.6 kB with damage. The server has no per-shard physics
or shard position stream.

The same diagnostic builds also ran on the server with 5,000 local breaks.

| Zombies | Variation | Mean ms/tick | Simulation | Replication | p95 ms | First tick ms |
|---:|---|---:|---:|---:|---:|---:|
| 100 | Whole pane breaks, skip empty search | 3.07 | 2.10 | 0.96 | 5.27 | 361 |
| 100,000 | Solid walls for zombie movement | 23.91 | 15.55 | 8.34 | 42.15 | 594 |
| 100,000 | Whole pane breaks | 22.13 | 13.88 | 8.23 | 39.37 | 432 |
| 100,000 | Whole pane breaks, skip empty search | 21.45 | 13.10 | 8.33 | 38.75 | 428 |

In the packed street, losing the frames and skipping the search saved
3.01 ms/tick over the cached game. The average still exceeded the 60 Hz
budget. Both whole-pane variants sent the same counts of window updates
as the cached game. The total message sizes across four peers differed
from the game on 44 of 360 ticks, by 364 bytes less in total. Both
variants and both repeats produced identical per-tick sizes to each other.
Using solid walls just for walking saved 0.55 ms/tick.

## Measurement details

The [original setup and fixture counts](window-cost-2026-12-18.md#what-ran)
apply here. Release builds used GCC 14.2 on the Ryzen 5 7535HS with
integrated Radeon 660M. The viewer ran hidden at 1280 × 720, with fixed
60 Hz simulation steps and VSync off. Each process skipped 120 frames,
then measured two 96-frame blocks, each after a further 24 warmup frames.
FPS is 1,000 divided by mean completed milliseconds per frame, including
GPU completion. The main cache and door comparisons reversed the order on
the second pass. Nearest-first 10,000 had four launches per save across
the two equivalent search limits. Diagnostic counters ran separately.

The regular game swings windows inward and only the inside grip can
unlatch a fully closed leaf. These saves have zero hinge angles. Rebuilding
with the final interaction changes reproduced all six saves byte for byte.
A 100,000-zombie, 5,000-break walk after this grip change matched all sampled color and
depth hashes from the main comparison and measured 54.8 FPS. The four-player
authority timings in the cache comparison used this build. The first
walking experiment and the whole-pane variations were temporary builds.
