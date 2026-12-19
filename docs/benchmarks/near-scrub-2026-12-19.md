# Close scrub in Gödöllő · 19 December 2026

The [mapped plants layer](../../assets/crops/README.md#mapped-plant-cover)
uses depth-first daytime scrub by default with `--crops`. Add
`--no-fast-scrub` to force the original shader. Both modes use the same
shrub atlas, three cards within 35 m of each block and the same bush
positions. Both also work with `--scrub-clumps`.

In unrestricted daylight the live renderer submits the shrub card batch
twice when it contains nearby bushes. A [mask shader](../../shaders/scrub_depth.frag)
samples alpha and writes depth only. The colour pass tests for equal depth
and keeps the alpha test for intersections. It skips lights known to be
inactive in daylight. Both passes use the same vertex shader, camera, UVs,
threshold and index ranges. The renderer restores colour writes, depth
writes and the camera's conventional or reversed depth test. Distant-only
batches use a single daylight draw. Night, restricted forest views, muzzle
flashes and explosions retain the original rendering path.

## Verification on master

The Release build on the Radeon 660M with Mesa 24.2.8 repeated the
1080p comparisons below after integration. The full map contained
20 farm fields and 19 mapped cover features. Each scrub trial started
with one full-resolution warmup frame to clear the adaptive terrain
history, then used adaptive shading for the rest of warmup and timing.
The table gives median round means in GPU milliseconds per frame.

| Camera | Original | Default |
| --- | ---: | ---: |
| Close | 3.046 | 2.335 |
| Looking down | 2.639 | 2.023 |
| Interior | 3.318 | 2.848 |
| Bank | 2.829 | 2.355 |
| Level | 4.634 | 4.014 |
| Moving from close | 2.524 | 2.111 |
| Moving from interior | 3.167 | 2.903 |
| Moving from bank | 3.158 | 2.617 |

The default used less GPU time in all 42 paired rounds. All 62
starting-pose RGB and depth comparisons matched, including the 23
control views with clumps enabled. The separate open-area control
submitted all 100,000 zombies in ten draws per frame at 1280 × 720.
Its median round mean was 4.559 ms GPU and its p95 was 5.972 ms.
This control has no plant layer.

The standalone viewer also replayed 240 fixed steps from the stream
spawn below with `--crops`, without distant clumps or zombies. Each
shader ran twice in separate processes. The first pair of final 1080p
screenshots differed by at most three channel levels out of 255. The
two runs with the original shader also differed by up to three levels.
In the second pair every difference was within the compass area and
at most one level. These screenshots include the HUD.

The 10, 15 and 20 m vegetation cache comparisons matched live colour
and depth at refresh and reuse across 14 views. The cache activated
at the street facing the hedge and in both forest interiors. The other
views used the live fallback.

The following sections document the original snapshot experiments.

## Isolating the cost

The original close view contains 373 nearby shrubs. The first draw adds
one submission, raising the submitted shrub triangle count from 2,238 to
4,476. Only surviving leaf pixels need the full colour calculation when
the GPU can reject depth failures early. The timings measure whole frames.
They do not count fragment shader invocations.

A preliminary four-round check held the terrain colour resolution constant
on the [cover-only map](plant-cover-2026-12-18.md#reproduce). The close view
went from 2.710 ms without plants to 3.018 ms with original cards at full
resolution. At half resolution it went from 1.789 to 3.082 ms. Visible
ground coverage falls from 64% to 17% with the bushes present. A cold
adaptive run therefore selects different terrain resolutions in those two
scenes. All subsequent comparisons keep the plants enabled and use the same
adaptive settings in both modes.

The existing daylight colour shader alone saved 0.29 ms in that view.
Another variant skipped the forest visibility branch. It saved about
0.50 ms but changed a few RGB values by one level. Precomputing four
front-to-back orders for the cards cost an extra 0.09 ms at the bank.
The retained path uses the original card order and keeps the normal
visibility and mask checks for colour.

## Snapshot renderer timings at 1080p

Release build on an AMD Radeon 660M with Mesa 24.2.8. The complete map
uses water, adaptive terrain colour, terrain horizon, adaptive scenery,
sky, building appearance, world shading cache and the 1 km distant cache.
Ground fog, the stationary vegetation cache and distant clumps were off.
The harness alternates which mode runs first. Each mode warms up for 60
frames. Fixed views use six rounds of 96 measured frames each. Moving
views use four rounds of 240 frames, moving east at 4 m/s on a 60 Hz
timeline. These are renderer timings without simulation or presentation.

GPU values are median round means in milliseconds. Changes use unrounded
times. The p95 column pools individual frames.

| Camera | Original | Fast | Change | GPU p95 original → fast |
| --- | ---: | ---: | ---: | ---: |
| Close | 3.033 | 2.322 | −0.711 | 3.126 → 2.350 |
| Looking down | 2.690 | 1.988 | −0.702 | 2.780 → 2.047 |
| Interior | 3.348 | 2.828 | −0.521 | 3.394 → 2.874 |
| Bank | 2.827 | 2.356 | −0.471 | 3.012 → 2.526 |
| Level | 4.656 | 4.032 | −0.624 | 6.141 → 5.641 |
| Moving from close | 2.533 | 2.133 | −0.400 | 3.147 → 2.468 |
| Moving from interior | 3.207 | 2.906 | −0.301 | 3.551 → 3.274 |
| Moving from bank | 3.231 | 2.665 | −0.566 | 3.595 → 2.904 |

The optimized path cost less GPU time in all 42 paired rounds. The
half-resolution share was identical in the two modes for each fixed view.
The original close view stayed full resolution. The moving pass starting
there used half resolution about 88% of the time in both modes.

## First-person replay

These are elapsed milliseconds per frame, including player updates, physics
and rendering. Each route ran in original, fast, fast, original order. The
viewer used a fixed 60 Hz simulation, a frozen 13:00 sky, no changing
weather, audio, birds or dogs, and the same distant clumps in both modes.
Each run comprised 120 settling frames and four blocks of 120 frames.
The first 24 frames in each block were excluded. The table averages the
eight timed blocks per mode per route. The viewer waits for GPU completion
at the boundaries of each measured block.

| Route | Timed distance per run | Original | Fast | Reduction |
| --- | ---: | ---: | ---: | ---: |
| Walk by stream, no zombies | 15.39 m | 3.933 | 3.384 | 14.0% |
| Crowded turn, 100 zombies | 0.95 m | 4.040 | 3.829 | 5.2% |

The crowd surrounded the player. The second row mainly measures looking
around while blocked. Those runs also requested per-frame GPU profiles,
which missed some timestamps when the query queue filled. Both rows use
complete `WALK_BLOCK` wall times. Neither should be extrapolated to a
typical session across town.

## Visual checks

The comparison harness checks RGB and depth at the starting pose on
frames 0 and 3. All 62 pairs matched exactly across the fixed, moving
and control sets. The 23 control views enabled distant clumps in both
modes and included the forest interiors, 100 m cutoff, unrestricted
forest, aerial, clearing, street, hedges, reeds and night lighting.

The first pair of standalone stream walks matched at all eight pre-HUD
samples. In the reverse-order pair, both colour and depth checksums
differed across launches. Even two runs of the fast path differed. All
four crowded runs matched at the four available sample points.

To isolate the rendering change, a separate local viewer probe alternated
original, fast, original and fast at the **same simulation time** in one
process. It tested 36 stream poses, every 15 frames from frame 120 through
585 plus the four cache reuse samples. It read back RGB and depth before
the weapon and HUD. Depth matched throughout. At frame 195 the first
original draw used half-resolution terrain at 12.16% coverage. The next
three draws used full resolution at 11.99%. The first and second original
draws differed on 99,356 pixels by at most four levels, as did the first
original and fast draws. After this transition settled, 33 of 36 pairs
matched exactly. The other three differed at one pixel each, with a
maximum channel change of 23 out of 255. This probe was separate from the
timings. The launch-to-launch depth checksum variation remains unexplained.

The synthetic regression checks overlapping shrubs with 24-bit and 32-bit
conventional depth and reversed depth where supported. It exercises day,
night, explosion lighting and the distant-only path. The open-area
100,000-zombie control submitted every actor in ten draws per frame at
1280 × 720. Its GPU median round mean was 4.409 ms and its p95 was
5.924 ms across 384 frames. This control has no plant layer.

## Reproduce

Run from the repository root with a published map, water, prepared plants and
the usual tree and zombie assets. The two comparison flags together keep
distant clumps enabled on both sides.

```bash
cmake --build build --parallel 7 --target benchmark_render_wins benchmark_zombie_crowd godollo_viewer
mkdir -p build/benchmarks
dir=$(mktemp -d build/benchmarks/near-scrub-XXXXXXXX)
sed -n '1p;3p;4p' tests/scrub_near_views.txt > "$dir/walk.txt"
sed -n '7p' tests/cover_views.txt > "$dir/controls.txt"
sed -n '2p;7,10p' tests/terrain_material_views.txt >> "$dir/controls.txt"
sed -n '2p;4p;6p' tests/cover_views.txt >> "$dir/controls.txt"
cat tests/scrub_views.txt >> "$dir/controls.txt"
benchmark_near_scrub() {
  views=$1
  shift
  ./build/benchmark_render_wins output/godollo.glb output/trees.instances.json \
    output/osm/forest_patches.json "$views" shaders "$@" --compare-scrub-near \
    --water --1080p --distant-cache --building-appearance --world-shading-cache
}
benchmark_near_scrub tests/scrub_near_views.txt "$dir/fixed" 6 96 close-
benchmark_near_scrub "$dir/walk.txt" "$dir/walk" 4 240 close- --terrain-walk
benchmark_near_scrub "$dir/controls.txt" "$dir/checks" 1 16 all --compare-scrub-clumps
./build/benchmark_zombie_crowd assets/zombies/models "$dir/crowd"
.venv/bin/python tools/summarize_render_benchmark.py "$dir/fixed"
.venv/bin/python tools/summarize_render_benchmark.py "$dir/walk"
```

The [first-person walk](../BENCHMARKS.md#first-person-gameplay-walk) uses
a clean copy of the executable. The two modes share the distant clumps.

```bash
cp build/godollo_viewer "$dir/"
for mode in original-1 fast-1 fast-2 original-2; do
  set --
  case "$mode" in original-*) set -- --no-fast-scrub ;; esac
  for route in stream crowd; do
    target="$dir/$route-$mode"
    if [ "$route" = stream ]; then
      args=(--spawn 303.76 1873.19 --benchmark-walk 35 --no-zombies)
    else
      args=(--spawn 1778.721 -2855.117 --benchmark-walk -60 --zombie-count 100
            --zombie-radius 100 --frame-profile "$target.csv")
    fi
    "$dir/godollo_viewer" output/godollo.glb --hidden --fixed-step --frames 600 \
      --windowed --resolution 1920x1080 --terrain-material adaptive --scrub-clumps \
      --time-of-day 13 --day-length 0 --no-weather --no-audio --no-birds --no-dogs \
      --distant-scene-cache --doodad-save "$target.json" --window-save "$target.sav" \
      "${args[@]}" "$@" > "$target.log" 2>&1 || exit 1
  done
done
```
