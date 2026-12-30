# Scenario navmesh navigation and Detour steering

Travelling scenario groups in the standalone viewer and authoritative
multiplayer server follow the tree-free navmesh using Detour's local velocity
sampler. Groups default to idle and do not request navigation. Normal perception
can still start their original direct movement. Ordinary behavior zombies also retain
that direct movement. The navmesh
branch was merged into local `master` at `dda2085`. This integration reuses the
Detour-only part of the committed local-steering experiment, without its other
controllers or benchmark harness.

## Map preparation and scenario navigation

Normal map generation (`python -m src.generate`) now bakes a tree-free,
four-vertex convex cache at `output/godollo.navmesh`. It extracts transformed
building footprints and individual fence panels from the exported GLB, using
the geometry approach from the earlier pathfinding benchmark. Buildings use
conservative oriented bounding rectangles; fence entrance gaps remain separate.
The verified map, cache, input JSON and metadata are staged before publication.
Bake failures preserve the previous map and navigation; replacement failures
roll back files already published. This is not a crash-safe multi-file transaction.

`--fences-only` rebuilds the cache before publishing updated fences.
`--trees-only` keeps it, and `--no-tree-preparation` still builds it.

With `--scenario`, any group using `movement = "travel"` makes the standalone
viewer or authoritative server load the `.navmesh` beside the selected `.glb`.
Travellers share one mesh in that process and retain separate paths/progress;
idle IDs receive no routes. Missing or invalid navigation data stops startup
when travel is requested. An entirely idle scenario does not load a navmesh or
initialize navigation. Ordinary viewer/server populations and multiplayer
clients also require no mesh.

```bash
./build/godollo_viewer output/godollo.glb --scenario scenarios/test-horde/scenario.toml
./build/multiplayer/godollo_server output/godollo.glb --scenario scenarios/test-horde/scenario.toml
```

