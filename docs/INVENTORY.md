# Inventory code and ownership

The inventory model has no OpenGL, RmlUi or window dependencies. Its CMake
targets are defined in `cmake/Inventory.cmake` for graphical and headless builds.

| Responsibility | Module |
| --- | --- |
| Item definition with inventory/gameplay components and shared tags | `src/inventory/item.hpp/.cpp` |
| Validate and atomically save complete crafted definitions and local palm frames | `src/inventory/crafted_item.hpp/.cpp` |
| Read item descriptors, tags and optional weapon gameplay | `src/inventory/item_config.hpp/.cpp` |
| Parse weapon gameplay settings for both items and combat | `src/weapon_config.hpp/.cpp` |
| Resolve component masses for physics and swing inertia | `src/inventory/item_mass.hpp/.cpp` |
| Calculate grip inertia, swing speed and fallback blunt impact damage | `src/crafted_swing.hpp/.cpp`, `src/blunt_damage.hpp/.cpp` |
| Read player ownership, placements and shortcuts | `src/inventory/inventory_config.hpp/.cpp` |
| Read storage catalogs and equipped loadout | `src/inventory/storage_config.hpp/.cpp` |
| Own player items, equipped storage, placements and held item, assign pickup shortcuts and answer queries | `src/inventory/player_inventory.hpp/.cpp` |
| Resolve compartments and validate footprints, tags and overlaps | `src/inventory/inventory_placement.hpp/.cpp` |
| Choose the quickest compatible storage for a pickup | `src/inventory/pickup_placement.hpp/.cpp` |
| Remember depleted ready-access slots and refill them from the backpack | `src/inventory/ready_access.cpp`, `src/weapon_reload.cpp` |
| Score backpack obstruction/support and calculate adjusted access times | `src/inventory/inventory_access.hpp/.cpp` |
| Pick up, rotate, place, swap and cancel a placement transaction | `src/inventory/inventory_drag.hpp/.cpp` |
| Own physical ground items and validate transfers within two metres | `src/ground_items.hpp/.cpp` |
| Acquire lifted world props atomically and calibrate inferred footprints | `src/ground_item_acquisition.cpp` |
| Estimate oriented dimensions and storage cells from existing items | `src/inventory/item_footprint.hpp/.cpp` |
| Serialize dynamic inventory ownership and ground replicas | `multiplayer/inventory_state.hpp/.cpp` |
| Group and place equipped pockets on the [body diagram](../storage/SCHEMA.md#body-storage) | `src/gui/body_storage_layout.hpp/.cpp`, `src/gui/body_diagram.hpp` |
| Draw storage grids and item details | `src/gui/inventory_view.hpp/.cpp` |
| Render/cache authored and runtime item photographs | `src/item_preview.hpp`, `src/item_preview.cpp`, `src/item_preview_cache.cpp`, `src/gui/item_previews.hpp/.cpp` |
| Convert pointer/wheel input and hit tests into inventory operations | `src/gui/inventory_interaction.hpp/.cpp` |
| Present configured action shortcuts | `src/gui/action_hotbar.hpp/.cpp` |
| Edit shared shortcuts from Inventory and Skills | `src/gui/hotbar_interaction.hpp/.cpp` |
| Preview and confirm ten action shortcuts | `src/action_selection.hpp/.cpp` |
| Calculate and advance timed weapon changes | `src/weapon_switch.hpp/.cpp` |
| Select ammo stacks and advance timed reloads | `src/weapon_reload.hpp/.cpp` |
| Coordinate GUI documents and rendering | `src/gui/hud.hpp/.cpp` |

## Item components

`Item` is an immutable definition. `inventory()` returns its display name, type,
N×M footprint, quantity unit and optional physical model, parsed from
`<id>.inventory.toml`. `gameplay()` returns the
actual `WeaponConfig`, parsed from `<id>.gameplay.toml`, including firing/ammo
settings and grenade parameters. `tags()` and `hasTag()` use the descriptor's
required top-level `tags` array. Item descriptors use schema version 3.
Combat's `Weapons` uses the same gameplay parser; there is no second inventory
interpretation of the gameplay schema.

All acquired objects use the same `Item` and `PlayerInventory` representation.
G, H, and returning a freehand prop to the inventory drawer use one acquisition path.
Known items retain their configured footprint, stack, ammunition, model, and grip
metadata. This includes the [supply crates, lids and warehouse pallets](../storage/items/README.md#crates-lids-and-pallets).
Generic world boxes, forest doodads, and loose wound contents receive an
in-memory custom definition when acquired. A saved grip is optional. H equips
weapons, spray cans or gripped items and otherwise stores the object.

Automatic placement ranks compatible body slots, backpack pockets and the main
grid by the incoming item's `inventoryAccess()` time. A stack that can absorb
the whole pickup wins ties with free space. For each distinct orientation and
horizontal position, only the highest free footprint needs scoring. Lower
positions can only increase obstruction or reduce support. Fixed-time pockets
need just one fit. The search stops for that orientation and compartment once
the current best reaches its theoretical minimum. Only the chosen destination
goes through the ownership transaction. Existing items stay put. Manual
ground-grid transfers use the selected cells. A split crafting supply keeps
its original stack ID across room unloading and campaign saves. Returning it
through the drawer tries that stack first. If the stack is gone, incompatible
or full, ordinary pickup placement applies.

For an unknown prop, an approximate minimum-volume oriented box is fitted to its
visual geometry, or its primitive geometry when no separate visual mesh exists.
The shortest dimension is ignored. The other two dimensions are rounded upward
to grid cells, with at least one cell per axis and ordinary 90-degree storage
rotation. A scale is fitted from the native loadout's physical models and authored
cell counts, including loaded weapon models; one-cell axes do not act as exact
physical measurements. A fixture without usable references retains the original
1.30 m / six-cell broom scale. Oversized footprints are rejected rather than
shrunk to fit a bag. Already-authored items keep their explicit dimensions.

Sources provide a read-only geometry capture and an ownership-aware removal
callback. The callback runs only after a candidate inventory insertion succeeds;
failed fits leave the source and inventory intact. Generic acquisition uses the
same 180 N lifting budget as Object handling. Doodads retain their original
colored triangle geometry and record removal tombstones so streaming cannot
respawn an acquired object. Custom definitions travel in multiplayer without
requiring a catalog entry. Primitive collision parts remain separate from an
optional flat-colored visual mesh.

`Item::withCrafting()` creates an immutable, nonstackable equippable definition
from primitive geometry and local `ItemGrip` frames. Positions are metres in the
model's Y-up frame; grip +Z points into the object and +Y points toward the
knuckles. Primitive rotations are local quaternions. Complete model, material,
and grip data travel with the physical item in inventory or on the ground.
Equipping requires a compatible storage footprint. Adding a grip preserves the
180 N lift limit for world props and assemblies.

Saved definitions use `userdata/crafted_items/<world-id>/<item-id>.toml`.
The game validates a temporary file before replacing the prior definition.
Campaigns use their run ID as the directory name. Each free-play world gets
a separate directory when it first saves a craft.

Crafted swing speed follows the object's mass distribution about that grip:
heavy parts farther from the palm slow the cut and recovery. The
[swing model](CRAFTED_SWINGS.md) describes the primitive inertia calculation,
material-based mass estimates and strength tuning.

An optional top-level `damage = 0.2` in an item inventory TOML overrides base
melee damage (full health is 1.0); an explicit zero disables damage. Omitting it
uses the [blunt impact calculation](CRAFTED_SWINGS.md#blunt-impact-damage-and-explicit-overrides).
Custom saves and multiplayer records retain this setting with component masses.

`Weapons` tracks magazine rounds and cooldowns and caches reserve counts for
display. Firearm reserves sum the rounds in matching ammo stacks. HE grenade
and Molotov reserves count other usable copies of the same type.
`PlayerInventory` owns the storage locations. Changing one player's placement
does not change an item's definition.

## Player model and queries

`loadInventoryContents(root)` reads configuration data without creating GUI
objects. `loadPlayerInventory(root)` also loads equipped storage and constructs
a validated loadout template. Every owned item must start in exactly one valid compartment.
The keys in `inventory.toml` identify entries within that template. The host calls
`ItemInstances::issueLoadout` for each new player, assigning fresh IDs to items
and stacks and updating placements, magazines and hotbar references together.
The standalone application and graphical multiplayer session own their model;
`Hud` receives a borrowed reference. Closing or recreating GUI documents does
not reload configuration or reset completed moves. Keep the model alive until
the HUD and any placement transaction controllers have been destroyed.

```cpp
// In a live inventory, look up the exact copy by its runtime ID.
const auto& pistolId = weapons.state(0).itemId;
bool havePistol = inventory.owns(pistolId);
bool haveLongGun = inventory.hasTag("long_gun");
bool haveWeapon = inventory.hasType("weapon");
const viewer::Item* pistol = inventory.find(pistolId);
auto location = inventory.locationOf(pistolId);
auto longGuns = inventory.findByTag("long_gun");
auto ownedWeapons = inventory.findByType("weapon");
auto backpackItems = inventory.itemsIn("backpack/tactical_backpack/main");
```

Unknown item IDs produce `false`, `nullptr` or an empty optional. Query lists
contain borrowed item pointers and value copies of their current locations.
Do not retain a location snapshot and expect it to update after a move.
`InventoryLocationKind::Storage` includes the compartment, cell position and
rotation. `InventoryLocationKind::Hand` represents an unfinished inventory
move. The item temporarily has no placement but remains owned and appears in
tag/type queries, including immediately after a swap.
During a move, the cursor and grid can also contain temporary empty frames.
Use `layoutItem(id)` for their geometry and storage restrictions. Use `find(id)`,
`items()` or `itemsIn(storage)` for actual belongings.

In `inventory.toml` a hotbar entry names a loadout key or `skill:<ID>`.
At runtime each shortcut holds a numeric item ID or a skill name. Skill labels
come from `skills.toml`. Skills occupy no storage. Unknown references are rejected.

Storage tiles, reachable ground items, drag ghosts, item details and the equipment
and crafting drawers show transparent photographs of the actual item geometry.
Hotbar icons remain unchanged. [Prepared catalog images](../storage/previews/README.md)
cover all item descriptors; runtime items are queued when they first enter carried
storage or appear in the open ground inventory. Rendering uses a fixed camera and
light, with footprint-aware framing. Cell rotation rotates the photograph too.
Quantity and fill labels remain independent overlays.

The CPU renderer also serves the offline preparation tool, so image production
needs no GL context or server work. Content keys include visible geometry,
colors, footprint and renderer version, rather than instance identity or world
pose. Cached images persist under `userdata/cache/item-previews`; one new runtime
raster is processed per HUD frame. PNG publication validates temporary output
before replacing it. UI textures are uploaded only when a ready image is used.

`assignShortcut()` replaces or clears a slot, and `swapShortcuts()` exchanges
two slots. These are instant session edits, independent of equipment and storage.
The UI accepts storage-to-hotbar drops, skill drags, and selection followed by a
number key. Right-click clears an idle hotbar slot. A simple cursor pickup is
restored before assignment, preserving its cells and rotation; an unfinished swap
chain must be completed or cancelled first. Multiplayer replays these edits on
the server and includes them in inventory snapshots.

`PlayerInventory::assignPickupShortcut()` binds a newly acquired firearm, melee
weapon (including an item with a saved grip), HE grenade, Molotov or spray can
to the first empty slot in 0–9 order. While a carried HE grenade or Molotov
has a shortcut, further pickups of that type leave the other keys free. You can still bind
additional copies yourself.
Existing assignments stay in place. A full bar or a pickup that already has a
shortcut leaves the bar unchanged. Reserve ammunition, ordinary supplies,
snapshot loads and moves within storage never trigger automatic assignment.

A gripped weapon remains in inventory while equipped. `Weapons` caches its
active combat model and clears it on a switch or drop. Drawing the weapon
again resolves its ID in inventory. A failed pickup leaves the world item,
current selection and shortcuts intact.

Dropping an assigned item preserves its shortcut and remembers metadata plus the
specific ground-body ID separately from carried ownership. It contributes no
carried mass or usable ammunition. Clearing its last shortcut discards this
metadata. A later pickup of an eligible item uses the usual first free slot.

`InventoryDrag` borrows the model and is the placement transaction service; it
contains no pointer coordinates or GUI code. The GUI uses it, and gameplay can
use the same operations. Only the controller that began a transaction can finish
or cancel it. Cancelling or destroying that controller restores the entire
unfinished chain; completed free-space drops persist. Storage and item maps
cannot be modified directly through the public model API.

Pickup is immediate. `drop()` validates the destination and starts `pending()`
for the source and destination compartment bases (one base if both references
identify the same compartment), plus both backpack endpoint adjustments.
Returning to the exact pickup compartment, cell and rotation is free if it
displaces no other item. Moving elsewhere in that compartment charges its base once.
`advance(seconds)` takes
elapsed simulation/session seconds and commits the placement when time is up.
Pending items still report `Hand` until completion. A displaced item is picked
up at completion for free and retains its source access for its next placement,
just like a manually picked-up item.
Further drops/rotation are blocked during a pending placement. `cancel()` needs
no time and restores the whole unfinished chain. The GUI consumes the caller's
`HudState::seconds` clock, which continues while menus are open, and draws a
progress bar beside the pending destination. When Inventory closes, the HUD
keeps advancing confirmed free-space drops and merges on that clock. A swap
leaves another item in hand, so closing with an unfinished swap or an
unplaced pickup cancels the chain. Right-click cancels while the page is open.

Reloads finish on schedule during inventory moves. Throwing a grenade or
Molotov removes the whole item and its weight immediately. An empty frame
keeps the spent item's ID, footprint and rotation under the cursor or in
storage, including during a pending swap. It can be rotated, placed or
swapped, but cannot be used, bound to a shortcut or dropped into the world.
The last placement, release of a real item, or cancellation clears all frames
in the chain. There is no timer for an unfinished move. Cancellation restores
only surviving items. A depleted body slot keeps its usual ready-access
preference at the original location if still vacant.

Click once to pick up an item and again to choose a destination. The mouse
wheel rotates a held item. The ground list resets to the first row on entry.

`inventoryAccess()` is a pure occupancy calculation used by source pickup,
destination placement and the item details display. Backpack main access starts
from the catalog's base time, adds a linear obstruction penalty and subtracts a
linear support bonus, floored at zero. Obstruction is the maximum occupied-cell
count above any footprint cell; support is the mean count below footprint cells.
Self is excluded; empty gaps do not stop the scan. For a swap, both exchanged
items are excluded. The incoming item uses its own destination footprint; the
outgoing item snapshots its own source footprint before the incoming item is
published, and pays that cost on its next placement. Non-main compartments
remain fixed. Pending placements retain source/destination scores and standalone
access times as snapshots for inspection by callers.

`inventoryTransferSeconds()` combines these scores for inventory moves and weapon
switches: add each distinct compartment's base once, add the source and
destination obstruction penalties, and subtract their support bonuses. Floor
the combined storage cost at zero, after all adjustments. Identical grid pointers
identify a shared compartment; null endpoints have no access cost (fists).
Standalone endpoint times cannot simply be added because their bases may be shared.

## Ammo stacks and reloads

Counted ammo descriptors in `storage/ammo/` define `type = "ammo"`, `ammo_type`,
`stackable = true` and `max_stack`. Root `inventory.toml` declares each stack
under `[ammo.<loadout-key>]`, with `item` naming its descriptor and
`quantity` between zero and its maximum. Each instance needs a placement.
Multiple stacks may share a descriptor. Empty stacks stay owned, occupy their
cell and remain movable. Dragging a compatible stack onto another merges up
to the target maximum and restores the source to its pickup position, including
when its quantity becomes zero.

`WeaponReload` selects a positive matching stack that is currently stored.
The shortest `inventoryAccess()` time wins, including backpack obstruction and
support. At equal access time, choose the smallest stack that can fill the
missing magazine rounds; if none can, choose the largest stack. One reload
uses one stack and may partially fill the magazine. The duration snapshots
`reload_time_seconds` from the weapon's gameplay file plus the selected stack's
access time. Transfer occurs at completion; shooting, switching and discarding
wait for it. Retrieval leaves counted stacks in place even at zero.

Each HE grenade occupies one cell and each [Molotov](#liquid-containers) occupies
two. Equipping one selects that exact item. A successful throw removes the item
and its mass at launch. A rejected throw leaves it in place. If a move is still in progress,
the spent grenade leaves an empty frame until the move ends.

The game selects the usable copy of the same type with the shortest storage
access time. The spent grenade's shortcut follows the selection. Its replacement stays in
its own cell throughout retrieval, which takes storage access time plus the
configured handling time. Both retrieval and cooldown must finish before the
next throw. Without a stored replacement, the shortcut clears and the player
returns to Object handling in free play or fists in the campaign. The server
owns this selection and timing in multiplayer.

## Ready-access storage

The Sleep drawer's **Replenish ready-access storage** checkbox starts checked.
When the chosen duration ends, each opted-in sleeper draws supplies from the
backpack's main grid and pockets. Guards and interrupted sleepers keep their
current layout. This happens once on the final simulation tick, on the server
in multiplayer. The operation moves intact HE grenades, fueled Molotovs and
other individual replacements into vacant positions and tops up eligible
stacks. It leaves firearm magazines alone.

Each body compartment (`body/`, including the vest and belt) remembers the
specific supply in each occupied footprint. Counted stacks retain their type
even at zero. Using a bottle or throwing an HE grenade or stone leaves a hidden
reservation with its position, size, rotation and supply type. An automatic
pickup may use that space only for a matching item that fits. A failed refill
keeps the reservation. Moving or dropping an item deliberately frees its old
space, and a manual placement can override a reservation. Cancelling a drag
preserves the original layout.

Ammo matches by `ammo_type`. Other equipment can opt in with the
[`replenishable` tag](../storage/SCHEMA.md#equippable-item-quantities-and-models).
Gathered stones share a type even when their meshes differ. Restocking moves
real items or units, preserving bottle fill, stack limits and the geometry of
the replacement stone. It never creates supplies or fills an unused slot.

## Crafting supplies and physical parts

Equipment descriptors in `storage/items/` may set `stackable = true`. Counted
supplies such as nails use integer `max_stack` and instance `quantity` values,
as ammunition does. Tape and wire set `quantity_unit = "m"`; their authored
`max_stack` and `quantity` values are metres and may contain three decimal
places. Runtime quantities use integer millimetres, so taking 0.125 m consumes
125 quanta without accumulating floating-point rounding errors. Nonfinite,
negative, overflowing and submillimetre amounts are rejected. Omitting
`quantity_unit` preserves the existing counted-item behavior.

Narrow storage cells mark metre-based stacks with `m`; item details and the
Inventory and Crafting drawers show the complete length, including decimals.

Each stack starts under `[equipment.<loadout-key>]`, referencing its descriptor
with `item` and providing `quantity`. Nonstackable equipment omits `quantity`.
For example, `item = "duct_tape"` and `quantity = 10.0` start a ten-metre roll.
Empty rolls remain owned and placed, following the existing ammo-stack policy.
Merging requires matching item types and quantity units; non-ammo supplies must
also share their catalog definition. Tape and wire never merge with each other
or with medical/count supplies merely because their ammo types are empty.

`PlayerInventory::quantity`, `setQuantity`, `consume`, ground transfers and
multiplayer snapshots all use integer quanta. Use `itemQuantityFromDisplay`
to convert authored quantities and `formatItemQuantity` for labels such as
`12.5 m`. Counted quantities retain their existing numeric values and display.
The fingerprinted descriptor determines the unit; network quantities retain
their integer representation.

`PlayerInventory::carriedMassKg()` totals owned item masses, current stack
quantities and liquid contents, including a dragged item. This total drives
[equipment movement penalties](PLAYER_ATTRIBUTES.md#equipment-weight).

`[model].mass_kg` is the mass of one item, or one displayed metre for a length
stack. Current stack mass scales with count or length. Firearm mass is fixed
independently of loaded rounds. HE grenade mass includes the complete grenade.
A Molotov weighs 245 g empty and 800 g with 0.75 L of gasoline. Catalog masses
are gameplay estimates.
A mass-only `[model]` table keeps the existing generic or
weapon visuals, while optional `[[model.parts]]` entries describe physical
geometry and named part materials in the same descriptor. An explicitly supplied
parts array must be nonempty. Part coordinates are local
Y-up metres. A broom's `handle` and `head` parts carry `material = "wood"`;
there is no separate component list to keep synchronized with its model.
Each part can also declare a positive `mass_kg`. Specify weights for every part
or none; their sum must match `[model].mass_kg`. The broom's 0.63 kg is split
between its brush (0.12 kg), head (0.11 kg) and handle (0.40 kg). Catalog weights
are gameplay estimates. Legacy items without part weights use volume/material
estimates normalized to their total mass. Ground physics preserves these same
component masses, including through assembly and regripping.
These fields describe the item; crafting recipes and disassembly rules remain
separate responsibilities.

The starter tools include a screwdriver, hammer, paring knife, utility knife,
hunting knife and machete alongside the existing broom, cleaver and knife.
Their primitive models retain separate handle and metal-part materials and
use the same Crafting retrieval and Set grip workflow. Dimensions, footprints
and model details are listed in [the item catalog](../storage/items/README.md).

Runtime collision uses one shape per authored model part. Boxes retain their
offsets and dimensions; frusta use boxes spanning their widest footprint.
Each shape retains its part material. `wood` and `cardboard` material names,
or those item tags when a part has no material, permit nail placement.

The `nail` tag marks the ten-centimetre nail. Retrieving it in Crafting consumes
one counted unit rather than removing its entire stack. A suspended preview
uses an enclosing sphere for selection; fastening overlaps use the authored
nail parts. Driving moves the nail 0.099 m along its point, then connects every
intersected body with a revolute joint around the shaft. Grabbing that nail
again removes its fastening joints.

The `bind` tag enables tape/wire handling during a Crafting drag. Five upright
30 cm square cross-sections, separated by 0.01 m along their horizontal normal,
query the actual collider surfaces. Their clipped intersections supply both
the visible lines and body-local attachment points. Temporary tension springs
tighten intersected bodies with contacts enabled; release creates distance
limits for each shared plane. Completed ties belong to the world and survive
returning the binding item to inventory. Active line pairs are replicated by
multiplayer snapshots and disappear when a drag finishes or is cancelled.

## Item identity and replication

The standalone game or multiplayer server assigns each new item or stack the
next unsigned 64-bit `ItemId` in that world. The sequence starts at 1 and
covers every player, spawn and craft. Zero denotes a definition or an empty
reference. An item keeps its number when it changes hands. Independent worlds
can reuse numbers because items stay in their world. World IDs appear only
in the directory path for crafted items.

Multiplayer messages and checkpoints store item numbers as unsigned integers.
Crafted TOML files store each number as decimal text to cover the full unsigned
range. When reopening a campaign the host resumes above both the saved counter
and any craft saved since that checkpoint.

`GroundItems::add` creates a new copy. `GroundItems::place` moves an existing
copy to the ground and preserves its ID. The numeric body ID identifies only
that stay on the ground. Splitting a stack gives the new piece its own ID.
Merging a pickup into an existing stack keeps the receiving stack's ID.

Each weapon has an inventory instance ID and shares a gameplay definition
with other copies of its type. Shortcuts identify the exact copy, including
gripped items such as campaign hunting knives. Each gun keeps its own magazine
and cooldown through switches, ground transfers and owner snapshots. Spare
rounds are shared by ammo type. Picking up another player's weapon preserves
its ID even when the recipient carries the same model.

A complete owner snapshot uses the equipped ID to select the crafted model
from inventory. Remote players and owners mid-move receive the visible model
only while it is equipped. Campaign checkpoints and death drops enumerate
the inventory once, including equipped items.

Multiplayer replays sequenced pickups, rotations, placements and cancellations
through the server's `InventoryDrag`. The HUD uses the latest reload and weapon
switch timers to block ground transfers while allowing storage moves.
Rotations and drops identify the held item. A storage drop also carries the
client's expected result (free, swap or merge) and the other item's ID, or zero
for an empty destination. After any earlier placement timer finishes, the
server checks these against the current hand and `InventoryDrag::preview()`.
A mismatch or failed pickup cancels the unfinished chain. This prevents a
rejected ground drop from turning a later placement into an unintended swap.

Snapshots update quantities during moves. While a move is open, the owner's
snapshots report a count of zero for each consumed reserve ID. The client
retains a counted stack at zero and shows an empty frame for an individual
reserve. Frames stay out of complete inventory records and campaign saves.
Complete ownership corrections wait until queued operations are acknowledged
and both placement transactions are idle. Ground updates can resume earlier
for an active crafting hand once the client's moves are acknowledged and
the local inventory drag is idle. This lets the player see and move a preview
while the server reserves its original slot. Placements and stack changes
last for the session and do not rewrite TOML.

The configuration formats and tag restrictions remain documented in
[the storage schema](../storage/SCHEMA.md) and
[weapon definitions](../storage/weapons/README.md).

## Weapon switching and theoretical access ranges

`WeaponSwitch` snapshots both storage accesses and both gameplay draw times
when a selection is confirmed. Draw time is also the old weapon's put-away
time. Storage timing uses `inventoryTransferSeconds()`: one base for a shared
compartment, otherwise both bases, plus the old weapon's backpack destination
adjustment and the new weapon's backpack source adjustment. Both obstruction
penalties and support bonuses apply. The pair is excluded from occupancy scoring.
Equipped weapons retain their reserved storage footprints. Timed switching
uses the current inventory on standalone and authoritative servers.

`ground_weapon_shortcuts.cpp` lets a weapon or gripped item shortcut retrieve its remembered
ground body without aiming at it. At switch start, the collider must be within
normal object-interaction reach (1.5 m horizontally, 2 m vertically), visible,
unreserved and ungripped, and the weapon must fit an available storage compartment.
The accepted transaction acquires it immediately, preserving its magazine and
cooldown, then performs the normal timed switch. Moving away during that draw
does not cancel it. It never substitutes another player's same-type ground item.

`inventoryAccessRange(grid, itemHeight)` calculates attainable limits across
all possible placements and other-item occupancy. With H grid rows and h item
rows, best access is `max(0, base - (H-h)*support_per_cell)`; worst is
`base + (H-h)*obstruction_per_cell`. Width does not affect the per-column scores.
External pockets without occupancy adjustments have equal best and worst times.
The inventory panel shows the overall main-grid range, using h=1:

| Backpack | Best | Worst |
| --- | ---: | ---: |
| Sling bag | 0.90 s | 1.54 s |
| Tactical backpack | 2.00 s | 4.16 s |
| Hiking backpack | 2.50 s | 6.40 s |

These are times for one access, before weapon draw/put-away costs. A taller
footprint narrows the range. The extrema place the item at the top with all
cells below occupied, or at the bottom with all cells above occupied.

Medical consumables live in `storage/medical/` and use `type = "medical"`,
stack limits and inventory footprints. The starter tactical backpack carries
four bandages in the main grid. Its 4×2 front utility pocket holds three
painkillers, two splints and two advanced bandages beside the two bottles.
On [F3](VIEWER.md#hud), select a wound to apply a dressing or splint. Use
**Take** for a painkiller. Doses stack and temporarily reduce pain across all injuries.
[Treatment](../src/player_medical.hpp) resolves the effect from the owned
item's tags, so transferred stacks keep their function when renamed.
[Sleep treatment](../src/sleep_treatment.cpp) uses the same checks. Stale
wound requests, empty stacks and attempts to take a painkiller with no pain
left or at the 60-point relief cap consume nothing.

## General equipment

`[equipment.<loadout-key>]` in `inventory.toml` references an `item` definition
under `storage/items/`. These use inventory schema 3 with `type = "equipment"`,
cell dimensions, tags and an acoustics sidecar, and have no weapon gameplay
component or ammunition count. Each instance needs a placement. They are handled
through the Object handling equipment drawer and ordinary ground-inventory
transfers. The starter canopy uses 2×2 cells while folded; its deployed size and
articulated physics are independent of its stored footprint. The two starter
support stakes each use 1×6 cells. See [canopy handling](VIEWER.md#tent-canopy-and-support-stakes).

## Spray paint cans

Each [spray can](VIEWER.md#spray-paint) is a 1×1 nonstackable equipment item.
The `storage/items/spray_*.inventory.toml` definitions use the palette and
procedural can model in `src/inventory/spray_can.cpp` and its header. Each
instance carries up to 0.4 litres. The sealed can shares liquid fill storage
and transfer rules. Only operating the nozzle releases paint. It has no pour
sensor and cannot be consumed as a crafting part.

## Liquid containers

`type = "liquid_container"` identifies a nonstackable container. Each Molotov
is a separate weapon with a `[liquid_container]` definition. The two
starter reserves occupy the utility pocket and top quick-access pocket.
Pouring out the last fuel unloads that bottle, even if it is on the ground.
An empty bottle remains a container and cannot be thrown as an incendiary or
used as a reserve. Reloading an empty bottle draws another fueled bottle
and leaves the empty one in storage. A throw launches the bottle at its
current mass, including its remaining gasoline. A rejected throw preserves
both the bottle and its contents.

The gasoline can is a white hollow box with a raised rim. Its inner footprint
is 0.25 × 0.205 m and its inner height is 0.40 m, giving exactly 20.5 litres.
It starts with 20 litres; its empty shell weighs 1.2 kg and gasoline adds
0.74 kg per litre. `[model].mass_kg` records the empty shell for containers.
The current fill belongs to the item instance and survives inventory/ground
transfers and multiplayer snapshots. The inventory displays current and maximum
fill in litres; an empty container remains a usable item.
The can and an empty bottle start on the ground in front of the player. Use
Object handling to grab and tilt them. Liquid containers stay separate from
solid assemblies when saving a crafted grip.

The liquid surface stays horizontal as the container rotates. Its polygonal
column is clipped at the height that preserves the current volume. The opening
has a matching polygonal column extending 5 mm into the cavity and through the
raised rim. Contact between the free surface and that column releases a
0.05-litre spherical parcel. Containers render with 80% opacity, the liquid is
dark, and spilled parcels render with 30% opacity before leaving ground stains.

## Cloth bindings and soaking

Four rags start as a counted stack in the main backpack. Rags and standard bandages
carry `absorbent`, `crafting` and `bind` tags. Applying a binding creates a
small visible box welded at the contact, carrying its source material's tags. Saving a
grip preserves that box as a distinct part of the resulting crafted item.

`[[model.parts]].tags` is a list of strings, independent of the item's whole
tag list. A liquid parcel hitting absorbent cloth adds `soaked_<liquid_id>` to
the item and the contacted part, for example `soaked_gasoline`, `soaked_water`
or `soaked_alcohol`. Liquid containers declare their material using
`[liquid_container].liquid_id`; omitted IDs retain the gasoline default.
Each cloth part carries its own absorbency and soaking tags, even on a
single rag or bandage. Torch flames depend only on the part's tags. Whole-item
tags still track stack state and water weight. Dry and soaked cloth stacks
remain separate so merging cannot erase their state.

Dropping absorbent cloth into [mapped water](VIEWER.md#water-queries-and-floating-objects)
also adds `soaked_water` to the item and the submerged part. Chest-deep
water soaks all carried absorbent parts, including stored items and equipped
bindings. Water takes precedence over fuel tags on the same cloth, so a
doused torch stays out when you surface. Loose absorbent stacks such as
rags and bandages weigh twice their dry mass on the ground and after pickup.
Repeated contact keeps that same weight. Cloth attached to a crafted object
receives the tag and retains its configured component mass.

An equipped item containing gasoline- or alcohol-soaked cloth uses the affected
part as a torch flame and light source in place of the flashlight. Water-soaked
cloth retains its tag without igniting. Switching items restores the player's
flashlight preference. Flames follow the saved part and its grip motion,
including on other players. Runtime item tags and part tags survive
storage/ground transfers and multiplayer snapshots. Crafted saves use schema 6
and preserve part-local [blade edges and thrust points](../storage/SCHEMA.md#cutting-edges-and-thrust-points).
Earlier schema versions are rejected. Parts without authored colliders remain blunt.
