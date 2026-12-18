# Breakable windows in Gödöllő

These measurements describe the first implementation. The
[follow-up measurements](window-caches-2026-12-18.md) cover the cached
version, including the effect of local crowd density.

Intact windows had no measurable steady frame cost in these walks. Local
breakage was expensive, especially around a crowd. The largest measured
cost was repeated collision work on damaged walls. Settled glass accounted
for about 0.6 ms of the 11.3 ms/frame increase in the 100-zombie street test.
Its cost rose to 3.5 ms/frame when the player walked freely through the debris.

## Street with 100,000 zombies

| Scene | FPS | ms/frame | Both launches, ms/frame | CPU simulation, ms | GPU, ms |
|---|---:|---:|---:|---:|---:|
| Before windows | 144.8 | 6.91 | 6.83, 6.98 | 3.39 | 5.25 |
| Intact | 144.7 | 6.91 | 7.01, 6.81 | 3.43 | 5.15 |
| 5,000 nearby breaks | 10.1 | 98.92 | 99.01, 98.83 | 92.31 | 9.59 |

The intact result differed from the old build by just 0.003 ms/frame,
smaller than the variation between runs. Heavy local damage added about
92 ms/frame. The old and intact views averaged 3,809 zombies drawn, versus
3,824 with local damage. The simulation held about 3,400 active behavior
entries. All 100,000 outdoor zombies were present. The separate open-field
control below draws every one of them.

Crowd contact changed the path despite identical input. The player reached
X −677.57, Z −358.77 before and with intact windows. At 5,000 breaks the
crowd pinned the player near X −680.37, Z −357.16. Health reached zero at
the end of the run. The damaged and intact results therefore compare the
whole encounter. Within each case, repeated launches matched positions,
visible counts and the sampled color and depth hashes.

## Street with 100 zombies

| Scene | FPS | ms/frame | Both launches, ms/frame | CPU simulation, ms | GPU, ms |
|---|---:|---:|---:|---:|---:|
| Before windows | 270.5 | 3.70 | 3.69, 3.70 | 1.23 | 3.48 |
| Intact | 271.3 | 3.69 | 3.69, 3.68 | 1.20 | 3.50 |
| 5,000 distant breaks | 271.9 | 3.68 | 3.66, 3.70 | 1.20 | 3.53 |
| 50 nearby breaks | 175.7 | 5.69 | 5.61, 5.78 | 2.73 | 4.69 |
| 500 nearby breaks | 95.6 | 10.46 | 10.38, 10.53 | 7.30 | 5.50 |
| 5,000 nearby breaks | 66.6 | 15.02 | 15.05, 15.00 | 11.08 | 6.89 |
| Same 5,000, shard pass skipped | 69.5 | 14.39 | 14.32, 14.47 | 11.23 | 6.01 |

Intact and distant-only cases were within 0.02 ms/frame of the old build.
With 5,000 local breaks, disabling only
[`drawWindowShards`](../../src/window_renderer.cpp) saved **0.63 ms/frame**
on average (0.73 and 0.53 ms on the two passes). This skips the local search,
landing work, mesh upload and draw. The same six interiors, 36 boxes, damaged
walls, player positions and visible zombie counts remained. The GPU timer
dropped by 0.88 ms. GPU time overlaps CPU work, so it cannot be added to
the completed-frame difference.

Two single-launch checks help interpret the scale. Breaking just the closest
leaf loaded one interior and measured 269.1 FPS, with a 35 ms first simulation
frame. In a diagnostic build with 5,000 local breaks, suppressing the
[window trigger for interior loading](../../src/floorplan_layer.cpp)
produced 159.1 FPS. That changed the interior meshes, physical objects,
indoor debris and crowd encounter together. The difference cannot be
attributed to indoor glass alone.

Cold costs are separate. The first simulation frame averaged 1.6 ms intact,
209 ms at 50 breaks, 388 ms at 500 and 679 ms at 5,000. These are first-entry
measurements with a pre-broken neighborhood. They include setting up the
interiors and physics. They don’t describe the latency of a single shot.

## Walking without zombies

Removing the crowd let the player walk the same path in every case. The two
blocks ended at X −677.33, Z −359.45 and X −675.33, Z −363.79. In the damaged
scene the number of loaded interiors grew from six to eight.

