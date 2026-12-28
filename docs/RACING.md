# Racing scenarios

Single Player and Host Game share the **Racing** category. Choose an installed
course from `scenarios/racing/`, or **Random race**. Random races take an unsigned
32-bit numeric seed, a generator (**Default** or **In-town**), a car, and a lap count from
1 to 1,000. Every player receives their own car of the selected type. Installed
courses supply car/lap defaults, which the menu can override without editing the
file. Drivers start in third person with driving controls active. **Alt** changes
the camera. **Enter** stops or starts driving while keeping the seat.
[Open the door and walk out](VIEWER.md#prototype-vehicles) to leave the car.

**Default** creates a fresh landscape and racing circuit from the seed. It is
selected initially and generates its own terrain and track for the race.
The level is a 1 km square park with seeded rolling terrain and a closed Bézier
circuit. A horizontal plane halfway between the terrain's minimum and maximum
heights intersects the rendered terrain triangles. Twenty seeded random control
points are sampled across those contour segments, weighted by segment length.
Nearest-neighbor ordering and 2-opt improve their closed tour, then a Bézier
curve is fitted and checked for self-crossings and road/shoulder clearance.
The road gets a smoothed elevation profile and level cross-sections. Its
supported starting grid can follow a curved approach;
each car gets its own position and local forward heading.
The server generates the landscape once and sends the final height grid and
course samples, finish line, ordered checkpoints, and starting grid to every
joining player, together with the generator version,
seed, car, lap count, and player count. Clients reconstruct the native level
from those samples before the ordinary content fingerprint handshake. Late
joins receive the same original world, independently of the cars' current poses.

Version 6 uses the supplied JavaScript `createTerrainNoise` function with its
original default options and the selected seed. It evaluates hashed
eight-gradient noise in double precision, with
quintic interpolation, `tanh` remapping, two domain-warp fields, six rotated
fractal octaves, and a smooth ridge blend. The default landscape scale is 250 m
and its height multiplier is 60 m. Warp seeds, offsets, octave seed construction,
rotation order, and the epsilon-smoothed ridge formula follow the original.
The [original source and reference samples](../tests/reference/terrain-noise/)
check the raw evaluator against JavaScript within 1e-8 m, including the original
65 × 65 grid, other seeds, and negative, off-grid and boundary coordinates.
Reference generation uses Node; normal C++ checks use the committed samples.
Floating-point contraction and fast-math reassociation are disabled for this
evaluator. The host's math library may still affect its last few bits; all
players share the host's canonical samples rather than evaluating noise locally.
Each terrain sample is the original function's output rounded to 1/1024 m.
Only the road is graded: its elevation is smoothed along the closed circuit
with a 20 m Gaussian and climbs/descents are limited to 8%. Both road edges
share the centerline elevation at each cross-section, removing sideways tilt.
Two-meter shoulders join the asphalt to the original terrain with local cuts
and embankments. The mountains outside that corridor retain their original
triangle geometry; the landscape is never broadly smoothed or flattened.

The canonical payload contains 201 × 201 signed 32-bit samples of this untouched
height field, in Z-major order, spanning X/Z from -500 to +500 m in 5 m steps.
Coordinates use integer 1/1024 m units. Course heights contain the authority's
smoothed road profile, initially sampled from the raw terrain triangles.
Reconstruction uses that profile to grade only the road/shoulder corridor.
The payload includes the road centerline and width plus authority-computed
finish/checkpoint endpoints and every starting position and yaw. The height
grid alone takes 161,604 bytes; limits of 1,536 course points, 64 checkpoints,
and eight starts keep the full transfer within the 256 KiB reliable message
budget. The server
retains this payload for discovery, including late joins. Receivers validate
counts, coordinates, and nondegenerate course geometry before construction;
missing terrain is an error rather than a request to regenerate it locally.

Mesh construction uses integer geometry before creating rendering buffers.
The terrain triangles outside the road/shoulder corridor stay in place; clipped
boundary triangles and shoulder strips connect them to the graded ribbon.
The terrain mesh includes the road's collision surface. A matching asphalt
ribbon is lifted by 4/1024 m for rendering. Its surface is also painted
into the generated terrain imagery used by the minimap. Imagery samples the
received height grid too, so clients never evaluate the analytic noise function.
The complete resulting geometry, materials, imagery, and race metadata remain
covered by the content fingerprint. Fog placement uses this level's local
starting elevation rather than the town's height datum.

**In-town** uses the launcher's current GLB level. It finds a circuit
in the level's rendered road geometry, checks ground support and vehicle
clearance, and lays out eight starting slots. Identical level geometry, seed,
car, and algorithm produce the same course. Maps without a suitable circuit
report an error. Generating a race keeps its definition in memory.

Installed definitions may be either `scenarios/racing/NAME.toml` or
`scenarios/racing/NAME/scenario.toml`. The bundled
[town circuit](../scenarios/racing/town-circuit/scenario.toml) targets the prepared
Gödöllő map. Coordinates in an authored course must match its specified level.

## Version 7 TOML

Races extend the ordinary zombie/dog scenario format with `version = 7`, a
`level`, and a `[race]` table. Version 8 supports the same race fields and
[independent zombie groups](ZOMBIE_NAVIGATION_RUNTIME.md#independent-zombie-groups-version-8). The
level is a portable relative GLB path in the installed content/project root,
for example `output/godollo.glb` or `levels/circuit.glb`. Absolute paths and `..`
are rejected. Joining clients resolve that level locally before loading assets;
the ordinary content fingerprint still has to match. Levels are not downloaded
by the game. Content packs include installed race definitions, their referenced
levels, and validated prepared companions.

All positions are runtime **X east / Z south meters**. Ground heights come from
the loaded level's collision surface. Yaw uses the player convention: `0` east,
`90` south, `180` west, and `-90` north.

```toml
version = 7
seed = 42
level = "output/godollo.glb"

[race]
vehicle = "toyota_corolla_1999" # A vehicles/*.toml filename stem.
laps = 3
start_finish = [[0, 8], [0, -8]]
checkpoints = [
    [[50, 8], [50, -8]],
    [[108, -50], [92, -50]],
    [[50, -108], [50, -92]],
    [[-8, -50], [8, -50]],
]

[[race.starts]]
position = [-6, 0]
yaw = 0

[[race.starts]]
position = [-13, 0]
yaw = 0
```

The coordinates above illustrate the format; author them against the intended
level. Supply one `[[race.starts]]` entry per supported player, from one to
eight. Entries have stable grid order. Starts require clear, supported car
footprints and must leave enough room for the chosen vehicle. Joining players
take a free starting slot; disconnecting releases it for later players.

Each line is `[[x1,z1],[x2,z2]]`. Endpoint order defines forward travel: a car
must cross from the negative to the positive side of
`cross(endpoint2 - endpoint1, position - endpoint1)`. Reverse crossings do not
count. Checkpoints are ordered; crossing every checkpoint and then the finish
line completes one lap. The initial departure over the finish does not award a
lap. The server tracks progress while a player drives their assigned car and
shows lap, next checkpoint, elapsed time, and completion in the HUD.
Small violet (`#b58ae6`) circles mark checkpoint centers on the map and minimap.
They keep a fixed screen size as the map zooms; checkpoints outside the visible
area are hidden. The host sends the marker positions during session discovery,
including for authored courses and late joins.

## Zombies and dogs

The normal `[zombies.NAME]` and `[dogs.NAME]` tables can be added unchanged to
the same version-7 file, including their ordinary seeds, rectangles, movement,
and density images. For example:

```toml
[zombies.spectators]
count = 20
movement = "idle"
spawn = [30, 20, 60, 35]

[dogs.roadsides]
count = 4
spawn = [80, 15, 100, 30]
```

A race may omit both populations, producing no outdoor zombies or dogs.
Traveling zombies still require the chosen level's prepared `.navmesh`.
Density image paths remain relative to the scenario TOML. Birds are a session
option; ordinary scenario files have no authored bird table, and racing adds
none. See [normal scenario definitions](ZOMBIE_NAVIGATION_RUNTIME.md) for the
shared population fields.
