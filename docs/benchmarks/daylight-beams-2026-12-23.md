# Flashlights and headlights in daylight

At noon in a furnished warehouse, the optimized renderer took 13% less time
with the flashlight and 19% less with a pair of headlights at 1080p with
shadows enabled. The two versions used the same beam strength and range.

## Completed render time

Times are milliseconds per frame on a Radeon 660M with Mesa 24.2.8.
The control already supported daylight beams. It used the previous beam
calculations and skipped early furniture depth. The last column compares
the optimized light against lights off with the same sunlight shadow setting.

| Resolution | Shadows | Light | Control | Optimized | Extra over lights off |
|---|---|---|---:|---:|---:|
| 720p | Off | Flashlight | 1.959 | 1.665 | 0.275 |
| 720p | Off | Headlights | 2.401 | 1.960 | 0.543 |
| 720p | On | Flashlight | 2.562 | 2.288 | 0.653 |
| 720p | On | Headlights | 2.599 | 2.116 | 0.493 |
| 1080p | Off | Flashlight | 4.153 | 3.517 | 0.461 |
| 1080p | Off | Headlights | 5.182 | 4.101 | 1.037 |
| 1080p | On | Flashlight | 5.121 | 4.445 | 1.038 |
| 1080p | On | Headlights | 5.509 | 4.446 | 1.052 |

Shadows on includes the sun and the local flashlight's shadow map.
Headlights have no separate shadow map. Their test includes a prototype
car behind the camera. The unlit reference has no car. At 1080p with
sunlight shadows already active, the flashlight shadow pass and filtering
added 0.509 ms over the same flashlight with its shadows disabled.

The local comparison used the [industrial fixture](../../tests/test_industrial_renderer.cpp)
with the 16 × 20 m warehouse, seed 42, 83 settled objects, the interior
preview camera, dust enabled and fog disabled. Each setting ran six paired
rounds in alternating order. Each block used 12 warmup frames, a GPU drain,
52 timed frames and a final drain. Time advanced at 60 Hz. The table shows
median block averages and median paired differences, which can differ
slightly from subtracting the medians. These render-only measurements
exclude simulation, audio and presentation.

## What saved time

- The camera shader rejects out-of-range surfaces and tests each lamp's
  cone before normalizing its ray. The renderer computes separate distance
  limits for flashlights and headlights. A parked car 160 m behind the
  camera no longer forces nearby furniture through the headlight loop.
- The [nighttime forest technique](tree-visibility-reuse-2026-12-20.md#drawing-nearby-leaves-into-depth-at-night)
  also works for solid furniture. In a separate four-round 1080p test with
  shadows, drawing furniture depth first took 4.434 ms versus 4.742 ms
  without it. Drawing floorplan depth alone took 4.853 ms. The renderer
  estimates coverage from the current visible item boxes and reuses
  their uploaded transforms. Sparse views skip the extra draw.
- [Continuous frustum reuse](frustum-reuse-2026-12-21.md) applies to the
  flashlight's town shadow casters. A separate CPU test compared the old
  rejecting-plane hints with an independent cache on the 67,392-draw map.
  At 20 industrial and warehouse sites, each 240-frame sequence returned
  the same ordered IDs. Median query time over eight rounds fell from
  3.33 to 1.47 µs walking at 1.5 m/s and turning 7.5°/s, and from 3.14
  to 2.55 µs at 90°/s. A 1,550°/s stress case took 3.20 versus 3.26 µs.
  This CPU saving is too small to explain the warehouse frame-time gains.

## Checks and limits

RGB and depth matched in 19 warehouse comparisons, 24 map comparisons
after the adaptive terrain query settled, and 146 moving views including
opening a door, crossing the threshold, toggling the beam and turning
beside shelving. The early pass ran in 31 of those moving views.

Results varied with coverage. Across four paired rounds in town at 720p,
the shadowed flashlight saved 0.070 ms and the headlights saved 0.187 ms.
The aerial flashlight view with shadows off took 0.127 ms longer.
With both beams off and sunlight shadows on, the warehouse took 0.030 ms
longer at 720p and 0.047 ms longer at 1080p.

The [open crowd control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
kept 100,000 actors, ten draws, six million triangles and identical captures.
Median round averages went from 3.190 to 3.141 ms on the GPU and 4.488 to
4.532 ms for CPU render submission. CPU and GPU times overlap.
