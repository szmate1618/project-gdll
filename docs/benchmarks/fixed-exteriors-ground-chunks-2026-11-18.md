# Fixed building exteriors and ground visibility

Release build against commit `ca9280e`, on an AMD Radeon 660M with Mesa 24.2.8.
Both builds used the same published map, trees, forest layers and shaders.
Timings are milliseconds. CPU render time and GPU time overlap.

## In-game shop entrance

Two launches per build and preset, in before/after/after/before order.
Each launch ran 420 fixed steps at 60 Hz, with the first 60 frames discarded.
The table pools the remaining 720 frames per build and preset. The camera faced
the entrance at world X/Z (−777.2, 758.2), yaw −135°, pitch 0°. Noon was
fixed, with haze, ground fog and audio disabled. The scenario had one distant
idle zombie. The viewer rendered its normal HUD and ran the game simulation.

| Preset | Town color draws on final frame | CPU render median | CPU render p95 | GPU median | GPU p95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1280×720, default shadows, cache off | 3,302 → 1,241 | 5.88 → 3.08 | 8.03 → 4.44 | 6.24 → 3.52 | 9.70 → 5.41 |
| Saved 960×540, shadows off, 500 m cache | 96 → 61 | 1.82 → 1.73 | 6.24 → 4.75 | 2.00 → 2.01 | 8.20 → 6.41 |

Both builds reported 7,200 visible town sources. The saved preset also skips
the highest detail level and draws the GUI at 1920×1200. Its median GPU time
was steady, while its p95 fell in both runs. Individual 720p median GPU
times were 6.09 and 6.37 before, and 3.32 and 3.76 after.

## Static views and turns

The standard 720p map harness ran all 13 views with 60 warmup frames and two
96-frame samples per view. The moving town harness ran two 80-frame samples
per case with a fixed 60 Hz camera timeline. These runs isolate rendering.

| View | Town color draws | CPU render median | GPU median | GPU p95 |
| --- | ---: | ---: | ---: | ---: |
| Daytime town | 6,128 → 1,584 | 8.18 → 4.44 | 8.14 → 4.30 | 10.45 → 6.90 |
| Town at night, flashlight on | 6,128 → 1,584 | 6.96 → 3.28 | 6.83 → 3.35 | 8.75 → 4.52 |
| Open clearing | 7,722 → 1,926 | 9.94 → 4.17 | 10.02 → 4.18 | 13.20 → 6.57 |
| Old forest, 100 m visibility | 7 → 4 | 0.49 → 0.30 | 5.83 → 5.14 | 5.92 → 5.24 |

During a walking turn the median GPU time went from 9.26 to 3.75 with the
cache off, and from 2.81 to 2.25 with the 1 km cache on. The cached p95
went from 10.18 to 4.31. During a fast turn the respective medians went from
7.07 to 3.18 and from 2.91 to 2.31. These figures measure all three changes
together.

## Terrain and road submissions

A separate OpenGL primitive query isolated the published terrain and four road
materials. They contain 521,594 triangles in total. The reference drew the
whole selected source meshes. With chunk culling, the camera and the sun each
used their own frustum. The sun column is the difference between matched
shadow-enabled and shadow-disabled frames, using the renderer's default sun.

| Camera | Camera triangles, before → after | Sun triangles, before → after |
| --- | ---: | ---: |
| Standard town | 521,594 → 182,816 | 521,594 → 5,149 |
| Shop entrance | 521,594 → 148,947 | 521,594 → 3,351 |

## Image and crowd controls

All 25 paired captures were byte-identical. They include 13 static views,
six static/walking/fast-turn town captures with the cache on and off, four
in-game shop captures, and two open-area crowd captures.

The standard 100,000-zombie control rendered 6,000,000 actor triangles in ten
actor draws in both builds. Across two launches per build, the median of six
completed-frame round times was 12.94 and 12.26 ms before, and 13.96 and
11.39 ms after. The differences changed direction between runs. This flat
crowd fixture exercises neither the building exteriors nor the map-wide ground.

The full build succeeded. All nine focused renderer checks passed, and 347
of 353 tests passed in the full suite. The three graphical failures
(`multiplayer_game_menu`, `multiplayer_client_weapons`, `multiplayer_client_display`)
reproduced with the original renderer from `ca9280e`. The first timed out
waiting for the playable window title. Both client tests failed their
held-input assertion. The acoustics, multiplayer sound and headless campaign
tests also repeated their failures independently. All three link solely to
code outside these renderer changes.

The [benchmark guide](../BENCHMARKS.md#other-isolated-renderer-comparisons)
describes the map harnesses. The generated raw CSVs, fixture, logs and PPMs for
this run are in `build/benchmarks/exterior-chunks-PpXCkmRe/`.
