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

With the sky enabled, a distance tint takes over as the fine texture fades
from 25 to 65 metres. Grass shifts toward muted green or dry ochre and
paths become cooler. This changes the colour seen through the haze without
adding fog. The shader applies the tint after material cache lookup so it
can follow the camera and fade at dusk. It needs no extra texture reads.

## Shoulders, soil and grass blades

The [cosmetic detail slider](../../docs/VIEWER.md#settings) enables the local
field on Cached and Full. Low keeps road grain and grass strokes, with one
broad sample for patches of dry grass. Off keeps the original ground colours.
Both lower settings skip field updates and the directional grass lookup. Existing
textures stay resident so switching back does not require a reload.

[GroundDetail](../../src/ground_detail.cpp) captures a 64 m square around the
camera into a 512×512 RGBA16 texture. It reuses the scene, ground chunk and tree
indexes. The capture snaps to whole metres and refreshes when the eye moves
more than 7 m on any axis. Its channels store relative terrain height, roof wear or
railway/water exclusion, road coverage and soft trunk or crop footprints.
Overlapping roads combine into one mask so junctions have no internal dusty
seams. Shrubs leave no trunk marks. The two coarser mip levels filter the
mask for shoulders and soil.

On the first capture [surface_patterns.frag](../../shaders/surface_patterns.frag)
bakes two mipmapped RGBA8 tiles. The 4 m gravel tile stores erosion, coverage,
signed distance to pebble outlines and stone brightness. The 8 m wide wall
tile stores the combined colour of mineral deposits, silt and moss, plus the
fraction of the original paint that shows through. Its vertical range is
2 m. The live shader samples ground height 19 cm outside the wall, so the
damp band follows slopes. The effect fades between 14 and 22 m from the eye.
Both tiles are sampled after material page lookup to preserve close detail
and keep temporary field coverage out of cached wall paint.

Generated facades already store per-building wear in vertex alpha.
[Building appearance](../../src/building_appearance.cpp) stores the complementary
value in opaque roof alpha so unpainted exteriors with default alpha 1 stay
clean. Added grime is zero up to 20% wear and reaches full strength at 80%,
with a smooth transition. The roof footprint carries this weight in the
green channel from 0.95 to 1.0, above the water and railway code of 0.94.
It scales the soil border and the amount of extra grass. Even clean roofs
exclude grass from their footprint. Roadside growth works independently.

On each field refresh [ground_edges.frag](../../shaders/ground_edges.frag)
filters the road union and probes roof footprints once per field texel.
The resulting RGBA8 texture packs shoulder proximity, building influence,
road coverage and soil coverage. Tracks and water exclude grass without
seeding moss. Soil and dust fade between 16 and 24 m.

## Directional grass

[The offline baker](../../tools/bake_grass_views.cpp) paints one four-metre
square of bent blades, sparse seed heads and short undergrowth. It projects
the same patch along 16 horizontal directions, starting at east (+X) and
turning toward south (+Z). It wraps each stroke before testing height and
averages 4 × 4 samples per pixel. The [grayscale atlas](grass_views.png)
contains four rows of four 512 × 512 views. The [overhead tile](grass_overhead.png)
projects the same blades straight down. A wider brush keeps foreshortened
tips visible. The average of all side views softens the gaps between clumps
without favouring one direction. The baker matches both images' mean brightness.
Both clients ship the two images. To regenerate them for inspection, run

```bash
cmake --build build --target bake_grass_views
./build/bake_grass_views build/grass_views.png build/grass_overhead.png
```

[The loader](../../src/ground_textures.cpp) pairs each view with its next
neighbour, wrapping from 15 to 0. [GroundDetail](../../src/ground_detail.cpp)
uploads the pairs and the overhead tile as one BC5 array with per-layer
mipmaps. The 17 layers use about 5.67 MiB on the GPU, including while Low
or Off is selected. All layers use world coordinates so the patch stays
put as the local field moves. The 5.2 cm reference plane and 2.45 horizontal
metres per vertical metre are shared with the baker.

The shader selects the view for each point on the ground using the angle
from the eye below the horizon. Up to 40° it blends neighbouring directions
from one filtered sample. Between 40° and 70° it smoothly mixes in the
overhead tile. At 70° and steeper it reads only that tile, with no horizontal
offset or azimuth. This keeps the grass directly underfoot from spreading
out in a radial pattern around the player.

[The shader](../../shaders/basic.frag) applies blade contrast to the local
terrain colour after looking up any cached material. Dry patches keep their
straw colour. A small amount of grass reaches the outer roadside and worn
foundations even on neutral terrain. A separate exclusion mask keeps blades
off tracks, water and building footprints without adding dirt. Contrast
starts softening at 3 m and reaches zero at 21 m. Lighting, ambient occlusion
and depth come from the ground. The blades have no separate geometry,
animation, silhouettes, collision or shadow pass.

See the [comparison benchmark](../../docs/BENCHMARKS.md#ground-detail-cost).
