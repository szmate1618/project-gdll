# Distant travellers in queues, 19 November 2026

Confirmed waits saved **0.38 ms per simulation tick (7.0%)** in the congested
town scenario at minutes 19–20, with 1,000 travellers. At startup the measured
difference was 0.024 ms and the paired blocks split evenly. With 1,500 zombies
on screen, established queues saved 0.48 ms per frame in interleaved replays
but cost 1.08 ms per frame in separate launches. The simulation saving is the
reason to retain the change. The replay results do not establish a general
FPS increase.

The reference is `b3e8cb3`, with its shipping distant-travel optimization
enabled. A crowd correction previously triggered 250 ms of full physical
movement. The candidate keeps the current steering command when a traveller
can wait on supported ground or slide to a verified position. It spends the
blocked time and can resume on the next tick when a neighbour moves. This
applies to distant scenario travel, which starts beyond 200 m of all players
and switches back to full movement within 160 m of any player. The per-route
movement state still occupies 88 bytes on this build.

## Town simulation

The Release builds used the same local town map and preplanned routes. The
Gray–Scott scenario contained 1,000 travellers, 52,000 idle zombies and 10,000
dormant interior slots. The observer stood at X/Z (−700, 300). Each window ran
3,600 simulation ticks at 60 Hz on CPU 0 of a Ryzen 5 7535HS. The startup
window began after 60 ticks, the aged window after 68,460. Alternating blocks
of 61 ticks provided 1,830 uninstrumented timings and 1,770 diagnostic samples
per window. The headless test includes perception and movement with static
world geometry and live collider queries. It excludes rendering, networking
and physics advancement.

