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
