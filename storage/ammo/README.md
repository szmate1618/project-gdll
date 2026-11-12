# Ammunition items and stacking schema

These files describe separate reserve-ammunition items for the current weapons.
They extend the [inventory item schema](../weapons/README.md#inventory-schema-v2)
with `type = "ammo"` and quantity fields. The inventory loader creates the
configured reserve stacks from root `inventory.toml`; their quantities and
placements belong to runtime inventory state. Reloads consume matching stored
stacks. The item descriptors also provide per-round or per-throwable masses.

## Ammo item schema (v2 extension)

```toml
schema_version = 2
id = "pistol_rounds"
name = "Pistol rounds"
type = "ammo"
ammo_type = "pistol_rounds"
width = 1
height = 1
stackable = true
max_stack = 60

[model]
mass_kg = 0.012
```

The filename is `<id>.inventory.toml`, with a matching `<id>.tags.txt` sidecar
in this directory. `id` is a unique item identifier; `name` is its display name.
`ammo_type` matches a weapon gameplay file's `ammo_type` and the corresponding
item referenced from root `inventory.toml`'s `[ammo.<stack ID>]` entries. Ammo items omit `weapon`
and have no gameplay file; firing behavior stays in the weapon definition.
Each unit represents one round, shell or grenade, rather than a magazine or box.

`width` and `height` retain the existing integer range of 1–16 inventory cells.
They describe the entire stack's footprint, independent of its current quantity.
All initial ammo footprints are 1×1; sizes and limits are editable prototype
values.

## Stacking fields for all item types

| Field | Type | Default when omitted | Meaning |
| --- | --- | --- | --- |
| `stackable` | Boolean | `false` | Whether multiple units of the same item may share one footprint |
| `max_stack` | Integer | `1` | Maximum number of units in one occupied footprint |

A non-stackable item uses the default `max_stack = 1`. A stackable item must
specify a positive integer `max_stack`. Ammo stacks with the same `ammo_type`
may merge; matching tags alone do not make stacks compatible.
Inventory stacks may retain their identity at zero quantity, with zero mass.
An empty stack cannot be dropped or retrieved as a physical object.
The limit is per stack, not a total inventory capacity or magazine capacity.
Current quantity belongs to inventory state, not the item definition.

These fields extend schema version 2. Weapon files omit them and describe
non-stackable items with a limit of 1. Root `[weapons]` values mean loaded
rounds, not stack quantities.

## Unit masses

`[model].mass_kg` is a gameplay estimate for one round, shell or throwable.
Multiply by the remaining quantity to obtain a reserve stack's current mass.
Molotov bottles are individual liquid containers and do not stack. Their 0.80 kg
full mass includes a 0.245 kg bottle and 0.75 L of gasoline at 0.74 kg/L; pouring
changes their current mass. The other mass-only tables retain generic ammo models.

| Ammo item | Mass per unit |
| --- | --- |
| `pistol_rounds` | 0.012 kg |
| `smg_rounds` | 0.012 kg |
| `shotgun_shells` | 0.045 kg |
| `sniper_rounds` | 0.025 kg |
| `he_grenades` | 0.40 kg |
| `molotovs` | 0.80 kg |

Firearm mass is fixed independently of its loaded round count. A loaded HE
grenade or Molotov is already included in its weapon item's complete mass, so
it is counted once.

## Ammo types and tags

| Item ID / ammo type | Current weapon | Maximum stack | Tags |
| --- | --- | --- | --- |
| `pistol_rounds` | Pistol | 60 | `ammo, pistol_ammo` |
| `smg_rounds` | Submachine gun | 60 | `ammo, smg_ammo` |
| `shotgun_shells` | Shotgun | 24 | `ammo, shotgun_ammo` |
| `sniper_rounds` | Sniper | 30 | `ammo, sniper_ammo` |
| `he_grenades` | HE grenade | 6 | `ammo, grenade_ammo, explosive` |
| `molotovs` | Molotov cocktail | 1 (nonstackable bottle) | `ammo, grenade_ammo, incendiary` |

Tags follow the existing comma-separated sidecar format: unique, nonempty
values containing lowercase letters, digits and underscores. `ammo` is the
common category; the other tags distinguish ammo families. Ammo does not carry
`handgun` or `long_gun`, so weapon-only holsters and slings do not accept it.

`he_grenades` describes reserve grenades for the existing `he_grenade` weapon
definition. `molotovs` similarly supplies the `molotov` weapon. Their reserve
quantities and starting placements are configured in root `inventory.toml`.
