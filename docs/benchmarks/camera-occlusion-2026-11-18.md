# General and indoor camera occlusion on Radeon 660M

The standalone viewer and multiplayer client adopted the indoor whole-view
mode at `b4f63b8`. In the full game it saved a median 1.37 ms per frame facing
a solid shop partition at 1280×720 and 0.54 ms with the saved 960×540
graphics settings. Looking through the window showed little benefit. The
broader indoor mode also helped at an opening door in the map benchmark.
General culling had no consistent benefit on the street or apartment stairs.
Both broader modes remain opt-in standalone experiments. Use
`--no-indoor-wall-occlusion` in either application to reproduce the baseline.
The subsequent [connected-room trial](connected-room-portals-2026-11-18.md)
measures the additional benefit of following doorways.

## First-person game frames

A second comparison ran the complete standalone game loop at 1280×720 with
the scenery cache off. The FPS player stood inside the furnished shop and
turned 12 degrees each way. The same scene included physics, the HUD, the
held weapon, parked cars, birds and a scenario with one distant idle zombie.
The 10,000 reserve interior zombie slots remained dormant. Audio and display
swap were off. The game advanced by a fixed 1/60 second per frame.

Each launch allowed 120 frames to settle, then warmed each block for 32
frames and timed 128 complete game frames, with GPU completion at each
boundary. Each of three launches rotated which mode ran at a given simulation
frame. The means include 2,304 timed frames per mode per view. The paired
savings compare the same 18 intervals of the simulation timeline.

| Player view | Occlusion off | General | Indoor with partial coverage | Indoor median paired saving |
| --- | ---: | ---: | ---: | ---: |
| Solid partition | 4.79 ms | 5.07 ms | 3.36 ms | 1.40 ms, 18/18 faster |
| Through the shop window | 3.34 ms | 3.71 ms | 3.44 ms | −0.12 ms, 3/18 faster |

The partition captures matched in all three runs. The three window captures
matched everywhere except 57 pixels under a HUD icon, where one color
channel differed by one level in one launch. The map checks below compare
the scene buffers directly, including depth.

### Requiring the whole viewport to be covered

The narrower indoor mode tests one screen region. It stops at the first
opaque face or connected surface that covers the whole viewport, including
the same edge guard. An aperture anywhere on screen keeps the ordinary
scenery query. A second series compared this rule directly with partial
indoor culling and the baseline at the same fixed game frames.

| Player view, 1280×720 | Off | Partial indoor | Whole-view indoor | Whole-view median paired saving |
| --- | ---: | ---: | ---: | ---: |
| Solid partition | 4.78 ms | 3.35 ms | 3.35 ms | 1.370 ms, 18/18 faster |
| Through the shop window | 3.28 ms | 3.45 ms | 3.36 ms | −0.036 ms, 5/18 faster |

The whole-view rule cut town submissions from 1,558 to 71 in the wall view.
At the window, it kept all 857 submissions. Searching for a blocker still
cost time. Each launch also captured an untimed frame immediately after
timing. Raw scene RGB and depth were byte-identical between all three
modes for each view. The HUD was composited separately. The largest window
HUD difference against the first launch was one color level across 4,246
pixels in its lower strip.

The same game loop also ran with a copy of the viewer's saved settings.
These used a 960×540 scene, 1920×1200 GUI, a 500 m distant scenery cache,
disabled shadow casters and the option to skip the highest detail level.
The same three rotations covered 18 matched simulation intervals per view.

| Player view, saved preset | Off | Partial indoor | Whole-view indoor | Whole-view median paired saving |
| --- | ---: | ---: | ---: | ---: |
| Solid partition | 3.47 ms | 2.97 ms | 2.91 ms | 0.542 ms, 18/18 faster |
| Through the shop window | 2.52 ms | 2.46 ms | 2.43 ms | 0.026 ms, 10/18 faster |

All three saved-preset scene color and depth captures matched for each view.
The window's paired samples varied in both directions. The reduced
resolution and cache still left a repeatable gain at the solid wall.

## Published map