| Scene | FPS | ms/frame | Both launches, ms/frame |
|---|---:|---:|---:|
| Before windows | 271.8 | 3.68 | 3.66, 3.70 |
| Intact | 273.6 | 3.66 | 3.70, 3.61 |
| 5,000 nearby breaks | 130.3 | 7.68 | 7.67, 7.68 |
| Same 5,000, shard pass skipped | 240.3 | 4.16 | 4.12, 4.20 |

With the same movement, collision and loaded interiors, the shard pass
accounted for **3.52 ms/frame**. The moving case matters even though the
glass had already settled.

In a separate trace, [the shard mesh](../../src/window_shards.cpp) rebuilt
on **85 of 192** measured frames during the clear walk, compared with
**13 of 192** with 100 zombies. Only one of the walking rebuilds coincided
with a floorplan revision. The other 84 followed changes in which broken
leaves were inside the local radius. A walking rebuild averaged 7.15 ms for
the update and another 0.47 ms to submit the mesh upload. A cached update
averaged 0.27 ms. The batch held 10,208–10,818 pieces along this walk.
Keeping settled geometry per building or cell would let most pieces survive
a change at the edge of the 40 m radius.

## What takes the time

Separate diagnostic builds timed the same 192 measured frames per population
with 5,000 local breaks. They used CPU wall timers around individual calls.
These runs are excluded from the FPS comparisons.

| Outdoor zombies | Wall cuts/frame | In wall cutting, ms/frame | In shard preparation and draw submission, ms/frame |
|---|---:|---:|---:|
| 100 | 47 | 8.24 | 0.78 |
| 100,000 | 936 | 74.04 | 0.80 |

[`CollisionWorld::Impl::visitMasonry`](../../src/collision_world.cpp)
calls [`WindowLayer::cut`](../../src/window_collision.cpp) for triangles
visited by contact queries. Each call rebuilds the opening list for the
modified building and clips the triangle again. An unchanged wall can be
queried by many actors in the same frame. The first optimization to test is
reusing the cut faces of an active wall until its opening geometry changes.
Keep the existing distance check ahead of the detailed collision work.
The [rigid-body scene](../../src/physics_scene.cpp) already tracks wall
revisions for its own static bodies.

## Multiplayer authority

Four simulated players spawned together, facing 90° apart, with stationary
inputs. Each tick submitted commands with view and snapshot receipts and
stepped the real server world. Every third tick built and encoded snapshots
for all four peers, including applicable setup and pose transfers. The
simulation targeted 60 Hz with snapshots at 20 Hz. Receipts were immediate
for reliable transfers and on the next command for snapshots. These are
server compute and payload measurements without sockets, pacing, packet loss
or client rendering. The first 120 ticks are reported separately from the
following 240. Replication time is amortized across all ticks. The p95 is
the mean of each run's 95th percentile, including send ticks.

| Zombies | Scene | Total ms/tick | Simulation | Replication | p95 ms | First tick ms | kB/peer per send |
|---:|---|---:|---:|---:|---:|---:|---:|
| 100 | Before | 2.44 | 2.04 | 0.39 | 3.48 | 1.9 | 31.8 |
| 100 | Intact | 2.46 | 2.06 | 0.40 | 3.55 | 1.9 | 31.8 |
| 100 | 50 nearby | 4.30 | 3.47 | 0.82 | 6.44 | 203 | 57.4 |
| 100 | 5,000 nearby | 11.31 | 10.32 | 0.98 | 14.54 | 639 | 66.1 |
| 100,000 | Before | 14.44 | 6.60 | 7.82 | 30.61 | 16.9 | 49.7 |
| 100,000 | Intact | 13.47 | 6.37 | 7.08 | 28.06 | 17.1 | 49.7 |
| 100,000 | 5,000 nearby | 111.79 | 102.34 | 9.44 | 142.30 | 732 | 85.6 |

With 100 zombies, the 5,000-break runs averaged 11.26 and 11.36 ms/tick.
Both stayed inside the 16.67 ms budget for all measured ticks after warmup.
The first 120 ticks averaged **22.9 ms/tick**, including the cold stall.

With 100,000 zombies, the old and intact builds averaged 43.3 and 40.4 ms
of work per three ticks, inside the 50 ms aggregate budget. Individual
snapshot ticks already ran long, averaging 29.8 and 27.2 ms respectively.
Most of the difference between intact and old was in snapshot work. Two
launches per case give limited evidence for a speedup.

