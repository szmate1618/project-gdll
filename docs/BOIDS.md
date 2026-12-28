# Fixed-point bird simulation

Only boid movement uses fixed-point arithmetic. Player movement, physics,
zombies, scene loading, geometry queries and rendering keep their existing
numeric representations. No global compiler floating-point settings change.

## Modules and ownership

- `src/boid/fixed.hpp`: integer units, checked narrowing, division, square root,
  vector scaling and integration remainders.
- `src/boid/simulation.hpp/.cpp`: pure deterministic movement and state. No
  clock, scene queries, floating-point arithmetic or client-local AI decisions.
- `src/boid/flock_neighbors.hpp/.cpp`: bounded spatial sampling for local
  separation and alignment, rebuilt from each flock's pre-tick positions.
- `src/boid/dive.hpp/.cpp` selects divers and advances the integer flight arcs.
- `src/boid/dive_feedback.hpp/.cpp` derives local HUD bearings and sound cues.
- `src/boid/bird_flock.hpp/.cpp`: authority decisions, bounded scene queries,
  player perception and swept damage. The standalone viewer also uses this.
- `src/boid/bird_flight_space.hpp/.cpp`: the existing float collision/canopy
  query boundary. Only the authority validates routes and selects targets.
- `src/boid/presentation.hpp`, `bird_renderer.hpp/.cpp`: float conversion and
  instanced animated pigeon rendering. Wing animation never feeds movement.
- `src/boid/bird_assets.hpp/.cpp`: validated baked meshes, animation bounds and
  projected-size LoD selection. `assets/pigeon/flock.json` contains the shared
  flight samples, three detail levels and the approved 16px palette atlas.
- `src/boid/replica.hpp/.cpp`: checkpoint restore, ordered command replay and
  presentation interpolation.
- `multiplayer/server/birds.hpp/.cpp`: command history and per-publication hash
  caching. `World` applies authoritative bird damage to existing player vitals.

## Numerical contract

Positions use signed 32-bit millimetres, velocity uses mm/s, and acceleration
uses mm/s². Coordinates are limited to +/-100 km on each axis. Queries outside
the supported frame fail explicitly. Products and flock sums use wider integer
intermediates. Signed division truncates toward zero, integer square root rounds
down, and checked narrowing rejects overflow instead of relying on signed wrap.

Every movement tick is exactly 1/60 second. Signed per-axis velocity and position
remainders preserve fractions between ticks, so slow movement is not discarded.
Movement rules and neighbor sampling are part of simulation version 4. Cruising
birds have no assigned formation slots. They align with nearby birds within 1.5 m,
separate within 1 m, and receive cohesion only outside a loose 3 m radius
(1.2 m during gathering and the dive). Smooth individual acceleration changes every two
seconds, allowing birds to exchange positions while following a shared route.

A per-flock spatial hash examines at most eight cells and eight bucket entries
per cell, including hash collisions. Crowded-cell samples rotate by integer
tick, rather than permanently choosing the same birds. All steering reads the
same pre-tick positions and velocities before integration. Storage is reserved
at restore and reused; neighbor work stays bounded per bird. Spawn offsets,
steering variation and render phases derive from stable unsigned integer hashes.
Checkpoints include all inputs needed to rebuild this scratch index and resume
the exact motion. Server and clients reject earlier movement versions.

The standalone `update(dt, player)` adapter accumulates presentation-frame time
into those fixed steps. Network replicas never use frame deltas for movement:
they advance to server tick watermarks. Authority-only float queries quantize
their resulting targets once; clients receive those integers verbatim.

## Committed dives

The authority reserves a stable player ID for one flock through the attack
and its 1,200–1,800 tick recovery. Other flocks skip that player. The flock
seed, first bird index and pass number select a rotating group of four to six
birds, bounded by the actual flock size. The flock steers in a circle using the
remaining birds' center and velocity.

