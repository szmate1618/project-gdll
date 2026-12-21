# Preparing the map and vegetation

The Linux and Windows OpenGL clients use the same content ZIP. Rebuild the
game before installing a pack that contains only compressed maps. Players
do not need Python, a texture encoder or separate KTX and Zstandard tools.

## Bake existing assets

Start with a configured viewer build, the Python environment from
[setup](../README.md#setup-and-run-on-linux) and the existing map and
vegetation. The following commands preserve the original files and placements.

```sh
.venv/bin/python -m pip install -r requirements.txt
cmake --build build --parallel 4 --target prepare_vegetation
.venv/bin/python tools/prepare_runtime_assets.py
.venv/bin/python tools/package_multiplayer_assets.py
```

For a Visual Studio build use `cmake --build build --config Release --target
prepare_vegetation` and the Python interpreter from the Windows environment.
Use `--baker PATH` for another build directory. The CPU baker needs no GL
context. Both the baker and game use the same KTX2 reader.

* The default input is `output/godollo.glb` with `--vegetation osm-tuned2`.
  Use the same vegetation preset for baking and packaging.
* Run the preparation command with `--map PATH.glb` for another level.
  Add `--vegetation none` for a map alone, for example when different maps
  share the same tree and forest sources.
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

## Client measurements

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
