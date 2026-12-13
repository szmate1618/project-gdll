# Player locomotion clips

The [demo and multiplayer renderer](../../tasks/player-locomotion.md) load `locomotion.json`.
It contains motion from the [Quaternius Universal Animation Library](https://quaternius.com/packs/universalanimationlibrary.html)
in the [KinemIQ v1.0 GLB release](https://github.com/Kinemiq/free-game-animations/releases/tag/v1.0).
The [release licence](https://github.com/Kinemiq/free-game-animations#licence)
identifies the motion as [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).
The file contains no character mesh, skin weights or textures. Keep the
separately licensed CGTrader model outside the repository and public packages.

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
landing. No model file or Blender installation is needed.

| Motion | Source clip | Keys | Right foot contact (zero-based) |
| --- | --- | ---: | ---: |
| Idle | `Idle_relaxed` | 75 | — |
| Walk | `Walk_forwards` | 39 | 20 |
| Jog | `Run_jog_forwards` | 26 | 13 |
| Run | `Run_sprint` | 19 | 10 |
| Takeoff | `Jump_take_off` | 38 | — |
| Air | `Jump_in_the_air` | 75 | — |
| Landing | `Jump_landing` | 38 | — |

## File format

Version 2 adds the three jump clips. Each clip stores `duration` in seconds,
`rightStrike` and an array of `keys`. Only walk, jog and run have contact
markers. These cycles start with left foot contact. The
[runtime sampler](../../src/player_gaits.cpp) maps the contacts to phases 0
and 0.5 so both sides stay in sync when blending different cycles.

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
