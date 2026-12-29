# Why the late client missed the zombie loopback threshold

The [loopback test](../../multiplayer/tests/zombie_loopback.py) requires 20
complete snapshots in three seconds. The server targets **20 per second**.
In one reproduction it generated 60 updates for the late client, handed 19
complete updates to the transport and replaced 39 waiting ones. At shutdown
one was in progress and one was waiting. The client accepted all 19.

With [protocol 134](#protocol-134-results), the late client received 399
updates in 20 seconds in each of three trials. The 10 ms queue window,
20 Hz target and test threshold are unchanged.

The [snapshot schedule](../../multiplayer/server/snapshot_schedule.hpp) kept
up. The [outgoing queue](../../multiplayer/outgoing_snapshots.cpp) finishes
the current update and keeps only the newest waiting update. A larger
backlog would deliver increasingly old poses.
The same failure occurred before knockdowns. The fixture disables perception
and neither client attacks. Its [ordinary zombie records](../../multiplayer/protocol.cpp)
still cost 19 bytes each. Only a living physical reaction carries the new
fall phase.

## What fits in 50 ms

The test sets 30 ms delay and 5% loss **on client sends only**. That affects
connection setup, commands and acknowledgements. The server sends its
snapshot fragments without simulated loss. The [pinned GameNetworkingSockets
build](../../multiplayer/CMakeLists.txt) initializes pacing from the handshake
round trip. In `steamnetworkingsockets_snp.cpp`, `SNP_InitializeConnection`
uses 4,380 bytes divided by the round trip in this case. `SNP_ClampSendRate`
applies the configured limits. The reported rate stayed at **146,000 B/s**
for a 30 ms handshake, even on local UDP. This is a software pacing rate.
In one control run, removing loss alone gave 19 updates. In another,
removing delay alone raised the rate to 1,048,576 B/s and gave 60 updates.

At 20 Hz the entire connection gets **7,300 bytes per interval** before
framing, character appearances and reliable zombie setup. The two-player
snapshot already used **8,298 bytes** after the initial vehicle update.
Re-encoding copies with one group removed at a time gave the following costs.

| Data sent to one client | Bytes per update |
|---|---:|
| Observer's full inventory, including placements | 3,090 |
| Separate placement lists for both players | 3,048 |
| Stack IDs and quantities for both players | 670 |
| Remaining player state | 640 |
| Ground items | 674 |
| Other fields and list counts | 176 |

[World::snapshot](../../multiplayer/server/world.cpp) sends the separate
lists for every player. The [client](../../multiplayer/client/session.cpp)
applies the full inventory for its own player and uses its stack counts while
edits are pending. The [full inventory](../../multiplayer/inventory_state.cpp)
already includes each item's placement.

In the 60-update reproduction the server generated 876,006 bytes of snapshots
for one client, averaging **14,600 bytes per update**. It also submitted
141,624 bytes of reliable zombie setup. The [transport](../../multiplayer/network.cpp)
allows about 10 ms of queued essential traffic, or 1,460 bytes at this rate.
A full [fragment](../../multiplayer/protocol.hpp) uses 900 payload bytes plus
27 bytes of framing. The queue usually fits one full fragment at a time.
All these messages were well below the 256 KiB message limit.

## Controlled prototype trials

Each row shows the range across three launches with 100,000 idle zombies.
The counts come from the late client's final summary. Size is the mean
payload over **all generated** snapshots per launch, before fragmentation.
Faster delivery also lets more reliable setups complete, increasing the
number of eligible motion records. All changes below were isolated experiments.

| Experiment | Updates in 3 s | Tracked zombies at exit | Mean bytes per update |
|---|---:|---:|---:|
| Protocol 133 baseline | 18–19 | 916–921 | 14,322–14,600 |
| Send placements and stack lists only to their owner | 22–23 | 1,081–1,155 | 12,691–12,784 |
| Also omit the duplicate owner placement list | 25–26 | 946–1,091 | 11,198–11,423 |
| Increase essential queue window to 40 ms | 26–27 | 576–656 | 12,846–12,958 |
| Raise server send minimum to 512 KiB/s per peer | 55–58 | 3,136–3,328 | 17,279–17,510 |
| Compress each snapshot independently | 47–48 | 1,358–1,452 | 5,377–5,434 |
| Compress using the latest acknowledged snapshot | 58–59 | 2,560–2,624 | 2,339–2,406 |
| Prefer an acknowledged snapshot with the same scheduled groups | 58–59 | 2,880–2,944 | 1,733–1,811 |

Increasing the window passed the assertion while the client tracked fewer
zombies. Raising the minimum assumes the link can carry more traffic.
Sending only the owner's lists saves 1,859 bytes for each other player
with this loadout, but leaves little margin here.

## Reusing acknowledged state

The [server](../../multiplayer/server/replication.cpp) staggers motion by
rank over 3, 12 and 60 simulation ticks. On a stationary view, the snapshot
from 60 ticks ago often contains the same IDs in the same order. The probe
kept the last 64 encoded snapshots per connection. It used only ticks
explicitly acknowledged through [Commands](../../multiplayer/protocol.hpp).
It preferred the newest matching tick modulo 60, then modulo 12, then the
latest acknowledgement. It could also send an independent frame.

The probe compressed the encoded bytes with Zstandard 1.5.6 level 1,
using the chosen snapshot as a dictionary. It included the reference tick
and kept the original bytes when compression would increase size. It checked
each dictionary round trip byte for byte before sending. The receiving client
decompressed before the normal protocol decoder. The server retained the
existing interest limits, simulation, setup delivery and motion schedule.

### Sustained delivery

Extending the first client to 23 seconds and the late client to 20 exposed
the cost of adding more zombies as setup progressed. Across three runs per
variant, the late client accepted **91 updates every time on the baseline**
and **399 every time with the matching dictionary**. The server reported
146,000 B/s in both cases.

| Late client over 20 s | Baseline | Matching dictionary |
|---|---:|---:|
| Generated updates | 400–402 | 399–400 |
| Replaced waiting updates | 307–308 | 0 |
| Accepted updates per second | 4.55 | 19.95 |
| Tracked zombies at exit | 6,166–7,483 | 10,000 |
| Mean payload per generated update | 20,728–20,804 B | 1,271–1,275 B |
| p95 interval between decoded updates | 273.5–283.5 ms | 57.1–57.4 ms |

Each p95 uses the nearest rank within one run. Compression took 62–64 µs
at p95 per generated snapshot, excluding the diagnostic round-trip check.
In single 20-second trials, independent compression delivered 221 updates,
the latest acknowledged dictionary delivered 361, and the higher send
minimum delivered 373.

Additional three-second checks used one run per case. With 50 and 1,000
zombies the baseline delivered 42 and 21 updates respectively. Matching the
scheduled groups delivered 59 in both cases. With both players walking
through the 100,000-zombie fixture, the counts were 20 and 59. With delay
and loss applied to **both** endpoints instead, the counts were 9 and 53.
The raised send minimum delivered 28 in that last case. Losing one server
fragment can now cost a complete snapshot.

## Protocol 134 results

The [implementation](../../multiplayer/snapshot_compression.cpp) uses the
matching dictionary policy with a frame checksum and a 17-byte envelope.
The [transport](../../multiplayer/network.cpp) handles missing references
separately for each peer. The normal size limit applies before compression.
Both peers need protocol 134. See [snapshot delivery](../../multiplayer/README.md#snapshot-delivery)
for the history limits and fallback behavior.

These are separate paired runs of the Release applications without probes.
We saved the protocol 133 executables before rebuilding and ran three pairs
per scenario, reversing order for the middle pair. Each entry counts updates
accepted by the late client with 100,000 idle zombies on the server.

| Simulated 30 ms delay and 5% loss | Duration | Protocol 133 | Protocol 134 |
|---|---:|---:|---:|
| Client sends, unchanged fixture | 3 s | 18, 19, 17 | 59, 59, 39 |
| Both directions | 3 s | 6, 5, 9 | 51, 55, 52 |
| Client sends, extended fixture | 20 s | 92, 92, 91 | 399, 399, 399 |

The short runs include connection setup. All six short runs with compression
passed the original threshold. The long runs delivered **19.95 Hz**, up from
**4.55–4.60 Hz**. The late client tracked 10,000 zombies at the end of each
compressed long run, up from 6,756–7,522. The fixture has little movement.
Combat, rapidly changing views, moving hordes, eight peers and real uplinks
remain unmeasured.

### Recovery from a missing reference

Ordinary losses cannot make an unacknowledged frame a dictionary. To force a
missing reference, the [UDP test](../../multiplayer/tests/test_snapshot_recovery.cpp)
receives an initial update into a temporary decoder, acknowledges it and
discards the decoder. It verifies a reliable request, sends a delayed receipt
for the discarded tick, drops the first independent replacement and checks
the next update byte for byte. It then verifies dictionary reuse. This
sequence passed ten consecutive runs with 10 ms simulated delay each way.

A separate timing probe used 100 new local UDP connections with **30 ms
delay and 5% random loss each way**. It repeated the forced history loss
with the [1,024-record test crowd](../../multiplayer/tests/test_snapshot_compression.cpp).
An independent update was 4,806 bytes before fragmentation. After confirming
the initial receipt, the server sent a new tick every 50 ms. The timer ran
from the first dependent send to the first correctly decoded replacement.
Both endpoints polled approximately every millisecond. Random loss applied
throughout, with no additional forced replacement loss in this measurement.

All 100 recovered within the five-second observation period. The median
was **163 ms**, p95 **312 ms**, p99 **414 ms** and maximum **513 ms**.
These are gaps in fresh world state after a forced failure. The probe did
not measure input latency, the frequency of reference loss during play or
the probability of recovery on a real link. A long outage can still trigger
the [client timeout and reconnect path](../../multiplayer/client/session.cpp).

## Reproducing the failure

The initial baseline used revision `bdd625c3`, Linux, GCC 14.2 Release
(`-O3 -DNDEBUG`) and a Ryzen 5 7535HS. The protocol 134 changes were tested
on top of `17bf85d1`. With multiplayer and tests enabled, run the following
from the repository root for each version.

```sh
cmake --build build -j4 --target godollo_server godollo_client
ctest --test-dir build -R '^multiplayer_zombie_loopback$' --output-on-failure -V
```

The fixture uses two headless clients on generated flat ground, a 1,000 m
population radius, fixed view and a half-second join delay after the first
connection. Joining counts toward the clients' five and three seconds. The
server can keep sending during the client's departure handshake.
For the extended trial, set the two durations to 23 and 20 seconds and
raise the process wait cap from 15 to 30 seconds in a scratch copy of the
fixture. For bidirectional loss, add `--lag-ms 30 --loss-percent 5` to the
server at the original durations.

For the prototype trials, separate Release binaries logged the connection rate and
encoded sizes at enqueue, replacements and final fragment submissions per
connection, and the decoded ticks on each client. Match counts against the
client summary before shutdown. The production binaries contain no probes.
