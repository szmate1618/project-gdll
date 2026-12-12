# Can we reuse one image per distant object?

**Keep images for groups of scenery.** An image per building was too
expensive even with a perfect cache hit rate. The most useful version
stored a screen-aligned image of each distant 512 m group with a small
depth value in every pixel. Depth let the renderer move the image of
a nearby roof farther across the screen than the hillside behind it.
This made longer reuse practical.

The [compact test](#compact-screen-space-prototype) gives image errors,
frame costs and cold-start results. The [proposed policy](#policy-i-would-try-in-the-game)
lists the parameters. This feasibility study predates the [in-game atlas](../DISTANT_SCENE_CACHE.md#texture-atlas).
The [follow-up experiment](atlas-hierarchy-2026-12-12.md) varies the size
of each group and tests SIMD visibility with and without a scenery cache.

## Gameplay result

The compact version reduced mean frame time by **7.9% at 540p** and
**3.0% at 1080p** on a crowded street. It beat the current cache in
all 24 matched blocks at both resolutions. Its lead over a wider single
image was smaller, 1.25% and 0.63% respectively. The clearest additional
benefit at 540p was fewer expensive GPU frames. The main weakness was
straight-line travel toward a clear skyline.

| Profile | Scenery | Game ms | CPU render ms | GPU p95 ms | GPU p99 ms |
| --- | --- | ---: | ---: | ---: | ---: |
| 960×540, 250 m | Current | 3.628 | 1.196 | 4.211 | 6.504 |
| | Wide | 3.383 | 0.947 | 3.944 | 6.314 |
| | Packed images alone | 3.682 | 1.262 | 3.580 | 3.927 |
| | Compact with less selection and drawing | **3.341** | **0.912** | **3.526** | **3.801** |
| 1920×1080, 1 km | Current | 8.852 | 2.031 | 11.385 | 13.054 |
| | Wide | 8.643 | 1.544 | 11.230 | 12.375 |
| | Packed images alone | 8.651 | 1.854 | 11.209 | 12.219 |
| | Compact with less selection and drawing | **8.589** | **1.527** | **10.116** | **11.975** |

At 540p, using packed images alone actually increased mean frame time.
Avoiding work on already cached scenery made the difference. Both packed
variants showed the same number of images and refreshed the same number
of groups. The compact version beat Wide in 17 of 24 blocks at 540p and
19 of 24 at 1080p. Given the small margins, I would repeat the comparison
on more routes and another GPU before changing defaults.

The standalone viewer ran the [gameplay walk](../BENCHMARKS.md#first-person-gameplay-walk)
using copies of the multiplayer and viewer graphics settings. Each
profile used four 3,000-frame launches at fixed 60 Hz with the water
layer, 100 nearby zombies, frozen noon and audio off. Launches rotated
the four variants over identical input. After 120 settling frames,
each two-second block started with empty caches and 24 warm-up frames.
That left 2,304 timed frames per variant. All matched blocks agreed
on final camera position, distance travelled and mean visible actor
count. The walk covered only 7.28 m during the timed intervals.

Game ms is mean completed wall time including a GPU completion boundary.
CPU render time overlaps GPU work. GPU percentiles describe GPU time
alone. Across 2,304 frames at 540p, Current refreshed the entire view
553 times and Wide 192 times. Compact displayed 235,332 group images
and redrew 475 of them, about one redraw every five frames. The
corresponding 1080p counts were 601 full captures, 192 wide captures,
212,577 displayed images and 398 group redraws. These figures exclude
the initial fills in the warm-up frames.

## What is the wider image?

The [wide experiment](scenery-layers-2026-12-12.md#renderer-comparison)
draws scenery just outside the edges of the screen. A 960×540 view
gets a 1200×648 capture, adding 120 pixels on each side and 54 above
and below. As you turn, that extra view slides into frame. The camera
keeps its normal field of view and apparent detail. The background
still has one depth for all objects.

Wide refreshes when a screen corner leaves the saved image, the image
reaches 200 ms, or the estimated travel at the cutoff exceeds one pixel.
It changes both coverage and timing. It uses 50% more capture storage
than the current rectangle. For a walking turn at 540p it cut full
redraws from 30 to 12 in 120 measured frames. During sideways travel at
24 m/s it increased them from 10 to 60. Raising the travel limit to
three pixels in a separate run reduced sideways cost from 1.178 to
0.799 ms but increased large color differences from 1.50% to 2.11%.
This is why the walking result alone is insufficient to pick a default.

## What counts as a refresh?

Imagine looking at a block of houses, turning away, then looking back
from the same spot. The houses show the same faces. Keep the image taken
on the first visit and project it into the new view every frame. Walking
sideways can reveal a wall that was hidden behind the corner. At that
point draw the block again from the new eye position.

A **tile** is the part of a shared texture that holds one such image.
A **tile refresh** redraws the original geometry into that part of the
texture. Drawing a saved image on screen costs much less than refreshing
it. In the 512 m skyline turn, the prototype displayed 131 tiles per
frame and refreshed about one. The [current cache](../DISTANT_SCENE_CACHE.md)
redrew its entire image every fourth frame on the same path.

The technique is called a dynamic impostor. The tests use a single
recent view per group. No offline views or map changes are required.
See the [survey of image-based rendering techniques](https://www.cg.tuwien.ac.at/research/publications/2005/jeschke-05-ISTAR/jeschke-05-ISTAR-Paper.pdf#page=13)
for the background on grouping and image reuse. The timings and
parameter choices below come from this renderer.

## Individual buildings

The [building renderer](../../src/building_renderer.cpp) already draws
many roofs and walls together. The test divided the same 562,322
triangles into smaller units using the [existing batches](../../src/building_batch.cpp).
There were 10,235 building-sized units, averaging only 55 triangles each.
Parts in different 128 m parent cells can form separate units even if
they belong to the same house. Group counts below are for one view.

| Clear skyline, stationary, 250 m cutoff | Visible images | First frame, ms | Warm frame, ms |
| --- | ---: | ---: | ---: |
| Fully live | 0 | 2.52 | 1.541 |
| Current cache | 1 | 4.25 | 0.667 |
| Individual buildings | 4,627 | 11.81 | 1.295 |
| Buildings in 32 m cells | 3,236 | 10.73 | 1.253 |
| Buildings in 64 m cells | 1,323 | 5.93 | 1.222 |
| Buildings in 128 m cells | 439 | 5.03 | 1.181 |

This test filled every image immediately. First-frame medians include a
GPU wait and can include driver warm-up. All building images were hits
during the timed stationary frames. The renderer still had to select
and draw the rest of the map.

In the walking skyline turn, removing eligible distant buildings entirely
cost 1.051 ms versus 0.731 ms for the current cache. Removing buildings
can also expose geometry behind them, so this is a diagnostic only.
With a 32-image budget, individual buildings cost 1.962 ms and left
2,675 visible units per frame drawing their original geometry. A second
cache of 128 m building images inside the current capture cost 0.724 ms.
That small difference disappeared during sideways travel.

## Caching whole groups of scenery

The next version grouped complete building batches, terrain and road
chunks, other eligible static scenery and 32,988 mapped trees by the
centre of their bounds. The 247 forest patches kept separate images
because each switches between detailed trees and a distant volume.
The cell size is a grouping rule. A road or building can extend past a
cell edge. A group stays live whenever **any part of its bounds**
crosses the near cutoff or needs close detail. Larger cells therefore
leave more nearby geometry live. This also affects image quality.

Each entry below is completed milliseconds per frame at 960×540 with a
250 m cutoff. The last column gives the GPU 95th percentile for the
current cache and the 512 m atlas, in that order.

| Camera path | Current | 128 m | 256 m | 512 m | GPU p95, ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Street, still | 0.940 | 1.019 | 0.949 | 0.926 | 1.56 → 0.86 |
| Street, walk and turn | 1.146 | 1.186 | 1.135 | 1.073 | 1.63 → 1.05 |
| Street, turn in place at 180°/s | 1.254 | 1.170 | 1.102 | 1.082 | 1.56 → 1.17 |
| Street, look left and right | 1.180 | 1.141 | 1.081 | 1.029 | 1.69 → 0.98 |
| Skyline, still | 0.658 | 0.746 | 0.672 | 0.634 | 1.42 → 0.58 |
| Skyline, walk and turn | 0.715 | 0.771 | 0.695 | 0.656 | 1.38 → 0.66 |
| Skyline, turn in place at 180°/s | 0.869 | 0.763 | 0.711 | 0.722 | 1.36 → 0.76 |
| Skyline, sideways at 24 m/s | 0.658 | 0.790 | 0.730 | 0.705 | 1.40 → 0.76 |

The clearest benefit is a reduction in expensive frames during turns.
Sideways travel illustrates the tradeoff. On that path the current
cache refreshed only once every 12 frames. With 512 m groups the atlas
spent more time per frame on average but roughly halved the GPU p95.
Updating 0.83 tiles each frame cost more than updating 2.07 during the
fast turn. The former rewrote 27,136 texels per frame and the latter
only 5,923. A tile count alone is a poor measure of work.

## How close is close enough?

The table gives the percentage of pixels where any RGB channel differed
by more than 32 out of 255 from a live render of the same pose. Smaller
is better. The elevated skyline has no haze and exposes far more detail
than the street. These averages measure individual frames. They miss
some of the flicker and popping that can matter more in motion.

| Skyline | Current | 128 m | 256 m | 512 m |
| --- | ---: | ---: | ---: | ---: |
| Still | 0.75% | 1.97% | 2.14% | 2.42% |
| Walk and turn | 2.47% | 1.82% | 2.02% | 2.01% |
| Turn at 180°/s | 2.17% | 1.39% | 1.24% | 0.90% |
| Sideways at 24 m/s | 4.49% | 2.12% | 2.30% | 2.53% |

The atlas softened roofs and fine treetops even when the camera was
stationary. In motion it covered the newly visible edges of the screen
and reduced the sliding of distant objects. Depth helps overlapping
images but cannot reconstruct a newly exposed wall or guarantee a
seamless join between road and terrain. Nearby buildings hid most of
the differences in the street view.

## What triggers a new view?

The original atlas uses one flat rectangle for each image. Depth from
the image decides which surface wins at a pixel. It does nothing to move
the image of a window relative to the image of the wall behind it. The
refresh heuristic estimates this remaining error.

Let `z0` and `z1` be the nearest and farthest depths of the eight box
corners in the capture camera. Put the rectangle at their harmonic mean
`P`. This puts its inverse depth halfway between the extremes. Measure
movement from the eye **at the last capture of this group**. Let `a` be
the signed distance forward along the capture axis, `s` the remaining
sideways distance, `m` the largest radius in the image plane at unit
depth and `f` the focal length in scene pixels.

```text
f = height / (2 tan(vertical FOV / 2))
P = 2 z0 z1 / (z0 + z1)
E = f (s + |a| m) max(1/(z0-a) - 1/(P-a), 1/(P-a) - 1/(z1-a))
```

**The pixel target is fixed. The amount of movement it permits varies.**
At 540p and a 60° vertical field of view, a 20 m deep building centred
500 m away takes about 80 m of sideways travel to reach 1.5 pixels.
An independent 8° change in the eye-to-building direction triggers first,
at about 70 m. A 128 m deep group at the same distance takes just 12 m.
At 1080p the pixel threshold is reached in half the distance. Turning
in place changes neither distance. Newly visible groups may need their
first capture. A narrower field of view raises `f`. Scopes should bypass
these images.

The estimate can understate displacement near a wide screen's edges.
I tested scaling it by the square of the secant of the angle off the
screen centre, capped at the corner angle. I also projected the near and
far endpoints of five rays through each image. In a separate sideways
run the two changes increased refreshes from 0.88 per frame to 1.32 and
1.59, respectively. Both reduced large pixel differences from 2.53% to
2.51%. I would keep the cheaper estimate. No variant guarantees a bound
when movement reveals a previously hidden surface. See the [layered
impostor error analysis](https://www.cg.tuwien.ac.at/research/publications/2002/TR-186-2-02-04/)
for related geometry.

For the original 512 m rectangles, sideways travel gave the following
tradeoff. The angle and pixel limits changed together.

| Refresh at either threshold | Redraws per frame | ms | Large differences |
| --- | ---: | ---: | ---: |
| 0.5 px or 4° | 2.8 | 0.849 | 2.46% |
| 1.5 px or 8° | 0.9 | 0.730 | 2.53% |
| 3 px or 12° | 0.4 | 0.684 | 2.72% |

With static lighting, expiring every image after one second increased
updates from 0.9 to 2.3 per frame. A four-image budget left four groups
per frame drawing directly during the ±60° sweep. Cutting image density
to 75% increased sideways differences to 2.84% for a 0.007 ms saving.

## Using depth to move pixels

The second prototype makes each saved image a **screen-space impostor**.
Project the group's bounds with the camera that sees it, keep the full
rectangle even when part of it is offscreen, and align its texels to the
scene's pixel grid. The camera can now look in a different direction
without losing the parts of a building outside the original viewport.
Very oblique groups use a camera aimed at the group. A 256-texel cap on
each dimension limits detail on large nearby groups.

For each covered screen pixel, start with the point on the proxy plane.
Read its saved depth and intersect today's viewing ray with a plane at
that depth. Look up color and depth again at that corrected position.
If the correction lands in empty space, keep the original valid sample.
Transform its depth into the current camera and write `gl_FragDepth` so
other impostors, live geometry and actors can pass in front or behind.
This only happens in the camera pass. Shadows keep their usual geometry.

In capture coordinates, `u` is the ray's horizontal and vertical slope
at the proxy, `d` is eye movement parallel to the capture plane and `q`
is the sampled inverse depth. The corrected slope is
`u + (d − a u) × (P q − 1) / (P − a)`. For a stationary eye it reduces
to `u` at every depth. One correction handles smooth surfaces well.
At a silhouette the first sample may belong to a different object.
There is no way to retrieve a surface missing from the saved image.

I let the **uncorrected** motion estimate reach 6 px in these tests.
The large-difference metric still compares actual output with live
rendering. The 6 px threshold describes when to refresh the source
image. It does not specify the final pixel error.

| 512 m groups, sideways at 24 m/s | ms | Large differences |
| --- | ---: | ---: |
| Group-facing, original 1.5 px rule | 0.733 | 2.53% |
| Group-facing, 6 px, depth for overlap only | 0.671 | 3.11% |
| Group-facing, one depth correction | 0.694 | 2.57% |
| Group-facing, two corrections | 0.717 | 2.57% |
| Screen-aligned, depth for overlap only | 0.676 | 2.62% |
| Screen-aligned, one correction | **0.695** | **1.94%** |
| Same, with a second image behind the buildings | 0.822 | 2.00% |

### Other ways to store or apply depth

- **A second surface.** I captured ground, roads and railways separately
  from buildings and foliage, each with its own color and depth. This
  gives genuine background behind a roof or tree. Both images still
  have sampling errors at their boundaries, and a second building behind
  the first stays hidden. This doubled nominal atlas storage to 64 MiB.
  The extra pass did not pay for itself on the tested views.
- **A displaced grid.** I sampled depth at the vertices of an 8×8 or
  16×16 grid and warped the triangles forward. A first version warped
  texture coordinates even at rest. Projecting the texture from the
  capture camera fixed that. On the follow-up sideways run, the corrected
  8×8 grid with hardware depth cost 0.653 ms with 2.27% large differences.
  Sampling depth per pixel gave 0.702 ms and 2.08%. The 16×16 grid with
  per-pixel depth reached 0.736 ms and 1.99%. Triangles can stretch
  across a skyline discontinuity.
- **Earlier depth rejection.** Drawing after live scenery and bounding
  the nearest possible depth with `GL_ARB_conservative_depth` allowed
  the GPU to reject hidden fragments. Against the same late draw without
  that bound, the sideways run went from 0.674 to 0.685 ms. Forward
  travel went from 0.855 to 0.832 ms. There was no consistent win.
- **Depth in alpha.** Once opaque and masked materials have passed
  their visibility tests, an empty pixel needs only one code. Store RGB
  and map inverse depth between this group's far and near limits to
  alpha values 1 through 255. Zero means empty. Sample the resulting
  RGBA8 texture at the nearest texel to avoid mixing unrelated depths.
  Reconstruct current reversed FP32 depth for the camera. This preserves
  full depth precision during capture but quantizes the saved result.
  The sideways test cost 0.656 ms with 1.80% large differences versus
  0.700 ms and 1.94% for separate depth and bilinear color. Filtering
  changed too, so this test cannot attribute the gain to packing alone.
- **Extra edge information.** I spent one bit distinguishing actual
  samples from depth and color copied into transparent neighbors. A
  copied depth could guide a lookup but only a real hit supplied a
  surface. This let color filtering use a one-texel border. The same
  run cost 0.690 ms with 1.91% large differences. I kept nearest sampling
  for the compact experiment. Check shimmer in motion before adopting it.

## Compact screen-space prototype

The final test kept one **2048×2048 RGBA8 atlas** (16 MiB) and a
**1024×512 temporary color and depth target** (4 MiB). Each frame up
to eight groups render into separate 256×256 slots on that target.
One instanced draw packs the changed rectangles into the atlas. Another
draw projects the visible images. A single shared texture suits the
variable image sizes and lets all groups use the same draw. I did not
time separate texture objects. Arrays by size class could also work.

Nominal texture storage is 20 MiB at either resolution. This excludes
metadata, driver overhead and the scene framebuffer. The original atlas
used 32 MiB for one layer. The current single image uses 3.96 MiB at
540p and 15.82 MiB at 1080p. The wide image uses 5.93 and 23.73 MiB.
The benchmark process keeps resources for several variants, so these
figures describe each design separately.

The compact version crops unused padding before drawing, removes cached
trees before sorting the live ones, limits building selection to a radius
covering uncached groups, and submits whole selected terrain and road
chunks together as the current cache does. Changing the order of road
triangles can affect exact depth ties. The following comparison includes
all four optimizations. A separate packed control in the gameplay walk
omits them.

| Clear skyline | Current ms | Wide ms | Compact ms | Current GPU p95 → compact | Large differences, current → compact |
| --- | ---: | ---: | ---: | ---: | ---: |
| 540p, still | 0.657 | 0.674 | 0.628 | 1.42 → 0.57 | 0.75% → 1.43% |
| 540p, walk and turn | 0.735 | 0.606 | 0.663 | 1.36 → 0.66 | 2.47% → 2.12% |
| 540p, 180°/s turn | 0.902 | 0.840 | 0.698 | 1.41 → 0.74 | 2.17% → 0.78% |
| 540p, sideways | 0.646 | 1.160 | 0.625 | 1.39 → 0.64 | 4.49% → 1.80% |
| 540p, forward | 0.634 | 1.163 | 0.783 | 1.38 → 0.79 | 3.72% → 1.97% |
| 1080p, walk and turn | 3.238 | 3.008 | 3.091 | 5.26 → 5.39 | 0.45% → 0.44% |
| 1080p, 180°/s turn | 3.973 | 3.554 | 3.381 | 5.81 → 5.60 | 0.05% → 0.17% |
| 1080p, sideways | 3.484 | 3.901 | 3.684 | 4.24 → 4.01 | 0.61% → 0.29% |
| 1080p, forward | 3.309 | 3.746 | 3.453 | 4.66 → 3.25 | 0.79% → 0.47% |

**Cold starts matter.** Including the first 24 frames in the 540p
sideways run changes the comparison to 0.664 ms current and 0.670 ms
compact. For the fast turn the corresponding means are 0.937 and
0.740 ms. Cold images cost time even when updates are spread over
multiple frames. A teleport or a rapid change of lighting can expose
the same problem.

**Smaller groups can improve detail.** The 256 m compact variant cut
large differences to 0.55% stationary and 1.29% sideways at 540p. On the
fast turn, 24 groups per frame still needed their original geometry on
average under the same eight-image limit. That figure was below one
for 512 m. The 256 m variant took 0.748 ms on the fast turn and 0.700 ms
on the forward run. Smaller groups can be useful on deep, prominent
blocks. The measurements compare fixed sizes across the map.

**Frame-to-frame errors.** On 72 consecutive frame pairs per path I
subtracted the change in the live render from the change in each cached
render at the same pixel. At 540p the share of pixels with a residual
over 32 in any channel fell from 2.60% to 1.03% sideways, from 1.35% to
0.58% forward and from 3.78% to 1.43% on the fast turn. Walking while
turning went the other way, from 3.42% to 3.70%. This test can detect
inconsistent motion but cannot tell how distracting it looks.

## Policy I would try in the game

These are starting values for this map and GPU. A different building
distribution, camera or cost of issuing draw calls can move the optimum.

| Decision | Tested compact policy |
| --- | --- |
| Eligibility | Static opaque and masked scenery. Use complete 512 m groups with the existing near cutoff. Keep detailed forest trees live and cache distant forest volumes per patch. |
| Representation | One current image per group. Project all eight corners, align to screen pixels within 60° of the view axis, otherwise aim at the group. Start at one texel per scene pixel. Clamp each dimension to 256 and leave one guard texel inside each edge. |
| Movement | Request a refresh at 6 px estimated displacement before correction or 8° change in the eye-to-group direction. Also request one if the distance ratio at capture versus now leaves 0.67–1.30. Look direction alone does not age an image. |
| Deadline | A missing image, more than 2.5× the motion or angle limit, or more than 1.6× magnification requires fresh geometry. Draw the original group if its refresh has to wait. Continue to show a valid old image while it is only slightly overdue. |
| Per-frame work | Prioritize required updates, then higher error, more triangles and more pixels on screen. Allow eight updates. Stop starting new ones at 131,072 reserved texels. This soft limit can overshoot by one tile. |
| Storage | Use a shared atlas with 256² pages. Each page serves one rectangular power-of-two size class, 8–256 per axis. Recycle the least recently seen page with no tile selected this frame. Fall back to live geometry on exhaustion. |

For production, retain the previous image until its replacement is
ready. Hand off a whole group in one frame. Use a little hysteresis
when returning to the cache near the cutoff. Charge updates for measured
capture time as well as texels. The tests used triangle counts and
projected size as proxies for cost. Only consider splitting a 512 m cell
if its projected depth range or size regularly forces a refresh or a
resolution clamp. Adaptive splitting and hysteresis remain untested.

Use explicit revisions for changes to geometry, materials, vegetation
detail, projection and lighting. Rebuild stale groups on demand and
bypass on scope entry, teleport or incompatible depth mode. Moving
surfaces, transparency, close interactions, rapidly changing weather,
shadows and actors need independent handling. Continuous wind and light
changes could eat the measured savings. The experiment froze daylight
and used no age deadline for unchanged content. Applying the same rule
to animated water or wind would leave a visibly frozen surface.

## Measurements and reproduction

All map runs used Release libraries from `5326f7d`, the local water
layer, mapped trees, runtime forests, reversed FP32 depth, a Radeon
660M and Mesa 24.2.8. The 540p profile uses a 250 m cutoff, no shadows
or ambient occlusion and skips the highest detail. The 1080p profile
uses 1 km, object shadows, ambient occlusion and highest detail. Compare
within a profile. No engine settings or game code changed.

The [map benchmark](../../tests/benchmark_distant_scene.cpp) supplied
the camera selection. The clear skyline starts at (−526.465, 65, 296.095)
with yaw −90° and pitch −8°. Walking and turning moves at 1.5 m/s along
the initial heading while yaw changes at 40°/s. The fast turn is pure
yaw at 180°/s. Sideways and forward move at 24 and 26 m/s respectively.
Simulation time advances by 1/60 s per frame. GPU timestamps were read
after a completion fence. Maps omit AI, physics, HUD and presentation.
Image readbacks run separately. The main 540p comparisons sample
frames 26, 31, …, 91 and 95. The frame-pair check and its 1080p
forward run sample every frame from 24 to 95.

Every timed block follows 24 warm-up frames. The building fill used
three rounds of 48 frames. The moving building tests used four of 120.
The first whole-scene comparison used three of 96. Threshold, extra
depth and packing tests used three of 120. The angle check and final
compact 540p test used four of 120. The compact 1080p tests used three
of 96. The order varied by round. Extra single rounds covered the forest
interiors, clearing, aerial, overview, shoreline and both old-forest
modes. These are coverage checks. The clipped 100 m forest bypassed
the atlas. The [open-area control](../BENCHMARKS.md#required-case-zombies-open-100k-v1)
retained all 100,000 actors, six million triangles, ten draws and
identical screenshots. Both renderers bypassed distant caching there.

Local experiment files are under
`build/benchmarks/runtime-impostors-IljbEDQJ/`. Open `compare.html`
for a sliding comparison at the same pose. The `screen/` directory
contains the compact prototype, `depth/` and `packed/` the depth
experiments, and `world/` the initial grouped atlas. The source archive
`experiment-source.zip` includes the reproduction instructions.
`measurements.zip` contains the CSV results. These scratch files are
outside version control.
