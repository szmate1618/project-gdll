# Player model, locomotion clips and seated poses

The viewer and multiplayer client include the full
[Low Poly Human](https://www.cgtrader.com/free-3d-models/character/man/low-poly-human-14e42a91-2872-4de6-93f7-b83aef1e7bf3)
from CGTrader. The game uses a custom skeleton and skin weights. The build
embeds the encoded mesh in the executable. Players need no separate model
file, key or installation step. Keep the original FBX and development keys
out of source control and packages.

## Player clothing

The character editor offers six slots under **Characters → Clothes**. The
editable style list lives in `assets/player/clothing/styles.inc` in the
source checkout. Each row gives the permanent save ID, slot, existing fitted
pattern, print number, display name, type, part labels and default RGB colors.
Two optional fields select the zero-based sleeve dye for first-person grips
and a fitted pad pattern. A padded item equips its base layer and pads in one
slot. Its third color controls both the pads and trim.
To add another colorway, copy a row, choose a new unique ID, name and colors,
and rebuild the client. Keep IDs and channel ordering stable across releases.
The editor, live operators and ragdolls share the shirt prints and dye rules
in `multiplayer/client/character_fabric.glsl`. Prints use bind-pose coordinates.
The build embeds styles and geometry. Players only need the packaged client,
which saves equipped items and dyes under `userdata/characters/current/`.

### Viewer and development defaults

The default is a pair of work gloves. Choose a development outfit with a
comma-separated list of patterns, using at most one item per row. An omitted
slot shows the player's skin or paint, including bare hands if you omit gloves.

| Slot | Item names |
| --- | --- |
| Gloves | `work`, `leather`, `tactical`, `gardening`, `rubber`, `winter`, `fingerless` |
| Shirt | `tshirt`, `longsleeve` |
| Bottoms | `underwear`, `shorts`, `jeans`, `trousers` |
| Feet | `socks` |
| Face | `balaclava` |
| Hat | `baseballcap`, `reversedcap`, `watchcap`, `tophat`, `beanie`, `beret`, `fedora` |
| Knees | `kneepads` |
| Elbows | `elbowpads` |

Preview the full model with the locomotion demo. Orbit with the right mouse
button and zoom with the wheel. Hold **G** to reach or press **Z** to carry
a parcel. The original `--gloves` option is shorthand for `--outfit work`.
Use `--portrait` to follow the head closely. You can wear a hat alone or
over a balaclava. The navy watch cap has a folded cuff. The beanie has a
taller, unrolled crown.

```bash
./build/player_locomotion_demo --outfit tshirt,shorts,socks,gardening --no-contacts
./build/player_locomotion_demo --outfit longsleeve,jeans,socks,winter,balaclava --no-contacts
./build/player_locomotion_demo --outfit reversedcap,tshirt --portrait --no-contacts
./build/player_locomotion_demo --outfit watchcap,balaclava,longsleeve --portrait --no-contacts
```

Set `GD_PLAYER_OUTFIT` before starting the viewer or multiplayer client.
For example, run this in the same shell you use to launch the game.

```bash
export GD_PLAYER_OUTFIT=baseballcap,fingerless,tshirt,trousers,socks,kneepads,elbowpads
```

Use `unset GD_PLAYER_OUTFIT` to restore the default. An unknown item or
conflicting selection prints a warning and restores work gloves in the game.
The demo rejects an invalid list. This setting applies to the viewer, remote
players rendered on this client and first-person play without a saved character.
The selected character takes precedence for your own arms, fists and grips.
Hats appear on full-body models only. Clothing remains local and cosmetic.

### Generate the patterns

Edit [wardrobe.toml](wardrobe.toml) for cut heights, fabric clearance and RGB
colors. [work_gloves.toml](work_gloves.toml) controls the work glove palette,
the simpler two-color styles, thickness (0.5–3 mm) and shared cuff (34–65 mm).
Regenerate after editing either file or changing `skin.gdp`. From the
repository root with the [project Python dependencies](../../requirements.txt)
installed, run

```bash
.venv/bin/python tools/player_locomotion/clothing.py
.venv/bin/python -m unittest discover -s tests -p test_player_clothing.py -v
cmake --build build -j4 --target player_locomotion_demo godollo_viewer
```

For multiplayer, rebuild `godollo_client` as well. Keep both generated headers
[wardrobe.hpp](wardrobe.hpp) and [work_gloves.hpp](work_gloves.hpp) with their
patterns. They compile into the game, so regular C++ builds and installed
clients need no extra Python packages. For scratch output, use `--output
build/work_gloves.hpp`. The generator writes `wardrobe.hpp` beside it. Use
`--wardrobe`, `--pattern` and `--skin` for alternative inputs.

The [body generator](../../tools/player_locomotion/wardrobe.py) separates
arms and head by joint weights, cuts shared edges at the hems and eye slot,
and assigns coverage to each triangle. The [fitter](../../src/player_clothing.cpp)
moves the shared points outward, interpolates the bone weights at each cut,
and replaces the covered surface. Pads cover sleeves and trousers, and trousers
cover sock tops. Each triangle has one visible material. The fitted clothes
follow the player's animation without a cloth simulation.

The [hat generator](../../tools/player_locomotion/headwear.py) stacks
sixteen-sided ovals around the scalp. It rotates the baseball cap half a
turn for `reversedcap`. The two orientations share one palette in the
`[hats]` section of [wardrobe.toml](wardrobe.toml). The fitter attaches
each hat to the head joint so it follows the player's gaze.

The [glove generator](../../tools/player_locomotion/clothing.py) cuts each
hand and traces its wrist. The [rig](../../src/player_fists.cpp) connects
both hand poses to one cuff. [First-person grips](../../src/hand_geometry.cpp)
sweep the generated palm and finger sections along the live weapon and prop
contacts. An incompatible control-point order leaves the original rig bare.

## Animation sources

The [demo and multiplayer renderer](../../tasks/player-locomotion.md) load `locomotion.json`.
Seven clips come from the [Quaternius Universal Animation Library](https://quaternius.com/packs/universalanimationlibrary.html)
in the [KinemIQ v1.0 GLB release](https://github.com/Kinemiq/free-game-animations/releases/tag/v1.0).
The [release licence](https://github.com/Kinemiq/free-game-animations#licence)
identifies that motion as [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).
Five [directional clips](../../tools/player_locomotion/directions.py),
seven [starts, stops and cuts](../../tools/player_locomotion/transitions.py),
ten [diagonal transitions](../../tools/player_locomotion/diagonals.py),
three [turns in place](../../tools/player_locomotion/turns.py)
and six [crouch and prone cycles](../../tools/player_locomotion/postures.py)
were hand-keyed for this project's player rig.
The CC0 motion licence applies to the source clips. The character mesh
is a separate asset.

## Reproduce the joint tracks

Both use the checked-in JSON directly. To regenerate it, download
`KinemIQ_Free_Animations_CC0_GLB.zip` from the linked release. Use the
[project Python dependencies](../../requirements.txt) and run from the project root.

```bash
.venv/bin/python tools/player_locomotion/retarget.py "$HOME/Downloads/KinemIQ_Free_Animations_CC0_GLB.zip"
```

The [converter](../../tools/player_locomotion/retarget.py) checks the ZIP's
SHA-256 before reading the seven motion files. It evaluates the source joint
hierarchy at the original 30 Hz, removes root travel, filters arm reversals
and combines the upper spine tracks into one chest rotation. The runtime
shares this rotation between the spine and chest. The converter omits the
repeated closing key of loops and preserves both endpoints of takeoff and
landing. The converter also builds the original tracks from joint angles in
degrees and offsets in centimetres. No model file or Blender installation is needed.

| Motion | Source clip | Keys | Right foot contact (zero-based) |
| --- | --- | ---: | ---: |
| Idle | `Idle_relaxed` | 75 | — |
| Walk | `Walk_forwards` | 39 | 20 |
| Jog | `Run_jog_forwards` | 26 | 13 |
| Run | `Run_sprint` | 19 | 10 |
| Takeoff | `Jump_take_off` | 38 | — |
| Air | `Jump_in_the_air` | 75 | — |
| Landing | `Jump_landing` | 38 | — |
| Left side step | Original `sideStep` | 8 | 4 |
| Left shuffle | Original `shuffle` | 8 | 4 |
| Backward walk | Original `backStep` | 8 | 4 |
| Backward run | Original `backRun` | 8 | 4 |
| Pivot over the left leg | Original `pivot` | 6 | — |
| Crouched breathing | Original `crouchIdle` | 4 | — |
| Crouched walk | Original `crouchWalk` | 8 | 4 |
| Crouched backstep | Original `crouchBack` | 8 | 4 |
| Crouched sidestep | Original `crouchSide` | 8 | 4 |
| Prone breathing | Original `proneIdle` | 4 | — |
| Crawl | Original `crawl` | 8 | — |

The 17 transitions and three turns play once. The player can mirror each clip to match
the direction of travel or the foot supporting the first step.

| Motion | Track | Keys | Duration |
| --- | --- | ---: | ---: |
| Forward start | `start` | 7 | 360 ms |
| Side step from rest | `sideStart` | 7 | 360 ms |
| Walking stop | `stop` | 7 | 360 ms |
| Sprint stop | `sprintStop` | 8 | 560 ms |
| Side stop | `sideStop` | 6 | 400 ms |
| Right-angle cut at a walk | `cut` | 7 | 420 ms |
| Right-angle cut at a sprint | `sprintCut` | 9 | 640 ms |
| Diagonal start | `diagonalStart` | 7 | 360 ms |
| Retreat from rest | `backDiagonalStart` | 7 | 360 ms |
| Diagonal walking stop | `diagonalStop` | 7 | 360 ms |
| Diagonal sprint stop | `diagonalSprintStop` | 9 | 560 ms |
| Backward diagonal walking stop | `backDiagonalStop` | 7 | 360 ms |
| Backward diagonal sprint stop | `backDiagonalSprintStop` | 9 | 560 ms |
| Forward into a diagonal at a walk | `diagonalCut` | 7 | 420 ms |
| Forward into a diagonal at a sprint | `diagonalSprintCut` | 9 | 640 ms |
| Switch diagonals at a walk | `crossCut` | 7 | 420 ms |
| Switch diagonals at a sprint | `sprintCrossCut` | 9 | 640 ms |
| 45° right turn | `turn45` | 5 | 360 ms |
| 90° right turn | `turn90` | 9 | 600 ms |
| 180° right turn | `turn180` | 13 | 810 ms |

## File format

Version 6 adds ten diagonal entries to `transitions` and six low cycles at
the top level. Crouch uses the standing stride clock. In the two breathing
loops and the crawl, `rightStrike` marks the midpoint of the cycle. Lateral
pelvis displacement and ankle lift time the crawl reach and recovery.
Versions 3–5 keep their procedural crouch and crawl.

Version 5 adds three turn tracks at the top level. Each even-numbered
key, starting at zero, has both feet down. The intervening keys mark
mid-swing, starting with the right foot. Turn tracks have a null
`rightStrike`. The loader accepts versions 3 and 4 and uses procedural
turns when the tracks are absent.

Version 4 adds a `transitions` object to the version 3 library. Each entry
has a `path` array with one row per key. A row stores forward and rightward
velocity in metres per second, followed by a support mask (0 for neither
foot, 1 for left, 2 for right, 3 for both). The rows span the full duration
at equal intervals. These clips have a null `rightStrike` and preserve
the underlying stride's ankle motion. Version 3 still loads without them.

Each clip stores `duration` in seconds, `rightStrike` and an array of
`keys`. Each stride cycle
starts with left foot contact and marks the right foot contact. The
[runtime sampler](../../src/player_gaits.cpp) maps the contacts to phases 0
and 0.5 so both sides stay in sync when blending different cycles. It mirrors
the side step and shuffle with a half-cycle offset for rightward travel.
It mirrors the pivot to load the right leg and keeps both ankle tracks from
the underlying stride.

Each key uses 34 numbers in rig space (+Y up, +Z forward, +X left).

| Indices | Values |
| --- | --- |
| 0–1 | Lateral and vertical pelvis offsets in metres |
| 2–13 | Parent-local rotations for pelvis, chest and head (xyzw) |
| 14–29 | Upper arm and forearm rotations, first left then right (xyzw) |
| 30–33 | Ankle lift in metres and toe-down pitch in radians for each foot, left first |

The foot solver owns ground contact and horizontal placement. It uses lift
and pitch for swing and flight and solves the knee and hip on the live pose.
Jump clips share the source rig's 10 cm resting ankle height so the airborne
loop retains the offset of each foot above the ground.

## Vehicle seat fits

[seats.json](seats.json) contains visual estimates for the [vehicle types](../../vehicles/README.md).
Use the vehicle TOML filename without its extension as the key. Each position
is relative to the seat eye in metres, with +X right, +Y up and −Z forward.

| Field | Meaning |
| --- | --- |
| `floorDepth` | Vertical distance down to the footwell floor for occupants |
| `ankleReach` | Maximum forward distance to the ankles, leaving space for shoes at the firewall (default 0.615 m) |
| `wheelCenter` | Driver's steering wheel centre in seat-eye coordinates |
| `wheelRadius` | Distance to the centreline of the rim |
| `tiltDegrees` | Angle of the rim from vertical, with the top tilted away |

The [seated pose solver](../../src/player_seated.cpp) bends the knees to reach
the floor and places the palms against the outside of a 3 cm thick rim.
The [wheel transform](../../src/vehicle_seat_fit.hpp) uses the average direction
of the two front axles in chassis coordinates. The wheel and both grips turn
together up to about 52° in either direction. The [simple interiors](../vehicles/README.md#simple-interiors)
use the same fit for the rendered wheel and floor. The front cushions and
rear bench sit 85 cm below each row's eye anchor at the back of the pad.
The imported passenger car interiors follow the fitted shell. The player's
standing height and limb lengths stay fixed. The driver's visible neck turn
and tilt leave room for the headrest. Leaning toward the driver's door eases
off as the head turns toward the glass. These pose limits leave the camera
and aim unchanged. The [playback test](../../multiplayer/tests/test_remote_locomotion.cpp)
sweeps steering, gaze and lean for each vehicle. Run it after adjusting a
fit or adding a vehicle. A missing file or unknown type uses the generic
wheel and an estimated floor.
