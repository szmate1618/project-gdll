# Crafted swing speed and blunt damage

`src/crafted_swing.hpp/.cpp` estimates the maximum angular speed of an
equippable crafted object from its saved primitive geometry and first grip.
It is a gameplay model, with the same effective-inertia approach as
[object throwing](../ATTRIBUTION.md#mass-dependent-object-throwing).
The [broom-and-stone experiments](CRAFTED_SWING_EXPERIMENTS.md) record contact
assumptions, movement comparisons and the hypothetical doubled sword speed.
The [human swing-speed research](SWING_RESEARCH.md) distinguishes measured
results, study limitations and provisional calibration recommendations.

## Mass distribution and grip

The saved total `model.massKg` is authoritative. Each `[[model.parts]]` may
declare its own positive `mass_kg`; specify all component masses or none.
Authored masses must sum to the total within floating-point tolerance
(`max(0.000001 kg, total * 0.0001)`). They determine the physical center of mass,
swing inertia and impact damage. Legacy definitions without component masses
use solid volumes and material weights, normalized to the total:

```text
partWeight[i] = volume[i] * density[material[i]]
partMass[i] = model.massKg * partWeight[i] / sum(partWeight)
I = sum(I_about_part_center[i] + partMass[i] * distance_to_axis[i]^2)
```

The density weights in kg/m³ are steel 7800, wood 650, cardboard/fiber 150,
and plastic/polymer 950. Unrecognized materials use 650. These are approximate
game weights for distributing the known total mass, rather than measurements
of each component. New catalog component weights are also gameplay estimates;
they can be tuned independently without changing the shapes or their materials.
Overlapping parts count as separate components, as they do in compound physics.

Saved grips retain the hand's palm frame: +X across the palm (along a held
shaft), +Y toward the knuckles, and +Z out of the palm. Equipped geometry and
mass properties rotate this frame +90 degrees about +Z into the directional
melee frame, where +Y runs along the weapon. Rendering, collision and impact
calculations share that conversion; saved grip rotations remain unchanged.
The native sword/axe and authored arena axe use a matching palm pose to retain
their existing weapon orientation. Existing crafted saves use the same conversion
when equipped and need no regripping or file migration.

Stored mass properties use the saved palm point and the melee-local +Z axis.
`sampleMeleeSwing()` moves that palm along an upper-body arc and rotates the
weapon in the chosen drag plane. Distances are perpendicular to the stored
axis, in metres; `I` is in kg·m². Moving mass twice as
far from the axis multiplies its distance contribution by four. Moving the
grip toward a heavy head reduces that contribution.

Box and frustum volumes, internal mass distributions, part rotations and grip
rotations all contribute. A frustum's center of mass shifts toward its wider
end. Three-point Gaussian integration of rectangular slices evaluates its
volume and inertia exactly, up to floating-point error: the integrands have
degree at most four. The optional visual mesh does not replace the physical
primitive volumes.

## Reference items

The catalog exposes the calibration objects with explicit reference labels.
Their stable IDs remain suitable for existing inventory and skill references.

| Display name | Catalog ID | Mass | Physical dimensions |
| --- | --- | --- | --- |
| Reference Broom Stick | `broom` | 0.63 kg | 1.30 m overall; 1.15 m wooden handle |
| Reference Sword | `sword` | 1.25 kg | 1.27 m overall; 1.04 m blade |
| Reference Axe | `reference_axe` | 2.80 kg | 0.99 m overall; 0.92 m handle |

The broom and reference axe start in the crafting inventory. Retrieve the axe,
use Set grip at its handle butt (model origin), then equip it with H. Its two
catalog parts are the axe geometry below, and it omits a `damage` override so
the calibrated speed and physical blunt damage apply. The native `axe` skill
continues to use its separate 1.5 kg axe. The reference sword retains the native
sword animation and its configured damage override.

## Horizontal swing geometry

