# Gödöllő fields, hedges, reedbeds and scrub

The game displays this summer landscape by default on levels with a prepared
`osm/crops.json`. The [town packager](../../multiplayer/README.md#portable-asset-pack)
includes the layer and its textures. The standalone viewer uses `--crops` or
`--scrub-clumps` to opt in. Both programs suppress the layer with `--no-trees`
or `--vegetation none`. Field boundaries are mapped. **Every crop choice in
this dataset is an estimate.** Mapped plants can hide players from zombies.
They remain passable and bullets travel through them.

```sh
.venv/bin/python tools/prepare_crops.py
cmake --build build --target godollo_viewer -j4
./build/godollo_viewer output/godollo.glb --crops --spawn 1743.107 1625.182
```

Preparation reads the published GLB and the cached OSM extract named by that
map. It only writes `osm/crops.json` beside the GLB. Rerun after changing the
map, the adjacent `water.glb` or the source outlines. Use `--map`, `--config`,
`--input` (farmland) and `--cover` (other plants) for alternate inputs.
The loader checks the map SHA-256, CRS and projected origin before building
any render geometry. Version 2 also checks the water companion's presence
and SHA-256. Use `--fields-only` during preparation to reproduce the original
version 1 layer. Both formats work in the game and the standalone viewer.
To [bake the textures](../../docs/ASSET_COMPRESSION.md) for a level with
`osm/crops.json`, build `prepare_vegetation` and run
`.venv/bin/python tools/prepare_runtime_assets.py --no-zombies` before packaging.
Use the same `--map` for both preparation steps.

| Place | Viewer spawn X Z in metres |
| --- | --- |
| Southeast maize interior | `1743.107 1625.182` |
| Road beside the same maize | `1889.435 1478.960` |
| Northwest maize | `-2630.135 -2461.006` |
| Eastern plots | `1677.983 225.308` |
| Southwest sunflowers | `-817.742 1657.241` |
| Tree line beside sunflowers | `-999.986 1341.475` |
| Southern wheat | `-799.211 2367.334` |
| Hedge beside the street | `1818.780 575.473` |
| Úrréti-nád reedbed | `-1734 -2329` |
| Scrub beside the stream | `299.300 1875.430` |

Use `--no-ground-fog` for a clear view of the low ground. The
[original benchmark](../../docs/benchmarks/crop-fields-2026-12-18.md) and
[optimization results](../../docs/benchmarks/crop-overdraw-2026-12-18.md)
include fixed angles and an in-game walk.

## Mapped plant cover

[cover.geojson](cover.geojson) contains the nine `barrier=hedge` ways,
three `wetland=reedbed` polygons and seven `natural=scrub` areas intersecting
the town in the cached October 2026 vegetation API tiles. It retains WGS84
coordinates, OSM identifiers, relevant tags and multipolygon holes. The
extract uses the same source and license as the farmland below. ©
[OpenStreetMap contributors](https://www.openstreetmap.org/copyright),
[ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/).

Preparation clips around buildings, roads and railways. When `water.glb` is
present, it projects the published water surfaces to exclude the full width
of each stream and lake. The priority on overlaps is hedges, reeds, scrub,
explicit crop tags and finally estimated crops. Only farmland marks tilled
soil. Hedge dimensions, reed height, shrub spacing and individual species
are visual estimates.

* **Hedges** follow the mapped lines (754 m before clipping). A 1.1 m wide
  buffer forms a continuous prism. Closed ways retain their open centres.
  The top sits at 1.44 m and the leafy fringe reaches 1.72 m. Both persist
  at close range. No internal walls divide adjacent cells.
* **Reeds** cover 8.30 ha after exclusions. Two irregular sets of bowed strips
  cross each other at ground level. Each strip spans up to 4.2 m and uses
  the crop renderer's wind and near depth passes. Tall plumes extend above
  a 1.27 m opaque canopy. The canopy remains visible from above and outside
  the 12 m detail opening.
* **Scrub** occupies 22.28 ha after exclusions. OSM IDs seed scattered
  clumps of 11,414 shrubs in total. The [forest shrub atlas](../forests/README.md)
  supplies two upright cards and a horizontal crown per bush. Blocks use
  all three within 35 m of their bounds and just the dominant viewing axis
  beyond that. A block can visibly change shape at the transition.

The game enables distant clumps by default. In the standalone viewer,
`--scrub-clumps` includes `--crops`. Beyond the same
35 m cutoff it replaces groups of three or more overlapping shrubs with
low, eight-triangle mounds textured with a warmer version of the forest
canopy. Each member must overlap the central bush in the same 64 m block
and mapped patch. If the outline misses a root or a corner has no terrain
support, that group is skipped. Ungrouped bushes keep one card. This
uses the opaque daytime shader. Night, dynamic lights and the short
old-forest view use the original cards. See the [timings and visual
tradeoffs](../../docs/benchmarks/scrub-clumps-2026-12-19.md).

Daylight scrub uses a simpler lighting program by default, with or
without distant clumps. If a visible block uses all three cards, the
live shrub batch first writes a depth biased slightly away from the camera
for leaves that pass the [alpha test](../../shaders/scrub_depth.frag).
The colour pass repeats the mask and writes the actual depth with the usual
strict depth test. This preserves draw order when leaves tie. Distant-only
batches skip the extra draw. Night, dynamic lights and restricted
old-forest views keep the original shader. Use `--crops --no-fast-scrub`
to force that shader in daylight too. See the [close scrub
comparison](../../docs/benchmarks/near-scrub-2026-12-19.md).

Hedges, reeds and scrub share the optional layer's culling, vegetation cache and draw
order. These plants cast no shadows.
At shallow angles the reedbed can show straight
edges and the top texture can repeat. The [eight cameras](../../tests/cover_views.txt)
and [benchmark](../../docs/benchmarks/plant-cover-2026-12-18.md) cover the
bank, dense interior, streets and scrubland.

## Zombie sight

The standalone viewer and multiplayer host check [plant cover](../../src/crop_cover.cpp)
on the same sight lines used for detection and starting an attack. Wheat can
hide a player's feet while leaving their head visible. A zombie can see down
a clear aisle between maize or sunflower rows. Reeds have two crossing sets
of rows. Hedges have a dense core and a leafy fringe. Each scrub bush uses
its three original cards, so the gaps between bushes stay open.

The simulation uses the terrain and clipped field outlines from the map,
including holes. It checks upright plants at rest against the source alpha
masks. Wind, camera position, texture compression and distant
scrub clumps do not change the result. A spatial index selects 8 m cells
along the ray. Detailed rows are generated on demand and the host keeps
up to 1,024 cells for subsequent checks.

## Movement and explosions

Brushing against maize, sunflowers, wheat, reeds, hedges or scrub makes
the same [rustle](../../docs/AUDIO.md#undergrowth-contact) as a leafy forest
bush. Zombies can hear it even with audio muted. The detector sweeps the
player's body through the planted rows, dense wheat and hedge bases, and
individual scrub bushes. A clear path stays quiet if the player's body fits.
Sight and movement share the cell index and cached terrain samples.

Grenades push nearby plants outward, followed by a short rebound. The
[vertex shader](../../shaders/crop.vert) uses the forest shrub pulse, with
a 12 m radius and a 0.9 s duration. Roots stay fixed. All cards in a scrub
bush bend together, including in the depth pass. Movement noise and sight
continue to use the resting plants.

## Boundaries and crop choices

[farmland.geojson](farmland.geojson) contains the 21 OSM `landuse=farmland`
ways and assembled multipolygons intersecting the project area in the cached
October 2026 vegetation API tiles. Missing relation members were completed
from the OSM API. Coordinates are WGS84 longitude, latitude. The file retains
OSM IDs, holes and names, with the additional local property `estimated_crop`.
© [OpenStreetMap contributors](https://www.openstreetmap.org/copyright),
[ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/).

The [preparer](../../src/crop_fields.py) gives an explicit `crop` property
priority over all estimates and reserves unsupported named crops from planting.
Supported values are `maize` (also `corn`), `sunflower` and `wheat`. It clips to
the map, clears mapped buildings, roads and railways, and claims overlapping
ground once. Ways 271988676 and 309944094 cover the same land. The result
has 20 records over 419.14 ha, including 93.45 ha of maize, 32.98 ha of
sunflowers and 292.71 ha of wheat. A record can include several separate plots.

Contains modified Copernicus Sentinel data 2025. The estimates use six
10 m Level-2A true-colour images for tile 34TCT from the
[Sentinel-2 archive](https://registry.opendata.aws/sentinel-2-l2a-cogs/).
The numbers below are the percentage of pixels with green above red inside
sample outlines before removing roads and buildings. This is a rough seasonal
colour cue. Clouds, cut fields, weeds and mixed trial plots can all affect it.

| OSM feature | May 1 | Jun 15 | Jul 5 | Jul 14 | Aug 13 | Sep 20 | Depiction |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| relation/18178784 | 46 | 22 | 16 | 35 | 41 | 31 | Maize |
| relation/7221451 | 81 | 38 | 27 | 40 | 27 | 61 | Maize |
| way/273235530 | 71 | 30 | 13 | 21 | 16 | 72 | Maize |
| way/228381723 | 1 | 33 | 20 | 38 | 17 | 6 | Sunflower |
| relation/6660746 | 76 | 27 | 12 | 24 | 6 | 70 | Wheat |
| way/228382158 | 72 | 5 | 1 | 4 | 1 | 75 | Wheat |

The eastern and northwest patches kept relatively more summer green.
The southeast assignment is weaker and could also be a cereal rotation.
The southwestern sunflower plot greens up after a bare May and fades late
in summer. Wheat stands in for earlier cereals elsewhere. The textures show
all three at a recognizable growth stage together. The imagery cannot tell
maize from sunflower reliably or confirm a current planting. Edit the
estimates in the source to change the scene. See the [data notices](../../ATTRIBUTION.md).

## Rendering

The ten PNGs are original Imagegen artwork. Transparent side views show
several plants per repeat. Separate opaque overhead textures tile across the
canopy. Like the [tree and shrub cards](../forests/README.md), the sides use
nearest texels, mipmaps, depth-writing cutouts and the game's unlit foliage
lighting. Overhead textures use trilinear filtering, with up to 4×
anisotropic filtering on the wheat canopy for shallow views.
The [shared image filter](../../src/vegetation_texture.cpp) halves both
dimensions of the cutouts and weights colors by alpha to keep leaf edges
bright. For repeating field tops, it rounds the half-size dimensions to
the nearest power of two (512 × 512 for the supplied tiles). This keeps the small
compressed mips free of partial edge blocks down to 4 × 4. The
offline baker stores BC1 canopies and BC3 cutouts in KTX2 with Zstandard
compression. It reuses the full-size forest shrub atlas and prepares a
separate warm canopy for distant scrub. On S3TC hardware the renderer
uploads all mip levels directly. Missing or invalid prepared files fall
back to the same filtering on the original PNG and driver compression.
Other devices use sRGB RGBA8.

* **At a distance** the [loader](../../src/crop_layer.cpp) uses the forest
  volume triangulator on 8 m cells with clipped boundaries and holes.
  Terrain heights come from the published triangles. Only outer walls are
  needed on the continuous canopy. A spatial index groups up to 8 × 8 grid
  positions per field block for culling and batched index ranges.
* **At ground level** the [row builder](../../src/crop_rows.cpp) opens tall crop cells
  whose centres lie within 12 m of the eye snapped to metres. It clips lines
  along the field's long axis. Each bowed strip covers up to 4.2 m of plants.
  Cells keep their clipped rows and sampled elevations until they leave the
  opening. Each crop has a separate instance buffer. Turning in place reuses
  the uploaded strips.
  Short wind motion and a slight lean break the parallel silhouettes.
* **Wheat** keeps its low, solid canopy. Successively sparser rows sink
  into that surface by 7, 11, 15 and 21 m, with a separate height fade
  for flight. The [vertex shader](../../shaders/crop.vert) uses the moving
  eye for the fade. Only the conservative CPU selection snaps to metres.
  At a shallow viewing angle the [canopy shader](../../shaders/basic.frag)
  blends in warm, overlapping ears and follows the same 46 cm row spacing.
  The row pattern fades before it becomes too fine to resolve. Steep views
  retain the overhead texture. The [crop renderer](../../src/crop_renderer.cpp)
  groups whole cells inside that steep viewing angle into one batch and skips
  the extra texture lookup and row shading. It checks the farthest corner
  against the block's highest point. Cells crossing the angle threshold,
  distant scene captures and blast motion keep the full calculation. Sight
  and movement still use full-size rows.
* **Overdraw** is limited to three rows per side of an aisle inside tall
  fields at ground level. Near boundaries, gaps and roads or above the plants,
  thinning starts at 3.5 and 7 m across the planting direction.
  A textured backing closes the opening at the next solid cell. In ordinary
  daylight [near rows](../../src/crop_renderer.cpp) draw opaque middles first,
  then cutout roots and tips. Each band is two joined quads. Tall rows within
  1.1 m laterally keep their full cutouts. The night and restricted forest
  shaders use one cutout band per strip. The forward renderer draws rows and
  canopies before the terrain to reject hidden fragments early.
  The optional surface buffer draws crops after resolve. Farm canopies stamp the
  nearby soil mask and suppress grass blades. The prototype casts no crop
  shadows. The moving tall-crop boundary can still show a straight edge or pop, and
  the overhead pattern repeats across large parcels.