Map SHA-256 was `b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
The collision scene had 1,146,649 triangles and 155,286 trunks.

| Initial prototypes, ms per uninstrumented tick | Startup mean | Startup median | Startup p95 | Aged mean | Aged median | Aged p95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Reference | 1.529 | 1.522 | 2.242 | 4.810 | 4.703 | 6.037 |
| Crowd stops and slides | 1.537 | 1.466 | 2.375 | 4.627 | 4.534 | 5.734 |
| Crowd changes plus slope shortcut | 1.467 | 1.452 | 2.173 | 4.971 | 4.863 | 6.233 |

In a second comparison, the crowd-only and reference builds ran in reverse
order. Startup means were 1.424 and 1.416 ms, respectively. Aged means were
4.317 and 4.193 ms, aged medians 4.270 and 4.093 ms, and aged p95s 5.249 and
5.042 ms. This reversed the initial CPU timing result. Each version reproduced
its own start positions, final poses and route outcomes byte for byte.

To control for drift, a third comparison kept three warmed simulations in
separate processes. It compared the reference, the first crowd change, and
a version that first checks whether a previously stopped traveller can stay
where it is. Static support and navmesh coverage have already been established
at that exact position. A change of route, feet or world invalidates the
command. A live crowd sweep and a current scene check still run before the
traveller can continue waiting.

Each process used its own core for the unmeasured warmup. All three then ran
serially on CPU 0, taking turns every 122 ticks. Each turn started with 61
uninstrumented ticks. The six possible build orders rotated over 30 blocks.
Pipes paused the other processes outside the timed update. All workers linked
the same Release libraries and benchmark driver, with each movement
implementation compiled against their common headers.

In the aged window, the reference averaged 5.494 ms per tick, the first
crowd prototype 5.499 ms, and the stationary check 5.112 ms. The final
version saved 0.382 ms (7.0%) and was faster in 26 of 30 matched blocks.
Median tick time fell from 5.419 to 5.007 ms and p95 from 6.842 to 6.440 ms.
The first prototype alone won 13 of 30 blocks. The stationary check avoided
695 ground queries per profiled tick compared with the first prototype and
reproduced its aged final poses byte for byte.

At startup the reference averaged 1.767 ms, the first prototype 1.742 ms and
the final version 1.743 ms. The final version won 15 of 30 matched blocks.
Mean and median tick times differed by less than 0.025 ms between the
reference and final build in this window.

The slope prototype accepted a non-road terrain triangle only when both feet
lay on its walkable plane and the entire swept footprint fit inside its three
edges. It reduced aged surface rejections from 9.22 to 1.74 per tick compared
with the crowd change alone. The additional geometry tests and movement
changes yielded a slower aged simulation, so the slope shortcut was removed.

| Aged diagnostic, per profiled tick | Reference | Final crowd change | Crowd and slope |
| --- | ---: | ---: | ---: |
| Entries into full physical movement | 48.67 | 21.93 | 15.63 |
| Travellers running the full solver during cooldown | 730.90 | 330.03 | 233.46 |
| Accepted crowd stops | — | 417.08 | 501.48 |
| Accepted crowd slides | — | 0.50 | 1.41 |

## Route and collision checks

The 1,000 initial positions and goals matched byte for byte across builds.
There were no runtime path searches. A stall here means an active route at
both ends of the measured minute whose horizontal position changed by less
than 10 cm. The gap check uses full-precision binary feet against other
present zombies with overlapping body heights, including the idle population.

| After 20 simulation minutes | Reference | Final crowd change | Crowd and slope |
| --- | ---: | ---: | ---: |
| Completed routes | 67 | 71 | 71 |
| Still travelling | 925 | 921 | 921 |
| Taken over by ordinary behaviour | 8 | 8 | 8 |
| Stalled in the measured minute | 748 | 738 | 741 |
| Mean distance to original goal, metres | 2,482.28 | 2,471.61 | 2,463.35 |
| Active travellers outside navmesh | 0 | 0 | 0 |
| Travellers with a blocking world contact | 1 | 0 | 0 |
| Closest traveller/neighbour centres, metres | 0.599677 | 0.599883 | 0.599495 |
| Overlaps greater than 1 mm, nominal diameter 0.60 m | 0 | 0 | 0 |
| Largest positive vertical offset from support below the centre, metres | 0.218 | 0.268 | 0.269 |

All three completed 14 routes in the startup window with zero stalls.
Final positions changed between movement policies. The vertical comparison
uses ground directly under the capsule centre, which can differ from rounded
foot support at ledges. The crowd version had four final offsets above 5 cm
versus three in the reference, and neither had a negative offset.

The full Release build and 31 focused CTest suites passed. Traveller tests
exercise queue release at walking speed, route reversal while stopped, a
live prop moving into an adjusted command, replacement of streamed support
and a slide pointing outside the navmesh.

## Visible horde

The standalone game ran on a Radeon 660M, Mesa 24.2.8, at 1280×720.
Two groups of 500 travellers head
in opposite directions past two groups of 250 standing zombies. The overview
camera frames both queues. The last frame drew all 1,500 at LoD3 in 10 instanced
calls. The game included town, trees, parked cars, birds, physics and HUD.
[Town queue fixture](../../tests/fixtures/traveler_queues.toml)

A separate profiled replay verified that this camera exercised distant
movement. Its final interval at six seconds averaged 117 crowd stops and
18 slides per tick, with zero direct nearby-player solver calls.

The hidden viewer used a fixed simulation step and an offscreen render target.
A benchmark-only timer called `glFinish()` immediately after the normal flush
on frames 240 and 1,200 for seconds 4–20, or 3,600 and 4,560 for seconds
60–76. Elapsed wall time divided by the 960 intervening frames measures
completed work with CPU/GPU overlap. The normal frame CSV
provided simulation CPU times and GPU timer queries. Display swap and VSync
are outside these numbers.

Each comparison used eight fresh processes in ABBA BAAB order. Each cell
below averages four runs of 960 measured frames.

| Final build, ms per frame | Reference completed | Final completed | Reference simulation CPU | Final simulation CPU | Reference GPU | Final GPU |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Seconds 4–20 | 7.366 | 7.572 | 3.556 | 3.608 | 6.212 | 6.398 |
| Seconds 60–76 | 7.144 | 8.225 | 3.531 | 3.993 | 6.079 | 6.941 |

In the opening window, the final version averaged 0.207 ms slower. The four
paired changes ranged from 0.646 ms faster to 0.656 ms slower, with one faster
pair. In the later window all four fresh-process pairs were slower, by
0.353 to 2.221 ms. The mean difference was 1.081 ms.

For a closer comparison, two warmed viewers took turns on the same GPU,
rendering the same 60-frame stretch before moving on. A GPU drain at each
boundary preceded the clock stop. The inactive viewer waited before the
next clock start, so the timed intervals exclude waiting for the other
process. A second replay reversed which build ran first. Each window has 32
matched pairs. This method keeps both scenes resident and drains the GPU
once per simulated second.

| Matched frames, ms per frame | Reference completed | Final completed | Reference simulation CPU | Final simulation CPU | Faster blocks |
| --- | ---: | ---: | ---: | ---: | ---: |
| Seconds 4–20 | 7.792 | 7.767 | 3.775 | 3.677 | 17/32 |
| Seconds 60–76 | 8.202 | 7.721 | 4.035 | 3.683 | 23/32 |
| Entire measured span, seconds 4–76 | 7.746 | 7.565 | 3.781 | 3.617 | 88/144 |

The later interleaved window saved 0.481 ms per completed frame on average.
The direction changed between the two timing methods on this integrated GPU.
The separate launches always had one scene resident, while interleaving put
the two builds much closer in wall time. The measurements cannot isolate the
cause of the difference.

In separate opening-window runs, the first crowd prototype averaged 6.813 ms
versus 6.739 ms for its control, with the pairs split evenly. The combined
slope prototype averaged 6.891 ms versus 6.973 ms for its control, with paired
changes spanning 0.239 ms faster to 0.221 ms slower.

## Reproduction

Use separate output directories for the reference and candidate. Change the
headless warmup to 60 for the startup window. The viewer command reproduces
the replay and per-frame CSV. For completed-frame timing, drain the GPU at
both frame boundaries as above. Use 4,560 frames for the later replay window.

```sh
taskset -c 0 ./build/multiplayer/benchmark_zombie_updates output/godollo.glb \
  scenarios/gray-scott-corridors/scenario.toml build/benchmarks/queues-aged \
  -700 300 --warmup-steps 68460 --steps 3600 --rounds 1 --profile-block-steps 61

./build/godollo_viewer output/godollo.glb --scenario tests/fixtures/traveler_queues.toml \
  --zombie-view --zombie-draw-distance 0 --hidden --windowed --resolution 1280x720 \
  --fixed-step --frames 1200 --no-audio --no-haze --no-ground-fog --time-of-day 12 \
  --day-length 0 --doodad-save build/benchmarks/queues-doodads.json \
  --frame-profile build/benchmarks/queues-game.csv
```
