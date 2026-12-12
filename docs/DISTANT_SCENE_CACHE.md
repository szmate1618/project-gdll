# Experimental distant scenery rectangle

Enable with `--distant-scene-cache` on `godollo_viewer` or the multiplayer game
client. It defaults off. The in-game **F12 Graphics** page selects 250 m, 500 m, 750 m,
1000 m or Disabled. Scopes bypass it. No generation, collision, simulation,
network protocol or resource fingerprint changes are involved.

Press **F7** during gameplay in either app to enable or disable it immediately,
including while driving. Each press prints the new state to the console. The
choice lasts for the current viewer/session; the startup flag sets its initial
state. Enabling captures a fresh image on the next render with distant scenery.

The viewer and multiplayer client use one screen-sized RGBA8 texture with
**adaptive refresh**. Distant scenery is drawn once from the current camera on
each refresh. The existing camera draw list is reused, so there is no extra
town visibility query for the capture. Between refreshes, four vertices place
that image on a rectangle fixed to the capture camera at the **selected distance** (1 km for the startup flag).
The current camera projects those vertices; the fragment shader samples only
color. The rectangle fills the screen at capture time. Uncovered texels are
transparent. After opaque foreground draws, the renderer draws the sky and
then composites cached color over it only where scene depth is still clear.
The sky follows the current view and lighting even between refreshes.

The renderer projects the four corners of the captured rectangle into the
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
intentional approximation limits. Visual review is left to the user.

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

## Foreground occlusion on refresh

Foreground occlusion is off by default at every cache distance in the viewer
and multiplayer client. With the distant scenery cache enabled, pass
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

## Rendering and timing

Both cached and full-rate town passes use the same [town shader](VIEWER.md#town-visibility)
for the frame. The renderer prepares lighting and camera uniforms before a
capture refresh, including in glass-only scenes. Trees and forest volumes
use their own program selection and camera matrices.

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
