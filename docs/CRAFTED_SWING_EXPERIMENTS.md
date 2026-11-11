# Broom-and-stone swing experiments

These experiments compare the Reference Broom Stick's maximum-speed blunt
contacts as mass is added at its far end. The current gameplay model includes
relative target velocity and movement slowdown during a swing. The proposed
reference-sword speed retune below is a calculation only; it is not enabled.
See [the model documentation](CRAFTED_SWINGS.md) for the implemented mechanics.

## Common inputs and contact configurations

- The reference broom weighs 0.63 kg. Its grip is at model `(0, 0.65, 0)`,
  rotated 180 degrees around model Z to point the brush away from the palm.
- Each stone weighs 1 kg, has box size `(0.160792375, 0.074, 0.145835071)` m,
  and is centered at model `(0, -0.65, 0)`, 1.30 m from the grip. All stones
  share that center for this balance comparison; attachment packing is omitted.
- Broom inertia is about `0.511313899947 kg*m^2`; each stone adds
  `1.692610848988 kg*m^2`, including its intrinsic box inertia. Total mass is
  `0.63 + N` kg. A compact 10 kg point load would give `17.4113139 kg*m^2`;
  ten modeled stones give the implemented stopping threshold, `17.4374224`.
- The stationary zombie has effective target mass 10 kg for every body region.
  These are uncapped head damage percentages of full health, including the
  2x head multiplier. Torso values are half the table; limbs are one quarter.
- Standing, walking and sideways-running columns use a square-on contact at
  nominal 1.30 m radius. Walking starts at 3 m/s and sideways running at
  5.25 m/s, aligned into the hit. Contact is halfway through the cutting arc.
- The downward column uses forward running initially at 6 m/s and the earlier
  centered-crown contact: the normalized 1.80 m ZombieMale_A idle pose at
  animation time zero, root 1.80 m ahead of the player. Translating its root
  +0.0761186 m in X places the highest crown vertex under the swing plane.
  Player eye height is 1.70 m; the active grip is 1.64 m high and 0.72 m ahead.
  The shaft contacts first near 1.00 m from the grip, at world height
  1.795847 m. The inward normal is approximately `(0, -0.9857229, -0.1683755)`,
  9.6934 degrees forward of downward vertical. The effective normal lever is
  1.002272964 m. Forward movement contributes only 0.1683755 of its speed.
- Strength 2x means twice the swing work, hence sqrt(2) times angular speed.
  Movement stats, inertia cutoff and braking remain the same. Stamina and
  injury effects are held constant for the numerical comparison.

The player starts at the stated movement speed when the swing is triggered,
then maintains the same input. The slowdown applies through windup, cut and
recovery. These are maximum-speed swings evaluated at the specified contact
configurations; distance, aim, animation pose and moving targets change the
resulting contact and damage.

## Reproducing the calculations

The inertia and speed inputs come from `craftedSwingProperties()` using the
catalog broom parts and saved grip. Impact results use `bluntImpact()`.
Movement was also integrated with the actual `FPSController` and checked
against the straight-line braking equation below. The downward contact lever
and normal were measured with `ZombieMeleeQuery` and the same swept primitive
parts used by crafted combat.

```text
I = 0.511313899947 + 1.692610848988 * N          # kg*m^2
I_arm = 0.493558343088                        # kg*m^2
K = 65.3733638917
omega_sword = radians(130) / 0.26             # about 8.72664626 rad/s
omega = speedRetune * sqrt(K * workMultiplier / (I_arm + I))
playbackRate = omega / omega_sword
movementScale = clamp(1 - I / 17.4374224, 0, 1)

cutFraction = 0.5                            # aligned tip hit
# Downward contact instead uses 0.5 - 9.693398476 / 130.
timeToContact = (0.09 + 0.26 * cutFraction) / playbackRate
u_contact = max(u_initial * movementScale, u_initial - 19.2 * timeToContact)

q = 1.30                                    # normal lever, m
normalMovementFraction = 1                   # aligned sideways movement
# Downward: q = 1.002272964; normalMovementFraction = 0.1683755368.
closingSpeed = omega * q + u_contact * normalMovementFraction
contactMass = 1 / (q*q / I + 1 / 10)
energyJ = 0.5 * contactMass * closingSpeed^2
headDamagePercent = 10 * energyJ / 16.14369
```

