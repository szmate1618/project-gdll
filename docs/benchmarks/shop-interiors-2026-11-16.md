# Small-shop interior validation

Publication: `output/godollo.glb`, without regeneration or map edits.
SHA256: `b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
Baseline: `e130a82`, with generic utility layouts and the household/prefab catalog.

## Published shops

| Measurement | Result |
| --- | ---: |
| Eligible source records | 23 |
| Fitted small-shop layouts | 12 |
| Connected fitted layouts | 12 |
| Fitted stockrooms and staff toilets | 6 of each |
| Other candidates retaining connected generic interiors | 10 |
| Candidate without an exterior entrance | 1 |
| Initial physical props, seed 42 | 880 |
| Standing-capsule samples clear against initial props | 5,107 |

The ten generic fallbacks exceed the small-shop size limit. The specialization
does not convert every retail category or create shop rooms in residential
buildings. All prepared exterior entrances remain in sales space; generated
door locations do not identify delivery access.

The furnishing audit builds the original navigation graph, places native shop
contents, then samples a 30 cm-radius, 1.8 m-tall capsule every 8 cm along graph
edges, with a 5 mm contact skin. Collision queries isolate the newly introduced
props. This validates their initial placement before simulation, independently
of whether the bare layout's graph is connected.

Three connected-wing layouts initially exposed a mismatch between approximate
room-center routes and the actual navigation graph: `building_way_272781442_0`,
`building_way_274084530_0` and `building_way_286802659_0`. Wall racks or gondola
price rails crossed the real routes. Placement now reserves the graph's exact
ground-floor edges and standing nodes, including clearance beyond path ends.
L-shaped, courtyard and narrow-entry regressions cover these cases; a narrow
entrance section can delegate checkout and refrigeration to another sales room.

## Application and test checks

- Viewer, client and dedicated server build successfully.
- Twenty-seven focused CPU suites pass, including existing family/prefab,
  utility, navigation and zombie-interior checks. Targeted shop and multiplayer
  suites were rerun after the final display-density adjustment.
- Native furniture, floorplan, apartment and shop GPU checks pass.
- The existing full town completes a hidden two-frame viewer smoke test.
- Fixture tests cover exact box colliders and masses, window/door clearance,
  actual standing-player routes, compound shelf support after 120 physics
  steps, reflected geometry, seed repeatability and the 80-item budget.
- Standalone lifecycle tests preserve moved/collected contents and supporting
  floors through reentry, avoid refilling emptied shops and reset for a new
  mission. Multiplayer tests cover independently generated rooms/door IDs,
  native model/pose/mass replication and item removal.

The representative `building_way_1339109106_0` is a 67.31 m² convenience store
with sales floor, stockroom, staff toilet and two internal doors. Production
generation, population and physics create its previews. The synthetic 12×16 m
shop exercises the same path with a larger sales floor.

## Reproduction

```bash
cmake --build build -j4 --target audit_shop_interiors test_shop_floorplan test_shop_furniture test_shop_furnishing test_shop_renderer
ctest --test-dir build -R '^viewer_shop_(floorplan|furniture|furnishing)$|^multiplayer_shops$' --output-on-failure
./build/audit_shop_interiors output/godollo.glb --furnish
./build/test_shop_renderer build/shop-preview/shop
./build/test_shop_renderer build/shop-preview/published output/godollo.glb building_way_1339109106_0
```

GPU captures require a display. Cutaways alter only the visual walls/ceiling;
placement and physics retain the complete building. Local captures live in
`build/shop-preview/`; final logs include `build/shop-final-publication-audit.log`,
`build/shop-final-tests.log` and `build/shop-final-targeted-tests.log`.