The baseline is the ordinary renderer with cross-cell building draws from
`38f0eb5`. Each cell below gives the **median milliseconds saved per completed
render frame** across six within-round pairs. Positive values mean faster.
Parentheses count the pairs that improved. The baseline columns give the
median time per frame with occlusion off. Each mode rendered 576 measured
frames per view and cache setting.

| Camera | Off, direct (ms) | General saving | Indoor saving | Off, 500 m cache (ms) | General saving | Indoor saving |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Town | 2.649 | +0.034 (4/6) | +0.009 (4/6) | 2.271 | -0.003 (2/6) | +0.015 (4/6) |
| Large facade | 2.281 | -0.060 (1/6) | -0.008 (2/6) | 1.895 | -0.053 (3/6) | -0.004 (2/6) |
| Large building | 2.243 | -0.001 (3/6) | -0.006 (2/6) | 2.316 | 0.000 (3/6) | -0.003 (3/6) |
| Clearing | 3.126 | +0.002 (3/6) | -0.014 (1/6) | 2.603 | +0.011 (4/6) | -0.009 (2/6) |
| Old forest, 100 m cutoff | 4.595 | -0.004 (3/6) | +0.017 (4/6) | 4.573 | +0.006 (5/6) | -0.003 (3/6) |
| Aerial | 4.131 | +0.007 (4/6) | +0.015 (4/6) | 4.224 | +0.008 (3/6) | +0.015 (3/6) |
| 12 m street walk | 2.647 | +0.007 (3/6) | +0.002 (3/6) | 2.352 | +0.005 (3/6) | +0.038 (5/6) |
| Shop sales floor | 2.271 | +0.053 (6/6) | +0.236 (6/6) | 2.143 | +0.046 (5/6) | +0.059 (5/6) |
| Shop stockroom | 2.223 | +0.034 (6/6) | +0.094 (6/6) | 2.298 | +0.024 (5/6) | +0.049 (6/6) |
| Shop solid partition | 4.270 | +0.003 (3/6) | +1.316 (6/6) | 3.725 | +0.069 (5/6) | +0.257 (6/6) |
| Apartment window wall | 2.827 | -0.010 (2/6) | +0.014 (6/6) | 2.806 | +0.013 (4/6) | +0.011 (3/6) |
| Apartment stairs | 3.592 | -0.012 (1/6) | -0.007 (2/6) | 3.610 | -0.028 (3/6) | -0.002 (3/6) |
| Shop doorway, door opening | 2.371 | -0.082 (1/6) | +0.206 (6/6) | 2.387 | +0.018 (4/6) | +0.065 (4/6) |
| Walk through shop doorway | 2.451 | +0.002 (3/6) | +0.058 (6/6) | 2.294 | -0.169 (1/6) | +0.005 (4/6) |
| Outside, facing the shop | 3.634 | +0.041 (6/6) | +0.011 (4/6) | 3.402 | -0.028 (2/6) | -0.011 (3/6) |
| Shop window | 2.798 | +0.032 (5/6) | +0.133 (6/6) | 2.658 | -0.014 (3/6) | -0.006 (2/6) |

At the solid partition the indoor test covered the full viewport on every
timed frame. Direct town submissions averaged 1,436 with occlusion off and
71 with indoor occlusion. Visible trees fell from 15,070 to one. With the
500 m cache, the baseline already submitted only 106 live town draws and
436 trees. Indoor occlusion brought that down to 69 draws and one tree.

At the opening door, direct town submissions fell from 728 to 330 and trees
from 8,566 to 3,859. The player could still see the roadside fence, the
street and trees. Walking across the threshold activated indoor culling on
37 of the 96 frames. The stair view started at 22 town submissions and six
trees. General culling activated on one frame of the 12 m street walk and
zero in the standard town, large-building and large-facade views.
Small timing differences in those views include run-to-run variation.

Repeating the map comparison with the whole-view shortcut saved a median
1.351 ms at the solid partition with the cache off and 0.212 ms with the
500 m cache. All six pairs improved in both settings. On the sales floor,
the shortcut activated for 18 of 96 frames and saved 0.133 ms direct and
0.034 ms cached. At the window, stockroom, stairs and open doorway it kept
the ordinary scenery draws.

