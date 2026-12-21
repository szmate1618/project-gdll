# Utility poles and distant balcony railings

On the Radeon 660M the two changes together cut town draw calls by 63% in
20 fixed views. The renderer spent about 64 µs less per frame submitting
town geometry in an isolated test. Completed frames improved by 0.029 ms in
the fixed views. Most of the saved work was in distant scenery refreshes.

## What changed

The map has 689 utility columns in 389 spatial batches. Each cell retains
its own visibility and shadow tests. The [shared index buffer](../../src/building_draw_buffer.cpp)
lets the [town renderer](../../src/building_renderer.cpp) issue consecutive
cells of the same material with one `glMultiDrawElements` call. Grey poles
and green HÉV masts stay separate. This costs a second GPU copy of the
eligible pole geometry. The original meshes remain available to other passes.

Balcony bars are holes and opaque stripes in a texture. At sufficiently
small mip levels, even the most opaque texel falls below the discard
threshold. Submitting that cell shades no visible pixels and breaks the
run of opaque walls and roofs on either side.

The [railing test](../../src/railing_visibility.cpp) reads the small end
of each eligible texture's mip chain once at load time. It checks every
coarser level too, with two alpha steps of margin. For each triangle it
inverts the UV mapping to bound the world distance covered by a texel.
The cell keeps the largest bound. At draw time it uses the nearest point
of the entire cell and the strongest magnification anywhere in the view,
with a further mip of slack. Scopes and widened scenery captures have
their own projection. Shadow maps and atlas tiles retain the normal draw.
The rule needs no map-specific cutoff distance or shader change.

I also tried combining masks and solids in a single shader. That brought
the mean town count to 20.25 draws but left the 20-view mean essentially
flat (2.510 to 2.513 ms) and cost about 4% in the street and facade views.
I dropped that version.

## Separating the two changes

Release, AMD Radeon 660M, Mesa 24.2.8, OpenGL 4.6, 1280 × 720.
A temporary build of the [map benchmark](../../tests/benchmark_render_wins.cpp)
loaded the pole layer and switched the two features independently in the
same process. It used the [20 outdoor views](../../tests/outdoor_views.txt),
full terrain material, building finishes, world shading cache, a 1 km
scenery cache and all shadow casters, with wind and ambient occlusion off.
Animation and cache time advanced at 60 Hz. Each mode ran four rounds
in rotating order with 24 warmup and 48 measured frames. Times include
waiting for the final frame to complete. Each column averages the median
for each view.

| Enabled | Town draws/frame | Scenery capture draws/frame | Town submission, µs/frame | Completed ms/frame |
|---|---:|---:|---:|---:|
| Neither | 71.60 | 118.61 | 140.4 | 2.4825 |
| Pole multi-draw | 61.00 | 86.98 | 133.9 | 2.4726 |
| Railing test | 36.85 | 35.19 | 84.7 | 2.4615 |
| Both | 26.25 | 3.55 | 76.0 | 2.4535 |

Capture counts include all scenery on refresh frames and zero on reuse
frames. Town submission came from a separate four-round measurement with
four warmup and eight measured frames. It timed `drawBuildingPrefix` and
`drawOpaqueTown`, including driver calls. A GPU drain before each timer
kept previously queued work outside the interval. This changes normal
CPU/GPU overlap, so the times cannot be subtracted from gameplay frame time.

The standard benchmark on the map alone omits poles. With adaptive terrain,
four rounds of 60 warmup and 80 measured frames, town calls fell from 60.30
to 25.55 and completed time went from 2.362 to 2.339 ms. All 20 screenshots
matched, as did visible counts and tree triangles.

## Viewer walks

I compared the Release viewer at `55f13f1f` with both changes, using separate
settings and saves. Both ran hidden at 1280 × 720 with ambient occlusion,
all shadow casters and the 1 km scenery cache. Each [walk](../../src/gameplay_walk.hpp)
used `--fixed-step --frames 1320 --day-length 0` at 1/60 s per step.
After 120 settling frames, ten blocks each had 24 warmup and 96 measured
frames. Each route ran twice per build in opposite launch orders.

The noon forest and street walks used 100 zombies within 150 m and audio
off. Their spawn X, Z and yaw were (2354.35, −1250.22, 180°) and
(−526.465, 296.095, −90°). [Gray–Scott Corridors](../../scenarios/gray-scott-corridors/scenario.toml)
used (−700, 300, −142.5°) at 13:00, with 63,000 zombie slots, 500 dogs
and OpenAL's null output.

Means over 20 measured blocks per build follow. Each pair shows the
baseline followed by both changes.

| Route | Town draws/frame | Scenery capture draws/frame | Completed ms/frame | Time change |
|---|---:|---:|---:|---:|
| Forest | 78.06 → 12.48 | 60.43 → 6.88 | 3.902 → 3.899 | −0.07% |
| Street | 129.38 → 70.36 | 38.45 → 3.79 | 3.150 → 3.166 | +0.50% |
| Gray–Scott Corridors | 89.89 → 33.82 | 27.63 → 2.82 | 4.361 → 4.387 | +0.58% |

The forest and street differences changed sign between launches. Gray–Scott
took about 0.025 ms longer in both orders. These runs show a substantial
reduction in submission work with no clear gameplay speedup. Crowds limited
travel in the timed blocks to roughly 3 m in the forest and 5 m on the street.
Gray–Scott covered 31 m.

The two builds matched on all 120 pre-HUD RGBA and depth sample pairs,
camera positions, travel, visible zombies and scenery refresh counts.
The final forest screenshots were identical. Street and Gray–Scott
screenshots with the HUD differed by at most one 8-bit channel step,
also seen between two launches of the baseline.

## Image and workload checks

All three feature combinations matched the control's RGB and float depth
in the 20 fixed views and ten additional poses. Two useful close-ups
were a balcony at eye (−499.54, 2.25, 198.67), yaw 129.95°, pitch −8.88°,
and a green mast at (117.86, 2.94, 18.21), yaw −110.56°, pitch 15.07°.
At seven sites I also compared both changes against neither for a full
turn in 15° steps plus four headings at each of 10° and 1° field of view.
All 448 day and night pairs matched, including night flashlight shadows.
The optional GPU scenery comparison agreed across CPU, GPU trees, GPU
buildings and both GPU paths on refresh and reuse at 12 daytime views.

The [open-area crowd control](../../tests/benchmark_zombie_crowd.cpp)
has no town geometry. All 100,000 actors rendered in ten draws with
six million triangles. Four launches per build each ran six rounds of
32 warmup and 64 measured frames. Median completed time was 4.509 versus
4.527 ms (+0.4%). The mean moved the other way, from 4.617 to 4.597 ms.
All four image pairs matched.
