# Gödöllő crop fields

This optional standalone viewer layer depicts a summer landscape. The field
boundaries are mapped. **Every crop choice in this snapshot is an estimate.**
Walking, collision, AI vision, projectiles, and the multiplayer map are unchanged.

```sh
.venv/bin/python tools/prepare_crops.py
cmake --build build --target godollo_viewer -j4
./build/godollo_viewer output/godollo.glb --crops --spawn 1743.107 1625.182
```

Preparation reads the published GLB and the cached OSM extract named by that
map. It only writes `osm/crops.json` beside the GLB. Rerun after changing the
map or the source outlines. Use `--map`, `--config` and `--input` for alternate
inputs. The loader checks the map SHA-256, CRS and projected origin before
building any render geometry. Removing `--crops` skips the entire layer.

| Place | Viewer spawn X Z in metres |
| --- | --- |
| Southeast maize interior | `1743.107 1625.182` |
| Road beside the same maize | `1889.435 1478.960` |
| Northwest maize | `-2630.135 -2461.006` |
| Eastern plots | `1677.983 225.308` |
| Southwest sunflowers | `-817.742 1657.241` |
| Tree line beside sunflowers | `-999.986 1341.475` |
| Southern wheat | `-799.211 2367.334` |

Use `--no-ground-fog` for a clear view of the low ground. The
[original benchmark](../../docs/benchmarks/crop-fields-2026-12-18.md) and
[optimization results](../../docs/benchmarks/crop-overdraw-2026-12-18.md)
include fixed angles and an in-game walk.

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

The six PNGs are original imagegen artwork. Transparent side views show
several plants per repeat. Separate opaque overhead textures tile across the
canopy. Like the [tree and shrub cards](../forests/README.md), the sides use
nearest texels, mipmaps, depth-writing cutouts and the game's unlit foliage
lighting. Overhead textures use trilinear filtering to limit aliasing.
The loader halves both dimensions with an alpha-weighted box filter. This
leaves visible pixels on leaves at arm's length. On S3TC hardware the
renderer uploads BC1 canopies and BC3 cutouts. Other devices use sRGB RGBA8.
Both paths leave the original PNGs untouched.

* **At a distance** the [loader](../../src/crop_layer.cpp) uses the forest
  volume triangulator on 8 m cells with clipped boundaries and holes.
  Terrain heights come from the published triangles. Only outer walls are
  needed on the continuous canopy. A spatial index groups up to 8 × 8 grid
  positions per field block for culling and batched index ranges.
* **At ground level** the [row builder](../../src/crop_rows.cpp) opens cells
  whose centres lie within 12 m of the eye snapped to metres. It clips lines
  along the field's long axis. Each bowed strip covers up to 4.2 m of plants.
  Cells keep their clipped rows and sampled elevations until they leave the
  opening. Each crop has a separate instance buffer. Turning in place reuses
  the uploaded strips. Wheat retains a lower solid canopy under its ears.
  Short wind motion and a slight lean break the parallel silhouettes.
* **Overdraw** is limited to three rows per side of an aisle inside tall
  fields at ground level. Near boundaries, gaps and roads, above the plants
  and in wheat, thinning starts at 3.5 and 7 m across the planting direction.
  A textured backing closes the opening at the next solid cell. In ordinary
  daylight [near rows](../../src/crop_renderer.cpp) draw opaque middles first,
  then cutout roots and tips. Each band is two joined quads. Tall rows within
  1.1 m laterally keep their full cutouts. The night and restricted forest
  shaders use one cutout band per strip. The forward renderer draws rows and
  canopies before the terrain to reject hidden fragments early.
  The optional surface buffer draws crops after resolve. Canopies stamp the
  nearby soil mask and suppress grass tufts. The prototype casts no crop
  shadows. The moving boundary can still show a straight edge or pop, and
  the overhead pattern repeats across large parcels.
