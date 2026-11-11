# Crafted object swing speed

`src/crafted_swing.hpp/.cpp` estimates the maximum angular speed of an
equippable crafted object from its saved primitive geometry and first grip.
It is a gameplay model, with the same effective-inertia approach as
[object throwing](../ATTRIBUTION.md#mass-dependent-object-throwing).

## Mass distribution and grip

The saved total `model.massKg` is authoritative. Individual part masses are
estimated from their solid volumes and material weights, then normalized:

```text
partWeight[i] = volume[i] * density[material[i]]
partMass[i] = model.massKg * partWeight[i] / sum(partWeight)
I = sum(I_about_part_center[i] + partMass[i] * distance_to_axis[i]^2)
```

The density weights in kg/m³ are steel 7800, wood 650, cardboard/fiber 150,
and plastic/polymer 950. Unrecognized materials use 650. These are approximate
game weights for distributing the known total mass, rather than measurements
of each component. The model does not yet store separately authored part masses.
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
