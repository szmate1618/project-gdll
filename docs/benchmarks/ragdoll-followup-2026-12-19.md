# Server ticks with 100 to 800 active ragdolls

At 400 active ragdolls, the mean server tick fell from **12.21 to 9.59 ms**
with the default four workers, a 21.5% reduction. Six workers brought the
mean to **8.69 ms** and the 95th percentile to 9.43 ms. At 600 ragdolls,
both worker counts stayed inside the 16.67 ms budget for every measured
tick. At 800, six workers missed the deadline on 25.4% of ticks.

## Server results

The baseline is `c36691f`, which already includes the
[stall timer and worker changes](box3d-server-2026-12-19.md). The new
build uses the same four substeps, continuous collision detection and
sleep settings. Times are milliseconds. Box3D and replication are both
included in the whole tick. The last column gives late ticks over total
measured ticks.

| Awake | Build | Workers | Mean Box3D | Mean replication | Mean tick | Tick p95 | Tick max | Late at 60 Hz |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|
| 100 | Baseline | 4 | 1.36 | 2.08 | 4.39 | 5.50 | 6.04 | 0/240 |
| 100 | New | 4 | 1.19 | 1.31 | 3.13 | 3.37 | 3.68 | 0/240 |
| 400 | Baseline | 4 | 4.39 | 2.38 | 12.21 | 13.92 | 15.22 | 0/480 |
| 400 | Baseline | 6 | 3.31 | 2.40 | 11.15 | 12.67 | 13.83 | 0/480 |
| 400 | New | 4 | 4.23 | 1.62 | 9.59 | 10.22 | 13.48 | 0/480 |
| 400 | New | 6 | 3.21 | 1.69 | 8.69 | 9.43 | 10.55 | 0/480 |
| 600 | Baseline | 4 | 6.52 | 2.54 | 18.13 | 20.31 | 28.04 | 236/240 |
| 600 | New | 4 | 6.26 | 1.70 | 14.23 | 14.84 | 15.69 | 0/240 |
| 600 | New | 6 | 4.67 | 1.82 | 12.79 | 13.66 | 16.33 | 0/480 |
| 800 | Baseline | 4 | 8.50 | 2.60 | 23.78 | 25.30 | 26.99 | 240/240 |
| 800 | New | 4 | 8.24 | 1.76 | 18.28 | 18.83 | 19.48 | 240/240 |
| 800 | New | 6 | 6.16 | 1.80 | 16.38 | 17.47 | 20.46 | 122/480 |

On this six-core dedicated host, use `GD_PHYSICS_WORKERS=6` for more
headroom. The automatic setting still caps the total at four workers,
including the calling thread. These runs had no competing renderer.
Two additional checks of the rebuilt executable at 400 ragdolls confirmed
that the automatic setting picked four. It averaged 10.95 ms during a
concurrent build and 9.98 ms once the build finished. Both checks matched
the baseline poses throughout. They are separate from the table above.

## Where the time went

Separate instrumented runs measured the following mean milliseconds per
tick. The simulation thread was pinned to one logical CPU after worker
creation. Cycle counts were scaled to each tick's elapsed time. The
probes and packet checks add overhead, so use the table above for whole
tick comparisons.

| Work | 400, 4 workers, before → after | 800, 6 workers, before → after |
|:---|---:|---:|
| Gather body positions for support | 0.160 → 0.061 | 0.445 → 0.155 |
| Update interiors, including retention checks | 0.657 → 0.041 | 1.254 → 0.048 |
| Prepare ragdoll scene collisions | 0.328 → 0.350 | 0.702 → 0.741 |
| Check corpses before the physics step | 0.247 → 0.156 | 0.736 → 0.443 |
| Check corpses after the physics step | 2.030 → 1.663 | 4.878 → 3.701 |
| Synchronize ragdolls, including bones | 1.146 → 1.059 | 2.535 → 2.196 |
| Send poses, including selection and encoding | 1.897 → 1.168 | 1.912 → 1.202 |

- Support queries read body positions directly. Interiors look up supporting
  bodies only when a building is otherwise eligible for eviction. The
  benefit depends on observer movement and which interiors are resident.
- Corpse settling still tracks exact joint and contact identities every
  tick. It builds the support graph only when a body reaches the two-second
  quiet period. At 800, scanning connections and checking support still
  consumed 3.33 ms of the 3.70 ms after the step. This is the next area to
  profile for a reliable 800-ragdoll workload.
- Skinning reuses the output palette for intermediate transforms. At 400,
  the bone calculations within synchronization fell from 0.663 to 0.587 ms.
  Collision preparation showed no measured improvement.
- The server prepares each rig once and shares encoded bytes across peers
  requesting the same pose on the same tick. The benchmark averaged 100
  distinct poses for 133.3 deliveries per tick. Peers with less overlap will
  see less reuse. Each connection keeps its own send budget and receipts.

## Mesh preparation

The two windings of a collision mesh now share a source edge table. Each
side still computes its own edge flags. A separate comparison covered
39 pairs from the map, 3,703 source faces and 1,331 triangles per winding.
It restored initial flags before each timed pass and rotated the order
of three implementations over three passes. All edge flags and both
mesh hashes matched the original for every pair.

Mean adjacency work across all 39 pairs fell from 2.965 to 2.353 ms.
A shared hash table took 2.341 ms. The small difference favored keeping
the existing ordered lookup for simplicity. This saving applies when
building meshes during streaming. It cannot be counted on every tick.

## Box3D stage timers

[Detailed stage profiling](../../patches/README.md#optional-box3d-stage-profiling)
defaults to off. Total step timing and explicit stall diagnostics remain
available. With `-DGD_BOX3D_DETAILED_PROFILE=ON`, one 400-ragdoll run
with four workers averaged 9.86 ms per tick. The difference from 9.59 ms
also includes run-to-run variation.

This Linux host uses HPET. In a separate single-worker test with one
awake sphere and four substeps, the mean step took 0.058 ms with detailed
timers and 0.003 ms without them. Each mode ran three times for 3,000
steps after 90 warmup steps. A fast sphere against a mesh used 52 and
2 clock reads respectively. Enabling stall warnings added six reads and
produced the same three warnings and impact height in both modes. Hosts
with cheaper clock reads may see much smaller savings.

## Reproduction and checks

- Follow the [benchmark instructions](../BENCHMARKS.md#server-ticks-with-active-ragdolls)
  with each population and worker count above. The host was a Ryzen 5
  7535HS with 6 cores and 12 threads, GCC 14.2, Release `-O3`, no PGO
  or LTO. Each run skipped 120 warmup ticks and measured 240 ticks.
  Rows with 480 ticks pool two runs. Percentiles use nearest rank.
- Four stationary players near (−681, −357) on `output/godollo.glb`
  shared the scene with 1,000 parked cars. Staggered impulses every half
  second kept every ragdoll awake. Each rig has 11 bodies. Total awake
  bodies in the world ranged from 6,600 to 6,601 at 600 ragdolls and from
  8,800 to 8,801 at 800. The 20 Hz snapshot schedule sent to two, one and
  one peers on successive ticks, with 100 poses per peer per send.
- Timing includes input submission, `World::step`, snapshots, pose encoding
  and immediate receipts. It excludes loading, activation, fixture impulses,
  checksums, socket I/O, network delays, rendering and pacing. A production
  server needs additional headroom for traffic and other gameplay.
- At each population, all 360 ticks matched the baseline on transform and
  bone palette hashes, awake counts, peer and pose counts and total encoded
  bytes. Separate 400- and 800-ragdoll runs also matched the SHA-256 of
  the encoded pose packets in send order on every tick.
