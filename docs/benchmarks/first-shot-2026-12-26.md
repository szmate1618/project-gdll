# First pistol shot in a crowded street

On the Radeon 660M, the first shot used to stall the game for about
0.61 seconds. In four paired launches, the highest CPU time including
presentation in the 12 frames starting with that shot fell from 624.0 to
6.5 ms. The longest GPU interval there fell from 650.5 to 7.5 ms. No
sample in that window exceeded a 60 Hz frame budget after the change.

## Game measurements

Each pair replayed the same 12 pistol shots. Times in this table are
means in milliseconds. Ranges give the minimum and maximum launch means.

| Metric | Before | After |
| --- | ---: | ---: |
| GPU on first shot, frame 157 | 642.34 (626.68–650.52) | 3.44 (2.83–3.75) |
| CPU preparation on frame 158 | 611.82 (606.81–616.18) | 0.042 (0.034–0.049) |
| Whole CPU frame 158 including presentation | 620.25 | 3.49 |
| Completed ms/frame, first 96-frame block | 12.210 | 3.338 |
| Completed ms/frame, remaining seven blocks | 5.726 | 5.651 |
| Completed ms/frame, whole timed walk | 6.536 | 5.362 |
| First 120 frames, total CPU plus presentation | 2,224 | 1,828 |

The full walk improved **17.96%** on average. Launch pairs improved
19.09%, 17.22%, 16.42% and 19.11%. The benefit came mainly from removing
the first pause. The complete process, including loading, settling and
teardown, averaged 17.20 s before and 15.80 s after.

Across 3,072 timed frames per build, mean CPU simulation, preparation and
rendering changed from 2.75, 1.46 and 2.21 ms to 2.70, 0.38 and 2.22 ms.
Mean presentation fell from 0.093 to 0.060 ms. CPU work excluding
presentation changed from 6.43 to 5.29 ms, with p95/p99 falling from
9.72/23.79 to 9.69/12.63 ms. GPU time averaged 5.59 then 4.52 ms, with
p95/p99 of 8.33/25.45 then 8.06/12.81 ms. One control and two trial GPU
samples were unavailable. All CPU samples were present.

## Later impacts

The [follow-up measurements](combat-hitches-2026-12-26.md) cover the
subsequent fix for these pauses.

The first two shots did not need the stained actor shader. Its first use
on shot three now costs time that the control paid during the first flash.
CPU work on frame 277 rose from 9.5 to 61.9 ms. Across trigger frames
alone, CPU work averaged 8.50 then 12.13 ms. Counting only those frames
misses the wait on the frame after firing.

The first wounded actor and later wound contents also caused pauses.
CPU preparation after shots four and eleven fell from 105 to 85 ms and
161 to 98 ms respectively. Over the whole walk, CPU frames including
presentation above 16.67 ms fell from 35 to 13. The worst remaining frame
took 111.6 ms on the CPU and the longest GPU interval was 135.7 ms.
An opening shot that immediately needs a new hit effect may still hitch.

## Where the wait came from