During the 90-tick warning the group flies toward a launch point. The authority
rechecks the target and flight corridor once at commitment. If the player has
reached shelter or left, the birds recover. Otherwise the route stays fixed.
Cubic Hermite segments connect the launch, level crossing and exit. Each tick
uses the current position, velocity, endpoint, tangent and remaining time, so
a checkpoint partway through the dive needs no extra initial poses.

The first crossing is 90 ticks after commitment. Lanes alternate height and
lateral offset, with six ticks between arrivals. Each bird travels at 18 m/s
through a level section within nine ticks of its crossing. The authority tests
only those sweeps against the target's current capsule or oriented prone box.
A potential hit triggers a cover check. A per-flock bit mask prevents repeat
hits, and checks stop after five contacts. The first contact locates the
abrasion. Later contacts extend it without losing healing or pain relief.

## Multiplayer timing

Multiplayer birds are opt-in with `--birds` on the server or hosted/local game.
There are six flocks of 192 birds by default. Existing standalone count controls
remain available; multiplayer checkpoint decoding is bounded to 4,096 birds.

The server simulates birds at 60 Hz and publishes a reliable ordered bird frame
at the existing 20 Hz send cadence. A frame contains a completed-through tick,
state checksum and all flock commands after that peer's previous accepted send.
Each command identifies its effective tick and flock. Its integer fields give
the destination, attack aim, exit, direction, mode, remaining ticks, pass
number and target player ID. A command cannot alter an already completed tick.

A client at tick 100 receiving a frame completed through 103 applies each
command at its original tick while advancing 101, 102 and 103. It never predicts
beyond the completed watermark, so late delivery does not require rollback or
historical simulation snapshots. Other game systems continue independently.
Presentation interpolates recent float poses against the existing delayed
remote-render clock; severe delivery delays freeze bird playback until data
arrives. Reliable bird updates share the regular reliable lane; a large join
checkpoint can temporarily increase that lane's backlog.

The authority picks at most one bird for perception per tick and rotates
candidate players. Only it queries geometry and applies swept-contact damage.
Health and injury data use the existing player snapshot. The warning and audio
cues use the latest completed simulation tick, independent of the delayed poses.
At 250 ms delivery latency a player still has about 1.25 seconds before the
first crossing, including the 0.75 seconds needed to go fully prone and any
return latency. There is no client-side hit decision or rewind.

## Checkpoints, recovery and memory

A checkpoint records the **replica movement state** at one tick. It includes
the schema version, seed, integer bird positions, velocities, integration
remainders, flock ranges, means, controls and four horizontal flight limits in
millimetres. The authority fits the flight area inside the terrain and leaves
one bird radius at each edge. Even during a dive, each bird stops at the limit
on the affected axis. Replicas use the same integer limits in movement and
checksums. Route selection, contact tracking and world geometry stay on the
authority.

The server sends a current checkpoint on join, explicit checksum recovery, or
when a peer exceeds the ten-second retained-command window or the 1,024-command
batch budget. There is no periodic full-state timer. A healthy client may only
receive its initial checkpoint. Each checksum is computed once per published
server tick and reused for all peers. Checksums cover canonical integer fields,
never struct padding or floating-point render data.

Server history holds only commands for the last 600 ticks. The client's current
integer simulation is the base state for replay; historical rollback states are
not stored. At the default population, one live checkpoint has 55,872 bytes of
bird and flock arrays and encodes into a 55,924-byte protocol message. Authority working
data, neighbor-index/acceleration scratch, vector/deque bookkeeping and float
presentation caches are extra.
Each retained command is 80 bytes in the measured Linux build. Six flocks can
produce at most 3,600 commands in 600 ticks, or 288,000 bytes of payload
before container overhead.

Client visual history is separate: at most 40 published poses, about 1.29 MB of
payload for 1,152 birds, plus the displayed pose and current simulation. It
retains two seconds at 20 Hz; normal sampling discards older poses earlier.

## Verification and costs

