# Preparing the map, vegetation and zombie animation

The Linux and Windows OpenGL clients use the same content ZIP. Use a matching
game build that can read standalone `.glb.gdmap` scenes. Extract into a fresh
game folder to avoid leaving maps from older packs on disk. Players do not
need Python, a texture encoder or separate KTX and Zstandard tools.

## Bake existing assets

Start with a configured viewer build, the Python environment from
[setup](../README.md#setup-and-run-on-linux) and the existing map and
vegetation. The following commands preserve the original files and placements.

```sh
.venv/bin/python -m pip install -r requirements.txt
cmake --build build --parallel 4 --target prepare_map prepare_vegetation prepare_zombie_animations
.venv/bin/python tools/prepare_runtime_assets.py
if test -f output/mariabesnyo/mariabesnyo.glb; then
    .venv/bin/python tools/prepare_runtime_assets.py --map output/mariabesnyo/mariabesnyo.glb --no-zombies
fi
.venv/bin/python tools/package_multiplayer_assets.py
```

For a Visual Studio build use `cmake --build build --config Release --target
prepare_map prepare_vegetation prepare_zombie_animations` and the Python interpreter from
the Windows environment. Use `--map-baker PATH`, `--baker PATH` and
`--animation-baker PATH` for another build directory. All three tools run
without a graphics context.

* The default input is `output/godollo.glb` with `--vegetation osm-tuned2`.
  Use the same vegetation preset for baking and packaging.
* For [mapped crops, hedges, reedbeds and scrub](../assets/crops/README.md),
  run `.venv/bin/python tools/prepare_crops.py` after publishing the map
  and water, before running `tools/prepare_runtime_assets.py`. The baker
  selects textures from the level's `osm/crops.json` when present.
* Run the preparation command with `--map PATH.glb` for another level.
  Add `--vegetation none` for a map alone, for example when different maps
  share the same tree and forest sources.
* The default run bakes installed GLBs under `assets/zombies/models`.
  Use `--no-zombies` to skip this step or `--animations-only` to run it
  separately. Use the same `--zombies PATH` for custom models and packaging.
* Full map generation publishes a verified `.glb.zst` alongside the GLB.
  When `prepare_map` is built it also publishes a `.glb.gdmap` binary scene.
  The shared map publisher refreshes an existing binary scene. If the tool
  is missing, it stops before replacing the map. Build it with
  `cmake --build build --target prepare_map`.
  [Tree preparation](TREES.md) also bakes textures when the native tool is
  built. Rerun the explicit preparation command after editing existing assets.
* The [packager](../tools/package_multiplayer_assets.py) checks each selected
  map against the original GLB and validates the prepared texture hashes.
  It rejects stale outputs before replacing the previous ZIP.
  The packer can recover an older tree layer's missing imagery date
  from the locally recorded raster metadata only when the raster hash, path,
  dimensions and coordinate system match. The source raster stays out of the ZIP.

## What the game loads

The ZIP carries **one map file per level**, including campaign and racing
levels. A prepared level ships as `.glb.gdmap` only. If that file is absent,
the packager selects a verified [Zstandard-compressed GLB](../src/map_compression.py)
(`.glb.zst`) or, as a last resort, the original `.glb`. The source files stay
in the checkout for generation, editing and validation.

The launchers name the installed map directly. The [runtime reader](../src/compressed_map.cpp)
also resolves logical names such as `mariabesnyo/mariabesnyo.glb` when only
the binary exists. Saves, navigation and scenarios retain those logical names.
The standalone OpenGL viewer and graphical multiplayer client
[compact resident geometry](#resident-collision-and-building-geometry) after GPU upload.

### Faster map loading

The [map baker](../tools/prepare_map.cpp) converts the self-contained GLB
once and writes a [versioned binary scene](../src/map_binary.cpp) next to it.
To update one map or replace an older binary format, run

```sh
cmake --build build --target prepare_map
.venv/bin/python tools/prepare_runtime_assets.py --map output/godollo.glb --vegetation none --no-zombies
```

The [standalone format](../src/prepared_map_file.cpp) starts with `GDMAP002`,
the original GLB's SHA-256 and one Zstandard level 3 frame. A trailing SHA-256
covers the version, original digest and compressed frame. The packager checks
the original digest against the source GLB and verifies the frame and checksum.
The [scene loader](../src/prepared_map.cpp) verifies the file and decodes the
scene directly. Layer loaders, saves and the multiplayer handshake reuse the
original digest without reading or parsing the GLB. The binary preserves
vertex and index order, texture pixels, materials, transforms, geographic
coordinates and building metadata. Authored floorplans go through the same
layout validation on both paths. Bump the format version when changing
the binary layout or how the source GLB is interpreted.

In the checkout, opening a source GLB or `.glb.zst` computes its original
digest once. Multiplayer checks for external resources before using a
matching binary sibling. If the sibling is absent, outdated or damaged, the
game parses the GLB. In a binary-only installation a damaged map stops loading.
Re-extract the map from a verified asset pack to recover.

### Package size and repeated data

The two-town ZIP measured 359,022,592 bytes with standalone maps, down from
413,041,058 bytes when it also contained both compressed GLBs. These sizes
come from the same source maps and shared assets.

| Content | Installed | Inside ZIP |
|---|---:|---:|
| Gödöllő binary scene | 46.98 MiB | 46.70 MiB |
| Máriabesnyő binary scene | 3.51 MiB | 3.50 MiB |
| Máriabesnyő companions and attribution in the level folder | 2.16 MiB | 0.46 MiB |

Every file in the ZIP uses DEFLATE. After extraction, the binary scene stays
Zstandard-compressed while the tree placements, forest patches, navigation
files and credits expand. Both levels reference the same tree models and
forest textures. Three of the four images inside Máriabesnyő's map also
occur inside Gödöllő's map. Their 2.59 MiB of decoded pixels cost about
0.32 MiB when compressed. Keeping them embedded lets each map load independently.

Across the asset ZIP, four extra copies of small acoustics files total
762 bytes. Repeated blocks inside separate GLBs account for much more.
A size experiment replaced identical glTF buffer views within each asset
family with references to earlier blocks. Each file and its reference table
used DEFLATE level 6. Reconstructing the 242 original models in order
reproduced every byte.

| Model files | Repeated bytes before compression | Estimated ZIP savings |
|---|---:|---:|
| 140 zombies | 125.07 MiB | 35.87 MiB |
| 90 vehicles | 12.21 MiB | 10.85 MiB |
| 12 dogs | 2.37 MiB | 0.75 MiB |

This experiment leaves the shipped GLBs unchanged. Sharing these blocks
would require an installer or a loader that can reconstruct self-contained
models. The separate `.zanim` files contain only 35,539 bytes of repeated
compressed buffers. Plant sources use 51.90 MiB in the ZIP alongside
8.95 MiB of KTX2 textures. The sections below explain why both are used.
The two `.navigation.json` replays add 1.36 MiB to the ZIP. The packager
checks them against the navigation meshes and their metadata. The native
game reads the meshes and metadata directly.

### Vegetation

The [vegetation baker](../tools/prepare_vegetation.cpp) stores each tree,
shrub, crop and forest image beside its source in `<source>.vegetation/`. A
versioned manifest holds source and texture hashes, material color averages
and the card meshes fitted to the original alpha masks. KTX2 files contain
sRGB BC1 blocks for opaque crop and scrub tops and sRGB BC3 for all other
vegetation. Zstandard compresses each mip level down to 1×1 losslessly
after the lossy block encoding step.

Version 2 applies the [painted vegetation palette](../src/vegetation_palette.cpp)
to a render copy before mip generation. Nearby pixels contribute to broad
leaf colours in proportion to their alpha. Each plant keeps a distinct
palette, with more fine detail on flowers and seed heads. This step preserves
the atlas dimensions and alpha and leaves the original material averages,
geometry, collision and sight masks alone. Rebuild the vegetation baker
and rerun asset preparation before packaging a version 1 cache.

On S3TC-capable drivers the [renderer](../src/renderer.cpp) uploads the
decoded blocks directly. The original plant files remain in the pack for
geometry, content checks and fallback. When a cache is absent, outdated
or invalid, or the driver lacks S3TC, the uploader paints the source once
using the same palette. No per-frame image filtering is required.

The [crop loader](../src/crop_layer.cpp) accepts a mix of prepared and
original textures. The baker and PNG fallback use the same
[image filters](../src/vegetation_texture.cpp). Side cutouts use an
alpha-weighted half-size filter. Repeating field, hedge and reed tops
use a wrapping box filter with each dimension rounded to the power of
two nearest half its source size. This avoids black seams on devices that
drop partial blocks from small BC1 mips. Older tops with mismatched
dimensions fall back to their PNGs until the next bake. Scrub uses the full-size
forest shrub atlas and its original three cards. Distant clumps use a
warmer half-size version of `assets/forests/top.png` stored separately in
`top.png.scrub.vegetation/`. The packager includes both scrub textures
even with `--no-forests`. On S3TC drivers a fallback PNG still gets driver
compression. Other drivers use sRGB RGBA8.

The standalone viewer and multiplayer server build zombie sight masks from
source PNGs. Forest shrubs and mapped scrub use full-resolution atlas alpha.
Fields, hedges and reeds use the first filtered mip of each side image.
Only the alpha channel stays in the sight index. Joining clients verify
the same source files and use the normal rendering path. The experimental
Vulkan viewer continues to load the original vegetation images.

## Zombie animation

The [animation baker](../tools/prepare_zombie_animations.cpp) follows the
same GLBs, LoD levels and joint manifests as the packager. It samples all
clips and generates the wound closures for original and severed meshes.
Each `.glb.zanim` file holds the original idle extent used for spawn height,
the extent of all poses for visibility, and one independent Zstandard level 3
frame per GPU buffer. Each frame contains the [existing GPU layout](benchmarks/zombie-animation-layouts-2026-12-21.md)
and any shared-position indices. This preserves the paired and FP32 fallback
formats. The baker decodes each buffer through the runtime reader and compares
the bytes, indices, bounds and gameplay poses before publishing the set.

The standalone OpenGL viewer, multiplayer client and server use the same
[runtime loader](../src/zombie_animation_cache.cpp) for base models, reduced
levels and severed meshes. It checks the version, mesh role, source and
payload SHA-256, frame counts and closure topology. It still loads the bind
geometry, weights and textures from the original GLB and samples full-precision
bone transforms for gameplay. The server uses the saved bounds and skips
vertex baking without decompressing GPU buffers. Both graphical programs
decode one buffer at a time during upload and release it immediately.
Missing or stale files fall back to source baking per mesh, with a warning
for invalid files. The offline baker always starts from source.
The packager rejects stale files. Prepared bytes stay outside the multiplayer
fingerprint. Bump the format version when changing clip sampling, closure
geometry or packing in a way that invalidates existing files.

### Resident zombie data

The [LoD loader](../src/zombie_lod_assets.cpp) verifies the skeleton, clip
timing and every bone transform before sharing the original rig's FP32
matrix tables with its three mesh levels. Each level keeps its own vertices,
weights and GPU animation buffers. An incompatible level still triggers the
original-mesh fallback. Loading still samples and checks each rig.

After uploading all meshes and wound closures, the standalone OpenGL viewer
and graphical multiplayer client keep each severed variant's original FP32
bind positions and triangle indices. They release the CPU copies of the
other vertex attributes and skinning weights.
Rebuilding bounds uses the bind positions. Wound masks use the distinct
reference-pose points already computed by the renderer before upload.
The original character retains its full CPU geometry for gameplay queries.
The asset pack and network format are unchanged.

## Resident collision and building geometry

These are runtime layout changes. The same asset pack works with both
layouts. All static collision and building geometry stays resident.

* [CollisionWorld](../src/collision_world.cpp) keeps the original float
  positions and face normals. The spatial index stores bounds per node.
  Triangle and trunk bounds are temporary during construction and computed
  from the original coordinates for candidates at query time. Each internal node's
  left child immediately follows it. A leaf stores a range of triangles
  in traversal order. Physics and breakable windows still receive the
  original face IDs. The client, standalone viewer and server share this code.
  Forest placement queries the town index before the game installs a
  separate index for the final trunk capsules. This keeps placement free of
  tree collisions and lets gameplay reuse the same town geometry. The optional
  terrain-overlay collision experiment still needs separate geometry because
  placement excludes its road and rail faces.
* The standalone OpenGL viewer and graphical multiplayer client use the
  [same cleanup routine](../src/scene_upload_memory.hpp) to replace CPU
  buffers for walls, roofs, windows and doors after GPU upload.
  [BuildingMeshView](../src/building_geometry.hpp) reads both layouts.
  It preserves full-precision positions and triangle order. Finished walls
  share bit-identical normals within each mesh so the wall shading cache can
  be toggled later. UVs and vertex colors remain on the GPU. Shared meshes
  and meshes with more than 65,536 vertices keep the original arrays.
  The compact buffers share a scene-lifetime arena. A copy of a compact
  primitive keeps that arena alive. Load the original model for a new upload.
  This conversion adds no streaming, distance thresholds or asset reads.

## Standalone viewer after upload

The [OpenGL viewer](../src/main.cpp) and [client](../multiplayer/client/session.cpp)
apply the same [renderer settings](../src/graphics_settings.cpp) at startup
and on menu changes. The viewer also accepts per-light benchmark overrides.
After setup, [scene cleanup](../src/scene_upload_memory.hpp) saves animation
bounds and frees CPU vertex frames for locally baked animations. It releases
CPU pixels for trees, forest volumes, zombies and dogs, including their mesh
variants. It keeps the scene and item images, compacts severed meshes and
buildings, and asks glibc to return unused heap pages. The Vulkan viewer
follows a separate path.

The original cleanup comparison used source-baked animations in both builds.
The baseline was `18a77b12`. Both Linux Release builds ran the
[street walk](BENCHMARKS.md#first-person-gameplay-walk) on the Radeon 660M
at 1280×720. Each build used a fresh settings directory, separate doodad
saves, the original `output/godollo.glb`, default vegetation, noon lighting,
1,000 parked cars, all ten zombie characters, 10,000 additional interior
slots and disabled audio. The walks started at (−526.465, 296.095) with
heading −90° and ran for 1,080 fixed steps. The outdoor population used a
150 m radius for 100 zombies and 1,000 m for 100,000.

Loading time runs from process launch to the `Fixed simulation step` log
entry just before the simulation loop. Peak RSS is the kernel's high-water
mark for the process. Gameplay RSS is the median of samples taken about
every 25 ms from the first `WALK_SAMPLE` at frame 120 through the last
`WALK_BLOCK`. Each row averages three runs with filesystem caching enabled.

| Outdoor zombies | Viewer | Loading (s) | Peak RSS (MiB) | Gameplay RSS (MiB) | Walk (ms/frame) |
|---:|---|---:|---:|---:|---:|
| 100 | Before | 13.54 | 1986.5 | 1236.0 | 2.68 |
| 100 | After | 13.82 | 1986.6 | 969.1 | 2.76 |
| 100,000 | Before | 13.87 | 2113.3 | 1362.6 | 9.91 |
| 100,000 | After | 14.24 | 2112.5 | 1086.3 | 10.46 |

Gameplay RSS fell by 266.9 and 276.3 MiB. The peak occurred before cleanup
in every run and changed by less than 1 MiB. No viewer process swapped.
Loading took an extra 0.28 and 0.38 seconds on average, calculated before
rounding the table entries. The final setup
interval from the day/night log entry to the simulation loop took under
1 ms before and 145–148 ms after. Earlier loading stages also varied.

The 100,000-zombie walk took 0.55 ms more per frame. To check for effects
from rebuilding the executable, a temporary build ran the same walk four
times with cleanup off, on, on and off. Enabling cleanup saved 276.9 MiB
and increased mean frame time by 0.32 ms (3.1%). This check reproduced a
smaller slowdown on the crowded street. It did not isolate the cause.

All 16 pairs of scene color and depth hashes per walk matched within each
population. Camera positions and draw counters matched as well. The final
screenshots differed in HUD regions by up to two channel values out of 255
relative to the first baseline, including differences between baseline runs.

The standard renderer benchmarks were also run with temporary copies that
called the cleanup after upload. The 23 map views with building appearance
and world shading enabled matched pixel for pixel with identical geometry
and draw counts. Mean frame time was 3.23 ms before and 3.24 ms after.
The open-field control drew 100,000 zombies in ten calls and produced an
identical image. It averaged 5.00 ms before and 4.99 ms after.

## Shared animation loader measurements

The baseline was `6857e224`. Both versions already ran post-upload cleanup.
The viewer gained prepared animations. The multiplayer client already used
them. Both versions ran on the same Linux Release build configuration,
Radeon 660M and 1280×720 render resolution, with warm filesystem caches.
Each result averages two process launches per build and population. Peak
RSS is the kernel high-water mark. Gameplay RSS averages the median for
each run. No measured process swapped.

The viewer repeated the [fixed-step street walk](#standalone-viewer-after-upload)
above. Loading ends just before the simulation loop. The client joined the
same separate private server build with the packaged Zstandard map, the
`osm-tuned2` vegetation preset and the same spawn and noon lighting. Client
loading ends at player spawn and includes renderer setup and the network
join. Client RSS excludes the server. Gameplay samples cover three seconds
after spawn through 0.2 seconds before the end of each 12-second bot run.

| Program | Outdoor zombies | Load before → after (s) | Peak RSS before → after (MiB) | Gameplay RSS before → after (MiB) |
|---|---:|---:|---:|---:|
| Viewer | 100 | 13.73 → 11.07 | 1986.6 → 1104.2 | 971.6 → 964.0 |
| Viewer | 100,000 | 13.99 → 11.41 | 2114.2 → 1107.9 | 1083.9 → 1082.4 |
| Client | 100 | 12.34 → 12.38 | 1232.8 → 1232.7 | 898.2 → 896.4 |
| Client | 100,000 | 12.44 → 12.49 | 1233.1 → 1233.1 | 1019.1 → 1017.8 |

With 100,000 zombies the viewer saved 1006.3 MiB at peak and reached the
simulation loop 2.59 s sooner, calculated before rounding. The old viewer
already freed CPU animation frames during setup, which explains the small
change in gameplay RSS. The client's time to `Scene ready` changed from
9.83 to 9.87 s with 100 zombies and stayed at 9.90 s with 100,000. These
short runs show little change for the client. Scene fingerprints matched.

Viewer frame times averaged 2.75 ms before and after with 100 zombies and
10.38 versus 10.34 ms with 100,000. All 16 scene color and depth samples,
camera positions and draw counts matched for each population. The authored
character and ragdoll test captures matched byte for byte between source
baking and the prepared loader.

### Isolating post-upload cleanup

A temporary build repeated the 100,000-zombie walk eight times with prepared
animations. It ran cleanup off, on, on, off, then repeated that order. Both
paths released any locally baked animation frames. The switch controlled
CPU image release, compact severed and building meshes, and glibc heap trimming.

| Cleanup | Load (s) | Peak RSS (MiB) | Gameplay RSS (MiB) | Mean ms/frame | Run means (ms/frame) |
|---|---:|---:|---:|---:|---|
| Off | 11.28 | 1184.4 | 1180.7 | 9.98 | 9.94, 9.98, 10.06, 9.93 |
| On | 11.46 | 1108.8 | 1082.6 | 10.41 | 10.35, 10.42, 10.47, 10.40 |

Cleanup saved 98.1 MiB during gameplay and increased mean frame time by
0.43 ms (4.3%). Every enabled run took longer per frame than every disabled
run. All eight walks matched the baseline scene samples, path and draw
counts. The earlier 3.1% effect persisted with prepared animations on this
route. The test isolates the combined effect of cleanup and does not
establish which operation causes the difference. The switch is absent
from production builds.

## Client measurements

### Server and client scene loading

On a Ryzen 5 7535HS running Linux, a Release build loaded the Gödöllő
scene with 100 outdoor zombies, the standard interior reserve, parked
vehicles and `osm-tuned2` vegetation. A temporary harness timed construction
of the server scene followed by a client scene using the advertised settings.
Each build ran twice with warm files, in baseline, updated, updated, baseline
order. These times exclude networking and graphics initialization.

| Scene | Baseline (`17ab5019`) | Prepared scene, reused hash and collision index | Time saved |
|---|---:|---:|---:|
| Server | 10.88 s | 7.06 s | 35% |
| Joining client | 9.84 s | 6.20 s | 37% |

Both builds read the original GLB. The updated build also used its binary
scene. The multiplayer fingerprint, spawn, geometry, material and texture
data, and tree transforms matched across all runs. Each scene had 1,380,256
static collision triangles and 155,285 trunk capsules.

In one launch of the extracted Linux package with only the binary scene,
`./play-town.sh --single-player --zombie-count 100 --hidden --no-audio --seconds 2`
opened the local server after 6.7 s and reported player spawn after 15.7 s
including graphics setup on a Radeon 660M. The same launch with both the
compressed GLB and its binary sibling took 7.5 s and 17.3 s respectively.
These single runs check the installed game and do not establish an average.

### Menu preloading

After drawing the first menu frame, the client starts one background job
to decode the selected map and parse tree placements into RAM. Changing
levels cancels the previous selection. The first matching scene can claim
this data once, even if the worker is still running. This is the server
scene when hosting and the client scene after discovery when joining.
The loader checks the map and tree file hashes again before reuse and
loads changed inputs normally. The menu creates no GPU resources for the
level and writes no cache files.

During scene construction, up to four workers load zombie models while
the main loader builds collision data. The loader applies models in sorted
file order so client and server agree on variant IDs. Crops and forests
share a terrain index when both are present. These changes also apply to
sessions launched without the menu.

On 23 December 2026, Linux Release runs on the Ryzen 5 7535HS and Radeon
660M compared the binary-only package above with the same assets and all
five startup changes. The original build ran first. Each build alternated
hosting and joining for three rounds. Each entry is the median of three
fresh processes, timed from the final input after 3.3 s in the menu.

| Gödöllő | Before | After | Time saved |
|---|---:|---:|---:|
| Host starts listening | 6.704 s | 3.159 s | 52.9% |
| Host player spawns | 15.740 s | 9.703 s | 38.4% |
| Joining player spawns | 9.175 s | 5.486 s | 40.2% |

Hosting includes the embedded server and local client. Joins used the
same pre-change dedicated server already listening on loopback. The
hidden OpenGL window rendered at 1280×720 with automatic deployment,
audio off, warm files, `osm-tuned2` vegetation, 100 outdoor zombies and
10,000 interior slots. All runs matched the original scene fingerprint
and spawn position. Cold storage and internet latency were outside the test.

Median process RSS in the host menu rose from 131.6 to 533.3 MiB. In
two separate checks, starting after 0.16 s in the menu took 10.97 s
to spawn as host and starting after 0.12 s took 6.72 s to join. These
single samples exercised the handoff while the worker was still loading.

### Client post-upload cleanup

The client comparison used `811d4991` on Linux with the Radeon 660M at
1280×720. A temporary Release build disabled VSync and logged the client's
one-second frame counters. Both paths released locally baked animation
frames. The switch controlled the same image release, mesh compaction and
heap trimming as the [viewer comparison](#isolating-post-upload-cleanup).

Each 16-second bot run joined a fresh private server on the same machine
with 100,000 outdoor zombies and 10,000 interior slots. The client used the
packaged map, `osm-tuned2` vegetation, all ten prepared characters, noon
lighting and the same spawn at (−526.465, 296.095). The server simulated the
population. The client received a changing subset over loopback.

The eight runs used one client executable. Cleanup was off, on, on, off in
the first four runs and on, off, off, on in the last four. Each run's frame
time is elapsed time divided by total frames over the final ten complete
one-second intervals. Gameplay RSS is the median from three seconds after spawn until
0.2 seconds before the end of the session. It excludes the separate server
process. Each condition averages four runs.

| Cleanup | Spawn (s) | Gameplay RSS (MiB) | Mean ms/frame | Mean FPS | Run means (ms/frame) |
|---|---:|---:|---:|---:|---|
| Off | 12.42 | 1164.7 | 6.251 | 160.0 | 6.155, 6.193, 6.383, 6.271 |
| On | 12.54 | 1014.2 | 6.291 | 159.0 | 6.233, 6.399, 6.162, 6.369 |

Cleanup saved 150.4 MiB of gameplay RSS and added 0.12 s to mean spawn
time, calculated before rounding. Mean frame time rose by 0.040 ms (0.64%).
It rose 2.3% in the first four runs and fell 1.0% in the last four. Scene
fingerprints matched and no client swapped. The client tracked about 8,500
zombies and rendered about 2,300 on average. The workload varied slightly
between sessions. These runs did not reproduce the viewer's consistent
4.3% slowdown.

### Map and vegetation

Local Release build on Linux, Radeon 660M, Mesa 24.2.8, 1280×720. The client
joined a private server running the original Gödöllő map with 100 outdoor
zombies and the standard interior reserve. Both installations used the same
executable, spawn, noon lighting and full model selection. Each row averages
two 12-second sessions. Gameplay samples use the median from three seconds
after spawn until 0.2 seconds before exit.

| Client content | Peak RSS (MiB) | Gameplay RSS (MiB) | Gameplay PSS (MiB) | Driver allocations (MiB) |
|---|---:|---:|---:|---:|
| Original GLB and vegetation | 2627.1 | 1630.2 | 1604.4 | 1120.5 |
| Zstandard GLB and baked BC3 | 2552.1 | 1628.4 | 1602.9 | 1062.3 |

Peak process memory fell by 75 MiB and graphics allocations by 58 MiB.
Steady process RSS varied by more than the 1.7 MiB difference between means.
The process and driver counters can overlap on integrated graphics.

The town map went from 191.08 to 46.21 MiB on disk. The 13 KTX2 files
totaled 5.74 MiB on disk. The GPU image payload including mipmaps fell from
82.65 to 20.70 MiB. All 13 textures reported sRGB BC3 at every mip level.
Across 35 matched camera views the mean absolute RGB channel change was
0.98 on a 0–255 scale. Depth changed at 0.19% of pixels, including leaf edges.
The same session fingerprint was observed with the prepared pack and with
damaged texture copies that exercised the fallback.

### Mapped foliage load time

On a Linux Release build with a Radeon 660M, the median time to load
the town's mapped foliage fell from **1,435 ms to 715 ms**. Six warm
runs per path alternated order on the same extracted town pack. The
measurement covered `Renderer::loadCrops` through GPU completion, including
map verification, placement, geometry, shaders and upload with scrub clumps
enabled. The scene and renderer were already loaded. These timings apply
only to this layer.

The 12 KTX2 textures totaled 3.52 MiB, including the shared forest shrub.
The driver received all 124 mip levels directly. The original PNGs remain
in the pack. Across the [nine field](../tests/crop_views.txt) and
[eight cover](../tests/cover_views.txt) cameras at 1280×720, the mean
absolute RGB channel difference from driver compression was 2.32 on a
0–255 scale. The largest view average was 4.72 in the maize overview.

### Zombie animation and draw buffers

The client ran on the same Linux Radeon 660M at 1280×720. The baseline was
`a29ba893`, with the compressed map and BC3 vegetation already enabled.
Each build joined the same separate loopback server three times with 100
outdoor zombies and twice with 100,000. Both populations had another 10,000
interior slots. The test used the packaged town, all ten rigs, the
`osm-tuned2` preset, noon lighting and a spawn at (−526.465, 296.095).
The server ran first and its memory and startup time are excluded.

Time starts at client launch. Ready is the client's `Scene ready` log entry.
Spawn includes renderer initialization and the network join. Peak is the
kernel's process high-water mark over the entire run. Gameplay is the median
RSS from 3 seconds after spawn until 0.2 seconds before the end of each
12-second bot session. Each table entry averages the runs. Driver memory
can overlap process RSS. These are local runs with filesystem caching enabled.

| Outdoor zombies | Client build | Ready (s) | Spawn (s) | Peak RSS (MiB) | Gameplay RSS (MiB) | Driver (MiB) |
|---:|---|---:|---:|---:|---:|---:|
| 100 | Original | 11.68 | 15.20 | 2572.7 | 1631.7 | 1061.0 |
| 100 | Prepared animation | 9.99 | 12.68 | 1617.0 | 1617.0 | 1060.9 |
| 100 | Prepared animation and on-demand draw buffers | 9.95 | 12.63 | 1571.0 | 1571.0 | 1034.4 |
| 100,000 | Original | 11.78 | 15.46 | 2800.2 | 1882.4 | 1364.0 |
| 100,000 | Prepared animation | 10.01 | 12.88 | 1963.8 | 1963.5 | 1366.2 |
| 100,000 | Prepared animation and on-demand draw buffers | 10.03 | 12.78 | 1677.8 | 1677.5 | 1146.3 |

Offline baking removes the large temporary CPU vertex arrays. In the first
implementation the 100,000-zombie gameplay RSS increased by 81 MiB. The
[renderer](../src/zombie_renderer.cpp) reserved camera and shadow lists
for the full population of each rig at every mesh level, severed part and
wound closure. The final version grows these lists with actual visibility
and waits until a mesh draws to allocate its GL instance store. Lists can
still grow as more variants appear. The sampled pre-spawn RSS peaks fell
from 2572.7 to 1535.1 MiB and from 2800.2 to 1635.3 MiB. The final builds
reached their whole-process peaks during gameplay.

The 140 files (10 original models, 30 LoDs and 100 severed meshes) add
136.6 MiB on disk. All 350 uploaded buffers, including closures, round-tripped
exactly. The original and prepared `test_zombie_renderer` captures matched
byte for byte for idle, walking, running and ragdolls. The scene fingerprint
matched across all builds for each population.

### Resident geometry measurements

The starting client already had prepared animations, on-demand draw
buffers, BC3 vegetation and the compressed map. A fresh comparison used
the same packaged town, loopback server and sampling procedure as above.
All runs used the Linux Release client on the Radeon 660M at 1280×720.
The figures exclude the server process. Each population includes another
10,000 interior slots. Scene fingerprints matched within each population.

| Outdoor zombies | Client layout | Runs | Spawn (s) | Peak RSS (MiB) | Gameplay RSS (MiB) | Gameplay PSS (MiB) |
|---:|---|---:|---:|---:|---:|---:|
| 100 | Original | 3 | 12.63 | 1565.2 | 1565.2 | 1539.4 |
| 100 | Compact buildings only | 2 | 12.91 | 1566.6 | 1539.0 | 1513.3 |
| 100 | Compact buildings and collision | 3 | 12.76 | 1506.8 | 1480.2 | 1454.6 |
| 100,000 | Original | 2 | 12.78 | 1672.9 | 1672.7 | 1647.1 |
| 100,000 | Compact buildings and collision | 2 | 12.86 | 1587.4 | 1587.0 | 1561.5 |

Gameplay RSS fell by 85.0 and 85.7 MiB. At 100 outdoor zombies the
building-only control saved 26.2 MiB. Adding the collision layout saved
another 58.7 MiB in that configuration. These differences include allocator
effects. The sizes of individual arrays and their capacities can change
much more than resident memory. Driver allocations changed by
less than 2 MiB. The client used no swap. These short sessions cover
spawn and nearby movement. Long-session memory depends on what the player
visits and which characters become visible.

An independent Gödöllő map check compared all 61,195 converted meshes.
The 3,495,260 positions, 10,020,519 indices and 1,924,551 required wall
normals matched exactly. Rebuilding collision from the compact model
preserved all 1,138,365 static triangles, their order in queries and their
original IDs. The seeded collision capture also matched byte for byte
across 48,000 capsule and 96,000 ground queries.

The town query benchmark used the base GLB with door panels and windows,
20,000 fixed sample locations within a kilometre-wide square around spawn,
and one pinned CPU core. Four alternating pairs of processes each ran one
warmup and six timed passes. The medians below are milliseconds for a
batch of 20,000 queries. These CPU timings cover collision only.

| Query | Original (ms) | Compact (ms) |
|---|---:|---:|
| Walking ground | 9.875 | 9.591 |
| Capsule contacts | 16.466 | 15.684 |
| Line of sight | 23.584 | 23.546 |

The separate open-field graphics check submitted all 100,000 zombies in
each of 384 measured frames with the ten original character types.

### Shared zombie poses and compact severed meshes

These are fresh measurements against `31b92f6a`, which already includes
the compact buildings and collision data. Both Linux Release clients used
the same packaged town, private server and 1280×720 Radeon 660M setup
described above. The counts exclude 10,000 reserved interior slots. Each
population had matching scene fingerprints. All ten characters loaded
their prepared animations and all three reduced mesh levels.

| Outdoor zombies | Client | Runs | Ready (s) | Spawn (s) | Peak RSS (MiB) | Gameplay RSS (MiB) | Gameplay PSS (MiB) |
|---:|---|---:|---:|---:|---:|---:|---:|
| 100 | Before | 3 | 9.86 | 12.65 | 1514.5 | 1486.2 | 1460.6 |
| 100 | After | 3 | 9.92 | 12.75 | 1467.2 | 1404.0 | 1378.3 |
| 100,000 | Before | 2 | 9.97 | 12.83 | 1601.4 | 1601.2 | 1575.6 |
| 100,000 | After | 2 | 9.92 | 12.83 | 1559.2 | 1511.0 | 1485.4 |

Gameplay RSS fell by 82.1 and 90.2 MiB. Peak savings were smaller because
the full severed meshes stay in memory until upload finishes. The two
changes removed 30.1 MiB of duplicate pose samples and 55.2 MiB of CPU
mesh data. Allocator behavior and run-to-run variation affect the observed
RSS. Average driver memory changed by less than 2 MiB. No client swapped.
The short runs show no consistent loading speedup.

The asset check compared all 578,808 original FP32 bind positions byte
for byte and checked indices and rebuilt bounds on all 100 severed meshes.
All 200 sampled wound masks matched the previous skinning calculation.
The prepared locomotion, ragdoll and initial joint separation screenshots
matched pixel for pixel. Later separation poses depend on random impulses.

### Inactive interior doors

The [door layer](../src/door_layer.cpp) reserves 726,377 interior IDs
in the packaged town. On this 64-bit build the initialized records fell
from 264 to 16 bytes each, saving 171.8 MiB before allocator effects.
Each installed interior door adds a 264-byte record until eviction.
The 21,598 exterior panels stay in a separate contiguous array.
The [floorplan guide](FLOORPLANS.md#streaming-and-multiplayer) describes
how damage survives eviction.

The baseline was `0156ac93`. Both Linux Release clients joined the same
separate server using the town, spawn, Radeon 660M and 1280×720 sampling
procedure above. Fingerprints matched within each population. Each run
included 10,000 additional interior zombie slots.

| Outdoor zombies | Client | Runs | Ready (s) | Spawn (s) | Peak RSS (MiB) | Gameplay RSS (MiB) |
|---:|---|---:|---:|---:|---:|---:|
| 100 | Before | 3 | 9.88 | 12.69 | 1467.4 | 1405.3 |
| 100 | After | 3 | 9.72 | 12.52 | 1296.5 | 1231.7 |
| 100,000 | Before | 2 | 9.95 | 12.83 | 1564.7 | 1515.6 |
| 100,000 | After | 2 | 9.77 | 12.65 | 1405.9 | 1357.9 |

Gameplay RSS fell by 173.7 and 157.7 MiB. The spawn area had no installed
interior doors at the start. Memory grows with the number of loaded rooms.
The small timing differences cover local joins with a warm filesystem cache.

A separate CPU check kept 256 interior panels installed across the reserved
ID range. Reading presence, center, angle and restraint together took 6.7 ns
before and 8.4 ns after. Evicting and reinstalling a panel without an active
physics body took 214 and 219 ns. These are medians over six alternating
process pairs on one core, excluding a warmup pass in each process.

### Shared OpenGL building buffers

The [mesh uploader](../src/renderer_meshes.cpp) groups building primitives
into pages of up to 4 MiB each, with separate pages for the two existing
vertex formats. Each page shares one vertex array, one vertex buffer and
one index buffer. Each mesh keeps its original material, transform, draw
order and visibility decisions. The renderer still batches distant walls
and fixed exteriors separately. No asset rebuild is needed.

Each mesh's indices start at its own base vertex. The largest local index
can be 65,535 even when the page contains more than 65,536 vertices.
Larger indices, oversized meshes, potential spatial chunks and primitives
also used outside buildings retain standalone 32-bit buffers. The uploader
never splits a mesh to fit a page. Moving doors update their transforms
and broken windows still use separate replacement geometry.

The [procedural window update](benchmarks/procedural-windows-2026-12-23.md)
moves eligible intact glass out of these pages. A single instance buffer
stores each opening in 36 bytes. The measurements below predate that change.

The baseline was `0a06062d`. Both Linux Release clients joined the same
separate server using the packaged town and the 1280×720 Radeon 660M
procedure above. Each population included 10,000 extra interior slots.
The driver reports resident graphics memory separately. Its figures
can overlap process RSS, and other drivers can have different costs per
OpenGL object.

| Outdoor zombies | Client | Runs | Ready (s) | Spawn (s) | Peak RSS (MiB) | Gameplay RSS (MiB) | Driver (MiB) |
|---:|---|---:|---:|---:|---:|---:|---:|
| 100 | Before | 3 | 9.65 | 12.43 | 1297.1 | 1233.6 | 1033.8 |
| 100 | After | 3 | 9.72 | 12.17 | 1233.2 | 900.6 | 974.7 |
| 100,000 | Before | 2 | 9.73 | 12.61 | 1391.4 | 1341.7 | 1145.1 |
| 100,000 | After | 2 | 9.79 | 12.30 | 1233.0 | 1012.9 | 1087.5 |

Gameplay RSS fell by 333.0 and 328.8 MiB. Peak RSS fell less because
the new peak occurred about three seconds into loading, before the
building upload. Scene fingerprints matched within each population.
No client used swap.

An independent GPU readback of the town with split door panels verified
all 3,906,600 vertices and 10,643,799 indices. The 79,160 source building
meshes used 45 pages, reducing their OpenGL object count from 237,480
to 135. All page handles were released when the renderer shut down.

The [map benchmark](BENCHMARKS.md#other-isolated-renderer-comparisons)
used `--throughput --building-appearance --world-shading-cache` with
60 warmup frames and two rounds of 72 timed frames per view. The 23
captures and draw counts matched exactly. Mean frame time across the
12 town views was 2.23 ms before and 2.24 ms after. Across all views
it was 2.86 and 2.89 ms. These measurements show no clear frame rate
gain. The open-field control still drew 100,000 zombies in ten calls,
with an identical capture.

### Shared vehicle textures

The [vehicle renderer](../src/vehicle_renderer.cpp) shares material textures
across models and levels of detail. At upload time the [renderer](../src/renderer.cpp)
fingerprints the decoded RGBA pixels after paint masking, including alpha.
Reuse requires matching dimensions, color format, filtering, wrapping and
anisotropy. Each catalog retains the SHA-256 fingerprints and OpenGL names
so it can release the source pixels. A failed upload releases only the new
textures. Replacing the catalog releases all vehicle textures. Zombie variants
use a separate pool with the same matching rules. No asset rebuild is needed.

The [fleet test](../tests/test_vehicle_lod_renderer.cpp) independently compares
the painted pixels and sampler settings for 18 models with four detail levels
each. The 132 texture slots use 70 distinct textures. Base-level RGBA data
fell from 84.50 to 58.89 MiB, saving about 34.1 MiB with mipmaps before
driver allocation overhead. All 80 vehicle captures matched byte for byte.
The instanced fleet still drew 114,173 triangles in 201 calls. The test
also reloads the catalog and checks the fleet image again.

A separate OpenGL check forced a failure during the second texture upload
for a new model. Both new names were released and the first model kept its
three textures. Catalog replacement released those three. After a reload
the 70 textures held 78.52 MiB across all mip levels, and all 70 names
were released on shutdown.

The baseline was `d93f3999`. Both Linux Release clients used the packaged
town and separate loopback server at 1280×720 on the Radeon 660M, with
10,000 additional interior slots. Each row averages three sessions. The
100,000-zombie baseline includes the two runs above with the identical
client binary and one additional run. Scene fingerprints matched within
each population. No client swapped.

| Outdoor zombies | Client | Ready (s) | Spawn (s) | Peak RSS (MiB) | Gameplay RSS (MiB) | Driver (MiB) |
|---:|---|---:|---:|---:|---:|---:|
| 100 | Before | 9.74 | 12.24 | 1233.3 | 910.4 | 975.3 |
| 100 | After | 9.75 | 12.27 | 1233.2 | 904.9 | 928.3 |
| 100,000 | Before | 9.77 | 12.29 | 1233.2 | 1011.7 | 1088.1 |
| 100,000 | After | 9.79 | 12.29 | 1233.0 | 1025.1 | 1042.1 |

Driver allocations fell by 47.0 and 46.0 MiB. The driver and process
counters can overlap on integrated graphics. Gameplay RSS fell by
5.5 MiB in the smaller case and rose by 13.4 MiB in the larger one.
In the larger case the last sample before `Scene ready` already averaged
40.0 MiB higher, before renderer initialization. The runs do not establish
the cause of that difference.

The same 23 map views as the building benchmark produced identical images
and draw counts, averaging 2.89 ms per frame on both builds. The open-field
control also matched pixel for pixel and drew 100,000 zombies in ten calls.
Mean frame time there went from 4.44 to 4.58 ms over six rounds. This
control contains no vehicles, and the round timings overlapped.
