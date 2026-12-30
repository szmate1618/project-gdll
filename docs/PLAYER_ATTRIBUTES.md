# Player attributes and eyesight

## Terminology and ownership

**Attributes** and **stats** are interchangeable terms.

- **Default values** (or **defaults**) are the starting values defined by the game.
  They do not change for an individual player.
- **Base stats** are the player's effective stats after attribute-point allocation
  and dependent recalculation, with no injuries, no accumulated strain, and no
  equipment. For example, muscle mass changes base stamina. Attribute-point
  spending will be implemented later; it is not part of this change.
- **Current values** apply runtime conditions to the base stats. Injury damage
  reduces current health; strain reduces available stamina capacity and stamina
  regeneration; running spends current stamina. Sleeping and posture modify
  regeneration during simulation. These effects do not change base stats.

`src/player_attributes.hpp` defines `PlayerAttributes` and the `PlayerStats` value
snapshot. `PlayerAttributes::defaults` contains immutable defaults;
`baseStats()` recalculates an individual player's base stats without modifying
those defaults or accumulating bonuses. The setters configure per-player inputs;
`allocatedStats()` exposes those inputs before dependent recalculation for
serialization. It does not implement point allocation or a spending UI.

| Attribute/stat | Default | Units |
| --- | --- | --- |
| Upper-body muscle mass | 1.0 | Normalized mass, clamped to 0.5–2.0 |
| Lower-body muscle mass | 1.0 | Normalized mass, clamped to 0.5–2.0 |
| Eyesight | 1.0 | Normalized eyesight, clamped to 0.25–2.0 |
| Health | 1.0 | Full health pool; 1 is the default full pool |
| Health regeneration | 0.5 | Fraction of original injury damage healed per game day before type and treatment modifiers |
| Stamina | 1.0 | Full stamina pool before muscle-mass recalculation |
| Stamina regeneration | 1/120 | Stamina units per simulation second, standing/walking at zero strain |
| Pain tolerance | 0.0 | Normalized tolerance, 0–1 |

All setters reject nonfinite inputs. Health must be positive; stamina and both
regeneration rates must be nonnegative. Recalculated base stamina stops at zero.