## Workload and checks

The test machine was an AC-powered AMD Radeon 660M with the radeonsi driver,
Mesa 24.2.8, LLVM 19.1.1 and Linux 6.11. The Release build used hardware
OpenGL at 1280×720. The 16 map views used the published town, trees, forest
patches, streamed interior geometry and furnishings. The convenience store
is `building_way_1339109106_0` and the four-storey apartment block is
`building_way_183872195_0`. Haze and ground fog were off, with the standard
sun shadows. Direct and cached trials used identical resolution and lighting.

One process rotated through all six orders of off, general and indoor.
Each block warmed up for 24 frames before 96 timed frames. The camera and
door followed the same fixed timeline in every block. The timer included
every render and flush and waited for GPU completion at the block boundaries.
Simulation, HUD, display swap and the image comparisons were outside these
map timings. The two indoor trials covered 256 view, pose and cache-setting
combinations. General culling and both indoor modes matched the baseline
RGB and depth exactly. All 1,024 comparisons passed, with the general mode
repeated in each trial. The samples included a door swinging open, the
step across its threshold, glazing, a stairwell and cached scenery refreshes.

The standard open-field control exercised all three modes in one process.
Every measured frame submitted 100,000 zombies, ten draws and 6,000,000
camera triangles. The captures matched. Median completed times were 9.98 ms
off, 9.86 ms general and 10.02 ms indoor. Each experimental mode was faster
in three of six paired rounds. The whole-view repeat measured 9.36 ms off,
9.26 ms general and 9.32 ms whole-view indoor. The whole-view mode was
faster in three of six pairs and kept the identical crowd capture. This
field contains no building occluders.

With whole-view indoor culling enabled by default, the Release build and 58
focused tests passed. The standalone viewer and a graphical multiplayer client
both ran through gameplay. A renderer regression checks the solid wall and
doorway with building batching on and off. A geometry regression checks a
narrow opening away from the center of the screen. The final map rerun matched
all 512 RGB and depth comparisons across both cache settings. All 18 crowd
blocks kept the same draw and triangle counts.

## How the trials work

General culling considers up to 24 nearby draw sources, ranked by bounds
size and distance. It checks the actual opaque geometry of roofs and the
wall detail level selected for this camera, up to 100 m of view depth.
Indoor culling first requires the eye to be within a streamed building's
occupied footprint and vertical extent. It tests the building shell and
nearby rendered structure up to 16 m. Door panels and glass provide no
occlusion evidence. Exact shared edges of opaque two-sided surfaces can be
combined across triangle seams while preserving openings.

The partial-coverage rule uses a 12×8 screen grid. It accepts only fully covered tiles, including a guard at
the edges. Full coverage shortens the spatial search. Partial coverage can
exclude complete scenery bounds behind solid rectangles. Cached far scenery
is captured with its usual camera so it can be reused after a turn. These
trials act on camera-visible static scenery. Actors, physics, shadow casters
and rendered depth use their existing paths. Scopes and the old-forest range
cap bypass the extra camera test.

Earlier trials on `experiment/whole-building-occlusion` used simplified
building shells. A filled shell can cover a genuine window or open doorway.
The CPU-frustum and tree Hi-Z trials also found that substantial geometry
rejection could cost more frame time than it recovered. The current comparison
checks actual openings and measures completed frames on the current renderer.

Commands and output formats are in the [benchmark guide](../BENCHMARKS.md#camera-occlusion-in-town-and-inside-buildings).

The retained local run is under
`build/benchmarks/camera-occlusion-38O0Edga/`. The `final-direct` and
`final-cache` directories contain the partial-coverage trials, and
`whole-direct` and `whole-cache` contain the whole-view trials.
`game-trial.py` and `game-full-trial.py` replay the same first-person
positions after the standard parked-car spawn check. They use the game's
normal collision check to place the player and verify indoor membership
in each timed block. Both pin the shop floorplan and set the furnishings
seed to 67. The full-game runs keep their logs, block CSVs and captures
alongside these scripts. The published GLB SHA-256 was
`b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
The tree and forest fingerprints are retained in `map-sha256.txt`.
