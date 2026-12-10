# Crowded street rendering trials, 2026-12-10

**The three new defaults cut GPU time by about 21–22% while walking and
turning** in the alternating comparison. The viewer and multiplayer client
now clip the center overlay, adapt the scenery refresh interval and draw
opaque zombies early. Cached terrain shading and HUD caching remain opt-in
viewer trials. The saved graphics profiles are unchanged.

## Combined gameplay defaults

The viewer replayed the same crowded street under each saved profile.
The control used `--street-trial control`. The combined runs launched with
no trial switch. Each profile ran in control, defaults, defaults, control
order. Each launch covered 3,000 fixed steps, giving 4,608 timed frames
per mode and profile. One interrupted control launch was repeated in full
and its partial data excluded.

| Saved profile | Control (ms) | All three (ms) | Frame time saved | Faster blocks | GPU mean (ms) | GPU p95 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Multiplayer, 250 m | 5.475 | 4.842 | 11.6% | 33/48 | 4.011 → 3.088 | 8.049 → 6.602 |
| Viewer, 500 m | 4.861 | 4.594 | 5.5% | 34/48 | 3.618 → 2.838 | 7.092 → 6.067 |

**The 250 m result varied considerably between launches.** The first
pair saved 25.3% and the second cost 4.7%. Mean simulation time also
fell from 3.267 to 2.969 ms across the two pairs. At 500 m the two
pairs saved 6.9% and 4.0%. The GPU improved in 42 of 48 matched blocks
at 250 m and all 48 at 500 m. Each profile dropped from 1,152 to
1,104 scenery refreshes over its timed frames.

Player positions, travel and visible zombie counts agreed in all 96
matched blocks. All 192 sampled depths matched. Pre-overlay color matched
in 34 of 96 samples at 250 m and all 96 at 500 m. The final full-resolution
images including the HUD differed by at most one channel level at 250 m
and two at 500 m on a 0–255 scale.

Two additional 250 m replays saved all 48 pre-overlay scene images per
mode and reproduced every original color and depth hash. The different
refresh schedules changed at most 72 of 518,400 pixels per sample.
The maximum channel difference across those samples was 10 out of 255.
The checks cover the sampled views only. Distant lighting and foliage can
still lag by up to 200 ms when holding the camera steady.

### Alternating the combined defaults within a launch

To check the effect of variation between launches, a temporary viewer
entry point switched between the same two modes at the start of each
120-frame block. One launch used control, defaults, defaults, control
in a repeating sequence. The second launch inverted it. Both used the
same Release libraries, two seconds of settling and 24 warmup frames per
block. That leaves 2,304 measured frames per mode and profile.

| Saved profile | Control (ms) | All three (ms) | Frame time saved | Faster blocks | GPU mean (ms) | GPU p95 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Multiplayer, 250 m | 4.674 | 4.286 | 8.3% | 17/24 | 3.461 → 2.745 | 6.950 → 5.687 |
| Viewer, 500 m | 4.771 | 4.167 | 12.7% | 23/24 | 3.612 → 2.803 | 6.824 → 5.192 |

GPU time fell in all 48 matched blocks. That is the most consistent
result across both methods. In the alternating runs the GPU saved
20.7% at 250 m and 22.4% at 500 m. The whole game also ran faster on
average, with smaller and more variable gains. Blocks in a launch
share the same system load and simulation history.

The multiplayer profile was timed in standalone gameplay. A separate
untimed client check entered a private local mission at the same street
location with 100 zombies, received 152 snapshots and saved a 1920×1200
capture with a 960×540 scene.

### Combined defaults with a steady view

The same alternating comparison also ran with a fixed heading of −90°,
pitch of −4° and no movement input. The world kept updating with 42.9
zombies visible on average. Two 2,040-frame launches per profile yielded
1,536 measured frames per mode. At both distances the cache refreshed
131 times with the three defaults and 384 times under control.

