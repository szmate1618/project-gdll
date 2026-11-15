# Máriabesnyő: column 7, rows 2–5

This separate map covers exactly **1,000 × 4,000 m (4 km²)** immediately east
of the configured Gödöllő level, using its projected grid alignment. Rows are
numbered from north to south. The basilica lies across the row 3/4 boundary.

`config.json` here records the grid selection and absolute UTM bounds. Its
longitude/latitude bbox encloses those bounds for source downloads. The optional
`projected_bounds_m` rectangle clips generated geometry and fixes the terrain
extent; values are `[west, south, east, north]` in the configured metric CRS.
The map has its own local origin and elevation datum.

Build the self-contained terrain/building/road/railway/fence GLB and navigation:

```bash
.venv/bin/python -m src.generate \
  --config maps/mariabesnyo/config.json \
  --workspace data/maps/mariabesnyo \
  --output output/mariabesnyo/mariabesnyo.glb \
  --no-tree-preparation
```

The workspace owns its source downloads and processed rasters. The output
directory owns its GLB, navigation, attribution and report. Neither the main
`config.json`, `output/godollo.glb`, nor the main processed rasters are replaced.
Add `--offline` to rebuild from the separate source cache. Custom workspace and
output options are paired and support full generation only.

Prepare mapped trees, tree rows and runtime forests:

```bash
.venv/bin/python tools/prepare_osm_vegetation.py \
  --config maps/mariabesnyo/config.json \
  --map output/mariabesnyo/mariabesnyo.glb
```

Apply the tuned2 tree detector, validating the original Gödöllő calibration
separately from the Máriabesnyő inference area:

```bash
.venv/bin/python tools/prepare_trees.py \
  --config maps/mariabesnyo/config.json \
  --map output/mariabesnyo/mariabesnyo.glb \
  --image data/maps/mariabesnyo/data/raw/sentinel/sentinel_rgb_TARGET.tif \
  --reference-config config.json \
  --reference-map output/godollo.glb \
  --reference-image data/raw/sentinel/sentinel_rgb_1634a030a25fb17e.tif
```

Replace `sentinel_rgb_TARGET.tif` with the source path recorded in the new
`report.json` under `sources.sentinel.path`. The original calibration's exact
image, forest reference, learned colour model, recall profile and precision
profile must pass their existing fingerprint checks. Detection uses only target
pixels and target terrain, excludes target forests, and deduplicates within 6 m
of mapped OSM trees. Applying the learned model to a neighboring area is a
transfer experiment; its accuracy has not been calibrated there. Native 10 m
pixels supply approximate canopy positions rather than resolved trunks.

Load the independent map with the normal viewer:

```bash
./build/godollo_viewer output/mariabesnyo/mariabesnyo.glb --fps
```

Keep the `osm/` directory and `trees.instances.json` beside the map. As with
Gödöllő, the GLB embeds terrain imagery and built geometry; the application loads
forests and tree instances from fingerprinted companion files and shared assets.
Use `--vegetation osm` for mapped trees and forests alone.
