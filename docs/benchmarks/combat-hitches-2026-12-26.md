# First use of combat effects on Radeon 660M

In four alternating pairs of fresh game launches, CPU frames over 50 ms
fell from **12 to zero** in the timed combat walk. The worst CPU frame
within 12 frames of any shot fell from 106.47 to 12.81 ms. The longest
GPU interval in those windows fell from 136.80 to 12.85 ms.

The tradeoff is startup time. Creating the first player target took
0.35 ms before and 244.39 ms after (240–253 ms across trials). Wall time
through submission of the first frame averaged 9.60 → 9.92 seconds.
The complete process including loading and teardown averaged 15.55 →
15.44 seconds. Existing driver and asset caches were left in place.

## Combat replay

Each entry averages the slowest frame in the 12-frame window starting
at the event, once per launch. Profile frame numbers start at one.
CPU time includes presentation. A GPU interval can span idle time while
the driver prepares a draw.

| First event | CPU before → after (ms) | GPU before → after (ms) |
| --- | ---: | ---: |
| Pistol flash, frame 157 | 5.55 → 5.69 | 3.99 → 5.63 |
| Stained actor, shot 3, frame 277 | 58.71 → 4.68 | 92.58 → 3.71 |
| Severed actor, shot 4, frame 307 | 88.79 → 4.77 | 51.50 → 5.95 |
| Stained baked pose, frame 496 | 32.51 → 9.02 | 17.80 → 5.87 |
| Open torso and contents, shot 11, frame 757 | 103.32 → 10.53 | 131.34 → 8.93 |

Frame 496 falls in the untimed lead-in to a block. All 12 shots fall
in timed blocks. Across the three problematic shot windows, CPU time
fell by 242 ms per launch. The complete timed walk averaged **5.210 →
4.671 ms per completed frame**, down 10.36%. The four paired changes
were −15.64%, −6.25%, −6.20% and −12.85%. Background frame costs also
varied. The 414 ms total difference over 768 frames includes that
variation. The event windows give a more direct estimate of the fix.

| Timed frames | Before | After |
| --- | ---: | ---: |
| CPU work excluding presentation, mean (ms) | 5.124 | 4.595 |
| CPU simulation / preparation / rendering, mean (ms) | 2.575 / 0.366 / 2.182 | 2.528 / 0.054 / 2.012 |
| Presentation, mean (ms) | 0.074 | 0.065 |
| CPU including presentation, p95 / p99 / max (ms) | 9.59 / 13.04 / 106.47 | 9.47 / 11.86 / 16.16 |
| GPU, mean / p95 / p99 (ms) | 4.40 / 7.93 / 14.83 | 3.88 / 7.57 / 10.71 |
| CPU frames over 16.67 ms | 13 / 3,072 | 0 / 3,072 |
| GPU intervals over 16.67 ms | 28 / 3,070 | 5 / 3,072 |

Two control GPU samples were unavailable. All 576 CPU and GPU samples
per build in the shot windows were present. The five long trial GPU
intervals were on frames 874 and 876, well after the last shot on 787.
The largest was 38.54 ms. The benchmark also performs synchronous
readbacks outside the timed blocks. Counting every frame after settling,
the worst trial CPU frame was 41.88 ms on a readback frame.
The [follow-up investigation](wind-debris-2026-12-27.md) traced the
recurring frame 874 stall to the first wind-blown debris draw.

## What stalled

The [first pistol flash](first-shot-2026-12-26.md) was already fixed.
The pauses that remained occurred when an impact first required a new
draw. The GPU could wait for submission on the firing frame and the CPU
could wait in preparation on the next frame. Those times overlap.

In a diagnostic build, draining the GL queue around individual draws
isolated 55 ms on the first stained actor using a mixed animation batch,
54 ms on the first severed mesh, and 44 ms on the first rigid wound
contents followed by 68 ms on the first open torso. A stained actor in
a baked-only batch also took 28 ms between shots. These are isolated
draw times from one launch. The game measurements use normal asynchronous
submission.

The driver appears to specialize shaders at draw time even after linking.
Submitting one triangle per program left the stalls in place. Submitting
the actual index count at a one-pixel viewport worked for actors. The
severed mesh needed its own animation format. Using the intact model
twice left a 56 ms frame on shot four.

Rigid wound contents use the general program that casts actor shadows.
Even with animation disabled, the last actor's animation layout affected
the first rigid draw. With only the loading draws, shot eleven still
cost 45 ms. Clearing the layout without preparing the rigid draw left
49 ms. The [wound renderer](../../src/zombie_wound_renderer.cpp) now
selects the same neutral layout for both draws.