With a level view, player-local X points right, Y points up, and forward is -Z.
For top-down bearings, use 0 degrees forward and positive angles toward the
player's right. A horizontal leftward drag (`direction = (-1, 0)`) starts the
blade 90 degrees to the right of forward and finishes 90 degrees to the left:

| Phase | Hand bearing from body centre | Blade bearing from grip | Sword-tip bearing from player origin |
| --- | ---: | ---: | ---: |
| Start of cut | +67.5 degrees | +90 degrees | +81.134 degrees |
| Halfway | 0 degrees | 0 degrees | 0 degrees |
| End of cut | -67.5 degrees | -90 degrees | -81.134 degrees |

The blade sweeps 180 degrees around the grip. Windup holds its starting
orientation; recovery then blends back to guard. These endpoints describe the
active cut, before a contact stop or recovery. The hands travel across the
player's front: the arm contributes a 135-degree sweep and the wrist supplies
the remaining 45 degrees of weapon rotation. Reach extends smoothly from
0.68 m at either end to 0.72 m through the centre, representing a mostly
straight arm with a small elbow extension. This is an authored gameplay curve,
not a fitted biomechanics model or a simulated arm skeleton.

The virtual body pivot is on the player centreline at eye-local `(0, -0.06, 0)`.
For a horizontal cut, its height represents the raised hand plane, not a
literal shoulder joint. Forward crossing retains the previous grip height and
full weapon reach. For normalized cut progress `u` and blade length `L = 1.04 m`:

```text
bladeBearing = pi * (0.5 - u)
armBearing = 0.75 * bladeBearing
armReach = 0.68 + 0.04 * sin(pi*u)^2
handRight = armReach * sin(armBearing)
handForward = armReach * cos(armBearing)
tipRight = handRight + L * sin(bladeBearing)
tipForward = handForward + L * cos(bladeBearing)
playerToTipBearing = atan2(tipRight, tipForward)
```

The guard's blade points forward in top view after recovery. The changing guard
translation and vertical pitch are separate from the cut's horizontal arc.
`src/melee_swing.hpp/.cpp` owns the cut frame and its analytical velocities.
`swordMotion()` adds contact holds and the existing guard recovery. Rendering,
collision sweeps and multiplayer playback use the same curve for every drag
direction, including vertical and diagonal cuts.

## Speed limit

```text
omegaReference = radians(swordCutArcDegrees) / swordCutSeconds  # about 8.73 rad/s
I_sword = 0.3648740333333334  # kg*m^2, current catalog sword at its native origin
I_axe = 2.043887916666667     # kg*m^2, reference felling axe below
r_axe = 0.92                 # m, grip-to-contact lever for square-on impact
M_target = 10               # kg, shared with blunt damage
I_arm = I_axe^2 / (M_target * r_axe^2)  # about 0.493558 kg*m^2
omegaMax = omegaReference * sqrt((I_arm + I_sword) / (I_arm + I))
playbackRate = omegaMax / omegaReference
```

These are gameplay calibration anchors, not fitted human performance data.
A crafted copy of the catalog sword's physical parts, held at its native
origin, has playback rate 1: a 180-degree cut in 0.36 seconds. Its original
fixed-grip speed anchor is 9.08 m/s at the 1.04 m blade tip; the new hand
translation contributes additional contact velocity. The catalog regression detects changes that
would invalidate the stored reference inertia. Equal total mass and length
alone do not imply equal speed: balance and grip still determine inertia.

The `storage/items/reference_axe.inventory.toml` felling axe is 2.8 kg total,
held at the handle butt. Its parts are boxes in grip-local metres:

| Part | Mass | Center | Size |
| --- | --- | --- | --- |
| Handle | 0.6 kg | (0, 0.46, 0) | (0.035, 0.92, 0.035) |
| Head | 2.2 kg | (0, 0.92, 0) | (0.22, 0.14, 0.05) |

