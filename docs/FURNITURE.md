# Household furniture

The first set comprises a two-seat sofa, dining table, wooden dining chair,
double bed, kitchen cupboard, and an independently movable pillow. The bed
contains its wooden frame and a single mattress; there are no sheet meshes or
fabric simulation. Cupboard doors are rigid parts of the cupboard.

`src/furniture.cpp` defines the native item prototypes. Each visible component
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
Its body positions retain streamed supporting floors while needed.
Mission retries reset this population after clearing the previous ground items.
Heavy pieces can be dragged with the existing force limit; furniture exceeding
the lift limit cannot be transferred directly into a backpack.

The inventory catalog includes these prototypes without granting starting
ownership. Multiplayer snapshots reference native IDs and instance poses,
sharing geometry rather than transmitting every part each tick. Increment
`furnitureCatalogVersion` when changing compiled definitions: it participates
in the content handshake so different furniture versions cannot join.

Focused checks and preview captures:

```bash
cmake --build build -j4 --target test_furniture test_interior_furniture test_ground_item_collision test_furniture_renderer
ctest --test-dir build -R '^viewer_(furniture|interior_furniture|ground_item_collision)$' --output-on-failure
./build/test_furniture_renderer build/furniture-preview/furniture
```

The rendering check needs an accessible display/GPU. Captures include a gallery
and individual views of each piece.
