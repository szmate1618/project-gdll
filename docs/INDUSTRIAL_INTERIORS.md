# Garages, workshops and warehouses

These profiles use the normal runtime floorplan and ground-item systems. They
do not require map regeneration or a saved demonstration room. Opening an
eligible building streams its supported layout. Approaching within 3 m or
entering triggers the first furnishing attempt for the session.

## Source evidence and layouts

`industrial_floorplan` specializes the existing utility layout using the
direct source object's selected activity:

| Source activity | Profile | Furnishings |
| --- | --- | --- |
| Garage or garage block | Garage | Wall-side workbench and tool storage; clear central space |
| Workshop, including car repair and supported crafts | Workshop | Workbenches, tool cabinets, toolboxes and parts bins |
| Warehouse | Warehouse | Pallet racks, pallets, shipping crates, cartons and hand trucks |

The existing activity priority still applies. Authored interiors and explicit
residential use retain priority. A generic industrial shell, name, operator,
nearby shop or land-use polygon does not establish one of these specialized
activities. For example, an otherwise unqualified `building=industrial`
remains a neutral industrial hall.

Garages retain the complete open space. Generated facade doors do not establish
private garage bays, vehicle dimensions or loading entrances. Workshops and
warehouses may receive a ground-floor storage room and staff WC when a simple
shell has sufficient space and safe door/window/stair clearances. Complex,
small and awkward shells retain open operational rooms. If service partitions
fail the whole-building navigation check, the runtime retries the open profile.

Only valid original `building:levels` creates upper storeys. Existing prepared
lower entrances retain basement support under the existing utility policy;
these profiles do not invent basements, mezzanines or loading docks. Every
retained operational storey receives an explicit room purpose.

## Native props and placement

`industrial_furniture` builds the workbench, tool cabinet, toolbox, pallet
rack, parts bin and hand truck. The [wooden pallet and open shipping crate](../storage/items/README.md#crates-lids-and-pallets)
load through the standard TOML item catalog. Each visible box also serves
as a Box3D collision primitive.
There are no new textures or downloaded meshes. The models retain physically
open shelving, pallet gaps, bin interiors and hand-truck frames. Small contents
are separate bodies on actual supporting boards.

`industrial_furnishing` chooses the profile's contents. The shared
`interior_prop_placement` module checks actual room polygons, courtyards,
supporting floor triangles, existing colliders, stair openings, door approaches
and directed door swings, including 10 cm headroom under each wing's roof.
It reserves the actual navigation graph's standing
positions and paths, including connected-wing hubs. Warehouse racks preserve
walking aisles; garages reserve central space before fitting wall-side props.
Unsupported or obstructed placements are omitted.

Each building has a bounded budget of 96 physical objects across all its
storeys. Deterministic identity and the session seed choose the initial layout.
`InteriorObjects` records the attempt even if a cramped room fits nothing.
Moving or collecting contents and unloading/reentering a building cannot refill
it. [Interior streaming](FLOORPLANS.md) keeps the floors while objects
move or remain in use. Settled inventory unloads with the building and
returns at its saved positions. A fresh scenario resets the furnishing state.

In multiplayer, the server alone creates contents. Clients generate the same room topology and
stable reserved interior-door IDs, then receive item identities,
poses and ownership through ordinary ground-item snapshots. The content
fingerprint includes the item files and the compiled model and layout versions.

## Verification

Build and run the focused suites after configuration:

```sh
cmake -S . -B build
cmake --build build -j4 --target test_industrial_floorplan test_industrial_furniture test_industrial_furnishing test_multiplayer_industrial_interiors
ctest --test-dir build -R '^(viewer_industrial_(floorplan|furniture|furnishing)|multiplayer_industrial_interiors)$' --output-on-failure
```

`test_industrial_renderer` captures the production streamed/furnished/settled
fixtures, with the full building kept for collision and a separate cutaway
used for the overview image. It needs a display and GPU, even when hidden.

```sh
./build/test_industrial_renderer build/industrial-preview/fixture
```

Fixtures are deliberately small; read-only published-map audits check actual
source classifications and supported routes without changing the publication.
The [validation report](benchmarks/industrial-interiors-2026-11-16.md) records
published-map coverage, inherited exclusions and capture commands.
