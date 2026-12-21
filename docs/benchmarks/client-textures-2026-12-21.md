# Client memory after texture upload

The two changes saved **231 MiB of gameplay RSS and 69 MiB of graphics
allocations** in the normal world. In the 100,000-zombie world the
corresponding reductions were **263 MiB and 68.5 MiB**. These counters may
overlap on integrated graphics. Keep them separate when budgeting RAM.

## Joined client results

The baseline is local master at `338d1161`, including the packed animation
buffers. Each row gives the mean of two runs. All memory values are MiB.

| World zombies | Changes | Gameplay RSS | Gameplay PSS | Peak RSS | Driver allocations |
|---:|---|---:|---:|---:|---:|
| 100 | Baseline | 1867.23 | 1837.44 | 2635.03 | 1189.61 |
| 100 | Release pixels and trim the heap | 1637.40 | 1607.57 | 2630.29 | 1190.38 |
| 100 | Share zombie textures | 1866.89 | 1836.93 | 2637.81 | 1119.70 |
| 100 | Both | 1636.35 | 1606.49 | 2648.08 | 1120.56 |
| 100,000 | Baseline | 2153.26 | 2123.63 | 2860.95 | 1495.65 |
| 100,000 | Both | 1890.36 | 1860.55 | 2861.87 | 1427.15 |

The smaller world isolates the changes. Releasing upload memory saved
229.83 MiB of process RSS by itself. Sharing textures saved 69.92 MiB of
driver allocations by itself. The loading peak was about 13 MiB higher
in the normal case and about 1 MiB higher in the large case with both
changes. The cleanup runs after the expensive loading allocations. There
is no evidence of a lower peak.

These are short samples on a Linux Release build with a Radeon 660M.
Normal-world gameplay RSS ranged from 1856 to 1878 MiB before the changes
and from 1635 to 1637 MiB afterwards. In the large world it ranged from
2149 to 2157 MiB before and from 1870 to 1911 MiB afterwards.

## What changed

The [client](../../multiplayer/client/upload_memory.hpp) drops CPU pixel
allocations for tree models, forest volumes, zombies, severed variants,
dogs and their reduced meshes once graphics initialization finishes. It
retains dimensions, image indices, materials and gameplay data. The main
scene and ground item images stay available. On glibc the client calls
`malloc_trim(0)` once to return unused heap pages. Other allocators still
benefit from releasing the pixels. Headless sessions and the authority
skip this cleanup.

The [zombie upload](../../src/zombie_renderer.cpp) keeps the shared GL
names for the renderer's lifetime. Its [lookup](../../src/renderer.cpp)
compares dimensions, the complete RGBA payload, internal format, both
filters, both wrap modes and anisotropy. Each model retains local texture
indices. The comparison copies disappear when zombie upload ends.

In a separate OpenGL capture of the full asset set, 140 requests for
256 × 256 character palettes produced one upload. Another 100 requests
for 64 × 64 cut textures produced one upload. The two remaining textures
preserve the ten characters, all reduced meshes and dismemberment variants.
The nominal saving for RGBA8 bytes with mipmaps is about 48.4 MiB.
Driver allocation counters also reflect storage layout and allocation
granularity, so the measured change can differ from this payload size.

## Reproduction and checks

Run a separate private server and a hidden graphical bot on the full
Gödöllő map at 1280 × 720, with 1,000 parked cars, vegetation, all ten
zombies and 10,000 reserved interior slots. Set both processes to
`--spawn -526.465 296.095 --time-of-day 12 --day-length 0`. Use the default
population or add `--zombie-count 100000 --zombie-radius 1000`. Connect
the client with `--bot --hidden --fullscreen --resolution 1280x720 --seconds 12`.
The world count excludes the interior reserve. The client receives nearby
actors, so this differs from the open-area benchmark drawing all actors.

Sample only the client process. Take the median of `VmRSS` in
`/proc/PID/status`, `Pss` in `smaps_rollup` and the DRM fdinfo memory
counters for GTT, VRAM and CPU, counting each DRM client ID once. Start
three seconds after spawn and stop 0.2 seconds before the client summary.
Peak RSS uses `wait4`'s lifetime high-water mark. All runs matched the
scene fingerprint for their population, spawned successfully, and had zero
client swap during the sampled interval.

All 960 daylight renders and 60 flashlight frames matched the baseline
byte for byte in RGB and depth masks. Authored locomotion and ragdoll
screenshots matched too. Focused tests cover pixel release, local texture
indices, dimensions, sampler and alpha differences, visible materials,
tree and forest rendering, zombies, shadows and multiplayer sessions.
Additional GPU checks exercised dogs and severed limbs.

## Separate compression experiments

These trials did not change the default client.

* **Zstandard level 3.** A lossless round trip of `output/godollo.glb`
  reduced 191.08 MiB to 46.24 MiB. Compressing the 350 packed animation
  buffers separately reduced 193.40 MiB to 136.46 MiB. Every decoded
  buffer matched its original bytes. The latter is a potential cache size,
  since the client currently bakes those buffers during loading. Neither
  result reduces the memory occupied by the decoded data in use.
* **BC3 vegetation.** In one extra run using both optimizations and the
  100-zombie world, the driver generated sRGB BC3 textures for the tree
  and forest models. All 13 textures reported the requested compressed
  format for every mip level. The total image payload including mipmaps
  went from 82.65 to 20.70 MiB. Median driver allocations were 1057.89 MiB,
  62.67 MiB below the two-run mean with both changes. Visual quality and
  frame time still need validation, especially at alpha-tested leaf edges.

For a future trial, [KTX2](https://github.khronos.org/KTX-Software/libktx/index.html)
could carry precomputed [BC3](https://registry.khronos.org/DataFormat/specs/1.3/dataformat.1.3.html)
mip levels. The experiment measured the GPU format only. It used the existing
decoded source images for tree card preparation and did not add a KTX2
loader. Those CPU preprocessing steps would still need source pixels or
equivalent precomputed metadata.
