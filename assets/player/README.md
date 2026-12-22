# Player model, locomotion clips and seated poses

The viewer and multiplayer client include the full
[Low Poly Human](https://www.cgtrader.com/free-3d-models/character/man/low-poly-human-14e42a91-2872-4de6-93f7-b83aef1e7bf3)
from CGTrader. The game uses a custom skeleton and skin weights. The build
embeds the encoded mesh in the executable. Players need no separate model
file, key or installation step. Keep the original FBX and development keys
out of source control and packages.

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
| `wheelCenter` | Driver's steering wheel centre in seat-eye coordinates |
| `wheelRadius` | Distance to the centreline of the rim |
| `tiltDegrees` | Angle of the rim from vertical, with the top tilted away |

The [seated pose solver](../../src/player_seated.cpp) places the palms on
the outside of a 3 cm thick rim. The [playback test](../../multiplayer/tests/test_remote_locomotion.cpp)
sweeps steering, gaze and lean for each vehicle. Run it after adjusting a
fit or adding a vehicle. A missing file or unknown type uses the generic
wheel and an estimated floor. These settings affect only the player rig.
They add no geometry to the imported cars.