For a stationary target, pure rotation and square-on contact at the head's
0.92 m lever, the finite-target collision energy below is proportional to
`I / ((I_arm + I) * (I + M_target*r_axe^2))`. It peaks where
`I^2 = I_arm * M_target * r_axe^2`. Solving for `I_arm` puts the peak at the
reference axe's inertia. Both lighter and heavier copies of this geometry
and balance transfer less collision energy. Varying only the head mass also peaks
at the reference, provided the contact lever remains fixed.

In the original fixed-grip calibration fixture, the reference swings at about
5.08 rad/s (4.67 m/s at the head), producing
21.21 J of collision energy and 6.57% base damage. This is damage
energy against the effective target, not the object's total kinetic energy.
Damage is proportional to collision energy, so both share the same optimum.
Different lengths, balance, grips, contacts or relative movement can change it;
the existing 1.5 kg catalog axe is not the calibration fixture.

The 180-degree arc takes 0.36 seconds, preserving the angular speed of the
previous 130-degree / 0.26-second cut. Windup remains 0.09 seconds and recovery
0.20 seconds, making the full native swing 0.65 seconds. Angular timing, the
grip-based speed/load calibration and damage conversion constants remain
unchanged. Actual contact energies reflect the moving hand and its shifted
rotation axis; the old reference energy optimum is a calibration anchor, not
a claim about every contact on the new curve.

The square-root term represents an effective rotational energy budget of
about 32.69 J for the player-plus-object system. It bounds unloaded speed at
about 11.51 rad/s and slows heavy objects without a speed floor or a fixed
angular-momentum ceiling. Local tangential speed at distance `r` is
`omegaMax * r` in m/s relative to the palm; runtime contact velocity also adds
hand translation. The approximation omits gravity and aerodynamic drag.

The 10 kg effective target is a gameplay collision-response setting, not the
target's total body mass. Changing it also recalibrates effective arm inertia
and the work budget to preserve both the sword speed and reference axe optimum.
Compared with the previous 1 kg setting, heavy objects therefore swing more
slowly; this is more than a change to damage at the same speed.

`Weapons` configures the rate when an object is equipped. `SwordMelee` latches
it when a cut starts, applying it to windup, cut, recovery and the next-cut gate.
`CraftedCombat` sweeps the same scaled animation time, including across frame
stalls. Contact angles and snapshot poses retain the existing canonical
animation seconds; local and remote multiplayer playback derive their rate
from the transmitted equipped definition. Sword and axe timing keep rate 1.

Analytical geometry, grip changes, material distribution, speed bounds,
coordinate invariance, the real sword speed anchor and the reference axe's
raw collision-energy maximum across a 0.5-8 kg mass sweep are checked in
`tests/test_crafted_swing.cpp`, using the actual reference item definitions.
Melee and multiplayer playback regressions also cover the scaled timing.

## Forward thrusts

Right click thrusts with Sword, Axe, or any gripped crafted item. A spear-like
assembly needs no separate item type: its saved grip and primitive geometry
set the forward tip and physical reach. Left click and drag still select the
existing directional swing. Knives repeat the thrust while the right button
stays down. Each stab finishes recovery before the next one starts. Other
melee weapons require a new press after recovery. Cancelling an attack
requires releasing the button before another thrust can start.

`src/melee_thrust.hpp/.cpp` moves the palm forward along eye-local -Z without
active-strike rotation. The saved melee-local +Y shaft points forward. During
the same canonical 0.09-second windup, 0.36-second strike, and 0.20-second
recovery, the palm draws back, extends 0.48 m along a cubic smoothstep, then
blends back to guard. Windup and recovery do no damage. For canonical strike
progress `u` and the latched rate:

```text
extension = 0.48 * (3*u*u - 2*u*u*u)
palmSpeed = 0.48 * 6*u*(1-u) * playbackRate / 0.36
peakSpeed = 4 * sqrt(upperBodyMuscleMass * (3 + 1.25) / (3 + itemMassKg))
playbackRate = peakSpeed / (1.5 * 0.48 / 0.36)
```

