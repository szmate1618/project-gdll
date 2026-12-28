# Máriabesnyő

This level covers **1,000 × 4,000 m** immediately east of Gödöllő. It uses
column 7, rows 2–5 of the projected grid, counted from north to south.
The basilica lies across the boundary between rows 3 and 4.

The longitude/latitude bbox in [config.json](config.json) encloses the
download area. `projected_bounds_m` gives the exact playable rectangle in
[west, south, east, north] order in the configured metric CRS. The level
has its own origin and elevation datum.

## Rebuild the complete level

Use the [project setup](../../README.md#setup-and-run-on-linux) and prepare
Gödöllő and its tree calibration first. From the project root, run

```sh
cmake --build build --parallel 4 --target prepare_map prepare_vegetation
.venv/bin/python tools/prepare_mariabesnyo.py --offline
```

Omit `--offline` to fetch missing sources. The [builder](../../tools/prepare_mariabesnyo.py)
stores map rasters and the separate road, water, pole and guardrail queries
under `data/maps/mariabesnyo/`. The tree survey uses the shared, query-keyed
`data/raw/osm/` cache. The builder stages the level beside
`output/mariabesnyo/`, validates the map, navigation and runtime dependencies,
then replaces the generated files together with rollback on error. It leaves
Gödöllő’s map and processed rasters alone.

Rerun the complete builder after changes to the level, water or planting
outlines. The generic terrain generator alone leaves existing placement
files tied to their previous map fingerprint.

## What gets placed

- The [basilica and monastery](../../assets/buildings/mariabesnyo-basilica/README.md)
  have an authored exterior and a walkable interior based on the historical
  plan. The front entrance leads to the lower church and the uphill entrance
  to the monastery. See the [game floor plan](../../assets/buildings/mariabesnyo-basilica/floorplan.png).
- The road and rail meshes divide overlapping pavement and ballast. Marked
  pedestrian crossings use the shared zebra paint. Water preparation cuts
  beds for lakes and streams and fits decks, paving and handrails to crossings.
- The pole survey is clipped to the projected boundary. The same roadside
  lighting rules as Gödöllő choose working lights. A guardrail query with
  no matching ways produces an empty layer.
- [Farmland](farmland.geojson) preserves the two parts of OpenStreetMap
  relation 11000944. Wheat is a visual estimate for an early cereal. The
  western part was green in May and largely bare in July in the 2025
  Sentinel imagery. [Shared cover](../../assets/crops/cover.geojson) supplies
  reedbed 6674304. No mapped hedge or scrub intersects this level in the survey.
- Mapped trees and rows retain their positions. The tuned2 detector uses
  the target’s 10 m pixels and terrain with the separately verified Gödöllő
  reference. Its accuracy here is uncalibrated. Generated forest and
  satellite trees leave roads, tracks, water, buildings and planted fields
  clear. This also keeps bridge approaches open.
- [Parking](parking.json) records authored roadside spots for free play.
  Positions are local X east and Z south in metres. Positive yaw rotates
  south toward east. The builder fits the vehicle underside to the published
  terrain. The [campaign](../../docs/CAMPAIGN.md) controls its own vehicles.

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright),
[ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/). Contains modified
Copernicus Sentinel data 2025. See the [data notices](../../ATTRIBUTION.md).

## Inspect and ship

The game loads the prepared vegetation automatically. Enable plant cover
in the standalone viewer with `--crops`.

```sh
./build/godollo_viewer output/mariabesnyo/mariabesnyo.glb --crops --spawn -300 385
```

| Place | Nearby X Z in metres |
| --- | --- |
| Besnyői-patak bridge | `-300 385` |
| Basilica street façade | `-346 56` |
| Zebra crossing near the basilica | `-354 -31` |
| Northern zebra crossing | `-242 -1716` |
| Reedbed | `-448 -1898` |
| Wheat field | `-292 1507` |
| Working lamp at night | `-420 42` |

The [portable asset pack](../../multiplayer/README.md#portable-asset-pack)
automatically includes this level beside Gödöllő. Keep the matching
navigation, vegetation, water, poles, lamps and car placements with the map.
Use a fresh extraction directory for each release.
