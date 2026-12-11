# CPU cost of distant scenery occlusion on Radeon 660M

## What changed

The renderer checks one previously visible distant chunk against the current
view, range and cache distance before searching the spatial index again.
The foreground searches within a cube around the capture origin and applies
the exact spherical distance test to the resulting chunks. Both shortcuts
require an explicit foreground occlusion flag in the viewer and multiplayer client.

With foreground occlusion enabled, the renderer also rejects offscreen
buildings before projecting faces, packs horizontal spans into 64-bit words,
and builds eight entries of a 16-bit summed-area table per lookup. It splits
opaque building batches and map chunks between the foreground and cached
background once on a refresh. Both passes keep their original draw order.

## Crowded-street gameplay

The ordinary standalone viewer replayed walking, turning, collision, AI,
physics and the HUD on the Gödöllő map. Copies of the multiplayer and viewer
graphics files selected 250 m and 500 m respectively. Both used a 960×540
scene, a 1920×1200 HUD, disabled shadows and skipped the highest detail.
The system was a Ryzen 5 7535HS with Radeon 660M graphics and Mesa 24.2.8.
The runs used a Release build, the fixed 60 Hz simulation, noon and the normal
weather timeline. The route included 100 outdoor zombies, 1,000 parked cars
and 1,152 birds. Audio and display swap were excluded.

Each profile ran six 3,000-frame launches. A local comparison build selected
the renderer paths from commit `282b440` and the optimized paths in the same
process. Each of the 24 route intervals ran once per implementation with
occlusion off and twice with it on. The first 120 frames and the first 24
frames of each interval were warm-up. That left 2,304 timed frames per
off condition and 4,608 per on condition per profile. Completed game times
include a GPU completion boundary. GPU p95 uses the asynchronous per-frame
timings. CPU render time overlaps GPU work.

The traversal-only control enabled the two chunk-search shortcuts with
the mask disabled to measure their contribution. The default configuration
uses the original chunk search at both distances.

| Profile | Renderer | Occlusion | Game ms | CPU render ms | GPU p95 ms | Draw calls per refresh |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| 250 m multiplayer | Previous | Off | 3.614 | 1.172 | 4.108 | 437.3 |
| 250 m multiplayer | Previous | On | 3.591 | 1.153 | 3.831 | 148.2 |
| 250 m multiplayer | Traversal-only control | Off | 3.619 | 1.165 | 4.113 | 437.3 |
| 250 m multiplayer | Optimized | On | 3.529 | 1.118 | 3.820 | 148.2 |
| 500 m viewer | Previous | Off | 3.648 | 1.210 | 4.213 | 426.3 |
| 500 m viewer | Previous | On | 3.628 | 1.196 | 3.867 | 141.1 |
| 500 m viewer | Traversal-only control | Off | 3.663 | 1.195 | 4.145 | 426.3 |
| 500 m viewer | Optimized | On | 3.612 | 1.170 | 3.852 | 141.1 |

With occlusion enabled, the update saved 0.062 ms per completed frame at
250 m (1.7%). It won 19 of the 24 matched intervals, with a median saving
of 0.054 ms. At 500 m it saved 0.016 ms on average (0.4%) and won 12 of
24 intervals. That result is within the observed variation. Against the
traversal-only control, enabling occlusion reduced average frame time by
2.5% and 1.4% respectively. GPU p95 fell by about 7% at both settings.

Each timed interval averaged 23 cache refreshes across 96 game frames.
With occlusion enabled, the foreground went from examining 1,683 chunk
candidates per frame to 37 at 250 m and 99 at 500 m. In both profiles
the last known distant chunk passed its current-view checks on 99.3% of
frames. The shared cache changes alone had little effect on completed
frames with occlusion off.

Inside gameplay, mask construction fell from 105 to 85 µs per refresh
at both distances. The CPU timer enclosing the entire distant capture
rose from 1.554 to 1.578 ms at 250 m and from 1.553 to 1.586 ms at
500 m. That callback now also prepares the near draw lists. The CPU
render column includes both passes. The route averaged 35.6 visible
zombies and covered 7.3 m during timed intervals, so these numbers describe
a crowded street with a warm neighborhood.

To reproduce the route with ordinary Release binaries, copy the saved profile
beside each executable and run the same command with occlusion off and on.
Give every run its own output files. The [gameplay benchmark guide](../BENCHMARKS.md#first-person-gameplay-walk)
describes the profile locations and timing fields.

```bash
"$viewer" output/godollo.glb --hidden --fixed-step --frames 3000 \
  --time-of-day 12 --day-length 0 --no-audio --spawn -526.465 296.095 \
  --benchmark-walk -90 --zombie-count 100 --zombie-radius 150 \
  --doodad-save "$run-doodads.json" --frame-profile "$run.csv" \
  --screenshot "$run.ppm" --scenery-occlusion
```

## Recorded bounds

The CPU replay used 184 recorded street refreshes at each distance and
rebuilt the mask from the map for each capture pose. Timings are the median
of five passes after warm-up, expressed as mean microseconds per refresh.
The query column includes every recorded candidate in submission order.

| Cache distance | Mask before | Mask after | Queries before | Queries after | Hidden / tested |
| --- | ---: | ---: | ---: | ---: | ---: |
| 250 m | 81.4 µs | 62.7 µs | 67.0 µs | 53.9 µs | 359,498 / 585,257 |
| 500 m | 81.8 µs | 63.2 µs | 65.5 µs | 52.6 µs | 353,942 / 571,087 |

Coverage totals and ordered decision hashes matched at both distances for
raw walls, merged walls and full surface coverage. One trial indexed the
mask with intersections of power-of-two row spans. It built the full mask
in about 61 µs, but raised query time to 80–83 µs per refresh. The selected
implementation keeps four table reads per rectangle.

## Image and workload checks

All 192 paired pre-HUD color and depth samples comparing the previous and
optimized occlusion paths matched. Their covered tiles, pruned nodes, rejected
ranges, refresh counts and submitted draws also matched in every paired
interval. Camera positions, distance traveled and visible zombie counts
agreed across all four conditions.

Ordinary Release binaries repeated the first eight intervals continuously in
each profile with the previous and optimized renderers, occlusion off and on,
and with forced scalar projection on the optimized renderer. Each walk had
184 timed refreshes. The AVX2 and scalar paths matched on all 32 sampled
color/depth pairs across the two profiles and on every block's culling counters.
Final images including the HUD differed from the corresponding images with
occlusion off by at most one level per 8-bit channel.

The map harness exercised 20 views at each distance, with fixed and turning
cameras. All 160 color and depth comparisons on capture and reuse matched
with occlusion off and on. These included streets, forest interiors, a
clearing, an aerial view and night scenes. The harness read the 500 m legacy
profile through a temporary settings file with the same graphics values.

The open-field control rendered all 100,000 zombies, ten draws and six
million triangles in each of six rounds at 1280×720. It averaged 9.443 ms
per completed frame. Its screenshot matched the previous open-field control.
