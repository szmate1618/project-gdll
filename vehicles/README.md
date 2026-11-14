# Vehicle definitions

Each TOML file defines a car type, following the gameplay definitions in `storage/weapons/*.gameplay.toml`.
There are 17 definitions for the downloaded vehicle types, including the three Fiat
variants. The filename stem is its stable type name. Definitions are loaded once
at startup; the default spawned car uses `toyota_corolla_1999.toml`.

| Field | Meaning |
| --- | --- |
| `name` | Display name used by the entry action |
| `seat_count` | Number of seats, from 1 to 4; must match the `[[seats]]` tables |
| `weight_kg` | Total gameplay mass; the chassis uses this minus the four 25 kg wheels |
| `[dimensions]` | `length_m` real-car fitting target; `width_m` and `height_m` measured fitted mesh bounds, including mirrors |
| `[cabin]` (optional) | Chassis-local `center` and `half_extents` in meters for a cab-over vehicle; absent preserves the scaled sedan fit |
| `[suspension]` (optional) | Body ride frequencies, damping, loaded travel, chassis center of mass and axle weight distribution; see below |
| `[drivetrain].layout` (optional table) | `fwd`, `rwd`, or `awd`; absent table preserves the legacy `awd` default |
| `[wheels].radius_m`, `width_m` | Per-type physical tire cylinder dimensions in meters |
| `[wheels]` | `front_left`, `front_right`, `rear_left`, `rear_right` wheel centers |
| `[headlights]` | `left` and `right` light-emitter positions |
| `[[seats]].eye_position` | Seated player's eye/camera position |
| `[[seats]].entry_position` | Center of the entry action's interaction region |
| `[[seats]].entry_radius` | Maximum distance from player's eyes to that center |
| `[[seats]].exit_position` | Preferred standing exit candidate |

All coordinates are chassis-local meters: **X right, Y up, -Z forward**, with
origin at a common pivot 0.68 m above the neutral tire support plane. Wheel
centers are suspension anchors at rest; tire bottoms lie at local Y=-0.68.
Headlight beams
follow chassis rotation and point forward with the existing downward tilt.

Seat order is fixed: **0 front-left driver, 1 front-right, 2 rear-left, 3 rear-right**.
For fewer seats, omit seats from the end and update `seat_count`. Only seat 0
controls throttle, steering, braking and the optional chase camera.

Walk near a configured entry point. When within its radius, with line of sight
to the point and vehicle speed below 1.5 m/s, the window title shows
`Enter: <car name> / <seat>`. Enter requests the nearest available seat.
Multiplayer admission is checked by the server; occupied seats are excluded
from the prompt using the newest confirmed snapshot. Simultaneous requests
cannot reserve the same seat. Up to four clients may occupy one vehicle.

Passengers can look around with the mouse and press Enter to leave. Weapons,
scopes, inventory selection, grabbing, movement and chase-camera selection are
disabled while seated. Enter exits below 1.5 m/s when a supported, unobstructed
standing position exists. The occupied seat's exit is tried first, followed by
other exits. A disconnect releases only that player's seat; losing the driver
applies the brakes. Passenger departures never take over the driver controls.

The initial masses are gameplay tuning values. Seat, wheel and light positions
are approximate per-type fits. [Dimensions and reference assumptions](../assets/vehicles/DIMENSIONS.md)
describe the original source scales and the uniform real-length fit. Collision
boxes and tire cylinders follow the per-type configuration. The runtime renders fitted
car LoDs when their cache is available, otherwise the box-and-wheel prototype.
Imported wheels are static visual geometry. Parked cars use two static box
colliders. Driver entry enables all four physical wheels; driver exit/disconnect
returns to boxes after the car brakes and settles. Passenger-only occupancy does
not activate suspension. See [vehicle LoDs and fitting](../assets/vehicles/README.md#vehicle-lods).

## Driven wheels and differential

Every catalog vehicle explicitly selects a drivetrain layout:

| Layout | Selected vehicle variants |
| --- | --- |
| `fwd` | Corolla, both Golfs, Focus, V70, Passat, Astra, Corsa, Octavia, Swift |
| `rwd` | All three Fiat 126p variants, Lada 2107, Mercedes S 500 |
| `awd` | Grand Vitara and the kei truck |

Source models do not consistently identify drivetrain trim. These are selected
gameplay variants; the V70 and Swift use their front-drive variants. All layouts
use an ideal open driveline, with an open center differential for AWD. Locking
transfer cases and limited-slip differentials are not represented.

The driven wheels share the existing whole-car torque budget equally. Their
average signed spin rate, relative to the chassis, drives one common speed
governor; undriven wheels contribute neither torque nor governor speed. Equal
torque does not force equal wheel speeds through a corner. If one driven tire
loses traction, it can spin faster and use up the governor's speed budget,
reducing the drive available to the other tires. A tightly packed crowd can
therefore stall an open driveline with wheelspin; a loose crowd can still be
pushed aside. Applied wheel torques have opposite chassis reactions. Airborne
driven tires can spin, without supplying horizontal propulsion. Service brakes
act on all four wheels, including undriven and airborne tires.

This pass retains shared gameplay thrust budgets and a simple average-wheel-speed
governor. It does not model individual engines, gear ratios, clutch engagement,
or engine braking after throttle release. The differential follows the equal
torque and weighted-average-speed approach described in the
[PhysX drivetrain guide](https://nvidia-omniverse.github.io/PhysX/physx/5.6.1/docs/Vehicles.html#pxvehiclemultiwheeldrivedifferentialparams).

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

Each wheel supports half its axle's sprung mass plus its own 25 kg. The chassis
COM lies between the axle midpoints according to the configured weight fraction.
Spring stiffness and damping are derived from each corner's sprung mass, then
converted to Box3D's wheel-joint effective-mass settings. Spring preload keeps
the published wheel centers at the intended loaded ride position, rather than
lowering the car when softer springs are selected. Compression/droop limits
refer to that loaded position. Pitch and roll arise from physical forces.

Tire grip fades smoothly with longitudinal and lateral slip independently.
The shared road-tire calibration retains about 0.9–0.98 g of ideal peak grip
and 0.69–0.71 g during a developed slide on the standard scene ground, before
load correction. Sharp turns and locked-wheel braking can exceed that grip;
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
heading to runtime -Z and lifts the chassis origin 0.68 m along the stored local
up axis; heights are already in the map's runtime datum. The quaternion is
authoritative, including ground tilt, so `yaw_rad` is not applied again.

Each level/server session assigns a pseudorandom type from the complete config
catalog to each position using the shared fixed seed 42. The same placement order
and catalog reproduce the same car types across runs, in standalone and server
loads. The nearby-car fallback uses that seed too. Multiplayer clients use the
server's choices.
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
not an identification of the model. The mesh retains its stylized width/height.
It has exactly two cab seats and two side entry/exit points, with no cargo-bed
seats. Seat 0 remains the front-left driver under the shared game convention.
The explicit forward `[cabin]` moves its collider away from the open bed. Enter,
WASD, Space braking and the existing third-person camera work as for other cars.
