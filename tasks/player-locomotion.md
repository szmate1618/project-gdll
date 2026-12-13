# Player locomotion prototype

**Players only.** Every phase applies exclusively to local and remote player
characters, up to [eight per session](../multiplayer/protocol.hpp). This
includes movement, animation, IK, traversal and any future motion matching.
Keep zombie, dog and other NPC movement, navigation and animation unchanged.

## Run the prototype

The standalone OpenGL demo uses the game's [FPSController](../src/fps_controller.hpp)
and collision system. The [live foot solver](../src/player_locomotion.cpp)
feeds a [temporary procedural rig](../tools/player_locomotion/mannequin.cpp)
and a skinning shader. The demo has no recorded clips or baked vertex frames.
It requires the [viewer build dependencies](../docs/VIEWER.md#configure-build-and-run)
and an accessible display. It needs no generated map.

```bash
cmake -S . -B build
cmake --build build -j4 --target player_locomotion_demo test_player_locomotion
ctest --test-dir build -R '^viewer_player_locomotion$' --output-on-failure
./build/player_locomotion_demo
```

By default the demo uses a built-in articulated figure. For a private preview
with the detailed [CGTrader mannequin](https://www.cgtrader.com/free-3d-models/character/man/low-poly-human-14e42a91-2872-4de6-93f7-b83aef1e7bf3),
use the original 650-vertex FBX. The [launcher](../tools/player_locomotion/preview.py)
checks the exact file because the joint locations and skin weights are specific
to that mesh. It converts the model locally into a private temporary directory
under `build/` and removes the conversion on exit. Keep all source and converted
models out of Git and public archives.

```bash
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx"
```

| Control | Action |
| --- | --- |
| WASD, left Ctrl, left Shift | Move, slow down, run |
| Left drag or left/right arrow | Turn the player |
| Right drag, scroll wheel | Orbit independently, zoom |
| Space | Jump |
| F | Toggle knee and foot markers. Teal marks planted feet and orange marks predicted landings. |
| P | Start or stop the scripted replay |
| R, Esc | Reset to manual control, exit |

Walk straight ahead to climb three 18 cm steps. The left lane has a ramp,
the right lane has a blocking wall and the platform slopes down at the back.
Pass `--replay` to start the 12-second loop or `--no-contacts` to hide markers.
For a reproducible capture, `--record 720` runs the replay in a hidden window
and streams 720 PPM frames at 60 fps to stdout.

## Next stages

Use an [ALS-style approach](https://github.com/Sixze/ALS-Refactored) to blend
a small set of synchronized clips. [Epic's Game Animation Sample (GASP)](https://dev.epicgames.com/documentation/unreal-engine/game-animation-sample-project-in-unreal-engine)
uses motion matching, which needs a collection of recorded movements to search.
Keep that option open by separating pose selection from foot placement.

### Live animation for players

The current [animation loader](../src/animated_model.cpp) precomputes bone matrices and
deformed vertices for every frame. Bypass that baking step for players.

- Share one mesh, skeleton and library of joint keyframes across all players
  using the mannequin. Store contact markers alongside the clips.
- Each client tracks gait phase, active clips, blend weights and planted
  feet per player. Sample only the active clips, blend local joint transforms
  and solve IK on the CPU. Send the resulting joint matrices to the vertex
  shader to deform the shared mesh. Reuse that pose across render passes.
- Test one and eight players with independent turns and foot contacts.
  Verify that adding players only adds per-player state and pose buffers,
  and that CPU pose evaluation runs once per visible player per frame.

### Requirements for the foot solver

- Use actual horizontal travel after collision to advance the gait. Input can
  anticipate a step, but holding forward against a wall should leave feet still.
  For a short tap, take one short step and settle the trailing foot.
- Keep each supporting foot fixed in world space. Lift the other in an arc to
  its predicted landing. While stationary, let the torso follow small changes
  in view yaw. When the twist grows uncomfortable, step around with alternating
  feet. Use separate start and stop thresholds to avoid twitching.
- Probe near the expected sole with [walkingGroundAt](../src/collision_world.hpp).
  Bound the height search to avoid picking another storey. Adjust the visible
  pelvis within reach, solve each hip–knee–ankle chain and align the sole to
  the surface. [House stair flights](../src/house_layout_geometry.cpp) use ramps,
  so they provide continuous slopes. Discrete footfalls need tread heights.

The [regression tests](../tests/test_player_locomotion.cpp) cover short taps,
a stationary 90° turn, a walk into a wall, stair ascent and descent, slopes,
running and jumping at 30 and 120 Hz. They check planted feet, segment lengths,
controller paths and independent state for eight players.

### After the feet feel right

1. **Prepare the production rig.** Replace the preview weights with an authored
   rig on the 650-vertex `Human+LowPoly1.fbx` and retarget clips to its skeleton.
   Keep source files private and encrypt only the derived character in the
   ordinary asset ZIP. Prepare idle, walk, jog and run clips with left/right
   contact markers. The controller defaults to 3 and 6 m/s, so tune clips
   against measured speed. A jog can cover the fast end of walking.
2. **Blend the body.** Match clips by supporting foot and stride phase, blend by
   speed and direction, then apply the foot solver. Add strafing, backward
   travel and airborne poses. Keep the existing physical upper body and
   first-person camera independent of leg adjustments.
3. **Try remote players.** Feed [interpolated movement](../multiplayer/client/snapshots.cpp)
   to one animation state per visible [player](../multiplayer/client/players.cpp).
   Smooth yaw across wraparound and clear foot locks on teleports or seat
   changes. Preserve existing appearances and unsupported poses as fallbacks.
   No bone streaming or new network messages are needed for this trial.
4. **Treat vaults as gameplay.** Keep [ordinary steps](../src/character_step.hpp)
   up to the configured 30 cm. For taller obstacles check approach, height,
   depth, headroom, path clearance and landing support. Validate the move
   on the server, predict it locally and fit animation to the approved path.
   Test one low vault before adding automatic triggers or climbing.

### When to try motion matching

If starts, stops and reversals still look canned once we have varied clips,
compare the baseline against a small pose search on the same recorded inputs.
Index foot positions and velocities, hip velocity and future path and facing.
Query with the current pose and predicted trajectory. Keep the same controller,
contact solver and renderer. Compare foot drift, response time and CPU cost.