`speedRetune = 1` is current tuning, and `2` is the hypothetical retune.
`workMultiplier` is 1 or 2. Small final-digit differences reflect float
geometry and controller arithmetic. In gameplay the signed dot product uses
`playerVelocity + angularContactVelocity - zombieVelocity` with the actual
contact normal; the scalar equation above describes these stationary-target
configurations.

## Earlier experiment with movement speed held constant

Before adding swing-related movement slowdown, maintaining full movement speed
favored very heavy tip loads. The earlier integer maxima over 0-61 stones were:

| Movement | Strength | Best stones | Head damage |
| --- | ---: | ---: | ---: |
| Walking, 3 m/s | 1x | 15 | 47.72% |
| Walking, 3 m/s | 2x | 8 | 66.90% |
| Sideways running, 5.25 m/s | 1x | 43 | 105.48% |
| Sideways running, 5.25 m/s | 2x | 22 | 125.32% |

Those values assume sustained speed despite the heavy weapon. They are useful
as a comparison with the implemented inertia-related movement limit below.

## Current tuning with movement slowdown

Normal strength:

| Stones | Standing | Walking | Sideways running | Forward running, downward hit |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 10.00% | 16.33% | 22.08% | 12.33% |
| 1 | 14.63% | 29.07% | 43.13% | 18.85% |
| 2 | 14.60% | 31.32% | 47.99% | 18.73% |
| 3 | 13.98% | 30.55% | 47.18% | 17.47% |
| 4 | 13.25% | 28.38% | 43.47% | 15.90% |
| 5 | 12.54% | 25.50% | 38.21% | 14.26% |

Twice the swing work:

| Stones | Standing | Walking | Sideways running | Forward running, downward hit |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 20.00% | 28.63% | 36.11% | 23.11% |
| 1 | 29.27% | 48.67% | 66.45% | 34.43% |
| 2 | 29.21% | 51.54% | 72.42% | 33.86% |
| 3 | 27.96% | 50.07% | 70.86% | 31.49% |
| 4 | 26.50% | 46.73% | 65.63% | 28.73% |
| 5 | 25.07% | 42.46% | 58.49% | 25.96% |

Within these contacts, one stone maximizes standing and downward-running
damage; two maximize walking and sideways-running damage, at both strengths.
Ten stones reach the zero-speed threshold. With current tuning and the stated
starting speeds, braking reaches the movement cap before halfway contact for
all 0-61 stone cases. For example, two stones permit 4.07684 m/s sideways
running and contact after 0.49752 s at normal strength or 0.35180 s at 2x work,
including windup. The downward contact occurs slightly earlier in the arc.

## Hypothetical reference sword at twice its current speed

This experiment multiplies every modeled angular speed and animation playback
rate by two. It increases the effective swing work budget fourfold while
retaining `I_arm`, so the stationary reference axe's pure-rotation optimum
remains at 2.8 kg. The sword's angular speed becomes about 17.4533 rad/s,
its 1.04 m blade-tip speed rises from 9.07571 to 18.15142 m/s, and the cut takes
0.13 s instead of 0.26 s. Windup and recovery wall times also halve.

The inertia movement cutoff, 19.2 m/s^2 braking, 10 kg target and numerical
joule-to-damage conversion stay unchanged. Explicit TOML damage overrides
retain their fixed damage; these tables are for the broom's physical fallback.

Normal strength under this retune:

| Stones | Standing | Walking | Sideways running | Forward running, downward hit |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 40.00% | 51.88% | 61.80% | 44.12% |
| 1 | 58.54% | 84.96% | 108.00% | 64.41% |
| 2 | 58.42% | 88.69% | 115.53% | 62.83% |
| 3 | 55.92% | 85.87% | 112.53% | 58.33% |
| 4 | 53.01% | 80.43% | 104.73% | 53.33% |
| 5 | 50.14% | 73.79% | 94.52% | 48.45% |

Twice the swing work, in addition to the speed retune:

| Stones | Standing | Walking | Sideways running | Forward running, downward hit |
| ---: | ---: | ---: | ---: | ---: |
| 0 | 80.00% | 96.48% | 109.85% | 85.30% |
| 1 | 117.07% | 153.43% | 183.92% | 122.69% |
| 2 | 116.83% | 158.34% | 193.61% | 118.98% |
| 3 | 111.85% | 152.87% | 187.84% | 110.28% |
| 4 | 106.02% | 143.61% | 175.54% | 100.99% |
| 5 | 100.28% | 132.78% | 160.15% | 92.12% |