[The original profile](affine-transforms-2026-12-26.md#pistol-shots-in-the-crowded-street)
put a roughly 610 ms wait in CPU preparation immediately **after** the shot.
The GPU timestamps put a similarly long interval on the **firing** frame.
The intervals overlap. Adding them would count the same delay twice.

Separate diagnostic builds drained the GL queue between passes and then
between actor draws. A muzzle pulse without weapon simulation took
545 ms in the early crowd pass alone. Firing with the scene flash suppressed
reduced that pass to 54 ms. Several meshes using the same linked program
each stalled on their first draw. In a separate control launch, disabling
driver shader variants with `AMD_DEBUG=nooptvariant` reduced preparation to
40 ms. That points to driver specialization during draws. GPU timestamps
include any time the GPU waited for the driver to submit work.

* A local muzzle pulse used to switch the entire daylight scene to general
  lighting, including every opaque zombie. The [daylight path](../../src/renderer.cpp)
  now evaluates the same [point light](../../shaders/basic.frag) inside the
  existing light-distance check. The CPU bounds its reach by the distance
  from eye to muzzle plus the flash radius. Additional lights retain the
  general path. The vegetation cache cannot retain a flash.
* The [actor vertex shader](../../shaders/basic.vert) chose an animation
  format by testing a per-mesh position count. A driver specializing this
  branch could compile different code for every count. The renderer now
  sends a separate zero or one in the same uniform upload. The counts
  still address the animation data. Both decoding and joint masking use
  the flag.

In one-off isolation runs, changing only the crowd lighting left 119 ms of
preparation. Keeping all daylight programs active left 47 ms, with further
pauses as new meshes appeared. The format flag removed the remaining
first-shot wait. Speculative draws during loading failed to address the
later hit effects and added startup work. The final build uses no warm-up
draws, driver overrides or extra synchronization.

## Other workloads

Each row is one matched pair of launches without firing. Times are mean
milliseconds per frame. The first three rows use the normal viewer binary
and the same block timing as the gunfire run. The two open-field cases
use [the 100,000-zombie benchmark](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
with six 64-frame rounds each. These are regression checks. A single
pair cannot establish a typical speedup.

| Workload | Completed before → after | CPU work | GPU | Presentation |
| --- | ---: | ---: | ---: | ---: |
| Street, 8 zombies | 3.438 → 2.921 | 3.08 → 2.60 | 3.21 → 2.73 | 0.35 → 0.32 |
| Street, 100 zombies and 8 dogs | 4.849 → 4.225 | 4.70 → 4.17 | 4.00 → 3.51 | 0.14 → 0.06 |
| Forest, 8 zombies | 3.617 → 3.383 | 3.53 → 3.33 | 3.32 → 3.11 | 0.08 → 0.05 |
| Open field, 100,000 idle | 5.941 → 5.803 | 5.60 → 5.43 | 3.98 → 3.88 | 0 → 0 |
| Open field, 100,000 moving | 22.463 → 22.744 | 22.26 → 22.44 | 8.62 → 8.60 | 0 → 0 |

All open-field rounds rendered all 100,000 actors. Both overview images
and the moving end pose matched. The moving case was 1.25% slower.
Mean CPU preparation rose from 6.41 to 6.73 ms while render submission
and GPU time both fell slightly. The idle case was 2.32% faster.

Two pairs of 20 fixed outdoor views ran in opposite orders, with three
48-frame rounds per view. This exposed a cost on static daylight views
even without firing. The 12 daytime views averaged 2.670 → 2.762 ms
(+3.45%). The eight night views averaged 2.871 → 2.803 ms (−2.38%).
Overall time rose 1.01% from 2.750 to 2.778 ms (+1.20% and +0.82%).
The extra daylight work is a tradeoff for keeping the same shader during
the flash. An earlier version that evaluated the flash separately from
the beam-distance check cost 3.06% over all 20 views in one pair.
Camera settings, geometry, image bytes and depth hashes matched for
all views in both final pairs.

To isolate that daylight cost, six more launches used the same executable
at `0408bbe1` and varied only the daylight branch of
[`basic.frag`](../../shaders/basic.frag). The original beam check averaged
2.675 ms across the 12 daylight views. Including the muzzle flash in the
distance check raised this to 2.697 ms (+0.022 ms). Adding the muzzle
flash lighting calculation raised it to 2.769 ms (another 0.073 ms, +3.52%
in total). Each version ran twice, reversing the order on the second pass.
Geometry, images and depth hashes matched in all six launches.

All 12 views had the flashlight enabled. Nearby fragments therefore enter
the lighting branch even between shots. The `pointLight` function returns
zero for an inactive flash, but keeping that path in the shader costs time
on this GPU. These comparisons isolate the shader changes without
identifying which GPU instructions account for the difference.

## Output checks

All four pistol pairs matched on shot frames, ragdoll counts, block
endpoints, distance, visible actors and scene counts. Timed travel was
2.16 m per launch. All 64 pre-HUD depth samples and 56 of 64 color
samples matched. The mismatches always occurred at zero-based frames
243 and 603. Separate readbacks found one pixel off by one 8-bit level
in each. The actual opening shot at 156, its fade at 158, expiry at
161 and the third shot at 276 all matched pixel for pixel in those
captures. Readbacks during firing were disabled for timing.

The no-fire walks also matched on movement, visible zombies and depth.
Travel was 26.71 m on the street but just 1.05 m in the crowd and 2.44 m
in the forest. The street differed by at most 0.021 town draws per frame
in a block. All 32 street and forest color samples and 14 of 16 crowded
samples matched.

Eight OpenGL renderer tests and the standalone dog test passed on the
same hardware. The optional GPU-driven crowd paths matched all three
reference captures. The LOD quality tool also rendered 384 color and
silhouette pairs for one character at 35 and 80 m, exercising the paired
animation format.

## How to reproduce

Compare `3dbc0dc615ec9bb462a081db7bdc301331d5a3df` with this revision on
the same prepared assets. Follow the [build, walk, crowd, map and seeded
input instructions](affine-transforms-2026-12-26.md#reproduction).
Use each build's own shaders, including for the camera comparisons.
The two revisions use different uniform types. Use fresh output paths
and default graphics settings. The input and RNG overrides belong only
in the two gunfire comparison builds.

The hidden 1280 × 720 viewer ran at noon with audio off and the default
1,000 m scene cache. Each process ran 1,080 fixed 1/60 s simulation steps.
The crowded walk used 100 zombies and eight dogs. Seeded pistol shots
fired twice in each of the first six blocks. Four pairs ran in AB, BA,
AB, BA order with normal driver settings. No driver cache was cleared.

Average the eight `WALK_BLOCK` times from each launch. Each block skips 24
frames and measures the next 96 through GPU completion after 120 initial
settling frames. Use the same 768 frames per launch for the stage
distributions. For the hitch, join [asynchronous profile
rows](../../src/frame_profile.cpp) by the one-based `frame` field. CSV
frame 157 is the first trigger pull. Check frame 158 for the CPU wait and
157–168 inclusive for delayed work. The intervals overlap, and these
hidden runs do not measure display latency.

```bash
python3 - "$out/crowded.csv" <<'PY'
import csv, sys
with open(sys.argv[1]) as stream:
    frames = {int(row["frame"]): row for row in csv.DictReader(stream)}
cost = lambda f: float(f["cpu_work_ms"]) + float(f["presentation_ms"])
print("Firing frame GPU ms", frames[157]["gpu_ms"])
print("Next frame preparation ms", frames[158]["cpu_preparation_ms"])
print("Peak CPU including presentation ms", max(cost(frames[i]) for i in range(157, 169)))
PY
```

These results cover Linux on one integrated GPU with GCC 14.2 Release
(`-O3 -DNDEBUG`), OpenGL 4.6 and Mesa 24.2.8. The PC was shared. Results
can differ across drivers, weapons and encounter order. The multiplayer
client shares this renderer but was not timed.
