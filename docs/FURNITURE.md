# Household furniture

Planned layout, walking-route and variation work is tracked in
[house furnishing follow-ups](../tasks/interior-furnishing.md).

The first set comprises a two-seat sofa, dining table, wooden dining chair,
double bed, kitchen cupboard, and an independently movable pillow. The bed
contains its wooden frame and a single mattress; there are no sheet meshes or
fabric simulation. Cupboard doors are rigid parts of the cupboard.

The household set also includes a wardrobe, refrigerator, cooker, washing
machine, toilet, and a freestanding shelving unit. The shelf stands on four feet
and has four boards with open space between them. Appliance and wardrobe
doors are rigid components, with no operating appliance or plumbing simulation.
Mugs, dinner plates, potted plants, framed family photographs and individual
slippers add smaller belongings. Photographs depict people using colored shapes.

Kitchen sink cabinets and pedestal washbasins have open physical basins and
square-section taps. Bedside cabinets support lamps; living rooms can use a
second low cabinet for an old CRT television. Thin patterned rugs, open laundry
baskets and seated teddy bears complete the next set. The lamps, television and
clock are decorative props; they do not add electrical simulation or clockwork.

The same native catalog includes retail wall shelves, double-sided gondolas,
a checkout counter, a separate cash register, an open-front refrigerated
display, stock cartons and packaged goods. `src/shop_furniture.cpp` defines
these colored box compounds. Shelf bays and the checkout's cashier space are
physically open. Named shelf boards and the register platform provide exact
support surfaces; cartons and products remain independently movable bodies.
See [shop interiors](SHOPS.md) for generation, placement and runtime behavior.

Garages, workshops and warehouses add a workbench, tool cabinet, toolbox,
pallet rack, wooden pallet, parts bin, shipping crate and hand truck. The
[pallet and shipping crate](../storage/items/README.md#crates-lids-and-pallets)
use TOML item definitions. Each furnishing moves as an independent rigid body.
See [industrial interiors](INDUSTRIAL_INTERIORS.md) for classification,
storey-aware placement, walking clearance and persistence.

`src/furniture.cpp` registers the native item prototypes;
`src/household_furniture.cpp` defines storage/appliances and
`src/household_clutter.cpp` defines the smaller household models.
`src/home_fixtures.cpp` adds sinks, bedside cabinets and wall fixtures;
`src/home_decor.cpp` adds lamps, televisions, rugs, baskets and toys. The
colored boxes normally double as Box3D primitives in the body's compound
collider. A patterned rug has one smooth fiber box covering its full 14 mm
thickness. The raised stripes and diamond remain visible without introducing
contact edges under chair feet. No textures or downloaded models are required.
Coordinates are local Y-up metres, with the floor at Y=0 and the front toward
+Z. Components have explicit masses. Gaps beneath and between components
remain open to collision.

The viewer and multiplayer server check for nearby players separately from
[floorplan streaming](FLOORPLANS.md#streaming-and-multiplayer). For a house,
shop or industrial building with a loaded floorplan, the first player inside
or within 3 m of its footprint and vertical extent triggers placement. The
distance follows the walls around recesses and courtyards. A distant opening,
campaign pin or supporting object alone leaves the structure unfurnished.
Apartment blocks use the per-flat rules below.

`src/interior_furniture.cpp` fits furniture to residential rooms. Furniture
takes priority over generic crates. `InteriorObjects` tracks population for the session,
including after items are moved or removed. Placement checks room boundaries,
floor support, existing objects, stairs and door clearance. Furniture uses the
same ground-item ownership, rendering and physics as other equippable items.
Room labels take precedence for bedrooms, kitchens, bathrooms and utility rooms.
Without labels, the smallest of multiple small rooms can become the bathroom;
open living rooms do not receive exposed toilet or laundry fixtures.
Mugs, plates, plants and photographs rest on physical table, counter or shelf
boards; slippers appear as two independent bodies beside beds. Shelf bays, mug
interiors and handles, plate recesses and toilet bowls remain physically open.
The [initial settling contacts](AUDIO.md#physical-impact-sounds) of newly placed
items and crates are quiet. Compiled furniture uses `makeFurnitureItem` to
bind a prototype to its `storage/furniture/<prototype>.acoustics.toml` profile
for subsequent drops. TOML items keep their sound profiles beside their
inventory definitions. When the last player leaves, [interior streaming](FLOORPLANS.md)
keeps the floors until the contents can safely unload together. Returning
restores the saved poses, including stacked objects and wall mounts. The game
creates bodies in increasing ground item ID order so a checkpoint or a change
in storage slots cannot reverse the contact order of the dining set. A
campaign checkpoint also remembers which rooms have issued their contents.
Heavy pieces can be dragged with the existing force limit; furniture exceeding
the lift limit cannot be transferred directly into a backpack.

Prefab blocks furnish each flat independently. The flat's stable identity
selects a small household profile, and combines with the session seed for
placement; another flat's
activation order does not consume its random choices. Explicit room purposes
put sanitary fixtures in bathrooms, beds in bedrooms and kitchen appliances
in kitchens, with combined furniture for studios. The 60-object placement
budget applies to one flat, rather than the entire block.

Players activate flats on their current storey when inside, or within 3 m of
the entrance with a visible corridor approach (6 m when the entrance is open).
At most two new flats are attempted per update. Walking upstairs therefore
works without a floorplan reload. Completed flat identities survive eviction;
moving, collecting or removing their contents does not refill them. Mission
resets clear that state. Both standalone play and the multiplayer server pass
their player positions into this same activation path; clients receive the
authoritative physical objects.

Circulation and structural geometry remain resident at building granularity.
Unvisited flats create no physical furniture bodies. On building eviction,
visited flats keep their furnishing markers and their settled contents become
records. Furniture moved to a different building follows its current location.

Radiators and wall clocks require solid static wall geometry across their full
back rectangles. `src/interior_wall_mount.cpp` rejects open room boundaries,
windows and doorways. `PhysicsMount` fixes their dynamic bodies to static anchors
with weld joints, preserving mass and exact compound collision shapes.
The per-instance `wall_mounted` tag travels through the existing multiplayer tag
state. Grabbing detaches the fixture; inventory transfers and crafting remove
the tag so a collected or dropped object cannot retain its original mount.

The inventory catalog includes these prototypes without granting starting
ownership. Multiplayer snapshots reference native IDs and instance poses,
sharing geometry rather than transmitting every part each tick. Increment
`furnitureCatalogVersion` when changing compiled definitions: it participates
in the content handshake so different furniture versions cannot join.

Focused checks and preview captures:

```bash
cmake --build build -j4 --target test_furniture test_home_fixtures test_home_decor test_wall_fixtures test_household_physics test_interior_furniture test_furniture_renderer
ctest --test-dir build -R '^viewer_(furniture|home_fixtures|home_decor|wall_fixtures|household_physics|interior_furniture)$' --output-on-failure
./build/test_furniture_renderer build/furniture-preview/furniture
cmake --build build -j4 --target test_apartment_furniture test_apartment_renderer
ctest --test-dir build -R '^viewer_apartment_furniture$' --output-on-failure
./build/test_apartment_renderer build/prefab-preview/apartment
# Optional capture of a building from an existing publication:
./build/test_apartment_renderer build/prefab-preview/published output/godollo.glb building_way_183872195_0
```

The rendering check needs an accessible display/GPU. Captures include galleries,
a furnished room and individual views of every piece. Mounted fixtures on the
two cut-away walls are hidden with their support in that diagnostic view.
