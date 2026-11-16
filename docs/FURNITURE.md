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

`src/furniture.cpp` registers the native item prototypes;
`src/household_furniture.cpp` defines storage/appliances and
`src/household_clutter.cpp` defines the smaller household models.
`src/home_fixtures.cpp` adds sinks, bedside cabinets and wall fixtures;
`src/home_decor.cpp` adds lamps, televisions, rugs, baskets and toys. Each visible component
is a colored box, also used directly as a Box3D primitive in the body's compound
collider. No textures or downloaded models are required. Coordinates are local
Y-up metres, with the floor at Y=0 and the front toward +Z. Components have
explicit masses; gaps beneath and between components remain open to collision.

`src/interior_furniture.cpp` fits furniture to residential rooms once their
floorplan is resident, including pinned campaign homes. Furniture takes priority
over the earlier generic crate population. `InteriorObjects` tracks population for the session,
including after items are moved or removed. Placement checks room boundaries,
floor support, existing objects, stairs and door clearance. Furniture uses the
same ground-item ownership, rendering and physics as other equippable items.
Room labels take precedence for bedrooms, kitchens, bathrooms and utility rooms.
Without labels, the smallest of multiple small rooms can become the bathroom;
open living rooms do not receive exposed toilet or laundry fixtures.
Mugs, plates, plants and photographs rest on physical table, counter or shelf
boards; slippers appear as two independent bodies beside beds. Shelf bays, mug
interiors and handles, plate recesses and toilet bowls remain physically open.
Its body positions retain streamed supporting floors while needed.
Mission retries reset this population after clearing the previous ground items.
Heavy pieces can be dragged with the existing force limit; furniture exceeding
the lift limit cannot be transferred directly into a backpack.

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
```

The rendering check needs an accessible display/GPU. Captures include galleries,
a furnished room and individual views of every piece. Mounted fixtures on the
two cut-away walls are hidden with their support in that diagnostic view.
