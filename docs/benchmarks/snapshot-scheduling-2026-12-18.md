# Multiplayer snapshots with 100,000 zombies

A snapshot is the server's update for one player. It includes nearby
entities, changes to the world and recent events. To choose which zombies
to send, the server considers the player's position, camera, zoom, possible
shadows and previous visibility. Players standing together and facing
opposite ways can receive different lists.

## Server time with four players

With 5,000 broken panes, average server work fell **30%** and the 95th
percentile fell **60%**. The checkpoint exceeded the 16.67 ms budget every
third tick. The updated server stayed within budget on all 480 measured
ticks in this scene.

| Street | Build and timing | Mean ms/tick | Simulation ms | Replication ms | p95 ms | Ticks over budget | kB/player per send |
|---|---|---:|---:|---:|---:|---:|---:|
| Intact | Checkpoint | 13.41 | 6.33 | 7.06 | 28.00 | 160 | 49.68 |
| Intact | Grouped, batched | 8.47 | 6.26 | 2.19 | 13.05 | 0 | 49.68 |
| Intact | Grouped, staggered | 8.83 | 6.47 | 2.35 | 10.54 | 0 | 49.77 |
| 5,000 broken | Checkpoint | 15.58 | 8.21 | 7.35 | 31.56 | 160 | 49.84 |
| 5,000 broken | Grouped, batched | 10.38 | 8.12 | 2.24 | 15.10 | 0 | 49.84 |
| 5,000 broken | Grouped, staggered | 10.86 | 8.30 | 2.54 | 12.57 | 0 | 49.92 |

Both grouped runs use cached searches and grouped visibility. With 5,000
breaks, keeping all four sends together gave the lowest average. Spreading
them out cost about half a millisecond per tick on average and lowered p95
by 2.53 ms. Ticks with two sends averaged 12.16 ms, and those with one
averaged 10.22 ms. The checkpoint averaged 29.93 ms on each send tick.

The checkpoint already has breakable windows and deferred furnishing.
The [original pre-window run](window-cost-2026-12-18.md#multiplayer-authority)
measured 14.44 ms/tick and a 30.61 ms p95. The [interior loading run](interior-loading-2026-12-18.md#multiplayer)
with 5,000 broken panes measured 17.62 ms/tick. The table uses a fresh
checkpoint run on the same fixtures so differences in system load between
experiments have less influence.

With the old send timing, the checkpoint and grouped runs matched on every
tick's encoded byte count, window batches, loaded interiors and item counts.
Staggering changes which world ticks each player sees. The average encoded
size per send increased by less than 0.2%. Each player received all 5,000
pane changes in the first 40 snapshots, in batches of at most 128. No
further window records were needed during timing. Clients reconstruct
persistent glass from break records.

## Where the savings came from

In a separate profile of the checkpoint with 5,000 broken panes, selecting
zombies accounted for 80% of the work to prepare four updates. Finding and
sorting occupied cells took 0.71 ms. Testing visibility took 16.47 ms.
Encoding the snapshots took 1.17 ms and checking for changed windows took
0.009 ms. These are costs on a tick that sent all four updates.

The [spatial index](../../src/zombie_spatial_index.cpp) caches the occupied
cell coordinates for up to eight areas. A 20 m margin lets nearby players
share the search. Each player gets their own distance cutoff and ranking.
Newly occupied or emptied cells invalidate overlapping entries. A zombie
can move within a cell or between occupied cells without waiting for a refresh.

[Visibility selection](../../multiplayer/server/zombie_selection.cpp) groups
four or more actors in a cell using their current combined bounds, including
ragdolls. When the whole group qualifies or the whole group falls outside
all relevant volumes, one decision covers it. Small groups and ambiguous
cases keep the individual tests.

In a separate diagnostic run on the damaged street, the four stationary
players shared one search across 480 snapshots. After warmup, an average
of 39,656 candidates per snapshot broke down as follows.

| How the server handled a candidate | Mean count |
|---|---:|
| Excluded with the group | 27,375 |
| Accepted with the group | 7,648 |
| Tested individually | 4,633 |

That saved 88% of individual visibility tests. The server still read live
bounds and selected an average of 9,748 zombies per player. The existing
10,000 selection limit and motion update rates remain in effect. In a
second run with forward movement, turns, pitch changes and zoom, the server
built two searches for 480 snapshots. For all 960 requests, a temporary
copy of the checkpoint selector running on the same world gave the same
IDs in the same order.

The [send schedule](../../multiplayer/server/snapshot_schedule.hpp) assigns
new connections to the least populated of three slots. With four players
that distributes the updates as 2, 1, 1 over consecutive ticks. Each player
still gets a 20 Hz target. Joins, sleep transitions and stalls can put more
updates on a single tick. Players in distant parts of town can need separate
searches.

## Reproducing the comparison

Use the [window fixtures](../BENCHMARKS.md#breakable-windows-and-settled-glass)
and the [server benchmark](../../tests/benchmark_windows.cpp) with population
100000, once with `0.sav` and once with `5000.sav`. The checkpoint used
`server` at `1bc0376`. The new build supports both `server-batched`
for the old timing and `server` for the staggered timing.

* GCC 14.2 Release on a Ryzen 5 7535HS. Four players at the street spawn
  look 90° apart. The damaged street keeps six interiors loaded. No
  furnishing triggers fire at that distance.
* Each row combines two launches, running the second set in reverse order.
  Skip the first 120 ticks of each launch. Each of the next 240 ticks
  includes input, simulation and any replication work. The p95 is the
  456th fastest of 480 ticks. The budget is 1,000 / 60 ms.
* The fixed clock produces 320 measured snapshots per launch. The benchmark
  builds and encodes messages with immediate reliable receipts and a snapshot
  acknowledgement on the next command. It omits network transit, socket
  overhead and pacing. A separate [loopback test](../../multiplayer/tests/zombie_loopback.py)
  checked delivery to two headless clients with 30 ms of simulated lag,
  5% packet loss and zombie perception disabled.
