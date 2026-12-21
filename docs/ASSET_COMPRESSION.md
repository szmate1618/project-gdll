# Preparing the map, vegetation and zombie animation

The Linux and Windows OpenGL clients use the same content ZIP. Rebuild the
game before installing a pack that contains only compressed maps. Players
do not need Python, a texture encoder or separate KTX and Zstandard tools.

## Bake existing assets

Start with a configured viewer build, the Python environment from
[setup](../README.md#setup-and-run-on-linux) and the existing map and
vegetation. The following commands preserve the original files and placements.

```sh
.venv/bin/python -m pip install -r requirements.txt
cmake --build build --parallel 4 --target prepare_vegetation prepare_zombie_animations
.venv/bin/python tools/prepare_runtime_assets.py
.venv/bin/python tools/package_multiplayer_assets.py
```

For a Visual Studio build use `cmake --build build --config Release --target
prepare_vegetation prepare_zombie_animations` and the Python interpreter from
the Windows environment. Use `--baker PATH` and `--animation-baker PATH` for
another build directory. Both tools run without a graphics context.

* The default input is `output/godollo.glb` with `--vegetation osm-tuned2`.
  Use the same vegetation preset for baking and packaging.
* Run the preparation command with `--map PATH.glb` for another level.
  Add `--vegetation none` for a map alone, for example when different maps
  share the same tree and forest sources.
* The default run bakes installed GLBs under `assets/zombies/models`.
  Use `--no-zombies` to skip this step or `--animations-only` to run it
  separately. Use the same `--zombies PATH` for custom models and packaging.
* Full map generation publishes a verified `.glb.zst` alongside the GLB.
  [Tree preparation](TREES.md) also bakes textures when the native tool is
  built. Rerun the explicit preparation command after editing existing assets.
* The [packager](../tools/package_multiplayer_assets.py) checks each compressed
  map against the original GLB and validates the prepared texture hashes.
  It rejects stale outputs. A level without prepared files keeps its original
  format. The packer can recover an older tree layer's missing imagery date
  from the locally recorded raster metadata only when the raster hash, path,
  dimensions and coordinate system match. The source raster stays out of the ZIP.

## What the game loads

The [map encoder](../src/map_compression.py) writes a single checksummed
Zstandard frame at level 3. It decodes the frame and compares the SHA-256
and size to the original before publishing. The ZIP carries one map per
level. The [runtime reader](../src/compressed_map.cpp) decodes to memory at
load time. Scene fingerprints, placement layers, navigation, save names and
session level names keep the original map identity. Multiplayer still checks
for external references before loading the decoded GLB.

In the checkout `output/godollo.glb` opens the original when both files
exist. Pass `output/godollo.glb.zst` explicitly to exercise compressed
loading. A logical `.glb` path also works in a compressed-only install.
The map uses the same geometry and precision in memory after loading.

The [vegetation baker](../tools/prepare_vegetation.cpp) stores each tree,
shrub and forest image beside its source in `<source>.vegetation/`. A
versioned manifest holds source and texture hashes, material color averages
and the card meshes fitted to the original alpha masks. Each KTX2 file
contains sRGB BC3 blocks at every mip level down to 1×1. Zstandard compresses
each level losslessly after the lossy BC3 encoding step.

On S3TC-capable drivers the [renderer](../src/renderer.cpp) uploads the
decoded blocks directly. The original plant files remain in the pack for
geometry, content checks and fallback. Missing or invalid prepared assets
and drivers without S3TC use the original images.

Zombie vision always uses the source shrub alpha mask. The standalone
viewer reads the original shrub atlas once when building its sight index
and releases the temporary pixels. The multiplayer server builds this index
from source data. The joined client needs only the rendering assets. The
experimental Vulkan viewer continues to load the original vegetation images.

## Zombie animation

The [animation baker](../tools/prepare_zombie_animations.cpp) follows the
same GLBs, LoD levels and joint manifests as the packager. It samples all
clips and generates the wound closures for original and severed meshes.
Each `.glb.zanim` file holds the original idle extent used for spawn height,
the extent of all poses for visibility, and one independent Zstandard level 3
frame per GPU buffer. Each frame contains the [existing GPU layout](benchmarks/zombie-animation-layouts-2026-12-21.md)
and any shared-position indices. This preserves the paired and FP32 fallback
formats. The baker decodes each buffer through the client reader and compares
the bytes, indices, bounds and gameplay poses before publishing the set.

The [client loader](../src/zombie_animation_cache.cpp) checks the version,
mesh role, source and payload SHA-256, frame counts and closure topology.
It retains offsets for GPU upload. Each decoded buffer is released after
upload. The client still loads bind geometry, weights and textures from the
original GLB and samples full-precision bone transforms for gameplay. The
server, standalone viewer and client fallback use the original source path.
Missing or stale files fall back per mesh, with a warning for invalid files.
The packager rejects stale files. Prepared bytes stay outside the multiplayer
fingerprint. Bump the format version when changing clip sampling, closure
geometry or packing in a way that invalidates existing files.

## Client measurements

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
