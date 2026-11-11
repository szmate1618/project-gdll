# General items and shelter equipment

General equipment definitions use inventory schema 2 and `type = "equipment"`.
They have an `.inventory.toml` descriptor and `.acoustics.toml` impact profile,
without a weapon gameplay file. Tags can be declared in the descriptor as
`tags = ["crafting", "bind"]`; existing definitions retain their `.tags.txt`
sidecars. `[equipment.<instance>]` in root `inventory.toml` references the
definition with `item = "<id>"`; placements use the existing storage API.

## Crafting supplies

The Crafting drawer lists carried items with the `crafting` or `bind` tag.
The starter backpack contains:

| Item | Inventory cells | Starting quantity | Tags |
| --- | --- | --- | --- |
| Duct tape | 1×1 | 10 m | `crafting`, `bind` |
| Spool of wire | 1×1 | 20 m | `crafting`, `bind` |
| Nails | 1×1 | 20 | `crafting`, `nail` |
| Reference Broom Stick | 1×6 | 1 | `crafting` |
| Reference Axe | 2×5 | 1 | `crafting` |
| Cleaver | 2×3 | 1 | `crafting` |
| Knife | 1×3 | 1 | `crafting` |
| Screwdriver | 1×2 | 1 | `crafting` |
| Hammer | 2×3 | 1 | `crafting` |
| Paring knife | 1×2 | 1 | `crafting` |
| Utility knife | 1×3 | 1 | `crafting` |
| Hunting knife | 1×3 | 1 | `crafting` |
| Machete | 1×5 | 1 | `crafting` |

Tape and wire define `stackable = true`, `quantity_unit = "m"` and
`max_stack = 50.0`. Their root inventory `quantity` is a length in metres and
may be fractional; it is not a count of rolls or spools. Counted stacks such as
nails omit `quantity_unit` and use an integer `max_stack` and `quantity`.
The broom, tools and blades are single, nonstackable items. The inventory cell
footprint is separate from the model's physical dimensions.
The screwdriver and paring knife start in the backpack's left and right side
pockets; the other tools and blades are in its main grid.

## Primitive item models

The same inventory TOML describes each item's low-poly model through a `[model]`
table with a positive `mass_kg`, followed by separate `[[model.parts]]` records.
Every catalog part also declares its positive `mass_kg`; their weights sum to
the model total. These are gameplay estimates and control the center of mass,
swing speed and fallback blunt damage. All-or-none component weights are
supported for older/custom descriptors. An optional top-level `damage` in
`[0, 1]` overrides base melee damage; omitting it uses physical impact damage.
Place that field before `[model]` so it belongs to the item itself.
Every part has a unique `name`, `shape`, `material`, `center`, `size` and RGB
`color`. Coordinates and full dimensions are in metres in the runtime frame:
X right/east, Y up, Z forward/south. Colors are normalized values from 0 to 1.

`shape = "box"` uses all three full dimensions in `size`. A rectangular
`shape = "frustum"` uses `size.x` and `size.z` for its lower footprint,
`size.y` for its full height, and `top_size = [width, depth]` for the upper
footprint. `center` is the midpoint of that height. Each closed primitive has
12 triangles, keeping the models deliberately simple.

Tape is a small grey box; wire is a blue-grey box. The steel nail is exactly
10 cm long, with a tapered rectangular shaft and a box head. The 1.30 m broom
has three separately described parts: a straw-colored `fiber` brush frustum,
a `wood` box head and a long `wood` box handle. Per-part materials remain item
metadata and identify nailable wood/cardboard surfaces; the separate acoustic
profile describes the overall object's impacts. Collision uses each primitive
separately, with rectangular boxes around frusta. The space beside the broom's
narrow handle stays empty.

The Reference Axe (`reference_axe`) is the swing calibration fixture: a 0.6 kg
wooden handle, 0.92 m long, and a 2.2 kg steel head centered 0.92 m from the
handle butt. Total mass is 2.8 kg and overall height is 0.99 m. It starts in
the backpack main grid; the bottle and spare Molotov stack occupy the front
utility pocket. Retrieve the axe through Crafting, use Set grip at the handle
butt, then equip it with H. Its component geometry and omitted damage override
use the [calibrated physical swing and blunt impact model](../../docs/CRAFTED_SWINGS.md).

The 32 cm cleaver has a dark wooden box handle, steel ferrule, rectangular steel
blade and a rotated frustum cutting edge (48 triangles). The 30 cm knife has a
brown wooden box handle, steel ferrule and a tapered steel blade (36 triangles).
Their handles retain the `wood` material separately from the `steel` blades.
Both use the same per-part collision and Set grip crafting path as the broom.

The screwdriver is 24 cm long, with a red polymer handle, steel shaft and flat
tip. The 32 cm hammer has a tapered wooden handle, steel striking face and two
separate tapered claws. The additional paring, utility and hunting knives are
23, 28 and 31 cm long, with different wooden handle colors, blade widths and
tip tapers. The hunting knife has a wider guard and a short point above its
straight blade. The 60 cm machete has a 14 cm wooden handle and a broad 46 cm
steel blade. All working ends point along local +Y, and each item has its own
mass and impact acoustic profile. Retrieve them from Crafting and use Set grip
to make an equippable tool with the existing swing controls.

Crafting retrieves one nail at a time. Its tip snaps onto a wood/cardboard hit,
and rotation pivots at that point. A parked nail uses an enclosing sphere for
selection. Clicking it drives it 9.9 cm inward; the actual nail parts determine
which intersected bodies receive revolute hinges around its shaft.

The `bind` tag also activates tape/wire binding while dragging in Crafting.
Five vertical 30 × 30 cm planes, spaced 1 cm apart, show their geometry
intersections as amber lines. They pull intersected bodies together through
ordinary physics contacts; release leaves rope constraints holding the reached
separation. The probing planes themselves stay invisible.

## Shelter equipment

- `canopy`: 2×2 packed cells, unfolding into a 3×3 m sheet of 36 rigid panels.
- `support_stake`: 1×6 cells, a 1.5 m wooden support with the same point-first
  flight and embedding as the equippable stake. Two start in the backpack.

Use the Object handling equipment drawer to take these items into the hand.
G stores them in the backpack. The ordinary stake remains equippable on slot 8.

`src/canopy.hpp/.cpp` owns the 35 additional bodies and 60 shared-side spring
hinges; `GroundItems` owns the representative panel and inventory lifetime.
Every panel resolves to its owning ground item for grabbing and retrieval.
The hinges return toward a flat sheet at 1.5 Hz with a 0.9 damping ratio. Each
plate weighs 80 g. Shared negative collision groups suppress sheet self-contact;
world, prop and stake contacts remain active. Embedded stakes retain canopy
contacts while staying fixed to their existing anchor. Ground-item snapshots
include all 36 poses; replicas create the same panels without solving hinges.
