# Outdoor culling in first-person gameplay, 2026-12-10

Terrain horizon and sun receiver culling together reduced mean frame time
by **16.5% in the forest, 10.6% in the clearing and 3.8% on the street**.
The [standalone viewer and graphical client](../VIEWER.md#outdoor-rendering-experiments)
now enable both by default. Late terrain shading stayed off throughout.
The [earlier rendering experiment](outdoor-rendering-2026-12-10.md)
measures the three techniques separately.

| Route | Both off (ms/frame) | Defaults (ms/frame) | Mean time saved | Faster intervals | Travel per run |
| --- | ---: | ---: | ---: | ---: | ---: |
| Street | 4.814 | 4.629 | 3.8% | 11/16 | 4.94 m |
| Forest | 7.011 | 5.855 | 16.5% | 16/16 | 3.14 m |
| Clearing | 3.810 | 3.405 | 10.6% | 16/16 | 30.23 m |

Savings divide the difference of the two means by the mean with both
methods off. The street was more variable. Its two launch pairs saved
0.313 and 0.057 ms per frame. The forest saved 1.111 and 1.200 ms,
and the clearing saved 0.443 and 0.365 ms. The crowded street and forest
limited player movement, so those runs mostly measure looking around
near moving actors. The clearing allowed sustained walking. Travel sums
horizontal movement during the timed frames only.

## Work per frame

Each cell shows the mean with both methods off followed by the mean
with both on. Hidden batches count the candidates rejected by terrain.
Several batches can share a draw call.

| Route | Town draw calls | Hidden batches | Trees in sun pass | Visible zombies |
| --- | ---: | ---: | ---: | ---: |
| Street | 495 → 357 | 0 → 463 | 127 → 29 | 34.1 → 34.1 |
| Forest | 923 → 271 | 0 → 2,610 | 1,306 → 710 | 19.9 → 19.9 |
| Clearing | 624 → 304 | 0 → 1,352 | 367 → 228 | 0 → 0 |

All 48 paired intervals matched in final camera position, distance
traveled and mean visible zombie count. All 48 pre-overlay scene samples
matched exactly in color and depth. Sampling took place once per block
outside the timed interval. Both final forest screenshot pairs matched
exactly. In the street and clearing, the final composited screenshots
differed by at most one 8-bit channel value in areas of the HUD.

## What ran

This was the Release `godollo_viewer` executable on the published Gödöllő
map with the normal walking controller and collision, physics, AI updates,
streaming, 1,000 parked cars, 1,152 birds, first-person overlays and HUD.
The game used the Radeon 660M with Mesa 24.2.8 at 1280×720, a fixed noon
sun, 1024² shadows and direct rendering. Audio playback and display swap
were disabled. The benchmark includes CPU work and GPU completion in one
wall-clock interval. It excludes loading and does not measure multiplayer
network latency.

I used the [first-person walk](../BENCHMARKS.md#first-person-gameplay-walk)
with the following inputs. The first and last runs on the street and in
the clearing used both opt-outs. In the forest, the first and last runs
used the new defaults. In each case the middle two used the other setting.

| Route | Spawn X, Z (m) | Central yaw | Population flags |
| --- | --- | ---: | --- |
| Street | −526.465, 296.095 | −90° | `--zombie-count 100 --zombie-radius 150` |
| Forest | 2354.35, −1250.22 | 180° | `--zombie-count 24 --zombie-radius 200` |
| Clearing | 2991.82, −507.753 | −135° | Default 300 in the palace gardens |

Each launch advanced 1,080 frames at a fixed 60 Hz. After 120 settling
frames, eight blocks each warmed up for 24 frames and measured 96.
That gives 1,536 measured frames per setting per route. Each run pair
compares the same eight simulation intervals. The two pairs have opposite
launch orders. Blocks within a launch share the same world history.

## Saved graphics settings

These measurements used the built-in graphics defaults in an isolated
executable directory. Saved settings were left intact. Both local profiles
had distant scenery caching enabled and shadow casters set to None.
The version measured here bypassed the terrain test during cache use.
The [cached gameplay follow-up](cached-horizon-2026-12-10.md) tests
the subsequent cache implementation at both saved distances.
Disabling shadows removes the sun pass. A separate street check using
the saved viewer preset at 1280×720 reported zero terrain rejections and
zero sun trees in both modes, with matching sampled color and depth.
The table above does not predict gains for that preset.

To reproduce the direct path, open **F12 → Graphics**, set **Distant
scenery** to **Disabled** and choose **+Trees** or higher for **Shadow
casters**. The measured runs used **+Objects** and allowed highest detail.
Enabling additional graphics features changes the total work per frame.

## Client check

The graphical multiplayer client also entered a private local mission on
the published map, received 152 snapshots and saved a 1280×720 gameplay
capture with the new defaults. That check was untimed. The automated
window helper selected Ready and Start before capture. A timed hidden
launch alone stayed at the briefing with no gameplay framebuffer to read.

Thirteen of fourteen focused tests passed. The separate
`multiplayer_client_display` fixture failed its input selection assertion
both with the defaults and with both culling methods explicitly disabled.