Pigeon rendering uses 710/240/62 triangles per bird. The full mesh is selected
at an enclosing diameter of at least 48 pixels, the middle mesh at 16–48 pixels,
and the lowest below 16 pixels. Projection scale and render-target height make
the policy respond to zoom and scene resolution. All levels share the same
12-frame Flapping clip with interpolated GPU playback and stable per-bird phase.
Full animated bounds enclose culling through the complete cycle. The 65cm
wingspan is in runtime meters; the source glTF's +Z faces the flight direction.
The main pass uses up to three instanced draws and one atlas. NPC sun shadows
add one instanced draw of just the visible diving group using the middle mesh
and the same animated poses.
There is no per-bird CPU skinning, GPU readback or movement-state change.

The self-contained descriptor is tracked so clean checkouts and client packages
need no model download or Blender installation. Rebuild it offline with
`prepare_pigeon_flock` as described in [the asset guide](../assets/pigeon/README.md).
Multiplayer includes its raw bytes in the content fingerprint when birds are
enabled, and `.gitattributes` keeps it in LF form across platforms.

```bash
cmake --build build --target test_boid_simulation test_bird_flock \
  test_multiplayer_birds test_multiplayer_transport benchmark_bird_flock \
  benchmark_bird_network test_bird_renderer -j4
ctest --test-dir build -R '^(viewer_boid_simulation|viewer_bird_flock|multiplayer_birds|multiplayer_transport)$' --output-on-failure
./build/benchmark_bird_flock
./build/multiplayer/benchmark_bird_network
```

The integer regression includes a fixed golden checksum after 3,720 ticks and
checkpoint continuation. It also varies the CPU floating-point rounding mode,
checks arithmetic boundaries and integration remainders, and tests duplicate
frames, delayed commands, mismatch detection and late-join restore. Windows CI
builds and runs this same golden-state check and the multiplayer bird suite.
Running it on Linux alone does not constitute Windows runtime validation.
Behavior regressions also check local separation across negative grid
boundaries, alignment, coincident-bird escape, isolation between flocks, and
continued internal movement and reordering after twenty seconds of travel.

Multiplayer tests round-trip signed protocol fields, reject malformed states,
compare clients with different delivery schedules and exercise a delayed
prone command beside a standing target. The tests also cover bounded history
and reliable delivery under packet loss alongside snapshots and corpse
poses. Run `./build/test_bird_renderer build/bird-dive-check` on a GPU to
capture the silhouettes, shadow depth and lit ground during the crossing.

### Release benchmark, 2026-12-14

The Ryzen 5 7535HS ran 120 warmup ticks followed by 3,600 fixed 60 Hz
ticks per case in a synthetic open world. Times are mean milliseconds per
tick. Construction and rendering are excluded. Values come from individual
runs, so small differences include CPU timing variability.

| Birds | Player | Version 2 | Version 3 | Version 3 contact checks per minute |
| ---: | --- | ---: | ---: | ---: |
| 1,152 | Spectator | 0.412 | 0.432 | 0 |
| 1,152 | Exposed | 0.416 | 0.424 | 92 |
| 12,288 | Spectator | 5.154 | 5.271 | 0 |
| 12,288 | Exposed | 5.092 | 5.343 | 83 |

The contact count measures candidate sweeps and excludes the refinement
steps used to locate confirmed impacts. The two exposed cases produced 10
and 9 hits respectively. The full flock still runs neighbor steering and
movement. These results show no overall CPU speedup.

At the default population, copying the checkpoint took about 0.001 ms,
hashing 0.054 ms, encoding 0.103 ms, decoding 0.042 ms and restoring the
integer simulation 0.004 ms. Replica join handling, including the checksum
and presentation, took 0.059 ms. Hashing at 20 Hz used about 1.1 ms of CPU
time per second.

The one-minute authority test emitted 65 commands and retained a peak of
15 commands (1,200 bytes). The two-player test with one delayed dodge sent
200 frames and 13 commands in ten simulated seconds. This used 6,949 bytes
per client, excluding the initial 55,908-byte checkpoint and transport
overhead. The previous checkpoint was 57,036 bytes. The target ID adds four
bytes per command and per checkpoint flock. Removing the old per-bird pass
flag saves one byte per checkpoint bird.