The 3 kg effective arm and 1.25 kg reference sword are gameplay calibration
anchors. At default strength, the sword reaches 4 m/s peak palm speed and
finishes the attack in 0.325 real seconds. Upper-body muscle mass scales the
work budget, while greater total item mass reduces speed without a minimum
speed floor. The rate is fixed when the attack starts. Native and crafted
equipment use the same model; rotational swing calibration remains separate.

All parts share the palm's translational velocity. The existing swept
primitive contacts and initial-overlap exclusions apply, and the first new
solid contact stops the extension until recovery. Thrusts use ordinary blunt
hit responses without the native swing's severing checks. Item damage
overrides retain their meaning; without an override, the finite-mass impact is:

```text
closingSpeed = max(0, dot(playerVelocity + palmVelocity - targetVelocity, normalIntoTarget))
contactMass = 1 / (1/itemMassKg + 1/10)
impactEnergy = 0.5 * contactMass * closingSpeed*closingSpeed
damage = 0.05 * impactEnergy / 16.14369
```

The normal is unit length and points into the target. Region multipliers and
player movement apply as for existing blunt contacts. Pure translation uses
item mass instead of a rotational lever or moment of inertia. The existing
active-attack movement limit still applies during thrusts. Multiplayer
publishes the attack kind and its latched playback rate, preserving contact
stops and timing even when attributes or the equipped definition change.
Protocol 91 requires matching client and server builds; crafted saves retain
their existing schema.

## Movement during a swing

Sword, axe and crafted attacks reduce the normal horizontal target speed
during windup, strike and recovery, including thrusts. Holding an idle item has no effect.
The physical inertia about the grip determines the multiplier, including for
items with an explicit damage override:

```text
speedScale = clamp(1 - I / 17.4374224, 0, 1)
targetSpeed = normalMovementSpeed * speedScale
```

Legacy native definitions without optional physical parts keep ordinary movement.

`swingStopInertiaKgM2` in `src/swing_movement.hpp` is the hardcoded stopping
threshold: the reference broom plus ten 1 kg stones centered 1.30 m from its
opposite-end grip, including the stones' intrinsic inertia. Half this inertia
allows half the ordinary speed; this inertia or greater permits no movement
once existing momentum has slowed. Normal speed still includes stance,
direction, movement stats, injury, stamina and carried equipment weight.

