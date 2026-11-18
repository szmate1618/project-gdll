# Connected-room portal culling on Radeon 660M

The standalone game and multiplayer client use the existing whole-wall test
first. When that leaves scenery visible and the center of the camera view
crosses an interior doorway within 16 m, the renderer can check which parts
of the view actually reach the exterior.

## Complete game frames

In the shop's two-room view, the default saved 0.346 ms per frame at 720p
direct and 0.114 ms with the saved graphics preset. At 720p it cut mean town
draws from 1,524 to 858 and won 11 of 12 matched intervals. The saved-preset
gain was more variable. It won 22 of 36 intervals, with the middle half of
savings ranging from a 0.140 ms loss to a 0.370 ms gain.

| Camera | Preset | Whole-wall ms | Connected-room ms | Paired saving ms | Faster intervals | Mean town draws |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Two openings | 720p direct | 4.559 | 4.222 | +0.346 | 11/12 | 1,524.1 → 858.5 |
| Two openings | 540p, 250 m cache | 3.421 | 3.315 | +0.114 | 22/36 | 62.5 → 41.9 |
| Straight window | 720p direct | 3.412 | 3.220 | +0.188 | 9/12 | 857.5 → 857.5 |
| Straight window | 540p, 250 m cache | 2.379 | 2.364 | −0.005 | 6/12 | 31.8 → 31.8 |
| Sidewalk | 720p direct | 3.172 | 3.186 | +0.006 | 6/12 | 1,189.3 → 1,189.3 |
| Sidewalk | 540p, 250 m cache | 2.348 | 2.352 | −0.012 | 5/12 | 48.2 → 48.2 |

Paired saving is the median of the same-interval differences. Each time column is
the median for that policy. The window and sidewalk used the graph on zero
frames and submitted identical workloads, giving a measure of timing variation.
The two-opening view used it on every measured game frame. Two repeat pairs
at the saved preset gave median savings of 0.063 and 0.116 ms after an initial
0.115 ms. The table includes all three pairs.

The furnished shop test uses a standing player, an open interior door, outdoor
scenery, physics, HUD and one distant idle zombie. The camera turns through
±12° of yaw. The two-opening view looks through an interior doorway and
across a second room to the exterior windows. The control views look
directly through a window or move 12 m along the sidewalk. The whole-wall and
connected-room policies run in the same Release executable. Each pair of
launches replays the same fixed-step simulation, reversing which policy
renders each block. Each launch settles for 120 frames, warms each block for
32 and measures 96 frames with GPU completion at both boundaries. Display
swap and audio are off. The saved preset uses a 960×540 scene, a 1920×1200 HUD
and the player's 250 m distant scenery cache. The direct preset uses a
1280×720 scene. The hardware is a Radeon 660M with Mesa 24.2.8.

## Where the work goes

The graph uses actual opaque, two-sided detail walls and the current floorplan's
static partitions, floors and ceilings. In a coordinate system aligned with
the footprint, nearby coplanar triangles form rectangular cell interfaces.
Triangles can close part of an interface only when their opaque coverage
survives an inset for plane error. Everything else is a possible opening.
Moving door leaves and glass leave their apertures open.

A 12×8 screen mask travels from the eye's cell through those openings.
Each cell combines all incoming paths. A screen region can hide exterior
scenery only when every path to the outside is blocked. The test retains
foreground up to the farthest building depth and opens faces viewed close up
or at grazing incidence. Each use checks that the detailed facade is live at
the current LoD and cache distance. Distant-cache captures, furniture,
characters and shadows use their usual visibility rules.

The renderer prepares a graph on the first eligible view and holds at most
one. It skips the attempt above 32 doors and falls back to whole-wall culling
above 768 input triangles or 64 cells. It releases the graph on leaving the
building. A change to the rendered floorplan revision invalidates the cached
geometry. A floorplan kept resident solely to support physics cannot supply
portal occluders.

On the shop route, direct CPU measurement of the camera visibility function
at 960×540 gave the following medians. Each round replayed 96 moving poses
24 times per policy, alternating execution order over 12 rounds.

