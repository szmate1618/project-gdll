# Adaptive terrain shading in Gödöllő

On a Radeon 660M at 1920 × 1080, the default adaptive mode reduced mean
GPU time from **3.743 to 3.263 ms** across 14 fixed views (12.8%). In the
aerial forest view only 0.7% of the screen showed terrain at the colour pass.
Staying at full resolution saved 0.495 ms there compared with forcing half
resolution. In the close grass view, switching to half saved 1.284 ms.

## What changes

The viewer and multiplayer client start with full-resolution terrain.
For eligible deferred daylight ground, a samples-passed query counts pixels
that survive the full-size colour draw, after roads, buildings and early
vegetation. Later draws can still hide some ground. The query also runs on
the full-size resolve when shading at half resolution. The renderer keeps
one query in flight, checks availability before reading it and leaves an
external visibility query alone. If queries are unavailable it stays at full.

At 20% coverage the renderer switches to half width and height. It returns
to full below 12%. The gap keeps small coverage changes from toggling the
mode. Queries are spaced five frames apart in motion and 21 frames apart
when the camera stays within 20 cm and roughly 0.8° of its last sample.
A resize, a skipped pass, a jump over 8 m or a turn over 45° clears history.

At half resolution the normal material shader first draws the selected
triangles into a 960 × 540 colour and depth target (about 4 MiB at 1080p).
The two full-size camera draws use the same linked program and geometry
for depth and colour. The second draw filters the smaller image only where
terrain still matches camera depth. A ridge too thin for any half-size
sample uses the base material. Grass can look softer and sharpness can
change abruptly. This approach adds a draw and can shade hidden terrain.
The coverage thresholds are a heuristic for the tested GPU and settings.

## Results

Times are GPU milliseconds per rendered frame. Each entry is the median
of three round means with the starting mode rotated each round and 60
untimed warmup frames per mode. The mean gives each camera equal weight,
including fallbacks. Coverage is the median of available terrain measurements.
Half use is the fraction of adaptive frames at half resolution. Negative
differences favour adaptive. Small differences can be noise.

The Release build used Mesa 24.2.8, the published map with water, mapped
trees, sky, a 1 km adaptive scenery cache, terrain horizon, sun receiver
culling, building finishes and the world shading cache. Ground fog and the
optional crop layer were off. The test excluded AI, physics, audio and
presentation. The standard town control repeats the town-street pose.
Two of the three moving cameras share the clearing. These are render
timings for specific views.

### Fixed cameras, 64 timed frames per round

| Camera | Coverage | Half use | Full | Half | Adaptive | vs full | vs half |
|---|---:|---:|---:|---:|---:|---:|---:|
| grass-road | 68.3% | 100% | 2.545 | 1.755 | 1.750 | −0.794 | −0.004 |
| grass-clearing | 47.1% | 100% | 3.302 | 2.687 | 2.684 | −0.618 | −0.003 |
| grass-close | 100.0% | 100% | 2.606 | 1.326 | 1.322 | −1.284 | −0.004 |
| field-open | 63.9% | 100% | 2.240 | 1.618 | 1.570 | −0.670 | −0.048 |
| grove | 64.0% | 100% | 2.782 | 1.835 | 1.786 | −0.997 | −0.049 |
| field-overhead | 86.1% | 100% | 1.938 | 1.471 | 1.477 | −0.461 | +0.006 |
| forest-east | 39.9% | 100% | 5.395 | 4.889 | 4.935 | −0.459 | +0.046 |
| forest-west | 25.2% | 100% | 5.625 | 5.376 | 5.332 | −0.294 | −0.044 |
| forest-aerial | 0.7% | 0% | 5.301 | 5.774 | 5.279 | −0.022 | −0.495 |
| town-street | 47.8% | 100% | 2.951 | 2.582 | 2.572 | −0.378 | −0.009 |
| town-oblique | 53.2% | 100% | 2.445 | 2.349 | 2.347 | −0.098 | −0.002 |
| old-forest-100m | – | – | 6.247 | 6.262 | 6.250 | +0.004 | −0.012 |
| old-forest-unrestricted | 34.4% | 100% | 6.066 | 5.740 | 5.760 | −0.306 | +0.020 |
| town | 47.8% | 100% | 2.954 | 2.616 | 2.622 | −0.332 | +0.006 |
| **Mean** | | | 3.743 | 3.306 | 3.263 | −0.479 | −0.042 |