All 0-5 stone cases still reach the movement cap before contact despite the
shorter swing. Two stones therefore still maximize aligned walking/running
damage; one still maximizes standing and the specified downward contact.
At two stones, normal-strength halfway tip contact is after 0.24876 s; with
2x work it is after 0.17590 s. Movement at contact remains 4.07684 m/s sideways.

Keeping the existing damage conversion makes pure-rotation damage four times
larger: the bare broom rises from 5% to 20% base damage, or 10% to 40% head
damage. If the desired retune instead preserves the bare broom's original 5%
base-damage anchor, change the reference collision energy to `64.57476 J`.
Every damage value in the hypothetical tables would then be divided by four;
contact speeds, timing, movement limits and optimal stone counts stay the same.
The deployed speed model and damage conversion have not been retuned.


## Follow-up: tip contacts and impact-only scaling

These follow-up comparisons are calculations only. The speed, damage and
movement variants in this section have not been applied to gameplay.
The [human swing-speed research](SWING_RESEARCH.md) records the evidence behind
the provisional 18-20 m/s sword-tip recommendation separately from these
model experiments.

### Fixed-angle downward tip contact

The earlier downward column used an actual first shaft contact near 1.00 m.
For the following comparison, move the nominal contact to 1.30 m while retaining
the same 9.6934-degree inward normal. Assume the sword/broom direction makes
that normal tangential, giving normal lever `q = 1.30 m`. This isolates the
change in lever and contact velocity. It is not a new first-contact sweep of
the original 1.80 m target placement: reaching the tip requires a different
distance or aim, which can also change the real surface normal.

Every column below now uses the 1.30 m contact lever. The downward column still
projects forward movement onto the normal with multiplier 0.1683755368.
Stones, masses, effective target mass and body multipliers are as above.
Walking starts at 3 m/s, sideways running at 5.25 m/s, and both downward cases
start with 6 m/s forward running. The last column sustains the full 6 m/s
through impact; it does not apply the swing-related movement slowdown.
That is a maintained-speed diagnostic, not a change to the ordinary movement
controller. The other columns retain the inertia cap and 19.2 m/s^2 braking.

### Current versus physically faster swing calculation

Each cell is **current speed -> doubled angular speed and animation rate**,
with the original `16.14369 J` reference energy unchanged. All entries are
uncapped head damage percentages. A doubled angular speed gives four times
standing collision energy and damage. Moving damage rises less because
player/target translation is not doubled.

Normal strength:

| Stones | Standing | Walking | Sideways run | Downward tip | Downward tip, no slowdown |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 10.00% -> 40.00% | 16.33% -> 51.88% | 22.08% -> 61.80% | 11.96% -> 43.83% | 12.02% -> 43.95% |
| 1 | 14.63% -> 58.54% | 29.07% -> 84.96% | 43.13% -> 108.00% | 18.95% -> 66.89% | 19.62% -> 68.14% |
| 2 | 14.60% -> 58.42% | 31.32% -> 88.69% | 47.99% -> 115.53% | 19.53% -> 67.91% | 21.08% -> 70.77% |
| 3 | 13.98% -> 55.92% | 30.55% -> 85.87% | 47.18% -> 112.53% | 18.85% -> 65.29% | 21.39% -> 69.97% |
| 4 | 13.25% -> 53.01% | 28.38% -> 80.43% | 43.47% -> 104.73% | 17.71% -> 61.61% | 21.31% -> 68.17% |
| 5 | 12.54% -> 50.14% | 25.50% -> 73.79% | 38.21% -> 94.52% | 16.39% -> 57.60% | 21.05% -> 66.07% |
| 6 | 11.86% -> 47.45% | 22.27% -> 66.65% | 32.22% -> 83.18% | 15.01% -> 53.56% | 20.71% -> 63.92% |
| 7 | 11.25% -> 44.98% | 18.95% -> 59.38% | 26.03% -> 71.50% | 13.62% -> 49.61% | 20.33% -> 61.82% |
| 8 | 10.68% -> 42.72% | 15.67% -> 52.22% | 20.04% -> 59.98% | 12.25% -> 45.81% | 19.94% -> 59.81% |
| 9 | 10.16% -> 40.65% | 12.56% -> 45.32% | 14.52% -> 48.98% | 10.94% -> 42.20% | 19.56% -> 57.92% |
| 10 | 9.69% -> 38.76% | 9.69% -> 38.76% | 9.69% -> 38.76% | 9.69% -> 38.76% | 19.18% -> 56.15% |