| Camera | Whole-wall CPU | Connected-room CPU | Paired extra CPU |
| --- | ---: | ---: | ---: |
| Two openings | 5.06 µs | 10.61 µs | 5.55 µs |
| Straight window | 3.35 µs | 3.40 µs | 0.05 µs |
| Solid partition | 4.24 µs | 4.30 µs | 0.04 µs |
| Sidewalk | 0.05 µs | 0.05 µs | <0.01 µs |

Building the shop graph from resident geometry took 0.243 ms on the first
build and a median 0.087 ms across 20 builds. An allocation probe measured
13.1 KiB of live heap for the shop graph and 49.2 KiB for the five-room house.
Peak heap during preparation was 32.6 KiB and 69.0 KiB respectively. Both
returned to zero incremental heap after releasing the graph. The owning
object also occupies 224 bytes in this build.

## Renderer and correctness checks

The separate 1280×720 map benchmark also moves the eye sideways while turning.
Six rounds rotated the execution order of all three modes and measured 96
frames per mode and round. In the shop, the portal proof applied on 87 of 96
frames. It applied on 42 frames in the five-room house and 95 in the
seven-room house. The five-room house repeats the same eye path with the open
door leaf swung to either side. In one direction the leaf fills most of the
sampled frame. In the other the furniture and exterior windows are visible.
The seven-room house has a clear view through a doorway to a building across
the street. Savings below are median paired frame times against whole-wall
culling.

| Camera | Scenery | Paired saving | Faster rounds | Mean town draws |
| --- | --- | ---: | ---: | ---: |
| Shop doorway to window | Direct | 0.464 ms | 6/6 | 1,524.1 → 896.1 |
| Shop doorway to window | 500 m cache | 0.097 ms | 6/6 | 86.6 → 60.8 |
| Five-room house, door away from camera | Direct | 0.007 ms | 5/6 | 288.1 → 272.5 |
| Five-room house, door away from camera | 500 m cache | 0.004 ms | 4/6 | 105.0 → 102.4 |
| Five-room house, door toward camera | Direct | 0.010 ms | 5/6 | 288.1 → 272.5 |
| Five-room house, door toward camera | 500 m cache | 0.001 ms | 3/6 | 105.0 → 102.4 |
| Seven-room house, clear doorway | Direct | 0.203 ms | 5/6 | 1,339.5 → 1,063.3 |
| Seven-room house, clear doorway | 500 m cache | 0.015 ms | 4/6 | 135.5 → 101.0 |

The five-room house had little scenery to reject and gained at most 0.010 ms.
The exterior view in the seven-room house offered a larger saving, especially
with direct rendering. The 100,000-zombie open-field control rendered the full population,
10 crowd draws and 6 million crowd triangles in all 18 blocks. Median frame
times were 11.37 ms with whole-wall culling and 11.32 ms with connected-room
culling. All three control screenshots matched.

Twenty-two distinct renderer routes covered the shop and houses, apartment
walls and stairs, moving doors, a threshold crossing, outdoor streets, a forest
and an aerial view. All 704 comparisons against culling off matched byte-for-byte in color
and exactly in float depth across the direct and cached configurations. Sixteen
full-game checkpoint pairs also matched in both color and depth. The unit
fixtures exercise two routes into one cell, narrow openings, near-plane
clipping, detail switches and floorplans kept solely for physical support.

The Release build and both Python bake tests passed. CTest passed 349 of 355
cases. Its six failures also occur in the earlier clean baseline. They are
`viewer_acoustics`, `multiplayer_sounds`, `multiplayer_campaign_sessions`,
`multiplayer_game_menu`, `multiplayer_client_weapons` and
`multiplayer_client_display`.

The shop is `building_way_1339109106_0`. The five-room and seven-room
houses are `building_way_1016873771_0` and `building_way_857608018_0`. The map SHA-256 is
`b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
The raw logs and frame readbacks are in
`build/benchmarks/connected-portals-cLstlBhL`. The map renderer and
open-field crowd comparisons can be repeated with the
[benchmark commands](../BENCHMARKS.md#connected-room-portal-culling).
