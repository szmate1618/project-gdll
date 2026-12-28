# Vehicle definitions

Each TOML file defines a car type, following the gameplay definitions in `storage/weapons/*.gameplay.toml`.
There are 18 definitions for the downloaded vehicle types, including the three Fiat
variants. The filename stem is its stable type name. Definitions are loaded once
at startup; the default spawned car uses `toyota_corolla_1999.toml`.

| Field | Meaning |
| --- | --- |
| `name` | Vehicle display name |
| `seat_count` | Number of seats, from 1 to 4; must match the `[[seats]]` tables |
| `weight_kg` | Total gameplay mass including four wheel assemblies |
| `[dimensions]` | `length_m`, `width_m` and `height_m` set the final mesh bounds in metres, including mirrors |
| `[dimensions].body_width_m` (optional) | Body width excluding mirrors, used for chassis collision and inertia; absent uses `width_m` |
| `[chassis].half_height_m` (optional) | Half-height of the inertia box about the shared pivot. Defaults to the scaled car fit |
| `[cabin]` (optional) | Chassis-local `center` and `half_extents` in meters for a cab-over vehicle; absent preserves the scaled sedan fit |
| `[water]` (optional) | [Displacement, intake location, flooding and draining](#water) |
| `[suspension]` (optional) | Body ride frequencies, damping, loaded travel, chassis center of mass and axle weight distribution; see below |
| `[drivetrain].layout` (optional table) | `fwd`, `rwd`, or `awd`; absent table preserves the legacy `awd` default |
| `[engine]` (optional) | RPM limits, launch RPM, torque curve in N·m and throttle-release engine braking |
| `[transmission]` (optional) | Forward/reverse ratios, final drive, automatic shift thresholds/delay and reverse RPM limit |
| `[resistance]` (optional) | Aerodynamic `drag_area_m2` (Cd × frontal area) and dimensionless `rolling_coefficient` |
| `[brakes].torque_nm` (optional) | Maximum service-brake torque per suspension point, default 1,400 N·m |
| `[wheels].radius_m`, `width_m` | Loaded tire radius and full sidewall width in meters |
| `[wheels].mass_kg` (optional) | Unsprung mass per suspension point, default 25 kg |
| `[wheels]` | `front_left`, `front_right`, `rear_left`, `rear_right` loaded suspension centers |
| `[headlights]` | `left` and `right` light-emitter positions |
| `[[seats]].eye_position` | Seated player's eye/camera position |
| `[[seats]].entry_position` | Reference point for seat proximity queries |
| `[[seats]].entry_radius` | Maximum distance for seat proximity queries |
| `[[seats]].exit_position` | Reference point for ground and deep-water exits |

All coordinates are chassis-local meters: **X right, Y up, -Z forward**, with
origin at a common pivot 0.68 m above the neutral tire support plane. Wheel
centers are suspension anchors at rest. Tire bottoms lie at local Y=-0.68.
Passenger car tires are fitted to these anchors before creating the LoDs.
The original shell scales linearly from this support plane to the roof. Its
width is fitted independently of the tires and [existing side mirrors](../assets/vehicles/DIMENSIONS.md#existing-side-mirrors).
Each car uses a common radius and width based on its modeled tires. Tires
wider than their radius, such as the Corolla's,
use beveled shoulders so the full sidewall can hit a curb while the narrower
tread contacts the road. The physics server only needs the TOML data.
Passenger car headlight positions share the fitted lens centres in X and Y.
The beam starts midway between the working lamps or at the surviving lamp
after damage. It follows chassis rotation with a slight downward tilt.

Seat order is fixed: **0 front-left driver, 1 front-right, 2 rear-left, 3 rear-right**.
For fewer seats, omit seats from the end and update `seat_count`. Only seat 0
can enable throttle, steering and braking. Any occupant can use the chase camera.

[Walking into a vehicle](../docs/VIEWER.md#prototype-vehicles) uses the fitted
door or luggage opening and the player's movement direction. The selected
opening leads to the seat on that side. Rear seats share the front doors on
two-door cars. A fitted luggage lid provides a separate crouched or prone
position. The trucks keep their existing cargo decks. The server reserves
the destination during the crossing and releases it on exit or disconnect.

In the driver seat **Enter** enables or disables driving. Disabling driving
applies the brakes and keeps the seat reserved. Release the movement keys,
then move toward your door to push it open and climb out. Moving toward
the other seat in the row changes seats if it is free. Moving toward a
broken window selects that opening, including overhead after a rollover.
The server checks the crossing and the standing or crouching landing.

The initial masses are gameplay tuning values. Seat, wheel and light positions
are approximate per-type fits. [Dimensions and reference assumptions](../assets/vehicles/DIMENSIONS.md)
describe the original source scales and the three-axis fit. The runtime renders fitted
car LoDs when their cache is available, otherwise the box-and-wheel prototype.
All 18 models [animate their road wheels](../assets/vehicles/README.md#moving-wheels)
on nearby LOD0 vehicles. [Collision profiles](../src/vehicle_collision.cpp)
use a raised body and a tapered cabin with a flat roof for passenger cars,
and individual cab and deck parts for the trucks. Heights are measured from
the neutral road plane. Custom types get a raised body and a box cabin.
All body shapes persist through activation. Parked tire hulls share the
static car body. Starting to drive activates four or six rolling tires which return to
fixed tire contacts after braking and settling. Passenger-only occupancy does
not activate suspension. See [vehicle LoDs and fitting](../assets/vehicles/README.md#vehicle-lods).

## Driven wheels and differential

Every catalog vehicle explicitly selects a drivetrain layout:

| Layout | Selected vehicle variants |
| --- | --- |
| `fwd` | Corolla, both Golfs, Focus, V70, Passat, Astra, Corsa, Octavia, Swift |
| `rwd` | All three Fiat 126p variants, Lada 2107, Mercedes S 500 |
| `awd` | Grand Vitara, the kei truck and Ural-4320 |

Source models do not consistently identify drivetrain trim. These are selected
gameplay variants; the V70 and Swift use their front-drive variants. All layouts
use an ideal open driveline, with an open center differential for AWD. Locking
transfer cases and limited-slip differentials are not represented.

The driven wheels share wheel-side torque equally. Their average signed spin
rate, relative to the chassis, determines engine RPM through the selected gear
and final drive. Undriven wheels coast freely. Equal torque permits unequal
inside/outside wheel speeds. One slipping tire can raise engine RPM to fuel cut
and limit the torque available to its partners, including through the open AWD
center differential. Wheel torques have equal and opposite chassis reactions;
airborne tires can spin without supplying horizontal propulsion. Service brakes
act on every wheel, including undriven and airborne tires.
Above 3 m/s, per-wheel braking slip control releases excessive brake pressure
and reserves tire grip for steering. At parking speeds and on airborne wheels,
the brakes retain their full holding torque.

Larger held steering inputs also receive bounded arcade cornering assistance at
road speed. Braking quickens turn-in and strengthens body rotation and sideways
course correction, allowing tighter brake turns with a controlled slide. Small
taps and parking maneuvers keep ordinary tire steering. Assistance fades with
excess sideways slip and requires an upright body with three supported wheels.
It applies no forward thrust. See [viewer handling](../docs/VIEWER.md#prototype-vehicles)
for controls and the distinction between tire grip and arcade assistance.

## Engines, automatic gears and road resistance

All 18 definitions specify a gameplay engine and transmission. The model assets
do not reliably identify engines, model-year trims or gearboxes. These values
are tuning estimates for selected variants, not manufacturer specifications.
Automatic shifting assists every car, including cars represented with manual
gear ratios. The tuned Fiat has a stronger engine as well as firmer suspension.

| Vehicle | Peak torque (N·m) | Redline (RPM) | Forward gears | Final drive |
| --- | ---: | ---: | ---: | ---: |
| Fiat 126p Maluch / basic | 43 | 5500 | 4 | 4.88 |
| Fiat 126p Maluch / flat | 43 | 5500 | 4 | 4.88 |
| Fiat 126p Maluch / tuned | 85 | 6500 | 4 | 4.4 |
| Ford Focus 2005 | 150 | 6500 | 5 | 4.06 |
| Japanese kei truck (1990s) | 54 | 7000 | 5 | 5.93 |
| Lada 2107 | 104 | 6000 | 5 | 3.9 |
| Mercedes-Benz S 500 1995 | 470 | 6000 | 5 | 2.65 |
| Opel Astra 2008 | 155 | 6500 | 5 | 3.94 |
| Opel Corsa B | 90 | 6000 | 5 | 4.18 |
| Skoda Octavia 2001 | 148 | 6200 | 5 | 3.68 |
| Suzuki Grand Vitara 2000 | 174 | 6500 | 5 | 4.88 |
| Suzuki Swift 2024 | 112 | 6500 | 5 | 4.29 |
| Toyota Corolla 1999 | 115 | 6500 | 5 | 4.05 |
| Ural-4320 military truck | 637 | 2800 | 5 | 7.32 |
| Volkswagen Golf Mk1 1983 | 132 | 6200 | 5 | 3.9 |
| Volkswagen Golf V 2006 | 148 | 6500 | 5 | 3.65 |
| Volkswagen Passat B8 | 250 | 6000 | 6 | 4.06 |
| Volvo V70 | 225 | 6500 | 5 | 4 |

`W` requests positive engine torque; pedal amount scales torque, rather than a
wheel-speed target. The torque curve interpolates `[rpm, torque_nm]` pairs.
An automatic slipping launch clutch keeps RPM above idle and approaches the
configured `launch_rpm` under throttle. Once coupled, RPM follows driven-wheel
speed. There is no independently simulated flywheel or torque converter.
Power transmission uses 90% efficiency; engine braking includes driveline loss.

The gearbox upshifts near `upshift_rpm` (earlier at partial throttle), cuts torque
for `shift_seconds`, then ramps clutch engagement over 0.2 seconds. Road speed
must support the next ratio, so a spinning unloaded wheel cannot trigger gear
hunting at a standstill. Downshifts use `downshift_rpm` and a predicted lower-gear
RPM check. Stopping selects first. Throttle release applies `engine_brake_nm`,
scaled with coupled RPM and through the selected ratio; the clutch opens near
idle to avoid reversing or stalling the engine. Service braking opens the clutch.
`S` brakes forward motion before selecting reverse (and `W` does the converse).
Direction changes hold the brakes throughout the configured shift delay and
wait if the car or driven wheels start moving again. Reverse uses its own ratio
and `reverse_max_rpm` fuel-cut limit.

Redline cuts positive engine drive. It does not clamp chassis speed or add wheel
braking on a downhill. Top speed follows available engine torque, gearing, grip,
terrain and road resistance. Aerodynamic drag is `0.5 × 1.225 × CdA × speed²` N
in still air; rolling resistance is `rolling_coefficient × supported load` N.
These explicit forces replace generic linear/wheel-spin damping. A blocked car
has no extra collision thrust reserve: its engine, gearing, open differential
and tire grip determine whether it can move a crowd.

Optional tables and omitted fields retain the defaults in `vehicle_config.hpp`.
A curve needs 2–16 finite, nonnegative torque points at strictly increasing RPM,
covering idle through redline. Forward ratios need 1–8 positive, strictly
decreasing entries; reverse/final drive are positive. Idle, launch, redline,
shift thresholds and reverse limits are validated together. A malformed optional
table is an error, rather than silently falling back to defaults. Definitions
are loaded once per session and participate in multiplayer content fingerprints;
restart the viewer/server/client together after editing them.

## Water

These are gameplay estimates. The authority evaluates ten buoyancy points on
the chassis and separate tire contacts, including all six Ural tires. Trapped
air provides most of the lift. The remaining solid parts displace water equal
to 30% of the vehicle mass. Pitch and roll change immersion at each point.

Each field in `[water]` is optional.

| Field | Default | Meaning |
| --- | --- | --- |
| `air_volume_m3` | 0 (automatic) | Dry trapped air in m³. Automatic gives 1.45 litres per kg. Use smaller values for open cargo beds. The maximum is 3 litres per kg. |
| `front_fraction` | 0.5 | Fraction of full displacement ahead of the center, counting half the middle row. Range 0.25–0.75. |
| `intake` | 0.05 m above the pivot, 36% of vehicle length forward | Engine air intake as chassis-local `[x, y, z]` in metres. The rear-engine Fiats use positive Z. |
| `fill_seconds` | 52 | Nominal empty-to-full time at the base leak rate. Submerged window seals and damaged doors increase the rate. |
| `drain_seconds` | 18 | Full-to-empty time on dry land. Both times accept 1–600 seconds. |
| `damage_leak` | 1 | Additional base leak rates per damage level at the worst submerged door. Range 0–10. |

Water rises toward the exterior surface in a horizontal plane within the
cab. Trucks use the configured `[cabin]` bounds. Passenger cars use seat rows,
body width and roof height. The engine stalls independently of cabin fill.
See [driving and escape controls](../docs/VIEWER.md#driving-and-escaping-in-water).

## Suspension and tire grip

The catalog includes suspension estimates for each vehicle. These are gameplay
tuning values, not manufacturer specifications. The luxury sedan has a softer
ride, the tuned Fiat has firmer springs, and the SUV has more travel and a higher
center of mass. Each optional `[suspension]` field falls back independently to
the shared road-car default:

| Field | Default | Meaning / accepted range |
| --- | --- | --- |
| `front_frequency_hz`, `rear_frequency_hz` | 1.6, 1.7 | Sprung-body ride frequencies in cycles/s; 0.8–3.5 |
| `front_damping_ratio`, `rear_damping_ratio` | 0.7, 0.7 | Body damping relative to critical damping; 0.2–1.5 |
| `compression_travel_m`, `droop_travel_m` | 0.14, 0.12 | Wheel travel from the loaded pose, toward/away from the body; 0.03–0.30 m |
| `center_of_mass_height_m` | 0.52 | Chassis COM above the neutral tire support plane; 0.2–1.2 m, within vehicle height |
| `front_weight_fraction` | 0.55 | Fraction of sprung chassis mass supported by the front axle; 0.25–0.75 |

Each suspension point supports its share of the sprung mass plus the wheel assembly
(25 kg by default). The chassis
COM lies between the axle midpoints according to the configured weight fraction.
Spring stiffness and damping are derived from each corner's sprung mass, then
converted to Box3D's wheel-joint effective-mass settings. Spring preload keeps
the published wheel centers at the intended loaded ride position, rather than
lowering the car when softer springs are selected. Compression/droop limits
refer to that loaded position. Pitch and roll arise from physical forces.

Tire grip fades smoothly with longitudinal and lateral slip independently.
The shared road-tire calibration retains about 0.9–0.98 g of ideal peak grip
and 0.69–0.71 g during a developed slide on the standard scene ground, before
load correction. Sharp turns and combined steering/braking can exceed that grip;
ordinary low-speed turns remain stable. These values are gameplay estimates.
Contact normal impulses provide the wheel load; a bounded load-sensitivity
correction reduces grip per newton as the tire becomes more heavily loaded.
The existing solver still supplies the load-dependent combined grip ellipse,
ground-material mixing and moving-surface response. See
[runtime details](../docs/VIEWER.md#prototype-vehicles).

All definitions are fingerprinted in multiplayer and included in portable asset
packs and Linux/Windows client packages. Keep their LF endings as required by
`.gitattributes`. Adding or changing a definition requires matching resources on
both peers. Seat indices and vehicle type IDs use wire protocol **11**; rebuild
client and server together.

## Parked positions

A selected map may have a sibling `abandoned_cars.instances.json` publication
(`godollo.abandoned-car-placements`, version 1). `vehicle_placement.*` validates
its map fingerprint, unique IDs, population, finite positions, and unit
`rotation_xyzw` quaternions before creating any cars. It converts the source +Z
heading to runtime -Z and lifts the initial chassis origin 0.68 m along the
stored local up axis. Heights are already in the map's runtime datum. The
quaternion supplies the orientation, so `yaw_rad` is not applied again.

Each level/server session assigns a pseudorandom type from the complete config
catalog to each position using the shared fixed seed 42. The same placement order
and catalog reproduce the same car types across runs, in standalone and server
loads. The nearby-car fallback uses that seed too. Multiplayer clients use the
server's choices and fitted poses.

Before play, [vehicle_ground.cpp](../src/vehicle_ground.cpp) samples the current
terrain and road triangles at the selected type's tire contacts. It fits the
chassis height, pitch and roll while keeping the ground pivot's X/Z and the
horizontal heading. Individual wheel travel accounts for uneven support.
The Ural's two rear tires on each side share a carrier, so the higher contact
supports that pair. Missing, steep or out-of-travel support leaves the original
pose intact. Fitting runs once on placement without stepping physics. Both
the static colliders and the first active suspension use the fitted wheel poses.

Cars retain their per-type dimensions at the published positions; long cars such
as the S 500 exceed the publication's nominal 2×4.7 m footprint. Existing positions
are not repacked, so crowded placements may overlap. Cars remain drivable rigid bodies.
The sidecar is an ignored
map output, preserved locally and included with its map in portable asset ZIPs.
Missing files use the nearby-car fallback; empty files disable it. Invalid or
stale files fail with a diagnostic instead of silently loading another map's
positions. The population limit is 1,024.

## Japanese kei truck

`japanese_kei_truck_1990s.toml` adds the generic 1990s flatbed to the normal seeded
vehicle population in standalone and multiplayer. It is fitted to a 3.255 m
reference length and weighs 710 kg empty; these are 1990 Acty 4WD SDX assumptions,
not an identification of the model. The body measures 1.395 m wide and 1.715 m high.
It has exactly two cab seats and two side entry/exit points, with no cargo-bed
seats. Seat 0 remains the front-left driver under the shared game convention.
The forward `[cabin]` leaves the open cargo floor at 0.649 m above the road.
Side rails and the rear board reach 0.882 m. Enter,
WASD, Space braking and the existing third-person camera work as for other cars.

## Ural-4320 military truck

`ural_4320.toml` joins the normal seeded vehicle population in standalone and
multiplayer. It uses a 7.366 m length and 8,020 kg empty mass reference, a diesel
torque curve, five automatically shifted gears and 6,500 N·m service-brake torque
per suspension point. The 0.28 m inertia half-height retains the driving tune.
The physical frame has 0.40 m neutral ground clearance. Steering torque scales
with supported tire load and radius above the existing car baseline.
Each front wheel and each rear assembly weighs 150 kg. Each rear assembly splits
that mass equally between its sliding carrier and the two wheels. The pair
retains the same combined spin inertia as one front wheel.
Engine, gearing, drag and suspension remain gameplay estimates.
Two usable cab seats follow the game's left-driver/right-passenger convention;
the reference truck's three-person bench and cargo passengers are not simulated.

The 2.50 m body collider excludes the mirrors, which span 2.82 m. The six
visible wheels use a 2.00 m track and 3.525 + 1.400 m axle spacing. All six
tire contacts use a 0.583 m loaded radius, both parked and driving. Each rear
pair shares vertical suspension travel. Its wheels spin on separate hinges
0.70 m ahead of and behind the carrier center. Each gets half the pair's
drive and brake torque with independent slip control. Powertrain input uses
the pair's mean spin. The spare remains fixed.
The 3.90 × 2.378 m cargo floor at
1.42 m is enclosed by side walls, a 0.885 m tailgate and a solid cover with
1.505 m interior headroom. The lower rear curtain leaves a 0.49 m opening
above the gate. Players can [climb through the back](../docs/VIEWER.md#prototype-vehicles)
and move in a crouch. See the
[asset preparation notes](../assets/vehicles/README.md#ural-4320-military-truck)
and [reference dimensions](../assets/vehicles/DIMENSIONS.md).
