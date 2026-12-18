# Loading interiors on approach with 100,000 zombies

With 5,000 panes already broken, the street walk went from **59.3 to 127.4 FPS**.
The four-player server went from **23.26 to 17.62 ms/tick**.
The [previous build](window-caches-2026-12-18.md) already included cached wall
collision, cached fragments and simplified zombie movement. Both builds kept
indoor and outdoor glass. The starting view had 1,302 damaged leaves within
40 m and 9,598 settled fragments.

## What loads

[Open doors and open or broken windows](../FLOORPLANS.md#streaming-and-multiplayer)
can still load floors, partitions, stairs and interior doors from 20 m.
The street spawn loaded six interiors. The closest wall was 6.85 m
away. The old server spawned 240 household objects and 36 crates there.
The new server spawned none. Both builds kept the two starting items.

[Physical furnishings](../FURNITURE.md) now appear when the first player
gets within 3 m of a loaded building or enters it. Prefab apartments keep
their existing per-flat triggers. Moving the starting point 6 m west placed the
player 1.77 m from one building. The new walk loaded five interiors and
added 60 objects in that one building. Contents can become visible suddenly
as a player approaches. After activation, moved objects keep their state
and can keep supporting floors resident. A return visit can therefore cost
more than the first view from the street.

## Viewer

| 100,000 zombies | FPS | Both launches, ms/frame | CPU simulation ms/frame | First simulation frame ms |
|---|---:|---|---:|---:|
| Intact street | 145.3 | 6.89, 6.87 | 3.37 | 7 |
| Four doors open | 143.1 | 6.99, 6.99 | 3.49 | 135 |
| Four window leaves open | 139.8 | 7.08, 7.23 | 3.56 | 136 |
| 5,000 broken, previous build | 59.3 | 16.76, 16.96 | 11.48 | 550 |
| 5,000 broken, quiet settling only | 88.7 | 11.26, 11.28 | 5.96 | 550 |
| 5,000 broken, current build | 127.4 | 7.80, 7.89 | 4.20 | 188 |
| Close, 5,000 broken, previous build | 60.8 | 16.51, 16.36 | 11.16 | 443 |
| Close, 5,000 broken, current build | 113.7 | 8.79, 8.80 | 4.82 | 231 |

To isolate the [impact rules](../AUDIO.md), a temporary build skipped the
[3 m distance check](../../src/interior_objects.cpp) and furnished every
loaded building immediately. The timing difference includes the change in
zombie behavior. In the old run, crowd contact stopped the player earlier.
With quiet placement, the walk reached a seventh building, which added
25 more crates in the experiment. With
deferred placement that same walk added no furniture or crates. The player
positions and visible zombie counts matched between the intact street,
quiet placement, deferred placement, four doors and four windows.

The first simulation frame still takes about 188 ms on the damaged street.
This measures arriving at previously broken windows, including structural
loading. It excludes drawing the first frame and the initial shatter animation.
Steady frames cost 0.97 ms more than the intact street. The closer
spawn changes the view and crowd layout. Compare those two runs with
each other to measure the change when a building receives furniture.

## Multiplayer

These runs sent all four players' updates together every third tick.
The [snapshot follow-up](snapshot-scheduling-2026-12-18.md) repeats this
baseline alongside grouped zombie visibility and staggered updates.

| Four simulated players | Mean ms/tick | Simulation ms | Replication ms | p95 ms | First tick ms | kB/peer per snapshot |
|---|---:|---:|---:|---:|---:|---:|
| Intact street | 13.38 | 6.35 | 7.01 | 28.02 | 17 | 49.7 |
| Four doors open | 14.04 | 6.85 | 7.18 | 29.16 | 140 | 49.8 |
| Four window leaves open | 14.20 | 6.92 | 7.26 | 29.29 | 142 | 49.8 |
| 5,000 broken, previous build | 23.26 | 14.81 | 8.43 | 41.50 | 601 | 85.6 |
| 5,000 broken, quiet settling only | 18.89 | 10.02 | 8.84 | 38.10 | 599 | 86.1 |
| 5,000 broken, current build | 17.62 | 9.05 | 8.55 | 37.07 | 215 | 49.8 |
| Close, 5,000 broken, previous build | 23.59 | 14.04 | 9.53 | 43.67 | 567 | 81.6 |
| Close, 5,000 broken, current build | 19.45 | 9.88 | 9.56 | 43.37 | 294 | 53.2 |

With 5,000 broken panes, mean tick time fell by 24%. The previous build
averaged 23.12 and 23.40 ms/tick in the two launches. The current build
averaged 16.98 and 18.27. Ticks without snapshots went from 15.01 to
9.19 ms. Snapshot ticks went from 39.76 to 34.49 ms. All 160 snapshot
ticks still exceeded the 16.67 ms budget for 60 Hz. All 320 other ticks
fit after the change. The average snapshot shrank by 42% per player.

At the closer spawn, the four players together kept six structures active.
The current build added 60 household items and no crates. The previous
build added 240 items and 36 crates. The two new close runs took 17.92 and
20.98 ms/tick, versus 23.44 and 23.74 previously. Background CPU use
was higher during the second new run. Treat the size of that gain as
approximate.

A separate period of heavy CPU use slowed the intact control to 20.27 ms/tick.
With 5,000 breaks, the previous build took 37.33 ms/tick and the current
one took 27.81, a 25% reduction under load. For the table, I repeated
the affected runs after that load subsided. The intact controls measured
13.37–13.38 ms/tick.

Every damaged run delivered all 5,000 pane changes to each of four peers
in the first 40 snapshots. The following 240 ticks carried no more window
updates. Per-tick item counts, window batches and encoded byte counts
matched across both launches of each case. The server sends break records
and clients recreate the fragments.

## Checking initial sounds

Only newly placed interior contents receive the [settling flag](../../src/physics_impacts.cpp).
Passive impacts on static scenery or another untouched body generated in the
same physics step stay quiet. A grab, push, impulse, repositioning or
external hit restores sound immediately. Suppression ends when the body
first sleeps or after three simulated seconds, whichever comes first.

A one-second limit let three impacts from one newly placed crate through.
The crate took about 2.8 seconds to sleep. Repeating the experiment
with the final limit gave zero physical impact noises for AI over 360 frames,
including that crate. The close walk with 60 new objects also produced zero.
[Physics tests](../../tests/test_acoustics.cpp) check ordinary drops,
interventions, the first fall after sleep, body reuse and the time limit.
The [two-player test](../../multiplayer/tests/test_floorplans.cpp) checks
that another player can trigger placement and that a real drop during
placement reaches both players.

## Method

* Same map, saves, hardware and [street commands](../BENCHMARKS.md#breakable-windows-and-settled-glass)
  as the [earlier measurements](window-cost-2026-12-18.md#what-ran).
  GCC 14.2 Release, Ryzen 5 7535HS and integrated Radeon 660M. The viewer
  ran at 1280 × 720 with vertical sync off, fixed 60 Hz simulation, no
  birds and no audio playback. AI hearing remained enabled. The street
  population used nearest-first placement within 1,000 m. Roughly 3,800
  zombies were drawn per frame.
* Each table row combines two launches. Each viewer run used 120 warmup frames and two
  96-frame samples, skipping the first 24 frames of each 120-frame block.
  FPS is 1,000 divided by the mean completed frame time. The first
  simulation frame is reported separately. Within each case the two launches matched on
  all four sampled color and depth hashes, positions and visible counts.
* The normal street starts at X −681, Z −357. The close variant uses
  X −687, Z −357 with the same save and walk direction. For the close
  server comparison the benchmark spawn was moved by the same amount.
  The door and open-window trials used [the same four buildings](window-caches-2026-12-18.md#doors-windows-and-interior-contents)
  and 80° angles. Each started with an intact save. Separate instrumented
  runs checked object and noise counts.
* The [server benchmark](../../tests/benchmark_windows.cpp) runs the
  authority with four stationary players. It encodes snapshots at 20 Hz,
  without network transit or pacing. Timing includes inputs. Simulation
  and replication average over all ticks, including ticks without a send.
  Each launch used 120 warmup ticks and 240 measured ticks. The p95 is
  the 95th percentile of the combined 480 ticks. Bytes are before transport.
* The [open-field control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
  drew all 100,000 idle models without buildings or crowd simulation.
  Two launches with six rounds each measured 6.36 and 6.06 ms/frame
  (**161.1 FPS** combined). Both images matched the previous control
  byte for byte.
