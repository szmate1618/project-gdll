# Configurable storage prototype (v1)

Physical item impact profiles live in separate `name.acoustics.toml` files under
`weapons/`, `ammo/`, `items/`, `medical/`, `furniture/`, `doodads/` and `props/`.
See [impact acoustics](../docs/AUDIO.md#physical-impact-sounds) for the controls.

`equipment.toml` and `backpacks.toml` are catalogs of possible storage types.
`loadout.toml` selects the player's equipped catalog IDs:

```toml
schema_version = 1
backpack = "tactical_backpack"
equipment = ["hip_holster", "tactical_vest", "left_shoulder_sling", "right_shoulder_sling", "utility_belt"]
```

The starter bag is the **8×10 tactical backpack**, large enough for the
vertical sniper placed in it. Other choices are `small_sling_bag` (4×5) and
`hiking_backpack` (10×14).
Omit `backpack` for no backpack; use `equipment = []` for no body storage.

The application reads all three files **when creating the player inventory**, then
keeps that model for the session. Restart the application to reload edits. The folder lives
beside `ui/` in the checkout and distributed clients. Missing files and invalid
values produce an error naming the source file and field.

## Catalog fields

Each storage catalog and loadout file has integer `schema_version = 1`. Each `[[equipment]]` or
`[[backpacks]]` entry has a unique nonempty `id`, a nonempty display `name`, and
`[[equipment.slots]]` / `[[backpacks.slots]]` compartment tables. To define no
external compartments, set `slots = []` directly on the backpack entry.
Each compartment has:

| Field | Meaning |
| --- | --- |
| `id`, `name` | ID unique within its parent, and display label |
| `body_anchor` | Optional body position `[x, y]` on equipment or one of its slots. A slot overrides its parent. |
| `x`, `y` | Finite pair in `[-1, 1]` for local pocket order or legacy panel position. Anchored slots may omit both, defaulting to `0, 0`. |
| `width`, `height` | Integer grid dimensions, 1–16 cells per axis |
| `access_time` | Finite nonnegative compartment access time in seconds |

Backpacks also have a `[backpacks.grid]` table with `width`, `height`,
and `access_time`. The main compartment's base is the former bottom-row time:
sling bag 1.22s, tactical backpack 3.08s, hiking backpack 4.45s. There is no direct
row/depth surcharge; `depth_time_per_row` is no longer used. External pockets and
body storage retain their fixed access times.

Main backpack grids also accept `obstruction_time_per_cell` and
`support_time_per_cell`. Specify both, as finite nonnegative seconds per score
point, or omit both for fixed access. Starter values reuse the former row
increments: 0.08s for the sling bag, 0.12s for the tactical pack, 0.15s for the
hiking pack, for both penalty and bonus.

For every cell of the item's rotated footprint, count occupied cells anywhere
above and below it in the same column, including across empty gaps. Exclude the
queried item itself. **Obstruction** is the largest above-count; **support** is
the average below-count across all footprint cells, including columns with zero
support. Access time is:

```text
max(0, access_time + obstruction * obstruction_time_per_cell
                   - support * support_time_per_cell)
```

Pickup snapshots the source scores before removing the item. Placement scores
the proposed destination. A swap excludes both exchanged items: the incoming
item uses its own destination scores, and the outgoing item snapshots its own
source scores before the incoming item is stored. Automatic pickup costs no time;
its source cost is deferred until that item's next placement, like manual pickup.

Picking up an item is immediate. A valid drop starts a timer for the original
compartment's base plus the destination compartment's base, charging the base
only once if both are the same compartment. Add obstruction penalties and subtract
support bonuses for both the source and destination backpack footprints, then
floor the combined time at zero. Returning to the exact pickup compartment, cell
and rotation is free if no other item is displaced, including inside the backpack.
Other moves within one compartment charge one base. Simple GUI clicks select details without picking up or replacing
the item.
Timed placements stay pending until the timer completes, with a progress bar beside the
destination. During placement, further moves/rotation are blocked; cancellation
remains available. An overlapping item is picked up automatically at completion
and pays its source and destination costs on its next placement. Cancelling an unfinished
chain restores all its original placements immediately. The game continues to
run, including time progression, while inventory is open.

## Shoulder slings

`left_shoulder_sling` and `right_shoulder_sling` each define a vertical **2×5**
`carry` compartment, with a prototype access time of 0.7 seconds. Both are
equipped in the starter loadout and appear on either side of the chest.
Their references are `body/left_shoulder_sling/carry` and
`body/right_shoulder_sling/carry`.

The SMG starts rotated 90° in the right sling; the shotgun starts rotated 90°
in the left. The sniper starts rotated 90° in the backpack, occupying 2×5 cells.
The slings also fit the sniper when rotated vertically.

## Tactical vest

`tactical_vest` replaces `chest_pouch` in the starter loadout. It has six **1×2**
pouches in two rows of three: `upper_left`, `upper_center`, `upper_right`,
`lower_left`, `lower_center`, and `lower_right`. Each has a fixed access time of
0.65 seconds and accepts any item that fits. References use
`body/tactical_vest/<pouch-id>`. The chest pouch remains available in the catalog.

All twelve vest cells start occupied: two pistol-ammo stacks, five SMG-ammo
stacks, two shotgun-shell stacks, one sniper-ammo stack, one grenade stack, and
the ready grenade. The pistol remains in the holster on the player's right hip,
below the vest.

## Utility belt

The starter `utility_belt` has four empty **1×1** slots at the waist. Each
accepts any item that fits and takes 0.60 seconds to access. From the wearer's
left to right the slots are `outer_left`, `inner_left`, `inner_right` and
`outer_right`. Use `body/utility_belt/<slot-id>` for placements.

## Item tag restrictions

Each compartment may specify `allowed_tags = ["handgun"]` alongside its width,
height and access time. An item must have at least one of the listed tags in its
`*.tags.txt` definition. Omit the field or use `[]` to accept any item. Entries
must be unique, nonempty strings containing lowercase letters, digits or underscores.
The same optional field works inside a backpack's main `grid` table.

Item descriptors may provide `tags = ["crafting", "bind"]` inline. The array
must be nonempty, contain only unique strings, and use lowercase letters,
digits and underscores without spaces. If present it is authoritative and
replaces the legacy `<id>.tags.txt` source; an absent inline field retains
the sidecar parser and its validation.

The hip holster accepts `handgun`, both shoulder slings accept `long_gun`, and the
tactical backpack's scabbard accepts `sword`. Quick pickup chooses the lowest
access time across all compatible compartments and orientations. The vest, belt,
chest pouch and remaining backpack compartments accept all tags. Startup placement
validation and drag/drop previews enforce the rule, including swaps and rotated
items. Rotation never changes item tags. The item must also fit the grid.

## Equippable item quantities and models

Item descriptors use `schema_version = 2`. Equipment in `storage/items/`
defaults to a single item. A stackable supply adds `stackable = true` and a
positive `max_stack`; its `[equipment.<instance-id>]` entry in `inventory.toml`
must then include `quantity`. Nonstackable equipment omits that field.

Use the `replenishable` tag to opt equipment into
[ready-access replenishment](../docs/INVENTORY.md#ready-access-storage).
Instances of the same descriptor share a supply type. Gathered stones carry
`stone`, `throwable` and `replenishable` and match other stones even when
their generated IDs differ. The `throwable` tag alone leaves items such as
stakes out. Ammo and grenade weapons (including Molotovs) already use
`ammo_type` and need no extra tag.

| Descriptor field | Meaning |
| --- | --- |
| `quantity_unit = "count"` | Default; `max_stack` and instance `quantity` are integers |
| `quantity_unit = "m"` | Stackable equipment measured in metres, to 0.001 m precision |
| `max_stack` | Maximum authored quantity in that unit; positive and within runtime integer range |

For metre stacks, `max_stack = 50.0` and instance `quantity = 12.5` mean a
50-metre maximum with 12.5 metres remaining. Configured values are validated and
converted once to integer millimetres. Negative/nonfinite values, quantities
above the maximum, and amounts that require submillimetre precision are rejected.
Counted ammo and medical definitions retain their integer-only quantities.

`[model].mass_kg` records the mass of one item in kilograms, or one displayed
metre for `quantity_unit = "m"`. Stack mass is this value times its count or
length. Firearm mass is fixed independently of loaded rounds. Catalog weights
are gameplay estimates. All catalog descriptors declare their mass; descriptors
without `[model]` retain the legacy 0.3 kg per-unit default.
A mass-only `[model]` table preserves
the item's existing generic or weapon model. Geometry is optional, but an
explicit `parts` array must contain 1–64 part tables.

For nonstackable equipment without a liquid container, a top-level
`grip_part = "handle"` creates a melee grip at the named model part's center.
The weapon must extend along model +Y. This uses the same gripped item and
hotbar path as **Set grip** and adds the `crafted`, `crafting` and `melee`
tags. Omit `damage` for impact-based damage. See the
[Arming Sword definition](items/arming_sword.inventory.toml).

`[[model.parts]]` geometry/material fields live in the same descriptor. Each
part has a name and material; those fields also serve
as component metadata, such as the wooden `handle` and `head` of a broom. Model
parts may also contain `tags = ["rag", "absorbent"]`. These are bounded lists
of unique strings, with up to 32 tags of 64 characters per item or part. Runtime
states use string tags such as `soaked_gasoline`; they do not alter geometry or
the native item category. Whole-item and part metadata is transferred separately
from geometry when a native item changes state.

### Cutting edges and thrust points

Each `[[model.parts]]` can define two independent kinds of melee contact.
Coordinates are XYZ metres from **that part's centre before rotation**.
For example, the tapered end of the Arming Sword has a cutting line on each
side and a thrust point at the centre of its tip.

```toml
[[model.parts]]
name = "point"
shape = "frustum"
material = "steel"
mass_kg = 0.04
center = [0.0, 0.89, 0.0]
size = [0.026, 0.10, 0.0035]
top_size = [0.002, 0.001]
color = [0.80, 0.85, 0.91]
blade_edges = [
    [[0.013, -0.05, 0], [0.001, 0.05, 0]],
    [[-0.013, -0.05, 0], [-0.001, 0.05, 0]],
]
thrust_point = [0, 0.05, 0]
```

- `blade_edges` is an optional array of 1–4 finite segments. Give each
  sharpened stretch two distinct endpoints on the actual edge. The game
  applies the 5 cm forward reach automatically during crafted swings.
- `thrust_point` is an optional single point. It can puncture on a thrust
  and never severs a joint. Omit it on a square-ended blade.
- All positions must fit inside or on the surface of the box or tapered
  frustum. Part names, materials and tags alone grant no sharp contacts.
  **Set grip** keeps the geometry when it moves or renames a part.

See [blade contact rules](../docs/CRAFTED_SWINGS.md#blade-contacts) for
collision order and instant kills.

The [legacy Axe](weapons/README.md#legacy-axe) uses the same part-local
endpoint format. Its `[model.chop]` profile places a separate visible wedge
ahead of the solid head. Its leading line already includes the 5 cm reach.

### Model coordinates and materials

Model coordinates and sizes use local Y-up metres, independently of inventory cells
or stack quantities. See [item definitions](items/README.md) for authored models.
Collision shapes follow the same part definitions: boxes stay boxes and frusta
use their widest rectangular footprint. Part material names `wood` and
`cardboard` identify nailable surfaces; an unspecified material falls back to
those item tags. The `nail` tag identifies a nail for single-unit Crafting
retrieval and tip placement.

## Coordinates and layout

### Body storage

Set `body_anchor = [x, y]` on `[[equipment]]` in [equipment.toml](equipment.toml).
The anchor is the preferred center on the same standing figure as Health.
Both numbers must be finite. X ranges from the wearer's left hand (`-1`) through
the centerline (`0`) to the right hand (`1`). The front view puts the player's
right on screen left. Y measures down from the crown (`0`) to the soles (`1`).
Useful heights are shoulders `0.19`, chest `0.28`, waist `0.40`, hips `0.47`
and ankles `0.93`.

Slots of one piece of equipment that share an anchor stay together. Within the
group, equal `y` values form a row, ordered by `x` from the player's left to
right. Smaller `y` comes first. The numbers specify order, so grid dimensions
can change without retuning offsets. Matching positions use slot ID as a
tie-breaker. Give a slot its own `body_anchor` to place it separately, as on
the jacket.

The [starter belt](equipment.toml) anchors all four slots at the waist. Its
first slot inherits the belt's anchor as shown below. The other three use
the same `y` with `x` values of `-0.25`, `0.25` and `0.75` to complete the row.

```toml
[[equipment]]
id = "utility_belt"
name = "Utility belt"
body_anchor = [0, 0.40]

[[equipment.slots]]
id = "outer_left"
name = "BELT / OUTER LEFT"
x = -0.75
y = 0
width = 1
height = 1
access_time = 0.60
```

The [layout engine](../src/gui/body_storage_layout.cpp) wraps wide rows and
reserves room for headings, grids and summaries. It places larger groups first,
then finds the nearest clear space for each remaining group. It tries smaller
cells down to 18 design dp before allowing the torso layout to scroll. Leg and
foot anchors extend the figure below the initial view. Only equipped storage
affects layout, so picking up an item leaves its grid in place. Hover a cell
to see its slot name, size, access time and contents, including during a drag.

### Panel coordinates and backpacks

Older body slots without an anchor still use their `x`, `y` pair as a preferred
panel position. Each participates in collision avoidance independently.
External backpack pockets keep their original panel layout. For both, `(0, 0)`
is the inner panel center, `(-1, -1)` the top left and `(1, 1)` the bottom right.
The backpack's inner rectangle is 388×344 design dp. Its main grid is centered
and scales to fit. Authors still position external pockets clear of that grid
and of one another.

## Prototype boundary

Item placements live in root `inventory.toml`, referencing equipped storage
with `body/<equipment-id>/<slot-id>`, `backpack/<backpack-id>/main`, or
`backpack/<backpack-id>/<slot-id>`. `main` is reserved for the internal grid.
Unlike compartment anchors, **item positions are integer cell coordinates** of
the footprint's top left. Dimensions come from the item definition. The UI
requires a valid non-overlapping placement for every owned item; it does not
rearrange items to make them fit. See [the item schema](weapons/README.md).

Dragging supports rotation, free-space placement and exchange with one overlapping
item. Right-click, closing Inventory or losing focus restores the entire unfinished
swap chain; placing into free space completes it. Moves last for the session only.
Optional placement `rotation` is 0, 90, 180 or 270 degrees, clockwise.
The interface arranges compartments only. Items keep their assigned cells.
Item details follow the selected item.
The shared hotbar reads owned item IDs and `skill:<ID>` shortcuts from root
`inventory.toml`; skills are registered in `skills.toml`. Gameplay previews
these slots and confirms a timed weapon switch with left click. Unknown extra catalog fields are ignored, so tags from an older
storage descriptor have no effect.

The equipment/backpack catalogs and `loadout.toml` configure the storage view.
Their bytes are included in multiplayer fingerprints because weapon switch
timing uses the configured storage layout. The weapon
files in the `weapons/` subfolder are shared content: gameplay TOMLs, inventory
TOMLs and tag sidecars are included in fingerprints and content packs. See
[weapon configuration](weapons/README.md) for their independent schemas.

Root `inventory.toml` continues to control ownership, ammunition, placements and
shortcuts. Gameplay behavior is defined in `storage/weapons/*.gameplay.toml`;
inventory names and footprints use `*.inventory.toml`, and tags use an inline
array or the legacy `*.tags.txt` fallback.
Ammo stack descriptors live in `storage/ammo/`; each `[ammo.<instance-id>]`
in the root config names an `item` descriptor and `quantity` from zero to
`max_stack`, plus its own `[placements.<instance-id>]`. Zero stacks stay in
place. Reloads add the selected stack's adjusted storage access time to the
weapon's `reload_time_seconds`; see [inventory behavior](../docs/INVENTORY.md#ammo-stacks-and-reloads).

## Medical supplies

Medical descriptors and tags live in `medical/`, using `type = "medical"`,
`stackable = true` and `max_stack` with the existing inventory footprint schema.
They have no gameplay TOML or ammo type. Root `[medical.<instance-id>]` entries
specify `item` and `quantity`, and use ordinary placements. Each supply carries
`medical` and one effect tag from `bandage`, `advanced_bandage`, `painkiller`
or `splint`. On the [Health page](../docs/VIEWER.md#hud), dressings and
splints target one selected wound. A painkiller temporarily reduces pain
across all injuries. Each treatment consumes one unit. The shared definitions
and acoustic profiles are fingerprinted, packaged and kept in LF form.

## Liquid container definitions and fill

Ordinary containers use inventory schema 2 with `type = "liquid_container"`.
They cannot stack. Weapon bottles and reserve bottle ammo may retain their
`weapon`/`ammo` category while declaring the same capability. Nonstackable
liquid ammo has a single reload unit; reloading consumes the whole instance.

`[liquid_container]` declares `capacity_litres`, `initial_fill_litres`,
`density_kg_per_litre`, `footprint`, `bottom`, `top`, `opening`, `rim_height`,
and optional `opening_depth` (default 0.005 m). The two polygons contain convex,
counterclockwise `[x,z]` pairs in model-local metres. The cavity extrudes its
footprint between `bottom` and `top`; its computed volume must match capacity.
The opening must lie inside the footprint. Its collider extends from
`top - opening_depth` through `top + rim_height`.
Optional `liquid_id` is a 1–32 character lowercase identifier using letters,
digits and underscores; it defaults to `gasoline`. A parcel carries that ID to
absorbent parts as a `soaked_<liquid_id>` tag. Water and alcohol can use their
own identifiers and configured densities without changing the container geometry.

For containers, `[model].mass_kg` is the empty shell mass. Current mass adds
`fill_litres × density_kg_per_litre`. Starting `[equipment.<id>]` and
`[ammo.<id>]` entries may override `fill_litres` without changing the shared
definition. Fill is finite and bounded from zero to the container's capacity.
The native item catalog includes world containers even when the player does
not own them, allowing transfers to preserve their prototype and fill.
