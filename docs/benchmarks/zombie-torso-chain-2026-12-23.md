# Five linked segments in a zombie torso

An opened torso contains six loose pieces and one folded rope. Protocol 119
uses the shared-point format tested below. Each rope update normally costs
36 bytes including its key, or 720 bytes/s per observer at 20 Hz. In the
prototype, 95% of reconstructed segment ends were within 0.86 mm of their
simulated positions.

## Physics

The prototype added a loose 45 cm chain to the six existing pieces.
Five 9 × 2 × 2 cm boxes folded back and forth 16 cm below the cavity centre.
Four Box3D spherical joints joined their ends. Adjacent segments ignored
each other. The chain used the existing contents' density, damping,
continuous collision and owner filter. It had no attachment to the zombie.

The table gives the extra time per 60 Hz tick in milliseconds, using
the median paired difference of five runs with and without the chain.

| Moving torsos | Lower hit at 1.15 m | Chest hit at 1.38 m |
| ---: | ---: | ---: |
| 1 | 0.035 | 0.036 |
| 10 | 0.164 | 0.200 |
| 20 | 0.286 | 0.420 |
| 40 | 0.549 | 0.814 |

The test ran a Linux Release build on a Ryzen 5 7535HS with four Box3D
workers and four substeps. Each case used the same prepared ZombieMale_A
idle animation and wound geometry, spacing actors 3 m apart over a flat
floor. Each run timed cavity movement and `PhysicsWorld::step` for 420 ticks,
discarded the first 60 and took the median of the remainder. Run order
alternated between trials. Animation sampling, spawning, streamed scenery,
rendering and networking were outside the timer.

With the idle animation running, all five segments per chain were awake at
the end. With the torso fixed, every chain slept by the end and the median
additional cost was under 0.001 ms per tick for the whole group. These
isolated timings do not predict a pile of moving ragdolls or the cost of
grabbing or carrying a chain.

## Snapshot cost and precision

The [snapshot encoder](../../multiplayer/protocol.cpp) previously wrote 64
bytes per loose piece at [20 Hz](../../multiplayer/server/snapshot_schedule.hpp).
It sent 384 bytes per torso on each snapshot, even after sleep. Appending
five more matrices would have added 320 bytes per chain per snapshot.

The [current codec](../../multiplayer/wound_codec.cpp) writes a 20-byte pose
for a torso piece or brain, including its stable key. The complete moving
torso with rope normally costs 156 bytes per snapshot, or 3.12 kB/s per
observer. A moving brain adds 400 bytes/s. The four-byte count header is
shared across all owners. The [server](../../multiplayer/server/wound_replication.cpp)
retries changed poses and removals until the receiving peer acknowledges a
snapshot that carried them. A confirmed unchanged pose costs zero bytes.
The [regression test](../../multiplayer/tests/test_wound_replication.cpp)
checks wire sizes, losses, late joins, independent movement and a full
second with no pose updates after a drop onto a flat floor.

For the alternatives below, the prototype encoded and decoded 5,600 chain
poses sampled at 20 Hz from the two moving 20-torso cases. Errors compare
all 56,000 reconstructed segment ends with their Box3D positions. Sizes
exclude the owner ID, list headers and transport overhead. The rates in
the last column include the 4-byte key per chain.

| Pose format | Bytes | 95th percentile error | Max error | 20 chains at 20 Hz per observer |
| --- | ---: | ---: | ---: | ---: |
| Five poses, 16-bit offsets | 56 | 0.077 mm | 0.102 mm | 24.0 kB/s |
| Five poses, 10-bit offsets | 48 | 0.696 mm | 0.911 mm | 20.8 kB/s |
| Six shared points, 16-bit offsets | 42 | 0.498 mm | 2.552 mm | 18.4 kB/s |
| Six shared points, 10-bit offsets | 32 | 0.856 mm | 2.733 mm | 14.4 kB/s |
| First centre and five rotations only | 32 | 1.213 mm | 12.060 mm | 14.4 kB/s |

Each pose starts with one world position as three 32-bit floats. All
remaining positions are relative to that point. The 10-bit version packs
three signed millimetre offsets into one 32-bit word. The 16-bit version
uses units of 1/65,536 m per component. Both cover the full 45 cm length.
If a stretched rope exceeds the 10-bit range, the encoder falls back to
six float positions (76 bytes including the key).

The five-pose versions send centres plus one 32-bit quaternion per segment.
Two bits select the largest component, made positive, and ten bits encode
each remaining component. The 95th percentile rotation error was 0.113°.
Reconstructing all centres from rotations alone accumulated joint errors.

The six-point versions send the two free ends and the midpoint of each
pair of adjacent anchors. A client draws one segment between each pair
of points. This closes small solver gaps already present in the input and
allows slight visual length changes. It omits roll. Neither approach
changes server physics.
