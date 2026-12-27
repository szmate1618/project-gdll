# Ground detail

`Grass004_1K-JPG_Color.jpg` is the unmodified 1024×1024 color map from
[Grass 004 by Lennart Demes / ambientCG](https://ambientcg.com/view?id=Grass004).
Downloaded from `https://ambientcg.com/get?file=Grass004_1K-JPG.zip`.
SHA-256: `9e1c60da44b34a9738b1256ba827541f097dc583521b1d281e61b5f4b4217bc5`.
The published tile covers approximately 1.4×1.4 metres.

Released under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/),
including commercial use, modification and redistribution without attribution.
See [ambientCG's license statement](https://docs.ambientcg.com/license/) and
[the shipped notice](../../credits/assets/TERRAIN_GRASS.txt).

## Surface textures

At load time, [ground_textures.cpp](../../src/ground_textures.cpp) normalizes
the grass image in linear light and adds short, sloping strokes to the
same tile. The loader also generates seamless 512×512 textures
for the road types present in the scene. The asphalt pattern combines grain
and sparse, tapering cracks. Dirt uses several sizes of noise. Gravel uses
the distance to jittered aggregate centres. These patterns need no downloads
or map regeneration.

Each mipmapped RGBA8 tile stores a brightness multiplier, two horizontal
normal offsets and a broad noise pattern. [The town shader](../../shaders/basic.frag)
uses world X/Z metres so the detail crosses mesh boundaries. The grass tile
repeats every 1.4 m, asphalt every 4.7 m, and dirt and gravel every 2.15 m.
Grass combines the noise pattern at 28 m with a rotated 5.5 m sample to
mix irregular patches of olive grass and dry straw.
The opaque daylight terrain pass reads the fine grass tile before its
distance and coverage checks. This lets the GPU select the mip level from
neighbouring pixels and reuse the sample with either live or cached ground
colour. Mixed surfaces still use explicit texture gradients.
The original terrain colour controls grass coverage. The asphalt treatment
also runs before wet sheen and puddles during rain.

## Shoulders, soil and grass blades

[GroundDetail](../../src/ground_detail.cpp) captures a 64 m square around the
camera into a 512×512 RGBA16 texture. It reuses the scene, ground chunk and tree
indexes. The capture snaps to whole metres and refreshes when the eye moves
more than 7 m on any axis. Its channels store relative terrain height, green
brightness or a roof/railway exclusion, road coverage and soft trunk footprints.
Overlapping roads combine into one mask so junctions have no internal dusty
seams. Shrubs leave no trunk marks. The two coarser mip levels filter the
mask for shoulders and soil. With all four surfaces loaded, the tiles and
local map use about 12 MiB of GPU memory including mipmaps.

[Grass tufts](../../shaders/grass_tuft.vert) use one instanced draw with five
opaque triangles per tuft. World cells give stable root positions at exact
terrain sample centres. The vertex shader skips covered, bare and distant
samples and shrinks blades near the cutoff. The local mask resolves 12.5 cm
per sample, so fine boundaries and narrow overhangs are approximate. There is
no GPU readback, physics, replication or shadow casting for these blades.
See the [comparison benchmark](../../docs/BENCHMARKS.md#ground-detail-cost).
