# Weapon configuration

Each weapon keeps its inventory description, gameplay settings and tags together
under `storage/weapons/`:

```text
pistol.inventory.toml    Inventory name and N×M footprint (schema version 2)
pistol.gameplay.toml     Firing, ammo, muzzle and other gameplay settings
pistol.acoustics.toml    Material, hollowness, size and physical impact sound settings
pistol.tags.txt          Comma-separated category tags
```

| Path | Responsibility |
| --- | --- |
| `storage/weapons/<id>.inventory.toml` | Item label, N×M cell footprint and gameplay reference |
| `storage/weapons/<id>.gameplay.toml` | Weapon behavior and combat HUD label |
| `storage/weapons/<id>.acoustics.toml` | Impact sound profile, shared with thrown/dropped instances |
| `storage/weapons/<id>.tags.txt` | Shared tags for that weapon |
| `inventory.toml` | Player ownership, loaded rounds, reserves, placements and action shortcuts |
| `storage/equipment.toml`, `storage/backpacks.toml` | Available storage equipment and compartments |
| `storage/loadout.toml` | Equipped backpack and body storage |

## Inventory schema (v2)

Weapons and ammo each have a matching `<id>.acoustics.toml`. Acoustic settings
load once per physics world, retain the item definition ID across renamed ammo
stacks, and participate in multiplayer fingerprints. See the
[impact schema and playback behavior](../../docs/AUDIO.md#physical-impact-sounds).

```toml
schema_version = 2
id = "pistol"
name = "Pistol"
type = "weapon"
weapon = "pistol"
width = 2
height = 1
```

`width` and `height` are **N columns × M rows of inventory cells**, not meters,
model dimensions or pixel sizes. Each must be an integer from 1 to 16. These
starter footprints are editable prototype values:

| Item | Footprint |
| --- | --- |
| Pistol | 2×1 |
| Submachine gun | 3×2 |
| Shotgun | 4×2 |
| Sniper | 5×2 |
| HE grenade | 1×1 |
| Molotov cocktail | 1×2 |

The filename prefix, `id`, and `weapon` must match. `weapon` references the
matching `<id>.gameplay.toml`. Ammo descriptors use `type = "ammo"` in
`storage/ammo/`, with `ammo_type`, `stackable = true` and `max_stack` instead
of a weapon gameplay reference.
`name` is the inventory display name. No icon, texture, font or model asset is
specified here.

## Firearm accuracy

The pistol's `hip_fire_inaccuracy_degrees = [0.55, 1.1, 2.2]` sets
the per-axis normal angular standard deviations in degrees while standing still,
walking at full speed, and running forward at full speed. Entries must be finite,
nondecreasing, and in `[0, 30)`. Omitting the field gives zero hip-fire spread.
Actual horizontal speed and continuous posture interpolate between these values.
Stationary crouch and prone use 85% and 75% of the standing value and reach
the full standing value at their maximum stance speed.

The pistol, SMG and shotgun use `aimed_inaccuracy_degrees` for their total
standing error with sights raised. This optional number must be finite and in
`(0, 30)`. It includes visible sway. Scoped sniper fire uses separate breathing sway.
The sampled offset applies once to a whole shot, including a shotgun's pellet
pattern. See [viewer accuracy behavior](../../docs/VIEWER.md#prototype-weapons-and-inventory).

## Tags files

Weapons without inline tags read them from `<id>.tags.txt`. A typical file contains

```text
handgun, ranged
```

Use one or more comma-separated tags, without quotes. Surrounding spaces and
newlines are trimmed. Tags contain lowercase letters, digits and underscores;
empty values, duplicate tags and missing files are rejected. Descriptors may
instead provide a nonempty inline `tags = ["crafting", "bind"]` array using
the same tag syntax. Inline tags are authoritative when present; omitting them
retains the sidecar source used by existing weapon definitions. Storage
catalogs retain their independent version 1 schema.

| Weapon | Tags |
| --- | --- |
| Pistol | `handgun, ranged` |
| HE grenade | `grenade, throwable, explosive` |
| Molotov cocktail | `grenade, throwable, incendiary` |
| Submachine gun | `long_gun, smg, ranged, two_handed` |
| Shotgun | `long_gun, shotgun, ranged, two_handed` |
| Sniper | `long_gun, rifle, ranged, two_handed` |

`long_gun` is the common category for our rifles, SMG and shotgun. The specific
weapon tags are retained alongside it. Storage compartments may restrict accepted
items using `allowed_tags`; see [the storage schema](../SCHEMA.md#item-tag-restrictions).

## Storage placements

Root `inventory.toml` gives each owned item one placement:

```toml
[placements.pistol]
storage = "body/hip_holster/holster"
x = 0
y = 0
rotation = 0 # Optional clockwise degrees: 0, 90, 180 or 270.
```

`storage` references an **equipped** compartment. Valid reference forms are:

- `body/<equipment-id>/<slot-id>`
- `backpack/<backpack-id>/main` for the internal grid
- `backpack/<backpack-id>/<slot-id>` for an external pocket

The IDs come from the storage catalogs and `storage/loadout.toml`. The slot ID
`main` is reserved for the backpack's internal grid. Item `x` and `y` are
**zero-based integer cell coordinates of its top left**, with X increasing to
the right and Y downward. These are different from the normalized panel
coordinates used to position storage compartments.

The rectangle size comes from the item descriptor's `width` and `height`; a
placement cannot override it. At 90° or 270°, width and height exchange axes.
On opening Inventory, all owned items must have
one placement, references must resolve to equipped storage, and rectangles must
fit without overlapping. Touching edges are allowed. Missing/stale placements,
unequipped compartments, disallowed item tags, invalid coordinates, oversized items and overlaps
produce configuration errors rather than clipping or silently moving items.

The starter pistol is 2×1 in the hip holster, and the grenade is in the chest
pouch. Left and right shoulder slings are also equipped, each with a vertical
2×5 grid. They fit the 5×2 sniper after a 90° wheel rotation while held; the
current weapon placements stay in the backpack, holster and pouch. The SMG, shotgun and sniper are in the tactical backpack. Those three
weapons need 24 cells, so the starter loadout now equips the existing 8×10
backpack instead of the 20-cell sling bag. The 4×5 sling-bag definition remains
available in the catalog.

The UI draws each occupied footprint as a labeled/tinted rectangle on the
compartment grid; tiny body-storage items also have a name below the grid.
Drag items with the left mouse button and rotate them with the wheel in 90°
steps. Valid drops charge each distinct source/destination compartment base once
plus both backpack footprint adjustments, with a progress bar beside the
destination. Returning to the exact pickup compartment, cell and rotation is free
if no other item is displaced. A displaced item's pickup is free; its next placement pays both
source and destination costs. A completed free-space placement finishes the move.
Overlapping multiple items or extending outside the grid is rejected.
Right-click, leaving Inventory or losing focus restores the whole unfinished swap
chain. Completed moves persist in memory until the session ends; no configuration
files are written. Compatible ammo stacks merge up to their maximum when
dropped onto one another; the source returns to its pickup position, even at
zero quantity. Automatic packing and runtime weapon ownership synchronization
are not implemented.

## Ownership and action hotbar

The existing `[weapons]` table in root `inventory.toml` is the ownership source:
a key means that weapon is owned, and its value is its starting loaded round
count. Zero rounds still means an owned weapon. This is not an item footprint
or a count of firearm instances. Grenades use a single loaded grenade.
There is no second list of owned weapons to keep synchronized.

Ammo comes from named stack instances in the same configuration:

```toml
[ammo.pistol_spare_1]
item = "pistol_rounds" # storage/ammo/pistol_rounds.inventory.toml
quantity = 60         # 0..max_stack; zero stacks remain in inventory

[placements.pistol_spare_1]
storage = "backpack/tactical_backpack/main"
x = 7
y = 0
```

Use distinct instance IDs for multiple stacks of the same ammo item. Each
needs its own valid placement. Matching uses the descriptor's `ammo_type`.
Starting loaded/reserve amounts are pistol 12/120, SMG 30/300, shotgun 6/48,
sniper 5/30, HE grenade 1/5 (six total), and Molotov 1/2 (three total).

Each weapon gameplay file defines nonnegative `reload_time_seconds`.
Reloading adds the selected ammo stack's current storage access time,
including backpack obstruction/support. Choose fastest access first, then
the smallest sufficient stack, or the largest insufficient stack. Transfer
happens when the timer finishes and uses one stack per reload. Throwing a
grenade automatically retrieves another of the same ammo type.

`[hotbar]` maps slots `0`–`9` to owned items and registered skills.
Omit a slot to leave it unassigned.

```toml
[hotbar]
0 = "skill:object_handling"
1 = "skill:punch"
2 = "pistol"
3 = "submachine_gun"
4 = "shotgun"
5 = "sniper"
6 = "he_grenade"
7 = "skill:kick"
8 = "stake"
9 = "skill:axe"
```

The starter hotbar puts Kick on 7. The Molotov remains in the backpack.
Assign `molotov` or `skill:sword` to a slot in `inventory.toml` or drag the
corresponding item or skill onto the hotbar in the game.
Shortcuts are references, so they add no ownership or storage capacity. Unknown
or unowned IDs and invalid slot numbers are rejected. Inventory and Skills use
the same player-owned model, loaded once at startup. Restart to apply
file edits. Shortcuts preview and confirm equipment changes; runtime weapon
ownership changes remain separate from the inventory model.

Gameplay reads `storage/weapons/*.gameplay.toml` and ownership/ammo from `inventory.toml` at startup.
Inventory descriptors, gameplay definitions, tag files and the player inventory
are included in multiplayer fingerprints and content packs, with LF line endings
for cross-platform byte consistency.

Weapon gameplay TOMLs require `draw_time_seconds`, a finite nonnegative number
of seconds. It is used for both drawing that weapon and putting it away.
A confirmed change adds the old put-away time, the combined storage cost and
the new draw time. Charge each distinct compartment's base once, plus both
backpack obstruction penalties minus both support bonuses, floored at zero.
See [weapon switching](../../docs/INVENTORY.md#weapon-switching-and-theoretical-access-ranges).

Molotov gameplay uses `kind = "molotov"` and `throw_speed`; impact ignition is
fixed at ten rays in a 60° full cone, two metres of reach and ten seconds of
client-side fire. It has no explosive fuse or blast radius. Bottle and spare
1×2 stacks start in the backpack; ammo uses the separate `molotovs` type.

## Native melee tags

The [Axe skill](axe.inventory.toml) carries the `legacy` tag inline.
The Laser Sword carries `legendary`. These labels leave both skills' combat
rules unchanged. The [Reference Axe and Arming Sword](../items/README.md#primitive-item-models)
are separate physical items.

## Legacy Axe

Edit [axe.inventory.toml](axe.inventory.toml) for the tags, damage, mass,
grip, colours and geometry. [axe.gameplay.toml](axe.gameplay.toml) defines
the melee skill's name and handling settings. The existing chop rules
run in [AxeCombat](../../src/axe_combat.cpp).

- Three axis-aligned boxes define the mass distribution and thrust contacts.
  `[model.chop]` names the handle, head and edge parts. Part order is immaterial.
- The [model](../../src/axe_geometry.cpp) and swing use the same square handle
  and flared head. `head_back_height` sets the shorter height at the socket.
  The head's +X face retains the full box height.
- The edge part's single `blade_edges` segment runs from bottom to top in
  the head's centre plane. Its endpoints are relative to the edge part's
  centre. The visible wedge joins that line to the front of the solid head.
  The head ends at X = 0.15 m and the line sits at X = 0.20 m. This already
  includes the 5 cm lead. Applying a second offset would double its reach.
- `hand_center` and `hand_radii` place the first-person hand around the
  handle. `query_radius` bounds the initial search for actors. All lengths
  are in metres in the grip frame with +Y along the shaft.

The cutting line can sever a joint before the handle or head stops the
swing. The separate [Reference Axe](../items/reference_axe.inventory.toml)
uses the [crafted contact rules](../../docs/CRAFTED_SWINGS.md#blade-contacts).

## Laser Sword

The `skill:sword` shortcut creates the Laser Sword while equipped. It needs no
stored instance, ammunition or reload. Its item definition is `sword.inventory.toml`
(1×5 cells, tags `sword, melee, bladed, one_handed, legendary`). Gameplay uses `kind = "melee"`
with zero magazine capacity and zero ammo per shot. It cannot be discarded.
[The model](../../src/sword_geometry.cpp) uses two hexagonal prisms, a 23 cm
metal handle and a 1.04 m blade. The blade glows blue and casts light from its
midpoint in first person and multiplayer. The two boxes in the inventory
descriptor approximate these parts for swing calculations.

Hold left click and drag at least 12 pixels to choose any cut direction,
including diagonals. The sword snaps to the opposite side for a 0.09-second
windup, cuts for 0.36 seconds, and returns to guard by 0.65 seconds. Keep holding
left click and drag at least 12 fresh pixels after recovery for each new cut.
Holding still does not repeat attacks, and recovery movement is discarded.
Cancellation requires a physical release and a new press to rearm. Dragging
controls the sword while the button is held; releasing restores mouse look.
Damage follows the finite swept blade and checks scene occlusion. Each cut can
apply ordinary damage once and sever one joint per zombie. Joint checks continue
after ordinary damage, so a later shoulder or neck contact can still sever.
A fatal first hit keeps its physical corpse eligible for the remainder of that
cut, preserving its rig, pose and wounds. Existing corpses are not acquired by
new cuts, and cancellation stops pending contacts. Joint tests use finite blade
segments independently of the bullet query's joint precedence.
The sword's inventory descriptor explicitly sets `damage = 0.2` (20 base
damage); zombie head contacts double it and arm/leg contacts halve it. Removing that override uses the
[physical blunt impact model](../../docs/CRAFTED_SWINGS.md#blunt-impact-damage-and-explicit-overrides)
and the descriptor's approximate component masses. Native cutting and joint
checks remain separate from body damage. The standalone viewer and multiplayer server share
these checks, while clients predict the local sword motion.

## Wooden stake

`stake` is a transferable equippable item with `kind = "melee"`, no ammo and
a 1×6 inventory footprint. The starter shortcut is 8. Throw it with F, or use
Object handling's charged F throw. Its model is `assets/weapons/stake.json`,
built offline with the other weapon GLBs: a 1.5 m rectangular wooden shaft
with a 30 cm rectangular-frustum tip pointing along model-local −Z.

`StakeProjectiles` runs once per shared physics step in the viewer/server,
aligns free flight to velocity, sweeps the point against scene triangles and
spatially selected zombies, and owns releasable embeddings. Grabbing releases
the embedding synchronously; G/H use the ordinary ground-inventory transfers.
