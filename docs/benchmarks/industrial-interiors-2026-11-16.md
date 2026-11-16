# Garage, workshop and warehouse validation — 2026-11-16

The existing `output/godollo.glb` publication was read without generation or
asset updates. Its SHA-256 remained
`b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.

## Published-map coverage

`audit_industrial_interiors --furnish` examined all directly eligible sources
with seed 42. Classification retained authored/residential priority, original
storeys and the existing activity-selection policy.

| Result | Count |
| --- | ---: |
| Eligible metadata records / building sources | 110 / 110 |
| Generated specialized layouts | 109 |
| Supported connected layouts | 107 |
| Connected garages, including garage blocks | 95 |
| Connected workshops | 6 |
| Connected warehouses | 6 |
| Layouts with storage / staff WC | 7 / 7 |
| Open-layout retries needed after service fitting | 0 |
| Initial independent physical props | 1,588 |
| Original navigation standing/edge capsule samples clear | 27,845 |
| Connected layouts safely left without props | 0 |

Capsules use the real 0.30 m standing radius and 1.8 m height, 5 mm skin,
and samples at most 8 cm apart. The audit checks introduced prop colliders
independently of existing map geometry and closed door leaves. This checks
initial placement; fixture tests additionally simulate 120 physics steps.

Three candidates retain inherited shell/access limitations. The warehouse
`building_way_192102341_0` has a roughly 21,292 m², 77-vertex footprint, beyond
the existing section-area and shell-tracing limits. Garages
`building_way_273216978_0` and `building_way_389207237_0` have basement doorway
thresholds roughly 0.83 m and 0.85 m above their supporting floor, exceeding
the supported 0.30 m step. Generic utility generation also rejects or fails
navigation for these candidates. The furnishing pass does not loosen those
limits or invent access geometry.

The shared placement extraction preserved shop coverage: 12 connected shops,
880 physical props and 5,180 clear capsule samples. The extra standing-node
checks account for the increase from the previous edge-only sample count.

## Focused checks and captures

The model, floorplan, furnishing, residential/utility regression and multiplayer
checks passed in 34 focused CPU suites. After the final local-roof headroom and
compact-shelf-content changes, all six affected furnishing/multiplayer suites
were rebuilt and passed again. Coverage includes transformed/reflected shells,
complex wings/courtyards, explicit upper floors, lower-roof storage fallbacks,
actual support boards, deterministic placement, moving/collecting/reentry and
mission reset. Multiplayer checks cover native model/mass/pose identity,
matching room purposes, stable door IDs and the content fingerprint.

Viewer, multiplayer client and dedicated server builds succeeded. The initial
build reported only the existing unused `debugMessage` warning in `main.cpp`;
the final incremental build had no warnings.

Hardware OpenGL checks passed for the complete 42-item native furniture
catalog, the three industrial fixtures, the shop renderer and the existing
floorplan renderer. Production fixtures were rendered after 120 physics steps.
Actual-map first-person and floor-cutaway captures were inspected for:

| Building | Profile | Area | Physical props |
| --- | --- | ---: | ---: |
| `building_way_925265916_0` | Garage | 25.78 m² | 9 |
| `building_way_299802891_0` | Workshop | 171.66 m² | 37 |
| `building_way_249483427_0` | Warehouse | 128.49 m² | 43 |

The full published map also completed a two-frame hidden viewer smoke run
with fixed simulation steps, trees/zombies/cars disabled, and no GL errors.

## Reproduce

Build the targets before running the tools:

```sh
cmake -S . -B build
cmake --build build -j4 --target audit_industrial_interiors audit_shop_interiors test_industrial_renderer test_shop_renderer test_floorplan_renderer test_furniture_renderer godollo_viewer
./build/audit_industrial_interiors output/godollo.glb --furnish
./build/audit_shop_interiors output/godollo.glb --furnish
./build/test_industrial_renderer build/industrial-preview/fixture
./build/test_industrial_renderer build/industrial-preview/published-garage output/godollo.glb building_way_925265916_0 garage
./build/test_industrial_renderer build/industrial-preview/published-workshop output/godollo.glb building_way_299802891_0 workshop
./build/test_industrial_renderer build/industrial-preview/published-warehouse output/godollo.glb building_way_249483427_0 warehouse
./build/test_shop_renderer build/industrial-preview/shop-regression
./build/test_floorplan_renderer
./build/test_furniture_renderer build/industrial-preview/catalog
./build/godollo_viewer output/godollo.glb --hidden --frames 2 --fixed-step --no-trees --no-zombies --no-cars
```

Captures and raw logs remain ignored build artifacts. See the
[profile guide](../INDUSTRIAL_INTERIORS.md) for behavior and focused CPU commands.