The [first player render target](../../src/renderer.cpp) gives the
renderer a place to issue the draws before the first scene clear. It
uses the [same mesh bindings](../../src/zombie_renderer.cpp) as gameplay,
one instance per draw and a local blood mist burst. No actor, wound or
particle is added to the simulation. Later resizes skip preparation.
There are no new per-frame waits or driver overrides.

## Correctness checks

The four pairs matched on shot frames, ragdoll counts, block endpoints,
visibility, cache counts and travel (2.16 m per run). All 64 pre-HUD
color and depth samples matched. Separate untimed runs also matched at
14 additional frames including the first two frames, the opening shot,
the affected hits and the aftermath. Those extra captures used zero-based
frames 0, 1, 156, 276, 278, 306, 310, 426, 495, 756, 759, 775, 786 and
810. The end-of-run HUD screenshots varied by at most two 8-bit levels
in the compass and ammunition areas. Differences also occurred between
control launches.

The [startup regression](../../tests/test_zombie_renderer.cpp) counts
generated primitives during initial allocation and a later resize. It
checks the caller's GL state, actor counts and effects, then compares the
first camera image and first impact against a renderer that skipped the
loading draws. Hardware tests also exercised authored blood effects.

## Other workloads

The normal viewer ran the same fixed-step walks without firing. The
lighter street ran in both launch orders. The other routes each ran
once per build. Times below are means in milliseconds per frame.

| Route | Completed before → after | CPU work | GPU | Presentation |
| --- | ---: | ---: | ---: | ---: |
| Crowded street, 100 zombies and 8 dogs | 4.278 → 4.235 | 4.195 → 4.176 | 3.523 → 3.542 | 0.072 → 0.048 |
| Street, 8 zombies | 2.959 → 2.992 | 2.602 → 2.674 | 2.730 → 2.781 | 0.342 → 0.309 |
| Forest, 8 zombies | 3.442 → 3.344 | 3.370 → 3.226 | 3.200 → 3.043 | 0.062 → 0.108 |

Both lighter street pairs were slightly slower (0.014 and 0.051 ms).
Travel, visible actors and depth matched on all routes. The crowded
street and forest matched in color too. On the lighter street 31 of
32 color samples matched. The unchanged control itself produced both
color hashes on frame 843. Town draw counts varied by at most 0.032
per frame in a block.

One pair of 20 fixed map views averaged 2.773 → 2.775 ms per completed
frame across three rounds of 48 frames per camera. Daylight views averaged
2.760 → 2.752 ms and night views 2.793 → 2.809 ms. All images, camera
settings, geometry counts and depth hashes matched.

The [open-area stress test](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
ran twice per build in opposite orders, each with six 64-frame rounds.
All rounds submitted 100,000 actors in 10 draws with six million triangles.
The images and metadata matched. This benchmark uses a bare renderer and
skips the player warm-up. It exercises the shared mesh binding code.
Presentation time is zero in this offscreen case.

| Open area, ms/frame | Completed before → after | CPU work | GPU |
| --- | ---: | ---: | ---: |
| Idle | 5.864 → 5.727 | 5.520 → 5.380 | 3.928 → 3.853 |
| Moving | 22.618 → 22.787 | 22.351 → 22.530 | 8.355 → 8.638 |

Idle completed time rose 1.7% in one pair and fell 6.2% in the other.
Moving time rose 2.1% and fell 0.6%. Neither difference was consistent
across launch order. The moving GPU interval increased in both pairs.

## Reproduction

Compare `6d0fb674ffffd110218fd13918c61a05286876d6` and this revision
in separate Release builds. Follow the [build, walk, crowd, map and
seeded gunfire instructions](affine-transforms-2026-12-26.md#reproduction).
Use the crowded street at noon with 100 zombies, eight dogs, 12 pistol
shots, audio off and a 1280 × 720 hidden window. Keep
`--fixed-step --frames 1080` for the same 60 Hz simulation. Use normal
driver settings and fresh processes with the same prepared assets and
existing caches. Alternate which build runs first. One control stopped
during map loading and was restarted before collecting its samples.
These results cover the local viewer on this driver. The hidden runs
exclude display swap. Multiplayer, other drivers and nighttime combat
remain unmeasured.

The machine had a Ryzen 5 7535HS with integrated Radeon 660M graphics,
Mesa 24.2.8 radeonsi and GCC 14.2 (`-O3 -DNDEBUG`). The SHA-256 prefixes
for the map, trees and forests were `b84d6b2f5796`, `61ad0d611438`
and `142a91d52084`.

Sort the frame profile by its one-based frame number. Skip 120 settling
frames and the first 24 of every 120-frame block. Average the eight
96-frame `WALK_BLOCK` times for completed frame time. Use CPU work plus
presentation for CPU frame peaks and count GPU intervals separately.
Record wall time around the initial `renderer.resize` and from entry
to `run` through the first submitted frame for startup. Keep extra
readbacks and diagnostic queue drains out of these measurements.
