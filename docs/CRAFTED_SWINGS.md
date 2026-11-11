# Crafted swing speed and blunt damage

`src/crafted_swing.hpp/.cpp` estimates the maximum angular speed of an
equippable crafted object from its saved primitive geometry and first grip.
It is a gameplay model, with the same effective-inertia approach as
[object throwing](../ATTRIBUTION.md#mass-dependent-object-throwing).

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

The swing axis passes through the saved palm point along grip-local +Z.
`swordMotion()` maps this axis into every mouse drag direction. Distances are
perpendicular to that axis, in metres; `I` is in kg·m². Moving mass twice as
far from the axis multiplies its distance contribution by four. Moving the
grip toward a heavy head reduces that contribution.

Box and frustum volumes, internal mass distributions, part rotations and grip
rotations all contribute. A frustum's center of mass shifts toward its wider
end. Three-point Gaussian integration of rectangular slices evaluates its
volume and inertia exactly, up to floating-point error: the integrands have
degree at most four. The optional visual mesh does not replace the physical
primitive volumes.

## Speed limit

```text
omegaReference = radians(swordCutArcDegrees) / swordCutSeconds  # about 8.73 rad/s
omegaEnergy = omegaReference * sqrt((0.35 + 0.20) / (0.35 + I))
omegaMax = min(omegaEnergy, 8 / I)
playbackRate = omegaMax / omegaReference
```

The 0.35 kg·m² effective arm inertia, 0.20 kg·m² reference object inertia and
8 N·m·s angular impulse ceiling are tuning choices, not fitted human performance
data. The square-root term represents a fixed rotational energy budget and
bounds the unloaded speed at about 10.94 rad/s; the angular impulse ceiling
bounds heavy loads. Local tangential speed at distance `r` is `omegaMax * r` in m/s.
The fixed-grip approximation omits hand translation, gravity and aerodynamic
drag.

`Weapons` configures the rate when an object is equipped. `SwordMelee` latches
it when a cut starts, applying it to windup, cut, recovery and the next-cut gate.
`CraftedCombat` sweeps the same scaled animation time, including across frame
stalls. Contact angles and snapshot poses retain the existing canonical
animation seconds; local and remote multiplayer playback derive their rate
from the transmitted equipped definition. Sword and axe timing keep rate 1.

Analytical geometry, grip changes, material distribution, speed bounds and
coordinate invariance are checked in `tests/test_crafted_swing.cpp`. Melee and
multiplayer playback regressions also cover the scaled timing.

## Blunt impact damage and explicit overrides

Every gripped equippable item uses physical blunt damage when its inventory
descriptor omits the top-level `damage` field. An explicit value in `[0, 1]`
sets normalized base damage instead; `damage = 0` makes contacts harmless while
still stopping a crafted cut. This is a melee-only override; firearm caliber
damage is unchanged. Sword and axe descriptors explicitly retain `damage = 0.2`.
Removing that field enables fallback damage using their approximate physical
parts; their existing native cutting/joint policy remains separate.

The model in `src/blunt_damage.hpp/.cpp` uses the actual contact point:

```text
q = dot(swingAxis, cross(contactOffset, normalIntoTarget))
closingSpeed = max(0, dot(weaponVelocity - targetVelocity, normalIntoTarget))
contactMass = 1 / (q*q / weaponInertia + 1 / targetEffectiveMass)
impactEnergy = 0.5 * contactMass * closingSpeed*closingSpeed
damage = clamp(0.1 * (0.5 * impactEnergy - 0.5), 0, 1)
```

Vectors share world metre coordinates; inertia is kg·m², speeds are m/s and
energy is joules. The effective target mass is 1 kg. The 50% transfer fraction,
0.5 J deposited-energy threshold and 0.1 normalized damage per deposited joule
are gameplay tuning: a square-on 5 J collision gives 0.2 base damage.

For a stationary target and pure rotation this finite-target approximation
keeps collision energy below the weapon's rotational energy, while faster tip
contacts transfer more than midpoint contacts. For example, a uniform 2 kg,
1 m stick at 6 rad/s gives about 3.27 J at its midpoint and 7.20 J at its tip.
Glancing and separating contacts use normal closing speed; unresolved initial
overlaps have no reliable impact normal and do no fallback damage. Native
sword ray contacts approximate a square-on impact because that query has no
surface normal; crafted primitives and axe sweeps return a contact normal.

Contact velocity uses the latched animation rate and solved player movement;
target locomotion is subtracted. Zombie base damage receives the existing
head multiplier and retains fractional health loss. Generic crafted and fallback
hits use a direct blunt-hit path without bullet penetration cavities; configured
native sword/axe hits retain their existing cutting effects and reactions.
Dogs receive the same base model.
Each crafted cut still stops at its first solid contact.

Component masses and damage overrides survive acquisition, ground physics,
assembly, regripping, saving and multiplayer transfer. New custom saves use
schema 3; schema 1/2 saves remain readable. Wire protocol 70 carries the new
fields, so multiplayer peers must use matching builds.