### Moving east at 4 m/s, 240 frames per round

| Camera | Coverage | Half use | Full | Half | Adaptive | vs full | vs half |
|---|---:|---:|---:|---:|---:|---:|---:|
| grass-road | 97.0% | 100% | 2.523 | 1.304 | 1.316 | −1.207 | +0.012 |
| grass-clearing | 43.2% | 100% | 2.951 | 2.464 | 2.460 | −0.491 | −0.004 |
| grass-close | 69.5% | 85% | 1.759 | 1.012 | 1.024 | −0.735 | +0.012 |
| **Mean** | | | 2.411 | 1.593 | 1.600 | −0.811 | +0.007 |

### Tilting up and back, 180 frames per round

Pitch increased by 90° over a second, capped at 88°, held for half a second
and returned. Animation and scenery followed a 60 Hz timeline.

| Camera | Coverage | Half use | Full | Half | Adaptive | vs full | vs half |
|---|---:|---:|---:|---:|---:|---:|---:|
| grass-road | 32.6% | 58% | 1.860 | 1.529 | 1.510 | −0.350 | −0.019 |
| grass-clearing | 0.0% | 29% | 1.597 | 1.407 | 1.404 | −0.193 | −0.003 |
| grass-close | 39.6% | 61% | 2.546 | 1.957 | 1.990 | −0.557 | +0.032 |
| **Mean** | | | 2.001 | 1.631 | 1.635 | −0.366 | +0.003 |

## Validation

- No fixed camera switched during timing. All 14 adaptive images matched
  the selected fixed mode. The 100 m old-forest view bypassed deferred shading.
  Across all three tests, full-size depth matched on both comparison frames
  for every starting pose. Moving tests compare captures at the start pose.
- Each of nine pitch runs changed modes twice. Only the downward clearing
  view switched on the eastward path, once per round. All 21 changes used
  four-frame-old results. With five frames between requests, the change
  can trail a threshold crossing by roughly four to eight frames.
- The terrain graphics test covers three depth formats, opaque paving,
  stationary sampling, camera cuts, resize, a skipped pass and caller-owned
  queries. An odd-sized viewport checks that moving across the terrain edge
  in both directions retains the previous mode between 12% and 20%.
- The separate 1280 × 720 crowd control rendered all 100,000 actors
  in ten draws with six million triangles. It measured 4.503 ms GPU,
  5.900 ms GPU p95 and 5.857 ms CPU render over six 64-frame rounds.
  This synthetic control has no adaptive terrain workload.

## Reproduction

The output includes per-frame timings, screenshots, depth and colour
differences, and `coverage.csv` with the last coverage (−1 when unknown),
the selected resolution, query submissions and ages of new results.

```bash
cmake --build build --target benchmark_render_wins test_terrain_grass_renderer benchmark_zombie_crowd -j6
./build/test_terrain_grass_renderer
mkdir -p build/benchmarks
dir=$(mktemp -d build/benchmarks/adaptive-ground-XXXXXXXX)
measure_adaptive_ground() {
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json tests/terrain_material_views.txt shaders "$@" \
    --1080p --water --distant-cache --building-appearance --world-shading-cache \
    --compare-adaptive-terrain
}
measure_adaptive_ground "$dir/fixed" 3 64 all
measure_adaptive_ground "$dir/walk" 3 240 grass- --terrain-walk
measure_adaptive_ground "$dir/sweep" 3 180 grass- --terrain-sweep
./build/benchmark_zombie_crowd assets/zombies/models "$dir/crowd"
.venv/bin/python tools/summarize_render_benchmark.py "$dir/crowd"
```