Twice the swing work:

| Stones | Standing | Walking | Sideways run | Downward tip | Downward tip, no slowdown |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 20.00% -> 80.00% | 28.63% -> 96.48% | 36.11% -> 109.85% | 22.73% -> 85.38% | 22.82% -> 85.54% |
| 1 | 29.27% -> 117.07% | 48.67% -> 153.43% | 66.45% -> 183.92% | 35.25% -> 128.77% | 36.17% -> 130.51% |
| 2 | 29.21% -> 116.83% | 51.54% -> 158.34% | 72.42% -> 193.61% | 36.02% -> 130.11% | 38.12% -> 134.06% |
| 3 | 27.96% -> 111.85% | 50.07% -> 152.87% | 70.86% -> 187.84% | 34.69% -> 124.95% | 38.12% -> 131.38% |
| 4 | 26.50% -> 106.02% | 46.73% -> 143.61% | 65.63% -> 175.54% | 32.68% -> 118.04% | 37.50% -> 127.06% |
| 5 | 25.07% -> 100.28% | 42.46% -> 132.78% | 58.49% -> 160.15% | 30.42% -> 110.72% | 36.65% -> 122.35% |
| 6 | 23.73% -> 94.91% | 37.78% -> 121.38% | 50.45% -> 143.37% | 28.10% -> 103.46% | 35.73% -> 117.68% |
| 7 | 22.49% -> 89.96% | 32.97% -> 109.92% | 42.13% -> 126.19% | 25.80% -> 96.46% | 34.79% -> 113.22% |
| 8 | 21.36% -> 85.44% | 28.22% -> 98.68% | 33.99% -> 109.24% | 23.56% -> 89.79% | 33.87% -> 109.02% |
| 9 | 20.33% -> 81.31% | 23.66% -> 87.85% | 26.33% -> 92.93% | 21.42% -> 83.48% | 32.98% -> 105.10% |
| 10 | 19.38% -> 77.53% | 19.38% -> 77.53% | 19.38% -> 77.53% | 19.38% -> 77.53% | 32.14% -> 101.44% |

All these 0-10 stone cases reach their movement cap before contact at both
animation speeds. At ten stones, the four slowdown-enabled columns therefore
coincide: the player has stopped and each uses the same normal contact lever.
The no-slowdown column retains a contribution from forward running.
For the fixed-angle tip comparison, two stones maximize the three moving
columns with slowdown at either strength and speed; standing remains best at
one stone. The no-slowdown downward column instead peaks at three stones with
current speed, or two with doubled speed. At current speed and 2x work, two and
three stones nearly tie: 38.11839% versus 38.12078% head damage.

### Sideways-running optimum when movement speed is sustained

Maintaining 5.25 m/s sideways, with a square-on 1.30 m tip hit and no
swing-related movement slowdown, favors heavier loads. Integer maxima over
0-61 stones are:

| Angular-speed multiplier | Strength/work | Best stones | Total mass | Collision energy | Head damage |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1x | 1x | 43 | 43.63 kg | 170.28 J | 105.48% |
| 1x | 2x | 22 | 22.63 kg | 202.32 J | 125.32% |
| 2x | 1x | 12 | 12.63 kg | 265.24 J | 164.30% |
| 2x | 2x | 7 | 7.63 kg | 387.35 J | 239.94% |
| 4x | 1x | 4 | 4.63 kg | 622.17 J | 385.40% |
| 4x | 2x | 3 | 3.63 kg | 1,071.05 J | 663.45% |

The 2x-speed peaks are broad: 11 versus 12 stones at ordinary strength gives
164.297% versus 164.300% head damage, and 6 versus 7 at 2x work gives 239.926%
versus 239.938%. These are sustained-speed assumptions, not movement-feasibility
predictions. Doubling player work continues to multiply angular speed by
sqrt(2); it does not double locomotion speed.

### Proposal: current animation with a doubled impact swing component

