# Distant scenery cache

New profiles and **Reset Graphics** use a single image at **1000 m**.
In the viewer and multiplayer client, open **F12 → Graphics → Distant scenery**
to select 250 m, 500 m, 750 m, 1000 m or Disabled. **Use texture atlas** switches
to [independent group images](#texture-atlas) at the same distance. Changes
apply immediately and persist in `userdata/settings.toml`. Older files without
`scenery_atlas` keep their saved distance, including Disabled, and use the single
image. No map generation or shared simulation changes are needed.

**F7** switches caching off or back on at 1000 m. It preserves the mode.
`--distant-scene-cache` selects 1000 m at startup. Both scopes render live.

## Single image

The viewer and multiplayer client use one RGBA8 texture with **adaptive
refresh**. Ordinary refreshes draw a screen-sized image from the current
camera and reuse the camera draw list. During sustained turns the renderer
can [aim a larger image ahead](#predicting-turns). Four vertices place the
image on a rectangle fixed to the capture camera at the **selected distance**.
The live camera projects those vertices and the fragment shader samples only
color. The rectangle covers the screen at capture time. Uncovered texels are
transparent. After opaque foreground draws, the renderer draws the sky and
then composites cached color over it only where scene depth is still clear.
The sky follows the current view and lighting even between refreshes.

For an ordinary capture the renderer projects the four corners of the rectangle into the
current view. At the usual 15 Hz deadline, it can reuse the image if each
corner has moved at most 14 scene pixels. A shift over 64 pixels or a corner
behind the camera triggers an immediate refresh even before the deadline.
The maximum reuse interval is 200 ms. The viewer's `--street-trial control`
restores the original fixed cadence and disables the other street optimizations.

Turning or moving can expose empty image margins until the next refresh. Camera
movement uses the rectangle's single proxy distance, so parallax is approximate.
The capture has its own depth renderbuffer for correct surface ordering within
the image. It uses reversed FP32 depth when the camera pass does, retaining the
precision needed by 1 mm terrain overlays; conventional modes use depth24.
Its depth is never sampled or written into the main scene.
Normally rendered actors and other foreground geometry always draw over it,
even when they would physically be behind distant cached scenery. These are
intentional approximation limits.

Static opaque/masked town geometry, trees and forest volumes whose complete
conservative bounds lie at least **the selected distance** from the refresh position enter the
capture. Bounds crossing that distance stay at full rate; complete building
batches share one decision. Translucent surfaces, movable panels, actors,
vehicles, props, effects, shadows and the HUD retain their normal cadence.
Views without distant static candidates bypass capture allocation and drawing.
The camera visibility list may represent a batch of fixed roofs, entrances,
balcony railings or distant walls with one source ID. The complete batch bounds
determine cache eligibility. Visible-object counters include the sources
selected for the current frame. During reuse this can exclude distant batches.

To check for distant work, the camera first retests the last qualifying chunk
against its current frustum, distance and any forest cutoff. A miss falls back
to the full search. When both passes share a selection, the refresh collects
nearby chunks for immediate reuse. Between captures, the foreground searches
within a horizontal radius of the capture origin and checks each candidate
in 3D. A moving player can therefore cross the distance threshold without a
chunk disappearing between captures. See the [visibility study](benchmarks/cached-visibility-2026-12-12.md).

### Reusing geometry tests

The foreground and same-view captures can reuse [frustum decisions](../src/frustum_cache.cpp)
for building batches and larger terrain or road indexes. A distant building
can skip the live pass only while it stays beyond both the capture's live
radius and the current eye's detail range. Zoom changes reset those limits.
Widened predictions use ordinary building and chunk traversal, leaving the
foreground history intact. Trees maintain a separate history for predictions.
The [walk comparison](benchmarks/frustum-reuse-2026-12-21.md) checks that the
same geometry reaches each pass. These limits say nothing about newly exposed
pixels, so the existing image validity and refresh rules still apply.

## Predicting turns

**Predict turns** is on by default for the adaptive single image. Use
`--no-predictive-scenery` to compare with ordinary adaptive refresh or
`--predictive-scenery` to override a saved preference. Neither switch changes
the cache distance or enables a disabled cache. The atlas has its own update policy.

On a refresh after two consecutive turns in the same direction, the
[cache](../src/distant_scene_cache.cpp) extrapolates yaw and pitch by up
to 83 ms. It keeps the actual eye position and focal length in pixels. An
extra 12.5% in width and 10% in height gives a 2160 × 1188 capture at 1080p,
about 24% more color and depth storage. Ordinary captures can use a
screen-sized portion of the same allocation to avoid resizing on turns.

The renderer halves the lead until all four corners of the live view fit
with a half-texel inset. Each subsequent frame checks coverage again,
including translation. A miss, 200 ms of age or more than one pixel of
travel at the proxy distance forces a refresh. Nearby terrain, trees and
buildings get their own live visibility query on a wide refresh. The
continuous tree culler keeps separate branch history for that capture.
Gameplay aim, foreground depth, shadow views and the cache split stay
anchored to actual camera positions.

Prediction requires a turn rate of 2–240 degrees per second. Travel at
6 m/s or more discards a wide capture and suspends prediction until speed
drops below 4.5 m/s. It needs the unrestricted outdoor terrain-horizon
path. Indoor occlusion, the old-forest view limit, foreground occlusion,
experimental GPU tree or building selection, the stationary vegetation
cache, immersion, active wet asphalt and lightning use ordinary captures.
The extra work on refresh frames can worsen slow frames even when fewer
refreshes raise throughput. [Queue limits](VIEWER.md#settings) are independent.

## Stationary vegetation

The standalone viewer has a separate experiment for dense woodland. Pass
`--vegetation-cache 10`, `15` or `20` to choose the foreground radius in
metres. Zero or omission disables it. It can coexist with the wide single
image. F7 and the graphics settings continue to control the wide cache.

At 10 m, a single rectangle would slide across nearby branches when walking
and would leave no depth to hide actors behind them. Instead the
[vegetation cache](../src/vegetation_cache.cpp) waits for an unchanged
camera and projection. The first frame always draws live. If at least
2,000 trees were submitted in that view, the next frame draws distant
trees, forest volumes and crop columns first. Each object's nearest point
on its bounding box must clear the radius. The wide cache keeps ownership
of everything beyond its own split.

A framebuffer blit saves the scene's RGBA8 colour and matching depth before
the foreground is drawn. Reuse restores both attachments. A 1920 × 1080
capture costs approximately 16 MiB. The ordinary depth test orders nearby
branches, terrain, moving actors and buildings against the saved vegetation.
The foreground tree query uses the smaller radius on reuse. A refresh
updates the image at 5 Hz or 15 Hz with active tree wind. The latter can
still make distant wind look stepped. The camera, wide cache origin and
radius, resolution and depth convention have to match for reuse.

Moving or turning returns to live drawing immediately. Close crop rows
already hide much of the view and suppress this extra pass. Scopes, night,
transient lights, beams that reach the cached vegetation, blast bends,
immersion, restricted forest range, camera occlusion, the atlas, the active
surface buffer and disabled tree culling also bypass it. This cache is
opt-in because copying two full-screen attachments can cost more than
drawing the plants, especially in open fields. See
[measurements and reproduction](benchmarks/crop-overdraw-2026-12-18.md).

## Live terrain and buildings

The viewer and multiplayer client use the opaque daylight terrain shader
for both the single-image capture and the live foreground. The first
opaque draw must be chunked, lit terrain without wall finishes or masks.
Flashlights and headlights work on this path. Forest clipping, interior
sun occlusion and point lights keep the general path.

The foreground can write terrain depth first, draw the opaque town and
tree cards, then apply colour only to terrain samples whose depth still matches.
This [default tree order](benchmarks/terrain-order-2026-12-18.md) leaves
forest columns after terrain. Both full-resolution terrain draws use
the same program, index buffer and selected ranges. The second draw
skips the visibility search. This preserves the first draw's priority at
equal depth, including where pavement touches the ground.

[Adaptive shading](benchmarks/adaptive-terrain-2026-12-19.md) counts the
samples that pass this second depth test. With enough visible ground,
the next frames shade the selected triangles in a separate half-size
target before writing foreground depth. The second camera draw then
reads filtered terrain colour. The distant capture stays unchanged.

This order is automatic with ground detail, scene culling and other
opaque draws when the single-image cache bounds the live terrain. It
also applies when all visible chunks are already close enough to skip
the capture. A restricted view or an early opaque crowd keeps a single
full-size ground draw. With the cache disabled or the atlas selected, the
existing large-water test still decides whether to defer terrain.

When early zombies cover an estimated fraction below 10%, that single
camera draw can still use [adaptive colour](benchmarks/gameplay-rendering-2026-12-19.md).
The query counts ground passing the actor depth test before later roads
and buildings. This measures the work of the direct draw. At higher actor
coverage the renderer skips the query and uses full resolution. Explicit
terrain order overrides still take precedence.

On that full-resolution path and on eligible uncached views, the
[grouped tree depth pass](benchmarks/terrain-behind-trees-2026-12-26.md)
can run before the terrain. The depth bias leaves the original colour
draws in charge of ties. Both tree draws use the same camera selection
and wind. Adaptive single-pass terrain keeps measuring ground before
trees so the resolution thresholds still see the same inputs.

Generated maps group most buildings before the roads. The live daylight
pass shades this run without ground detail or water calculations. The
run stops at the first ground or water material, so interleaved meshes
retain their original order. Wall finishes, alpha masks, sidedness and
lighting still apply. The capture schedule and live distance are unchanged.

## Terrain horizon

When a visible distant terrain chunk guarantees a cache pass, the renderer
waits to see whether it needs a new capture before selecting buildings.
On reuse it skips groups of static buildings wholly outside the horizontal
cache radius around the **last capture position**. Batches crossing the
boundary still go through the ordinary three-dimensional check. This
distance test works even when the terrain cannot supply a horizon.

A refresh uses the capture camera. It ignores ridges in the live foreground because
the camera can move between captures and expose the landscape behind them.
Sampling starts one maximum horizontal terrain chunk diagonal beyond the
selected distance. Even a chunk extending back toward the camera at that
point is part of the distant pass.

The test needs two samples in each angular interval across the whole batch.
The first puts even the lowest sightline above the highest possible terrain.
The second puts even the highest sightline below the lowest possible terrain,
before reaching the nearest part of the batch. Together they prove a
crossing of the continuous terrain inside the captured image. This also
handles rays that enter the distant region already below the terrain.

Water changes the surface between the original height samples. A creek
can run below all four corners of a cell. The loader preserves the original
grid dimensions and the renderer checks which pairs of triangles remain.
It counts cells missing either triangle in a summed-area table, so checking
a rectangle takes four lookups. Each angular interval must have intact
ground across both samples **and the whole strip between them**. A cut
breaks the proof. A later valley and ridge can establish a new crossing
on the far bank, even when the camera is beside the water. The renderer
uses no assumed creek depth or water level.

Indoor occlusion and clipped forest views keep their ordinary selection
path. Use `--no-terrain-horizon` to disable both the ridge and distance
shortcuts for comparison. The [layering study](benchmarks/scenery-layers-2026-12-12.md)
compares building selection, wider captures and two distance bands.
The [runtime impostor study](benchmarks/runtime-impostors-2026-12-12.md)
tests storing one image per building or scenery group and refreshing it
when movement reveals a different view. Both studies used experimental
renderers outside the game.

## Foreground occlusion on refresh

Foreground occlusion is off by default at every cache distance in the viewer
and multiplayer client. With the single-image cache enabled, pass
`--scenery-occlusion` to enable the mask and its chunk-search shortcuts.
The mask requires a complete terrain grid. It stays off on water-patched
maps, in scopes, during indoor occlusion and in restricted forest views.
The switch does not enable the cache or change saved preferences.

The renderer queries its existing spatial index for nearby opaque building
geometry within 96 m and updates the neighborhood after 8 m of travel.
It pairs actual triangles across a shared diagonal and combines coplanar
rectangles only along complete shared sides. Movable, masked, translucent,
one-sided building faces and walls near a detail transition cannot become
blockers. Roof triangles and the validated terrain grid use their real
transformed vertices. Ground triangles must face the entire eye region.

A refresh builds a 240 × 135 tile mask on the fixed background rectangle.
Each face must cover an entire tile from every eye position in a box
extending 25 cm from the capture position on each world axis. For each
inward edge, the renderer finds the most restrictive projected slope over
the eight corners of that box. It combines separate faces only after each
one has passed this test. Camera rotation reprojects the same background
plane. Leaving the box, changing projection or losing the outdoor proof
forces a fresh capture before any missing color could be displayed.

A summed-area table counts open tiles inside the projected bounds of each
candidate, expanded by two scene pixels. The renderer skips offscreen
building bounds before projecting their faces. It writes covered scanline
spans into 64-bit words. A lookup gives the eight horizontal prefix counts
for one byte, so the renderer can build eight table entries together. All
32,400 tiles fit in a 16-bit count. The camera BVH can reject a whole
distant node only when all its contents are eligible for the background.
Individual building ranges and terrain, road and other static chunks use
the same coverage test. Actors, vegetation and shadow passes retain their
existing visibility paths. There is no depth readback. The adaptive stage
skips empty neighborhoods and stops retrying weak building coverage until
the view turns or the neighborhood changes.

On a refresh with foreground coverage, both town passes use the capture
camera. The renderer splits opaque sources before sorting, using the full
bounds of any batch they submit. It queries each map-wide mesh once and
keeps the near chunks for the foreground draw in that frame. On subsequent
frames the foreground queries the current frustum within a cube around the
capture origin, then tests the exact spherical cutoff. To decide whether
the cache has distant work, the renderer first checks the last qualifying
chunk against the current frustum, distance and any forest range.

On x86 GCC and Clang builds, a runtime AVX2 check selects the eight-corner
vector projection. The scalar implementation is always available, including
on other architectures. Use `--scalar-scenery-occlusion` to enable the same
algorithm with scalar projection. See the [initial gameplay comparisons](benchmarks/scenery-occlusion-2026-12-10.md)
and the [mask and chunk traversal timings](benchmarks/scenery-occlusion-cost-2026-12-11.md).

## Single-image rendering and timing

Both passes share the frame's lighting. A predicted capture temporarily
changes the camera matrices for the distant passes and restores the live
matrices before foreground drawing. The renderer
prepares the [town shaders](VIEWER.md#town-visibility) before a capture
refresh, including in glass-only scenes. The separate daylight building
shader runs only in the live pass. Trees and forest volumes use their own
program selection and camera matrices.

On refresh frames the foreground reuses the capture's sorted tree list when
both passes have the same camera frustum. Indoor and portal views with a
restricted frustum still query trees separately. Between refreshes the
billboard index can reject whole groups beyond the capture radius before
sorting. This uses the current camera direction and the last capture position.
The final near/far test still uses each tree's full three-dimensional bounds.
Sun and flashlight shadows keep independent lists.

Map-wide static meshes have a BVH over 128 m cells with conservative bounds.
The cache can keep nearby terrain, roads, railways and fences at full rate
while capturing distant sections of the same mesh. Triangles stay whole and
share the original vertices and transforms. The direct camera, sun and
flashlight passes query the same index independently for these meshes and
fitted paths. They select ranges from the original index buffer in source
order. Cache passes use a separate index
buffer arranged by cell. Each multi-draw counts as one GL submission.

At 1280x720, one RGBA8 image plus a depth24 renderbuffer with four-byte storage
uses approximately **7 MiB**, compared with approximately 75 MiB for the earlier
cubemap. Linear filtering smooths the projected image. No per-pixel viewing-ray
rotation or depth conversion remains in the composite shader.
Changing the camera depth convention reallocates and refreshes the capture.
CPU visibility and rectangle placement retain conventional projection matrices;
only the capture's GPU projection follows reversed depth. Composition writes no
depth and restores the active camera comparison before foreground drawing.

Refresh uses an explicit presentation clock when supplied, otherwise monotonic
wall time. The viewer supplies simulation time independently of frozen animation
poses. Teleports over 20 m, resizing, clock resets and toggling force a refresh.
In a steady view, distant lighting and foliage can lag by up to 200 ms.
Refresh work can still cause spikes.

The earlier tiled implementation is preserved in commit `a3eb387` on
`experiment/distant-scene-cache`; its [benchmark report](benchmarks/distant-scene-cache-2026-11-02.txt)
remains available. See [benchmark instructions](BENCHMARKS.md#experimental-distant-scenery-cache)
for the current capture harness.

## Texture atlas

Enable **Use texture atlas** to reuse a separate image for each distant
group. The renderer assigns whole building batches, mesh chunks and ordinary
trees to 512 m cells by their centers. It tests the combined bounds, including
parts beyond cell edges. A group touching the live radius or requiring facade
detail stays live. Each forest volume has its own image. Individual trees in
detailed forest patches always use the live path. Shadows are independent.

Each visible group gets a cropped view, aligned to the screen grid when
possible. Slots range from 8 to 256 texels per axis. The first capture
allocates a 2048 × 2048 RGBA8 texture (16 MiB) and a 1024 × 512 color and
FP32 depth workspace (4 MiB). Each occupied pixel stores RGB and one of 255
inverse-depth codes over the group's own depth interval. Zero alpha denotes
empty space. The composite shader takes a second sample to correct for
parallax and publishes approximate scene depth. Both samples stay inside the
tile, including at the edges.

The renderer requests a refresh at about 6 pixels of estimated parallax,
8 degrees of viewpoint change around a group, or a projected scale outside
0.67–1.30 times the capture scale. Turning in place can expose uncached
groups without invalidating the rest. The renderer prioritizes missing images,
then expensive or visibly displaced groups. Each frame can capture at most
eight groups and 131,072 allocated texels. An image beyond 2.5 times the
motion threshold or 1.6 times the capture scale loses eligibility. Groups
without a usable image draw live, even when the update budget is exhausted.
The allocator reclaims only pages whose occupants are outside the current
working set.

Resizing, changing the depth convention or cutoff, and substantial lighting
or fog changes invalidate retained images. Scopes, indoor occlusion, restricted
forest views, submersion and lightning use live geometry. The optional
foreground mask applies only to the single image. A stationary atlas can hold
one wind pose for a long time. Thin details can soften or shift, and movement
can reveal surfaces that were hidden when a tile was captured. A single
stored depth cannot reconstruct those surfaces. See the [motion comparisons](benchmarks/atlas-hierarchy-2026-12-12.md#movement-and-image-quality).

## Shared visibility and SIMD

The atlas associates each group with bits in the leaves of the existing
camera visibility indexes. Switching a group between cached and live updates
those leaves and their ancestor counts. An entirely cached subtree needs no
individual checks. Other cameras and shadow queries retain the original tree.

On x86 GCC and Clang builds, a runtime check for AVX2 and POPCNT selects
eight-box frustum and optional horizontal-range tests. These operate on
current bounds, including refits. They preserve the original order of visible
IDs and use scalar tests for short tails, region queries and unsupported CPUs.
This applies with either cache and with caching disabled. The separate
`--scalar-scenery-occlusion` flag controls only foreground mask projection.
