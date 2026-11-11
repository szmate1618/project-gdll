# Racing scenarios

Single Player and Host Game share the **Racing** category. Choose an installed
course from `scenarios/racing/`, or **Random race**. Random races take an unsigned
32-bit numeric seed, a generator (**Default**), a car, and a lap count from
1 to 1,000. Every player receives their own car of the selected type. Installed
courses supply car/lap defaults, which the menu can override without editing the
file. Drivers start seated and in third person; **Alt** changes the camera and
**Enter** retains the usual vehicle exit/entry behavior.

The default generator uses the launcher's current GLB level. It finds a circuit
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
`level`, and a `[race]` table. Versions 4–6 retain their existing behavior. The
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