`PlayerVitals::attributes()` and `PlayerHealth::attributes()` refer to the same
player-owned attributes in standalone play and on the server. `PlayerHealth`
retains injury records and derives current health from base health and fractional
injury damage. Combat hit amounts use default-health units and are converted to
fractions of this player's base health, so increased base health improves damage
endurance. Bird contacts and landing injuries use fractions of base health.
[Injury profiles](VIEWER.md#injury-types-and-recovery) scale pain and weakness
by the fraction lost, and adjust base healing by type and treatment. Movement
uses the player's base pain tolerance. [Pain relief](VIEWER.md#hud) is
temporary and tracked separately. Each injury's felt pain is its current
raw pain minus active relief, floored at zero. For sleep and limb penalties,
subtract another fifth of the base pain tolerance, again floored at zero.
`PlayerExertion` retains current stamina, strain, and movement load, using base
stamina and stamina regeneration from the movement checkpoint. Medical snapshots
and movement replay receive the same authoritative attributes.

## Percentage conventions

Unless stated otherwise, percentages describing attribute/stat buffs, nerfs,
penalties, or other modifiers refer to the individual player's **base stat**,
after allocation and dependent recalculation and before runtime effects. For
example, with a base stat of `150`, a `10%` modifier represents `15` units even
when the current modified value is `90`. An effect using another reference,
such as the current value, must state that explicitly.

Calculating a base stat itself is the exception: percentages inside its defining
formula use that formula's specified inputs. This convention establishes the
percentage reference; each mechanic's documented rules determine how multiple
effects combine.

## Muscle mass

For [painkillers](VIEWER.md#hud), let `M` be the average of the upper- and
lower-body base muscle mass when the player takes a dose. Each dose starts at
`20 − 3 × (M − 1)` percentage points of relief. At minimum, default and
maximum muscle mass this gives 21.5, 20 and 17 points respectively. Each dose
fades linearly over four game hours. Add the remaining contributions and cap
the result at 60 points. Later attribute changes affect only future doses.

Each muscle-mass attribute independently changes stamina capacity: `+0.25` at
`0.5`, zero at `1.0`, and `−0.25` at `2.0`, with linear interpolation on each side
of `1.0`. Add the two bonuses to the configured stamina attribute (default `1.0`)
to obtain base stamina, then apply strain to obtain the current capacity. Both masses at `0.5` allow `1.5` stamina;
both at `2.0` allow `0.5`. Drain, regeneration rates, and the absolute low-stamina
movement thresholds stay unchanged. Attribute changes clamp excess stamina but
do not refill it. The HUD percentage can exceed 100%; its bar fills at 100%.

Lower-body muscle mass also scales movement:

| Lower-body muscle mass | Jump height | All directional/stance speed caps | Acceleration and braking |
| --- | --- | --- | --- |
| 0.5 | 75% | 87.5% | 50% |
| 1.0 | 100% | 100% | 100% |
| 2.0 | 150% | 125% | 200% |

Jump height and speed caps interpolate linearly across the range. Acceleration
and braking are proportional to leg muscle mass, including swing braking.
Upper-body muscle mass leaves walking, running and jumping unchanged.
The controller checkpoints attributes for replay,
including rest, sleep, vehicle seats, and camera mode changes.

### Explosive movements

For muscle mass `M`, the available work multiplier is `W = 1 + 0.5 × (M − 1)`.
At a fixed load the corresponding speed multiplier is `√W`, since kinetic
energy grows with speed squared. The half slope is a gameplay choice that
keeps light builds viable and limits how much a strong build gains in both
impact energy and attack frequency.

| Muscle mass | Work | Launch or strike speed |
| --- | --- | --- |
| 0.5 | 75% | 86.6% |
| 1.0 | 100% | 100% |
| 1.5 | 125% | 111.8% |
| 2.0 | 150% | 122.5% |

Legs supply jump height and kick work. Arms supply the speed of
[physics-based swings and thrusts](CRAFTED_SWINGS.md), punches and free prop
throws or pushes. Each action uses the muscle mass at its start. The speed
factor applies to the player's own effort. Existing prop momentum and
relative movement at weapon contact stay independent. The resulting impact
already includes strength, so it gets no second damage multiplier.

The legacy Axe and legendary Laser Sword keep fixed swing timing and use
`W = M` for [thrusts](CRAFTED_SWINGS.md#forward-thrusts).

### Combat fatigue

Punches, kicks and [gripped item attacks](CRAFTED_SWINGS.md#attack-effort-and-fatigue)
use the stamina and strain present at windup. Exhaustion `E` rises linearly
from zero at 0.25 stamina to one at empty. Let `T` be strain clamped to
the range 0–1. Both reduce the speed factor `F = 1 − 0.12 × E − 0.12 × T`.
The maximum horizontal aim error is `3° × E + 7° × T`. Punches can also
drift vertically by half that amount. Each punch has a
`0.02 × T² × (1 + 0.5 × E)` chance of bruising the striking wrist if it
has no existing bruise.

An accepted attack spends its full cost even if it misses. Each stamina
unit spent adds two units of recent exertion load. The player can keep
attacking after depletion, with 40% of any unpaid cost becoming strain.
A block still needs enough stamina to pay the whole cost.

### Front kicks

The [front kick](VIEWER.md#front-kick) takes a snapshot of both legs when
the player starts the move. Each leg uses the same impairment score as walking.
For each injury from hip to foot, take the larger of weakness and felt pain minus
one fifth of pain tolerance. Use the worst score on that leg. The healthier
leg strikes, with the right foot preferred on a tie.

Let `K` be the striking leg's impairment and `S` the supporting leg's.
Use lower-body muscle mass to calculate `W` as above.

- Leg condition is `max(0.25, 1 − 0.55 × K − 0.30 × S)`.
- Base torso damage is `0.14 × W × condition × F²` in zombie health units. The usual hit
  location multipliers apply.
- The unobstructed waist push travels `1.25 × √W × condition × F` metres. Multiply by
  `1 − abs(height)` when blending the motion. Height goes from −1 for a
  full stomp through 0 at the waist to +1 for a full snap.
- A kick spends `0.080 × (1 + 0.30 × K + 0.50 × S)` stamina units at windup.
  Fatigue affects impact, push and aim. The kick animation and cooldown
  retain their fixed durations.

## Equipment weight

Carried equippable items reduce walking and running maximum speeds, and all
horizontal acceleration and deceleration (including braking during melee swings).
The movement penalty is **0.5% per kilogram**. Jump height loses **0.25% per
kilogram**; launch velocity uses the square root of the remaining height fraction.
These percentages use the player's base movement values after muscle-mass scaling.
Speed and ordinary acceleration subtract the weight penalty alongside the existing
injury/exhaustion modifier; neither penalty shrinks the other's base reference.

Lower-body muscle mass scales the weight penalty, interpolating linearly between
these points, with a separate slope on each side of `1.0`:

| Lower-body muscle mass | Weight penalty multiplier | Speed/acceleration penalty at 20 kg | Jump height penalty at 20 kg |
| --- | --- | --- | --- |
| 0.5 | 2.0 | 20% | 10% |
| 1.0 | 1.0 | 10% | 5% |
| 2.0 | 0.5 | 5% | 2.5% |

Penalties stop at 100%, so speeds, acceleration, braking and jump height cannot
become negative. Crouched/prone speed caps retain their existing values; their
acceleration and deceleration receive the weight penalty. Weight adds no separate
stamina drain.

`PlayerInventory::carriedMassKg()` totals owned items, including items being
dragged, current ammunition counts, fractional metre stacks, crafted models and
liquid contents. Dropped world items and grabbable props are outside this total.
Storage compartments/backpacks currently have no shell-mass field. Inventory
changes update the standalone controller and authoritative server controller;
movement checkpoints retain the mass for client prediction and replay.

## Firearm accuracy

There is no allocated marksmanship attribute. [Firearm accuracy](VIEWER.md#prototype-weapons-and-inventory)
depends on the weapon, grip, posture and actual movement. Sprint recovery,
current exhaustion and arm or hand injuries affect held aim.

## Eyesight

Eyesight changes zombie, undead dog, and bird rendering. It does not change AI,
collision, damage, or weapon accuracy. The shared policy is in
`src/player_eyesight.hpp`:

| Eyesight | Base saturation multiplier | Fully opaque through | Invisible at and beyond |
| --- | --- | --- | --- |
| 0.25 | 0.25 | 25 m | 50 m |
| 0.5 | 0.5 | 50 m | 100 m |
| 1.0 | 1.0 | 100 m | 200 m |
| 2.0 | 2.0 | 100 m | 200 m |

Above `1.0`, range stays fixed while saturation increases and fog weakens.
Below `1.0`, both distance limits scale proportionally. Between the two limits,
opacity is linear:
`clamp((invisibleDistance - distance) / (invisibleDistance - opaqueDistance), 0, 1)`.
Distance is from the camera to the actor root, so an entire actor fades together.
Saturation scales the linear-light color's difference from its luminance.

When the player's eyesight is above `1.0`, zombie saturation instead rises
linearly from `1.0` at 0 m to `2.0` at 50 m, then to `4.0` at 200 m, and stays
capped at `4.0` beyond that. The curve uses physical camera-to-root distance,
including through scopes. Dogs and birds retain the base eyesight saturation
multiplier. The 100/200 m opacity fade and the range cap above eyesight `1.0` are
unchanged.

Fog contributes its normal amount at eyesight `1.0` and below. Above `1.0`,
its color contribution to zombies, dogs, and birds decreases linearly: `75%`
at `1.5`, and `50%` at `2.0`. This scales the final fog blend, rather than its
physical density, and applies to both distance haze and the ground-fog layer.
Scenery retains the full scene fog. The factor is independent of scope zoom.
Birds now receive the scene's fog, including day/night color and enabled layers,
in both standalone and multiplayer play; asset previews can omit atmosphere.

## Scopes

The scope changes optical magnification, leaving the attributes and saturation
unchanged. Both distance limits multiply by the projection's vertical scale
divided by `sqrt(3)`, the normal 60-degree vertical field of view's scale.

- The 10-degree view provides about 6.6x magnification. At eyesight `1.0`, actors
  stay opaque through about 660 m and disappear at about 1,320 m. At `0.5`, those
  limits are about 330 m and 660 m.
- The 1-degree view provides about 66x magnification. The camera's existing
  10 km far clip still limits the visible scene.

Zombie and dog LOD/range selection and bird screen-size LOD use the same actual
camera projection. Multiplayer interest uses the authoritative unscoped eyesight
limit and the reported camera field of view; scoped dogs are no longer restricted
by their old fixed replication radius. Nearby threats and existing interest
margins remain available for simulation and timely playback.

## Rendering and ownership

`Renderer::setPlayerAttributes()` affects zombies and dogs, and
`BirdRenderer::setPlayerAttributes()` affects birds. The application supplies the
current local player's attributes each frame. Bare renderers without attributes
retain raw diagnostic rendering; `clearPlayerAttributes()` restores that state.
Standalone `--zombie-view` also retains its raw overview unless `--eyesight` is
specified explicitly.

Opaque scenery is drawn before fading actors. Actor batches remain instanced,
with depth testing and depth writes enabled. There is no alpha sorting, so
overlapping translucent surfaces retain order artifacts. Fully invisible actors
are culled or discarded before they can write depth. World shadow casting remains
independent of camera visibility.

Multiplayer snapshots carry all eight attributes in protocol **77**. The server
owns the values; clients use their authoritative local player snapshot for all
three renderers and movement prediction. Client and server builds must use the
same protocol version.
Attributes are session state; no character editor or persistent attribute saves
are introduced by this change.

## Checks and standalone preview

```bash
./build/godollo_viewer output/godollo.glb --fps --eyesight 0.5
ctest --test-dir build -R 'viewer_(player_attributes|player_eyesight|actor_eyesight|bird_eyesight_renderer)' --output-on-failure
```

The focused tests cover bounds, defaults, linear fades, saturation, fog
attenuation, scope scaling, actor root boundaries, invisible-depth protection,
foreground occlusion, batching,
GL state, and both camera depth conventions. Multiplayer tests cover attribute
roundtrips, invalid wire values, authoritative ownership, scoped dog interest,
and version-dependent scene fingerprints.

The integrated change passed ten focused CTest checks, including the existing
zombie renderer and presentation regressions. The viewer, graphical client, and
dedicated server build successfully. The standard raw 100,000-zombie rendering
control still submits all 100,000 actors in ten camera draws; its raw CSVs and
metadata are under `build/benchmarks/player-eyesight-2026-11-12/standard-100k/`.
That control does not enable player eyesight and is not an eyesight performance
measurement. Real-asset normal/scoped captures are under
`build/eyesight-check/captures/`, including `comparison.png`.