Zombie groups plan every leg when placed, either at load or at deployment
for team-scaled sessions. Per-frame following, patrol turns
and ordinary zombie chasing/investigation never request or retry searches.
[Dog scent hunting](DOGS.md#blood-scent-and-hunting) additionally makes bounded
runtime path requests for scent destinations, short local searches and returns
to spawn. Its controller owns separate IDs, paths and search state; immutable
mesh geometry is shared when scenario navigation already loaded it. Dogs load
the published companion on authoritative owners even without a travel scenario.

## Test-horde scenario

The directory `scenarios/test-horde/` contains one configuration file with
multiple named hordes:

```toml
version = 4
seed = 42

[player]
spawn = [2258.579, 2258.579]
orientation = [45.0, 0.0]

[zombies.roamers]
count = 1000
movement = "travel"

[zombies.crossing_horde]
count = 600
movement = "travel"
spawn = [2400.0, 2400.0, 2900.0, 2900.0]
destination = [-2900.0, -2900.0, -2400.0, -2400.0]
```

This example has 1,000 zombies with mapwide random spawns and destinations,
plus 600 traveling from the lower-right (southeast) corner to the upper-left
(northwest) corner of the current roughly 6 km map, for 1,600 zombies total.
The player starts 200 m northwest of the crossing horde's nearest spawn corner,
facing southeast toward its spawn region.

### 100,000-zombie viewer scenario

The [100k-horde scenario](../scenarios/100k-horde/scenario.toml) places exactly
100,000 initially idle zombies on safe, nonoverlapping ground across the map,
with the same player start and fixed seed as `test-horde`. Run it in the
standalone viewer:

```bash
./build/godollo_viewer output/godollo.glb --scenario scenarios/100k-horde/scenario.toml
```

No navmesh or scripted travel routes are needed. Zombies initially wait at their
spawn positions; normal sight and hearing can trigger investigation, chasing,
and attacks. This scenario reaches the multiplayer outdoor population limit.

The [20k-horde scenario](../scenarios/20k-horde/scenario.toml) uses the same
settings with exactly 20,000 initially idle zombies. To run it fullscreen:

```bash
./build/godollo_viewer output/godollo.glb --scenario scenarios/20k-horde/scenario.toml --fullscreen
```

### Scenario settings

Each `[zombies.NAME]` table requires its own `count`. The optional `movement`
setting accepts `"idle"` (the default) or `"travel"`. `spawn` is an optional flat
rectangle; omitting it allows random safe positions across the map. Travelling
groups accept a `destination` rectangle or, in version 9, an ordered list of
`destinations`. Omitting both selects one random reachable destination per
walker. A destination on an idle group is an error.
There is no `"random"` specifier. Counts must be positive integers, with at most
100,000 zombies across all hordes; the separate multiplayer capacity limit
still applies.

For a population that waits at its initial positions without any navmesh file:

```toml
version = 4
seed = 42

[zombies.residents]
count = 1000
# movement = "idle" is the default; optional spawn bounds restrict placement.
```

Idle means no initial scripted travel. Normal sight/hearing can still trigger
looking, investigation, chasing and attacks. Idle and travelling groups may
coexist in one scenario; navigation is initialized and paths planned only for
the travelling groups.

Rectangles use `[min_x, min_z, max_x, max_z]` in absolute runtime meters,
X east and Z south. They are relative to the map's recorded origin, independent
of the scene bounds center and identical to the `--spawn X Z` coordinate frame.
All scenario locations use meters; the `coordinates` setting is rejected.
The C++ viewer/server do not require PROJ or geographic metadata to load them.
The optional unsigned 32-bit `seed` makes layouts repeatable. Omitting it
chooses a fresh seed for the viewer load or server session.

Version 8 adds [independent zombie groups](#independent-zombie-groups-version-8).
Version 9 adds [ordered destinations and patrols](#ordered-destinations-and-patrols-version-9).
Omitting `version` still selects version 6. Versions 4 through 7 draw from
one random sequence in horde-name order and allow overlapping destinations.
Version 7 adds [racing](RACING.md). Version 6 adds dog packs.
Version 5 adds density maps and nearby search. Explicit version 4 retains its original uniform sampling
and no nearby placement search. Version 4 rejects the new density/search fields.
To preserve a version-3 scenario's
existing movement, set `version = 4` and add `movement = "travel"` to every
group, including groups without destination bounds. Version-2 scenarios already
using world meters need the same changes and removal of `coordinates = "world"`.
For WGS84 bounds, first convert the region offline using Python's `pyproj` and
the published map's recorded CRS and origin: project longitude/latitude,
subtract the projected origin, then use X = east and Z = -north. Choose world
rectangle bounds around the projected region; geographic rectangles generally
do not project to axis-aligned world rectangles, so this can enlarge the region.
Remove `coordinates = "wgs84"` after conversion. Python map/asset preparation
continues to use `pyproj`.

### Independent zombie groups (version 8)

```toml
version = 8
seed = 42

[zombies.guards]
count = 6

[zombies.crossing]
count = 10
extra_per_survivor = 2
cap = 20
movement = "travel"
spawn = [2400, 2400, 2900, 2900]
destination = [-2900, -2900, -2400, -2400]
```

The six guards stay at their solo count. The crossing group has 10 walkers
solo, 12 with two survivors, 16 with four and 20 with six or more.
Supply both `extra_per_survivor` and `cap` to scale a group. Both are integers.
The increment may be zero and the cap must be at least `count`. Fixed counts
plus scaled caps must fit within 100,000 zombies. Dog packs keep fixed counts.

The viewer and Single Player use solo counts. The server reserves slots for
its largest possible team before clients connect. When the population can vary,
it places the active groups and plans routes at the start of each attempt.
The ready team sets the counts for that attempt. Joining or leaving during play
doesn't resize groups. Retrying uses the same session seed and the new roster.
Unused outdoor slots stay separate from the interior encounter pool.

Version 8 also changes placement for **fixed** groups. Each group uses a
random sequence derived from the base seed and the exact group name. Members
draw spawns, travel goals and facing angles in sequence. Renaming a group
changes its sequence. Increasing another group's count leaves that sequence
alone, though overlapping areas can still cause candidates to be rejected.

Walkers reserve reachable destinations at least 0.602 m apart horizontally,
including across groups. The reservation covers endpoints only. Walkers can
share paths and ordinary perception can interrupt travel. Allow space for the
largest team in every destination area. If sampling runs out of attempts,
placement fails with the group and endpoint that could not be placed.

### Ordered destinations and patrols (version 9)

In the [walker patrol example](../scenarios/walker-patrol/scenario.toml), six
walkers retrace their steps and six walk a circuit. Run it with
`./build/godollo_viewer output/godollo.glb --scenario scenarios/walker-patrol/scenario.toml`.

```toml
version = 9
seed = 42

[zombies.shuttle]
count = 6
movement = "travel"
spawn = [-630, 2, -624, 8]
destinations = [
    [-612, 4, -606, 10],
    [-597, 0, -591, 6],
]
route_mode = "patrol"
```

Each walker starts at its own sampled spawn **A**. It visits one fixed point
in each rectangle, **B** and **C** here, in the order listed. Each rectangle
uses `[min_x, min_z, max_x, max_z]` in world meters. The next leg starts as
soon as the walker reaches a stop. A return to A uses the original position.

| `route_mode` | Visit order | Paths planned per walker for N destinations |
| --- | --- | --- |
| `"once"` (default) | A → B → C, then stop | N |
| `"patrol"` | A → B → C → B → A → B → … | N, reusing the same corners in reverse |
| `"circular"` | A → B → C → A → B → … | N + 1, including the path from C to A |

Use a nonempty `destinations` list **or** the existing single-goal settings
(`destination`, `destination_density`, or neither). Both forms accept
`route_mode` on travel groups. A single destination is enough for a shuttle.
`spawn_density`, placement search and team scaling work with either form.

Allow space for every walker at every stop. The 0.602 m destination spacing
also applies to the starting positions of walkers that will return. All
stops share the scenario's 1,000,000 destination probes. More stops increase
setup time and waypoint storage. Each route needs one contiguous span in the
shared 10,000,000-byte buffer (625,000 X/Z points). If no span can hold the
whole route, setup reports the walker and leg that could not be planned.
Further laps use the same storage and never trigger a path search.
Patrolling walkers continue to consume movement time after a one-way group
would have stopped.

### Density maps and nearby placement (version 5 and later)

Each group optionally accepts `spawn_density`, `destination_density`, and
`placement_search_radius`:

```toml
version = 5
seed = 42

[zombies.horde]
count = 600
movement = "travel"
spawn = [2400.0, 2400.0, 2900.0, 2900.0]
spawn_density = "../density/gray_scott_corridors_cropped.png"
# No destination rectangle: stretch the image across the whole map.
destination_density = "../density/gray_scott_corridors_cropped.png"
placement_search_radius = 100.0 # Meters; default 100, zero disables adjustment.
```

[Campaign missions](CAMPAIGN.md#density-maps) also accept these image fields
on their named zombie groups. Image paths are relative to the scenario TOML,
using portable `/` separators.
PNG images may contain 8-bit or 16-bit grayscale, including RGB exports whose
channels are equal. Any alpha must be fully opaque. Images are limited to
16,777,216 pixels. Raw grayscale values are relative probability weights, with
no gamma correction: black prohibits placement, and twice the brightness gives
twice the sampling weight. The group `count` still determines its population.
Missing, undecodable, colored, transparent, or all-black images fail loading.

Each image is stretched independently over its endpoint rectangle, or the
scene's X/Z bounds when that rectangle is omitted. Image left/right correspond
to minimum/maximum X, and top/bottom to minimum/maximum Z (north/south). The
image edges cover the bounds without preserving aspect ratio or tiling. A
weighted pixel is selected from cumulative weights, then a uniform point is
chosen inside that pixel's mapped area. Without an image, existing uniform
sampling applies: within the rectangle, across safe map ground for idle spawns,
or over navmesh area for unbounded travelling endpoints.

Nearby adjustment applies to **both uniform and weighted spawns and
destinations**. The intended point is tried first. An invalid point starts a
search on expanding rings from 0.25 m (or the smaller configured radius) to the
maximum radius, with a seeded random starting angle and at most 64 probes per
ring. Rings grow by a factor of 1.5 and rotate between rings. This bounded
discrete search prefers nearby positions but does not guarantee the exact
nearest valid point or detection of tiny gaps. It can concentrate placements
along obstacle edges, so the final distribution approximates the input density.

Every nearby probe repeats the terrain, slope, building, and obstacle checks.
It must stay inside the endpoint bounds and positive-density pixels. Spawns
must also avoid bodies across all groups; travelling spawns require navmesh
ground. Destinations must lie on the final spawn's connected navmesh component
and differ from the spawn. Versions 8 and later also check the distance to earlier goals.
`destination_density`, like `destination`, requires `movement = "travel"`.

If repair finds no valid point, another weighted or uniform target is sampled.
Every target and nearby validation probe consumes the same attempt budgets:
4,096 per zombie per endpoint, and separate scenario-wide limits of 1,000,000
spawn and 1,000,000 destination probes. Exhaustion reports the group, endpoint
and density image path at load or deployment. The population is
never silently reduced or placed in zero-density pixels. Fixed seeds reproduce
sampling and repair for unchanged assets. Version 4 skips adjustment and retains
its original random-number sequence.

### Density-placed dog packs (version 6)

Add named `[dogs.NAME]` tables in version 6 or later. Dog-only scenarios may
omit `[zombies]` entirely; mixed scenarios keep the existing zombie tables.
For a file such as `scenarios/my-scenario/scenario.toml`:

```toml
version = 6
seed = 42

[dogs.neighborhood]
count = 100
spawn_density = "../density/family_house_density.png"
# Optional: spawn = [-1000, -1000, 1000, 1000]
placement_search_radius = 100
```

`count` is required and positive. The total across all dog packs must not exceed
1,500, independently of zombie capacity. `spawn`, `spawn_density`, and
`placement_search_radius` use the same world coordinates, image orientation,
grayscale weighting and bounded nearby repair as zombie placement. Omitting
the image selects uniform placement; omitting bounds uses the complete map.
Black pixels remain excluded even after repair. Placement uses the established
conservative upright-body clearance already used for ordinary dog spawns, with
nonoverlap across dog packs. Insufficient valid space fails loading rather than
silently reducing the requested count.

Dog packs have no scripted `movement` or destination fields. They start with
ordinary dog behavior, including scent hunting; every sampled spawn becomes a
fixed territorial home. Their RNG and occupancy are independent of zombies.
Adding/removing packs leaves the same seed's zombie placements unchanged.

Authored dog groups set both count and placement, replacing `--dog-count`,
`--no-dogs` and the manual Host Game count for that scenario. Scenarios without
dog groups retain those existing controls. Host Game shows the authored dog
count and disables its manual selector. Standalone and authoritative servers
generate placements; joining clients receive the effective count and replicate
the dogs without sampling the density image or running AI. Asset packs include
referenced dog density images just like zombie density images.

The tracked `scenarios/density/gray_scott_corridors.png` is the original,
unmodified user-supplied ChatGPT image. Its solid white frame is removed in
`scenarios/density/gray_scott_corridors_cropped.png`, the density input used by
the scenario. The crop keeps original pixel bounds `[10, 9, 610, 609)` and
preserves all retained pixel values, producing a 600 × 600 image. The accompanying
[`gray-scott-corridors` scenario](../scenarios/gray-scott-corridors/scenario.toml)
contains 2,000 uniformly placed idle zombies, 50,000 idle zombies weighted by
that image across the map, and 1,000 mapwide travellers. The travellers require
the map's navigation companions. Scenario density image references are included
in multiplayer asset packages.

```bash
./build/godollo_viewer output/godollo.glb --scenario scenarios/gray-scott-corridors/scenario.toml
```

The [`gray-scott-corridors-2` variant](../scenarios/gray-scott-corridors-2/scenario.toml)
keeps the same seed, zombie groups and density images, with 1,500 dogs (three
times the original's 500). It starts east of the MOL station at Pattantyús
Ábrahám körút 4 in the southwest industrial area,
facing southwest toward the station's shop (OSM way/272536099).

```bash
./build/godollo_viewer output/godollo.glb --scenario scenarios/gray-scott-corridors-2/scenario.toml
```

### Player starting position

An optional `[player]` table supplies a ground-level starting location and
orientation. Existing scenarios can omit it:

```toml
[player]
spawn = [700.0, -2600.0] # Absolute world X/Z meters, X east / Z south.
orientation = [-90.0, 0.0] # Yaw/pitch degrees; -90 north, 0 east, 90 south.
```

Both arrays are required when the table is present. Ground height is resolved by
the normal safe-player-spawn query. Yaw is in [-180,180], pitch in [-89,89], and
positive pitch looks up. The viewer enters walking mode automatically; `--spawn`
overrides the location while retaining the authored facing. The server uses the
same location/facing for joining players, with its existing small per-player
spacing. Clients take the initial facing from the first snapshot unless `--look`
is supplied. Clients must still use the same `--spawn` position and vegetation
preset as the server for the existing shared-content fingerprint.

The [old-forest damage scenario](../scenarios/old-forest-damage/scenario.toml)
contains 100 zombies, initially 100–120 m ahead of the player in the original
orthophoto forest patch `northeast_north_e+01_n+05_01`. The player starts at
world X/Z `[700, -2700]`, facing north. The horde walks south toward and past
the player, continuing to destinations 100–150 m behind it for roughly
200–270 m routes. The player and both endpoint rectangles lie inside that same
patch. Its positions are authored constants selected from `forest_patches.json`;
no forest detection runs at load.
Use the original vegetation preset:

```bash
./build/godollo_viewer output/godollo.glb --vegetation orthophoto \
  --scenario scenarios/old-forest-damage/scenario.toml
```

## Car-park horde scenario

`scenarios/car-park-horde/scenario.toml` starts the player at world X/Z
`[-620, -22]` on Szabadság út, facing northeast across a cluster of abandoned
cars. In the current published map, the nearest car is about 6 m away and six
cars are within 50 m. The scenario uses the existing map-sidecar placements;
it does not generate or relocate cars. It requires that sidecar for the cluster.

Exactly 300 zombies start north/northeast of the player, roughly 50–120 m away,
and walk through the cars toward the open ground to the south. Seed 42 fixes
their initial sampling. Standalone and server car choices also repeat across
loads using the shared fixed seed, independently of the zombie scenario seed.

```bash
./build/godollo_viewer output/godollo.glb --scenario scenarios/car-park-horde/scenario.toml
./build/multiplayer/godollo_server output/godollo.glb --scenario scenarios/car-park-horde/scenario.toml
```

For a separate multiplayer client, use matching `--zombie-count 300` and
`--spawn -620 -22` along with the server's vegetation preset. The scenario's
player position automatically selects walking mode in the standalone viewer.

## Older scenario formats

The old flat `[zombies]` format is rejected. To migrate, change it to
`[zombies.NAME]`, remove `spawn = "random"` and `destination = "random"`, and
replace the old spawn rectangle key with `spawn`. Old `spawn_rectangle_m`
bounds used east/north offsets: for a georeferenced map convert
`[west, south, east, north]` to world `[west, -north, east, -south]`.
For unreferenced maps, also add the old scene-bounds center to X/Z.
Old `spawn_rectangle_wgs84` bounds require the offline geographic conversion
above. Set `version = 4` and `movement = "travel"` after migrating either old
rectangle format when preserving the old routes.

```bash
./build/godollo_viewer output/godollo.glb --scenario scenarios/test-horde/scenario.toml
./build/multiplayer/godollo_server output/godollo.glb --scenario scenarios/test-horde/scenario.toml
```

The scenario supplies the population instead of the ordinary park/radial
placement. All spawns must be on safe terrain inside any authored spawn rectangle,
with no body overlap even between idle and travelling groups. Idle groups
sample scene X/Z bounds and use ground/collision checks without consulting a
mesh. Travelling spawns must also be inside the mesh; unbounded travelling
spawns sample navmesh area across all components. Their destinations must be safe points in
the spawn's connected navmesh component and inside any authored destination
rectangle. Unbounded destinations sample that entire component by area.
Sampling has bounded retries. Insufficient space, an unreachable destination
region, failed path searches or exhausted route storage prevent the attempt
from starting. Endpoint sampling errors identify the affected horde.
All requested travel paths are calculated before the population begins simulation.

During play, travelling groups follow their initial routes regardless of
player distance. Noticing a player can permanently hand the actor to ordinary
investigation or chasing.
That handoff releases the scenario path. Original behavior uses direct movement
with the existing physical collision and crowd guards, without navmesh queries
or Detour avoidance. It cannot reactivate scenario travel, even after the
behavior becomes idle, expires or observes another player. A looking reaction
pauses the route until the walker finishes turning. One-way walkers stop at
their last destination and remain able to react to players. Death ends the
route. Movement retains
ordinary terrain, door, tree and crowd constraints. Global connectivity does not guarantee physical
passage through dense trees or steep terrain, which remain outside the mesh.

Only the multiplayer server receives `--scenario`. Clients discover the
reserved slot count before connecting, including on small maps with authored
groups. The server sends active positions through existing snapshots.

## Ownership and movement

`ZombieNavigation` owns the immutable mesh, the existing independent weighted
search (`g + 8h`, 50,000 search records), the exactly 10,000,000-byte waypoint
arena and an index from stable NPC IDs to path state. The layer enables it only
after its population is loaded. Each NPC keeps its own route progress and actual
accepted velocity. Navigation and Detour buffers are allocated during setup.

The waypoint follower validates corner shortcuts against the mesh. If a goal
is within the 15 cm arrival radius but a bend still blocks the direct approach,
the walker follows the remaining waypoints instead of abandoning the route.
The collision world's BVH supplies nearby trunk circles through a preallocated
256-entry buffer. Detour uses those stationary circles and the NPC's previous
accepted velocity to select a local velocity. The selected step must remain in
the navmesh. Nearby actors use the existing full scene/terrain/door/crowd guard;
distant scenario travelers use the swept approximation described below. Accepted
movement feeds the next steering update.

`setScenarioRoutes()` plans one contiguous path per traveler, appending each
leg without duplicating its starting point. When a campaign adds patrols to
a live world, completed or interrupted routes may have left small gaps between
surviving paths. Single-leg paths reuse the first gap that fits. Multi-leg
paths start in the largest free span so subsequent legs can grow in place
without moving existing routes or repeating searches. A separate stop array records
the sampled feet, polygon and waypoint index at each leg boundary. Steering,
shortcut checks and accelerated sleep see only the current leg, in the
direction of travel. Sleep can spend its remaining distance on subsequent
legs and checks each traversed segment for wake threats.
The travelers and their movement caches occupy a contiguous array in ID
order. A tick walks that array in order, and individual lookups use binary search.
The existing all-traveller `setScenarioDestinations()` interface delegates to it.
`ZombieNavigation::follow()` follows the stored goal and path; it cannot start a
search. Stalls and tree/crowd obstruction retain that path without replanning.
If a double-precision portal corner cannot be reached faithfully by float body
positions, the follower first tries a 5 × 5 grid of neighboring floats.
This includes steps that round to a nonzero displacement of 10 micrometres
or less, too small for the physical movement solver to accept. Near
a tangent edge it can also try eight offsets at each of 2, 10 and 40 mm per
axis. Each candidate needs covered incoming and outgoing connections and a
covered speed-limited first step. Corner recovery owns the 15 cm arrival
neighborhood. Farther away, an actor displaced by avoidance can rejoin the
same stored segment from up to 50 cm away at ordinary speed. An exact-key
memo avoids repeating the mesh calculation at an unchanged position.
Position, segment, speed or timestep changes recompute it, and cold path
replacement/reset/release invalidate it.

A full local trunk buffer stops the NPC and increments an overflow counter.
Death releases the path. Teleports, uncovered positions and population changes
invalidate stale routes and stop travel rather than silently searching again.

The current leg's destination polygon and generation-checked path handle are retained
from planning. The follower reuses the current polygon before locating a new
one, and calculates final-goal distance only when the final leg needs it.
Coverage first tests
both endpoints against the cached current convex polygon; boundary-crossing
segments retain the full spatial/interval fallback. Exact containment does not
relax mesh boundary tolerances.

Scenario following also certifies a small rectangle inside one convex polygon:
all four corners must be covered, preferably extending 60 cm ahead with 2 cm
padding. Any subsequent segment with both endpoints inside that rectangle is
covered, even if steering/crowd sliding changes it. Outside the rectangle, use
the normal coverage check. A covered current position also reuses the certified
polygon. These are geometric proofs, not reduced-frequency optimistic checks.
The existing exact-match step cache still avoids duplicate physical validation;
accepting movement clears that one-step result, while certified regions remain
valid until exit or route invalidation. Reset/replan/release clear the region.

Behavior and scenario loops update gameplay spatial membership, replication
bounds and shooting bounds together when the root or rendered transform changes,
including turns in place. The render notification reuses that bounds update.
Unchanged living actors retain their existing membership. Death/removal/invalid
asset handling and explicit population/rig rebuilds retain their existing
invalidation paths. Stationary locomotion skips unused facing trigonometry;
moving actors retain the original rotation calculation.

Steering also reuses at most 32 static trunk candidates in a padded 3D patch.
Every call still filters the current height/range in original BVH order;
world changes or patch exit refresh it, and dense overflow uses the full BVH.
The path follower rejects obviously distant arrival tests before `hypot`, with
the original calculation retained around arrival/reached boundaries.

The shared crowd keeps exact current occupancy counts in 8 m sectors. When the
walker is alone in its sector, sweeps and steering queries spanning up to two
sectors on each axis check every other touched sector, including the diagonal.
If all are empty, the walker skips the fine grid. Wider queries and occupied
neighborhoods retain the fine-grid solver, ID ties and budget. Counts change
immediately on movement or removal. See the
[route, crowd and pose experiments](benchmarks/zombie-route-efficiency-2026-10-24.txt).

Each scenario route owns a bounded walking-ground cache for a 1 m square patch.
It keeps up to 16 static support candidates across all heights, re-evaluating
triangle coverage and the current height limits on every query. Leaving the
patch or changing collision worlds refreshes it; overflowing patches use the
full BVH. Live props use a [shared Box3D overlap check](SIMULATION_QUERIES.md#capsule-contacts-with-movable-props)
on each query. An empty region skips separate prop, item and vehicle
searches. These caches preserve the existing slope, step, contact and crowd checks.

Movement streams contacts to select the first blocker or deepest blocking
contact, retaining the existing collision predicate and deterministic tie key.
The legacy sorted contact-list API remains for other callers. Each scenario
route also caches up to 64 static triangle and 32 trunk candidates in a padded
3D patch. Reuse requires the complete current query bounds to remain covered;
world replacement or patch exit refreshes it, and overflow uses the full BVH.
The walking query also caches conservative maximum triangle heights clipped to
that patch. If every possible static contact is provably harmless support, it
skips the triangle tests while retaining trunk/live-object work. Height bounds,
body radius, wall padding and float-coordinate margins must prove an upward
normal above the existing support threshold; uncertain patches use exact tests.
The complete contact-list API retains every contact for other callers.
Candidate refresh also certifies
whether the full patch is outside all potential door hinge sweeps. A certified
empty patch skips live door lookup until patch exit/world replacement; patches
near doors query current poses. Live props remain separate. This does not assume
navmesh routes are clear of open doors. Full movement retains ground support,
10 cm movement segments and crowd guards.

Successful ground lowering reuses its exact clear contact query for the
immediately following resolution query with the same skin. It still queries
the supporting height every movement step, including offscreen travelers.
Triangle contacts use a guarded face-interior fast path; edges, vertices and
plane crossings retain the general calculation. See the [contact and ground
experiments](benchmarks/zombie-contact-efficiency-2026-10-24.txt) for validation,
rejected alternatives and measured limits.

Original behavior movement has no navigation argument. Scenario following is
implemented in `zombie_scenario_routes.cpp`, with distant travel isolated in
`zombie_travel.hpp/.cpp`. Both retain shared ground, crowd and locomotion pose
updates. Perception owns the one-way handoff.

### Distant scenario travelers

Beyond 200 horizontal meters from every player, scenario travelers may refresh
steering and a short movement segment at 10 Hz. They return to full movement
within 160 m of any player; the gap prevents rapid switching. With no players,
all scenario travelers qualify. Initial segment durations are staggered by stable
ID. Application steps longer than 50 ms use full movement instead of a large
catch-up update. Ordinary behavior zombies always use their original movement.

Only the expensive segment refresh slows down. The authoritative feet advance
smoothly every frame; rendering, shooting, perception, ragdoll handoff and server
snapshots all use that same current position. Ground height and crowd sweeps
remain current. Every change of position still receives navmesh coverage validation.
These segment refreshes follow the existing path; they never search for a path.

The segment guard uses conservative horizontal wall segments and trunk circles.
Wall segments include the third projected triangle vertex and building padding;
trunks use a swept radius test. Potential door sweeps, nearby live props, unusual
geometry and overflowing candidate patches trigger the existing full solver.
Ground support must remain terrain with the existing slope limit. Drops over
30 cm hand control to full movement so the capsule can clear the lip and
fall. The traveler discards its cached command at takeoff, checks horizontal
navmesh coverage during flight and resumes the same route on landing. A distant
traveler blocked by another zombie can wait at its supported feet or take a
short slide. A slide requires a clear straight sweep from the current feet to
the grounded landing point, including crowd and navmesh coverage. After either
correction, every remaining step of that command checks current scene clearance.
An already stationary traveller first checks whether the crowd still blocks
its next step at its current height. If so, it keeps the same supported position.
A live prop entering the space invokes physical collision. Replacing streamed
geometry invalidates the position's support before it can be reused.
Time spent waiting consumes the steering command's original 100 ms budget.
Sharp height changes outside the certified endpoint envelope, uncertain contacts
and rejected coverage still trigger the short full-physics cooldown. Distant
cooldown movement refreshes navigation/steering
at about 10 Hz, retaining a bounded command between refreshes. Every physical
step checks current scene/crowd contacts, ground support and navmesh coverage.
A rejected cached command refreshes immediately with a frame-sized sample;
float portal recovery may temporarily use the ordinary frame cadence.
World replacement, external feet changes, looking reactions, mode changes and
ordinary-behavior takeover invalidate pending segments.
Navigation reset/replacement also invalidates crowd-adjusted and fallback commands. Commands
expire within 100 ms and cannot catch up distance lost to collisions. A close
representable corner or goal can finish only within the current step's speed
budget. A frame crossing command boundaries retains the complete chord guard.

When a scenario traveler slows to 20 cm/s or less, it starts tracking
horizontal displacement. Moving more than 7.5 cm from that spot clears the
timer. If still slow after 0.75 s (1.5 s during a cached crowd wait), the
traveler checks for a body ahead or a sloping contact at foot height. Brief
shuffles inside that radius no longer restart the wait.

Opposing walkers try the same side relative to their own heading. A traveler
can step 1.35 m aside to pass, or 0.8 m to clear a low edge. It checks mesh
coverage, other bodies, scene collisions and ground support before choosing
a destination. If neither side works it can try backing out diagonally.
It can also sidestep up to 1.6 m past a railing or hold a side around a tree
for up to 3.2 s. A blocked tangent can switch sides once after 0.35 s. The
retry and other sidesteps each expire after 1.6 s.
If a trunk covers a planned turn, steering can aim outside the bend when
both connecting segments have full mesh coverage. The full body, crowd,
ground and mesh guards run on every step. A changed world, path, movement
mode or position cancels the maneuver. The [route recovery
report](benchmarks/zombie-route-recovery-2026-12-10.md) records the cases
and the measurement limits.

The [fallback cadence benchmark](benchmarks/traveler-nav-cadence-2026-11-04.txt)
records the aged CPU gain, route progress and remaining collision differences.
Route completions, stalled travelers and whole-game frame times with a visible
horde are recorded in the [crowd queue benchmark](benchmarks/traveler-crowd-2026-11-19.md).

This is a distant movement approximation. Steering decisions may differ near
trees/corners, and a moving or newly spawned prop can enter a segment before
its next refresh (up to 100 ms). Nearby-player interactions retain full checks.
Ground heights are not replaced by stale samples or interpolated terrain heights.

A zero-length proposed distant segment falls back to ordinary frame-sized
movement instead of caching a stationary wait. When a frame contains several
segment slices, the complete start-to-final chord must also remain covered;
individually covered legs do not prove that chord safe around a corner.
The [route-progress evaluation](benchmarks/zombie-route-progress-2026-10-24.txt)
records these fixes and the rejected cheaper-ground, facing-cache and longer
segment experiments. The retained refresh interval remains 100 ms.

For a viewer comparison using the full movement model everywhere:

```bash
./build/godollo_viewer output/godollo.glb \
  --scenario scenarios/test-horde/scenario.toml --full-scenario-movement
```

The owning C++ layer exposes `setDistantScenarioTravelEnabled(false)` for the
same comparison on a server or test fixture. The [experiment report](benchmarks/zombie-distant-travel-2026-10-24.txt)
records the independently measured navigation/contact changes, rejected
standalone modes, quality limits and selected combined version.

## Server and client boundary

The scenario loader initializes navigation on its `ZombieLayer` in either the
standalone viewer or authoritative server. On a fixed-population retry,
`World` restores the starting positions and restarts the complete sampled
routes. Team-scaled scenarios and campaign encounters generate and plan
their routes at deployment. `World::step()` calls the shared update, including
scenario following when no players are connected. Default shared multiplayer
scene loading does not initialize navigation. For scenarios, the server injects
its authoritative population loader while the scene assembles collision and
asset fingerprints.

The existing build links the NPC library into both client and server, and its
shared headers remain visible to both. This is build coupling: the multiplayer
client applies server snapshots and does not run NPC navigation or avoidance.
No files under `multiplayer/client/` are changed for this integration.

## Scope and cache identity

Trees remain outside the global navmesh and are handled locally. This is the
standalone Detour obstacle-avoidance sampler, not full DetourCrowd, shared group
routes, new NPC-to-NPC avoidance, or runtime obstacle carving. Existing crowd
collision constraints continue to apply. Local avoidance cannot guarantee
escape from a tree cluster that blocks a globally selected corridor.

The mesh records the SHA-256 of its input replay JSON, not the loaded map GLB.
Generated `godollo.navigation.json` and `godollo.navmesh.json` also record the
exact source GLB SHA-256, and `report.json` records navigation provenance.
The runtime reports the cache and replay fingerprints; it cannot infer a map
content match from that header alone. Use the cache published with the map.
Runtime clearance checks reject meshes whose body clearance is too small.
The physical guard remains independent of navmesh coverage; distant travelers
use the swept approximation above.

The existing mesh is planar: buildings and fences are baked obstacles, with
no terrain slope, indoor or moving-door connectivity model. Goals outside the
mesh or in disconnected regions stop safely. Those capabilities require later
navigation work rather than additional Detour sampler settings.

## Validation

`--profile` prints a separate zombie-update breakdown for ground, contacts,
navmesh coverage, Detour steering and spatial updates. See the
[real-map profiling harness](BENCHMARKS.md#real-map-zombie-update-substeps) for
fixed-step runs and instrumentation-overhead controls.

When profiling scenarios, distinguish nearby behavior-pool entries from actors
following scenario routes: travel continues outside player activation range and
camera visibility. On tested integrated hardware, its CPU load also increased GPU
elapsed time for unchanged rendering. Read the [GPU timing caveat](BENCHMARKS.md#interpreting-gpu-time-under-cpu-load)
and linked controlled report before attributing that increase to GPU animation,
additional geometry or per-frame path searches.

Focused tests cover config validation, rejection of geographic/old formats,
world meter axes, safe random spawning, preplanned route storage,
autonomous following without runtime searches,
one-way perception takeover and ordinary behavior isolation. Existing movement,
crowd, server snapshot and client/server checks cover the shared integration. Real-map startup validates loading and route preparation;
movement correctness is checked through focused simulation fixtures.