| Saved profile | Control (ms) | All three (ms) | Frame time saved | Faster blocks | GPU mean (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Multiplayer, 250 m | 3.636 | 2.857 | 21.4% | 16/16 | 3.045 → 1.898 |
| Viewer, 500 m | 3.751 | 3.112 | 17.0% | 14/16 | 3.060 → 2.018 |

All 64 paired depth samples matched on the first and fourth frames of
each block. The two differing color samples at 250 m had at most 15
changed pixels each and a maximum channel difference of 8 out of 255.

The rebuilt viewer and client passed the gameplay checks. Three focused
GPU tests passed, including a mixed opaque and fading crowd drawn over
both fresh and reused scenery. All six rounds of the 100,000-actor open
field retained 10 draws and six million triangles. The capture matched
the original build byte for byte.

## Individual trials while walking and turning

Each cell gives mean completed milliseconds per game frame and the percentage
of frame time saved against control. Wins count matching simulation blocks
that finished faster. Each comparison enables exactly one trial.

| Trial | 250 m | Wins | 500 m | Wins |
| --- | ---: | ---: | ---: | ---: |
| Control | 4.584 | | 4.575 | |
| Clip center overlay | 4.429 (+3.4%) | 17/24 | 4.321 (+5.5%) | 15/24 |
| Adaptive scenery refresh | 4.392 (+4.2%) | 16/24 | 4.522 (+1.1%) | 13/24 |
| Opaque crowd first | 4.516 (+1.5%) | 17/24 | 4.469 (+2.3%) | 13/24 |
| Cached terrain shader | 4.701 (−2.5%) | 10/24 | 4.568 (+0.1%) | 11/24 |
| HUD caching | 4.511 (+1.6%) | 16/24 | 4.448 (+2.8%) | 13/24 |

The six-launch comparison found a smaller overall gain for clipping than
the initial short overlay test. At 500 m, adaptive refresh, early crowd and
HUD caching each won just over half their comparisons. The cached terrain
shader had no convincing benefit. Treat small differences as tentative.

### GPU and CPU rendering

These are asynchronous GPU elapsed times and inclusive CPU render times
in milliseconds. The columns overlap. The GPU p95 describes the slow end
of GPU samples, while the table above covers the whole game loop.

| Trial | 250 m GPU mean / p95 | 500 m GPU mean / p95 | CPU render mean, 250 / 500 m |
| --- | ---: | ---: | ---: |
| Control | 3.447 / 7.128 | 3.412 / 7.116 | 1.678 / 1.687 |
| Clip center overlay | 2.953 / 6.373 | 2.869 / 6.231 | 1.645 / 1.593 |
| Adaptive scenery refresh | 3.308 / 6.890 | 3.365 / 6.915 | 1.598 / 1.665 |
| Opaque crowd first | 3.198 / 6.612 | 3.205 / 6.592 | 1.620 / 1.616 |
| Cached terrain shader | 3.470 / 7.244 | 3.377 / 6.898 | 1.752 / 1.700 |
| HUD caching | 3.343 / 6.899 | 3.343 / 6.880 | 1.573 / 1.566 |

The clipped overlay reduced mean GPU time in 47 of 48 paired blocks.
Drawing nearby opaque zombies first won 38 of 48 GPU comparisons. It
allows the foreground depth test to reject scenery behind actors while
retaining the original fade and wound paths. The HUD trial saved about
0.1 ms of CPU rendering at both distances. Simulation alone averaged
2.8 ms in the control. CPU work and GPU timings can move together on
[this integrated GPU](../BENCHMARKS.md#interpreting-gpu-time-under-cpu-load).

## Adaptive scenery as an individual trial

The baseline redraws distant scenery at 15 Hz. The adaptive trial projects
the four corners of the last captured rectangle into the current viewport.
At the usual refresh deadline it can reuse an image with at most 14 pixels
of corner motion. More than 64 pixels forces an early refresh. The image
expires after 200 ms even if the player stands still. Lighting and distant
foliage can lag for that long. The thresholds are experimental.

The turning walk reduced refreshes from 576 to 553 per profile (4.0%).
The difference in completed time between the two profiles is larger than
that small reduction alone would predict.

### Holding the view steady

With the same 100 zombies and a steady view, adaptive refresh reduced
completed frame time by about 13% at both distances. This is the strongest
case for testing the policy further. It saved 252 of 384 captures at
each distance.

| Profile | Control (ms) | Adaptive (ms) | Saved | Wins | Mean GPU time (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 250 m | 3.582 | 3.118 | 12.9% | 12/16 | 3.014 → 2.605 |
| 500 m | 3.612 | 3.127 | 13.4% | 15/16 | 3.015 → 2.595 |

A temporary copy of the viewer entry point kept yaw at −90° and pitch at
−4° with no movement input. The world and nearby actors kept updating.
The same libraries and graphics preferences were used. Each of two
launches per profile ran 2,040 frames, with 120 settling frames and
16 blocks using the same warmup and timing boundaries as the walk.
Blocks alternated in control/adaptive/adaptive/control order, inverted
in the second launch. The player traveled zero metres with 42.9 actors
visible on average.

All 64 paired depth samples matched on the first and twelfth frames
of each block. Color matched in 62 pairs. The two differences were
at 250 m on frames 131 and 251, counting from zero. Replaying those frames
and reading the full scene reproduced all four color hashes. The images
differed at 11 and 36 of 518,400 pixels respectively. The largest channel
differences were 4 and 6 out of 255.

## Individual trial image and workload checks

All 480 paired pre-overlay samples on the turning walk matched the control
in color and depth.
These checks sampled the first and fourth frames of each block, so they
cannot establish identical imagery throughout adaptive reuse. All 240
matched block pairs agreed on final position, distance traveled and average
visible zombie count.

Final 1920×1200 captures differed from control by at most two channel
levels out of 255 outside the minimap. Only HUD caching changed the map
appreciably. Its padded 375 m road image follows the player's 300 m view
with linear filtering. Road edges looked softer, with 3,877 pixels
differing by more than two levels at each distance. The satellite image
and markers still update from the current position.

Eight focused GPU tests passed, including checks of the clip rectangle,
mixed opaque and fading actors, cached terrain, refresh timing, HUD road
alignment, presentation, HUD backdrops and zombie rendering. The
[open-field control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
retained 100,000 actors, 10 draws and six million triangles in every
round. The original and rebuilt executables produced byte-identical
captures and averaged 13.721 and 12.365 ms over six rounds respectively.
This is a regression check. The open field has no HUD or distant town,
and the two separate launches do not isolate the effect of any trial.

## Method

The [reproduction commands](../BENCHMARKS.md#crowded-street-rendering-trials)
use the Release viewer on the published Gödöllő map. The Radeon 660M ran
Mesa 24.2.8. Both saved profiles used a 960×540 scene, 1920×1200 GUI,
no shadow casters, the highest detail level skipped and ambient occlusion
off. The multiplayer settings specified 250 m and the standalone viewer's
legacy graphics file specified 500 m. Each executable used isolated copies.

The 12 individual-trial walk launches used 3,000 fixed 1/60 s steps each. Orders ran in sequence
0, 3, 1, 4, 2, 5, with 250 m then 500 m per order. After 120 settling
frames each launch ran 24 blocks of 24 warmup and 96 measured frames.
Each trial and control therefore had 2,304 measured frames per profile.
The benchmark waited for GPU completion at both timing boundaries.

The normal first-person controller, collision, physics, AI, streaming,
1,000 parked cars, 1,152 birds, overlays and HUD ran at fixed noon.
The crowd of 100 zombies within 150 m limited movement to 7.28 m across
the measured intervals. An average of 35.6 zombies were visible. The final
view showed the player surrounded at zero health. These results describe
a congested street with frequent camera turns. They exclude audio, window
swap, network traffic and server processing.