An active swing brakes excess horizontal speed at the separate hardcoded
`swingDecelerationMetresPerSecondSquared = 19.2`, the default unpenalized braking
rate in m/s². Lower-body muscle mass scales this rate, then
[equipment weight](PLAYER_ATTRIBUTES.md#equipment-weight) reduces it by the
same percentage as ordinary braking. Injury and stamina do not change this rate.
Braking preserves the existing world direction until speed reaches the cap;
any remaining fixed-step time then uses ordinary steering and acceleration.
Speed never snaps to the cap. Ending or cancelling the swing restores the
ordinary speed target, with ordinary acceleration back toward it.

Standalone movement and authoritative multiplayer derive this limit from the
equipped definition and active swing. Client prediction retains its locally
derived limit when replaying pending movement commands; the wire command does
not carry this value, and the server independently recomputes it.

For a square-on tip contact halfway through the cut, time since triggering is
`(swordWindupSeconds + swordCutSeconds / 2) / playbackRate`: 0.27 canonical
seconds scaled by the object's swing rate. Starting with sideways speed `u`,
maintaining the same input at default strength with no equipment load and ignoring
changes in stamina, speed at contact is
`max(u * speedScale, u - 19.2 * timeToContact)`. Impact velocity below still
subtracts the target's actual locomotion vector before projecting onto the
contact normal.

## Blunt impact damage and explicit overrides

Every gripped equippable item uses physical blunt damage when its inventory
descriptor omits the top-level `damage` field. An explicit value in `[0, 1]`
sets normalized base damage instead; `damage = 0` makes contacts harmless while
still stopping a crafted cut. This is a melee-only override; firearm caliber
damage is unchanged. Sword and axe descriptors explicitly retain `damage = 0.2`.
Removing that field enables fallback damage using their approximate physical
parts; their existing native cutting/joint policy remains separate.

`meleeSwingImpact()` first shifts the mass properties to the weapon's
instantaneous rotation centre. It derives that centre from the translating
palm and weapon angular velocity, then applies the parallel-axis theorem to
the saved mass, centre of mass and grip inertia. This gives contact velocity
and inertia the same moving rotation axis.
The model in `src/blunt_damage.hpp/.cpp` then uses the actual contact point:

```text
weaponVelocity = playerVelocity + gripVelocity + cross(angularVelocity, point - gripPosition)
q = dot(swingAxis, cross(point - instantaneousRotationCentre, normalIntoTarget))
closingSpeed = max(0, dot(weaponVelocity - targetVelocity, normalIntoTarget))
contactMass = 1 / (q*q / weaponInertia + 1 / targetEffectiveMass)
impactEnergy = 0.5 * contactMass * closingSpeed*closingSpeed
damage = 0.05 * impactEnergy / 16.14369
```

Vectors share world metre coordinates; inertia is kg·m², speeds are m/s and
energy is joules. The effective target mass is 10 kg. The original fixed-grip
Reference Broom Stick calibration, held at the opposite end with a 1.30 m
lever, produces about 16.14369 J and 0.05 base damage (5% of full health).
This conversion is retained for moving-arm impacts. The proportional scale
is about 0.00309719 normalized damage per collision joule. It includes the
gameplay energy-to-health conversion directly, with no minimum energy threshold
or upper damage clamp. Every positive collision energy yields positive damage;
remaining health is floored at zero. Twice the collision energy gives twice the
damage, including above 100% base damage. A 5 J collision gives about 1.55% damage.
Zombie health multipliers apply afterward: head hits use 2x, torso/pelvis hits
use 1x, and arm/leg hits use 0.5x. For the original fixed-grip calibration hit,
the reference broom deals 10% head, 5% torso or 2.5% limb damage. Hands, fingers, feet
and toes inherit their mapped limb's multiplier. Explicit TOML overrides keep
their configured base value and receive the same regional multipliers.

For a stationary target and pure rotation this finite-target approximation
keeps collision energy below the weapon's rotational energy, while faster tip
contacts transfer more than midpoint contacts. For example, a uniform 2 kg,
1 m stick at 6 rad/s gives about 9.47 J at its midpoint and 11.25 J at its tip.
Glancing and separating contacts use normal closing speed. Enemies overlapping
the weapon at the start of the damaging cut are excluded for that entire swing,
including configured damage and dismemberment. Crafted cuts also ignore world
surfaces overlapping the initial weapon shape, while later obstacles still stop
them. Exclusions reset for the next swing. Native
sword ray contacts approximate a square-on impact because that query has no
surface normal; crafted primitives and axe sweeps return a contact normal.

Contact velocity uses the latched animation rate and solved player movement;
target locomotion is subtracted. Zombie base damage receives the shared
head/torso/limb multipliers and retains fractional health loss. Generic crafted and fallback
hits use a direct blunt-hit path without bullet penetration cavities; configured
native sword/axe hits retain their existing cutting effects and reactions.
Dogs receive the same base model.
Each crafted cut stops at its first solid contact outside these initial exclusions.

Firearms use the same regional health multipliers. Low-caliber bullets and
shotgun pellets deal 20% head, 10% torso and 5% limb damage; high-caliber bullets
deal 40%, 20% and 10%, respectively. Standalone and reported multiplayer hits
preserve the struck bone until health damage is applied. Custom rigs without
mapped limb geometry retain their torso/head proxy behavior. Severing a joint
remains a separate cutting effect rather than ordinary health damage.

Component masses and damage overrides survive acquisition, ground physics,
assembly, regripping, saving and multiplayer transfer. New custom saves use
schema 3; schema 1/2 saves remain readable. Wire protocol 70 carries the new
fields, so multiplayer peers must use matching builds.