This proposal keeps the current animation rate, collision-sweep timing,
movement cap and braking. Only the rotational component supplied to the
energy/damage calculation is doubled. Player and target velocities stay
unscaled before the normal projection:

```text
v_rotation = cross(actualAngularVelocity, contactOffset)
v_effective = 2 * v_rotation + playerVelocity - targetVelocity
closingSpeed = max(0, dot(v_effective, normalIntoTarget))
contactMass = 1 / (q*q / weaponInertia + 1 / targetEffectiveMass)
effectiveImpactEnergy = 0.5 * contactMass * closingSpeed^2
baseDamage = 0.05 * effectiveImpactEnergy / 64.57476
```

The new reference is `4 * 16.14369 = 64.57476 J`. A standing empty broom then
returns to 5% torso damage, or 10% head damage, at normal strength. This keeps
all stationary rotational damage unchanged, not just the broom anchor.
Explicit TOML damage overrides would retain their configured values.
The boosted energy is a gameplay input rather than physical kinetic energy
consistent with the slower displayed motion.

For normal components `x = dot(v_rotation, normal)` and
`y = dot(playerVelocity - targetVelocity, normal)`, the normalization obeys:

```text
max(0, 2*x + y)^2 / 4 = max(0, x + y/2)^2
```

Consequently, the proposal has the same normalized damage as the original
model with half the relative translational contribution. That is an algebraic
equivalence of the damage result; player and target motion themselves are not
changed. The zero/separating-contact clamp is preserved.

For the specified 0-10 stone cases, contact movement is the same under the
original and doubled animation timing because the cap has already been reached.
These proposed damage values therefore equal the doubled-speed side of the
preceding tables divided by four. Timing can change this equivalence for other
initial speeds or contacts reached before braking finishes.

Normal strength, proposed impact-only rule:

| Stones | Standing | Walking | Sideways run | Downward tip | Downward tip, no slowdown |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 10.00% | 12.97% | 15.45% | 10.96% | 10.99% |
| 1 | 14.63% | 21.24% | 27.00% | 16.72% | 17.04% |
| 2 | 14.60% | 22.17% | 28.88% | 16.98% | 17.69% |
| 3 | 13.98% | 21.47% | 28.13% | 16.32% | 17.49% |
| 4 | 13.25% | 20.11% | 26.18% | 15.40% | 17.04% |
| 5 | 12.54% | 18.45% | 23.63% | 14.40% | 16.52% |
| 6 | 11.86% | 16.66% | 20.79% | 13.39% | 15.98% |
| 7 | 11.25% | 14.85% | 17.87% | 12.40% | 15.45% |
| 8 | 10.68% | 13.06% | 14.99% | 11.45% | 14.95% |
| 9 | 10.16% | 11.33% | 12.25% | 10.55% | 14.48% |
| 10 | 9.69% | 9.69% | 9.69% | 9.69% | 14.04% |

Twice the swing work, proposed impact-only rule:

| Stones | Standing | Walking | Sideways run | Downward tip | Downward tip, no slowdown |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 20.00% | 24.12% | 27.46% | 21.34% | 21.39% |
| 1 | 29.27% | 38.36% | 45.98% | 32.19% | 32.63% |
| 2 | 29.21% | 39.59% | 48.40% | 32.53% | 33.52% |
| 3 | 27.96% | 38.22% | 46.96% | 31.24% | 32.84% |
| 4 | 26.50% | 35.90% | 43.89% | 29.51% | 31.76% |
| 5 | 25.07% | 33.20% | 40.04% | 27.68% | 30.59% |
| 6 | 23.73% | 30.35% | 35.84% | 25.87% | 29.42% |
| 7 | 22.49% | 27.48% | 31.55% | 24.12% | 28.31% |
| 8 | 21.36% | 24.67% | 27.31% | 22.45% | 27.26% |
| 9 | 20.33% | 21.96% | 23.23% | 20.87% | 26.27% |
| 10 | 19.38% | 19.38% | 19.38% | 19.38% | 25.36% |

These tables use the same fixed-angle downward tip assumption. Torso damage
is half the head values; limbs are one quarter. One stone remains optimal
standing, and two maximize the four moving columns at both strengths.
The original animation, impact calculation and damage scale remain deployed;
this impact-only multiplier and renormalization are recorded proposals.