The damaged street took **111.67 and 111.91 ms/tick**. Even the ticks without
snapshots averaged 102.35 ms. Every measured tick missed 16.67 ms. Work
increased as the crowd gathered, from 98.3 ms/tick in ticks 121–180 to
124.1 ms/tick in ticks 301–360. The average is equivalent to about nine
simulation steps per wall-clock second for this workload. A live overloaded
server can schedule sends at a different cadence.

The server sends break records and never simulates individual shards. Each
peer received exactly 5,000 records in 40 snapshots (128 per batch, then 8).
At 15 bytes per record that is **75,000 bytes per peer** and two simulated
seconds under ideal delivery. No further window records were sent during
the measured ticks. The larger steady payload counts the whole world state,
including the objects made resident by the broken windows.
Compared with the old protocol, intact snapshots used four additional bytes
per peer, for the empty window list.

The [rerunnable benchmark](../../tests/benchmark_windows.cpp) regenerated
all six fixtures byte for byte. In a separate four-player check with 100
zombies it measured 11.14 ms/tick for 5,000 nearby breaks and 2.48 ms/tick
for 5,000 distant ones. Both transmitted 5,000 updates per peer initially.
The distant case loaded no interiors and returned to the intact payload size.

## What ran

The control was `cc4dbc4`, the revision immediately before the window changes.
Both builds used the same local map, assets, GCC 14.2 Release flags, Ryzen 5 7535HS,
integrated Radeon 660M and Mesa 24.2.8 on AC power. The control was linked
separately after rebuilding the affected sources and header dependents against
the old tree. Builds, viewer trials and server trials ran serially.

The [reproduction commands](../BENCHMARKS.md#breakable-windows-and-settled-glass)
use the apartment street at X −681, Z −357. The map SHA-256 was
`b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
It had 269,619 openings and 449,429 separately operable leaves. Each break
here means one leaf. The saves contain closed sashes with shattered glass,
varied impact points and both inward and outward debris. All fragments had
already fallen. These runs don’t measure the initial shatter animation.

| Broken leaves | Affected buildings | Leaves within 40 m | Interiors loaded | Shards in the starting mesh |
|---|---:|---:|---:|---:|
| Intact | 0 | 0 | 0 | 0 |
| Nearest 1 | 1 | 1 | 1 | 8 |
| Nearest 50 | 3 | 50 | 3 | 400 |
| Nearest 500 | 7 | 500 | 6 | 3,918 |
| Nearest 5,000 | 41 | 1,302 | 6 | 9,598 |
| Farthest 5,000 | 135 | 0 | 0 | 0 |

The nearest 5,000 fit inside 110 m. Every distant break was over 3.6 km
away. Mesh counts include indoor glass and pieces outside the camera frustum.
An unloaded interior defers its indoor pieces until its floors are resident.

## Measuring frames

The hidden viewer rendered at 1280 × 720 with the default graphics settings,
ambient occlusion off, nearest vegetation filtering, shadows, parked cars,
physics and normal zombie perception. The sun stayed at 13:00. Audio and
birds were off. The viewer used
the same scripted movement and look inputs at 60 fixed steps per simulated
second, with a furnishing seed of 1 in both builds. Instrumentation logged
interior and actor counts outside the timed blocks. A 100 m placement radius
was used for 100 outdoor zombies and 1,000 m for 100,000. The separate reserve
of 10,000 dormant indoor slots was enabled in both builds.

Each 360-frame process settled for 120 frames. Each of the next two 120-frame
blocks skipped its first 24 frames, then timed 96 completed frames between
GPU drains. The reported FPS is 1,000 divided by mean completed milliseconds
per frame. This includes the game loop and GPU work, excluding startup,
display presentation and VSync. CPU and asynchronous GPU times overlap.
Each main comparison ran twice in reverse order on the second pass.
A final check using the rebuilt viewer without the extra instrumentation
matched the sampled color and depth hashes at 100 zombies and 5,000 local
breaks. It measured 67.7 FPS with the default settings.

The standard [open-field benchmark](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
measured 6.315 ms/frame (158.4 FPS) before and 6.153 ms/frame (162.5 FPS)
after. It ran in before, after, after, before order. Each process ran six
rounds with 32 warmup and 64 measured frames per round. All 100,000 idle
zombies were submitted in ten draws, six million triangles per frame, at the
lowest mesh detail. There are no buildings in this control. The small
difference gives no evidence that windows improve rendering speed.
