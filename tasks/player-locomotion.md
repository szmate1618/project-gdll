# Player locomotion prototype

**Players only.** Every phase applies exclusively to local and remote player
characters, up to [eight per session](../multiplayer/protocol.hpp). This
includes movement, animation, IK, traversal and any future motion matching.
Keep zombie, dog and other NPC movement, navigation and animation unchanged.

## Run the prototype

The standalone OpenGL demo uses the game's [FPSController](../src/fps_controller.hpp)
and collision system. It [blends seven motion clips](../src/player_gaits.cpp)
and applies the [live foot solver](../src/player_locomotion.cpp) to a
[temporary rig](../tools/player_locomotion/mannequin.cpp). A vertex shader
skins the current pose. The [motion library](../assets/player/README.md)
stores joint keys and foot contacts without baking deformed vertices.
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
| P | Start or stop the stairs and jump replay |
| T | Start or stop the directional replay |
| R, Esc | Reset to manual control, exit |

Walk straight ahead to climb three 18 cm steps. The left lane has a ramp,
the right lane has a blocking wall and the platform slopes down at the back.
Pass `--replay` to see a short tap, two turns, a slow stair climb, a jog,
a sprint, a stop and a jump in a 12-second loop. Pass `--directions` to see
side steps in both directions, a backward diagonal, backpedaling, a reversal
into a curving run and a turn in place. The second loop also lasts 12 seconds.
Use `--no-contacts` to hide markers. Add `--record 720` to run either loop
in a hidden window and stream 720 PPM frames at 60 fps to stdout.

## Current approach

The demo uses an [ALS-style approach](https://github.com/Sixze/ALS-Refactored)
with synchronized clips. [Epic's Game Animation Sample (GASP)](https://dev.epicgames.com/documentation/unreal-engine/game-animation-sample-project-in-unreal-engine)
uses motion matching, which needs a collection of recorded movements to search.
Keep that option open by separating pose selection from foot placement.

### Live animation for players

One `PlayerGaits` library serves all player instances. Each `PlayerLocomotion`
instance tracks speed, stride phase, idle time and world-space foot locks.
The demo bypasses the [crowd animation loader](../src/animated_model.cpp).

- Smooth the measured horizontal speed and blend idle, walk, jog and sprint
  at 0, 1.15, 3 and 6 m/s respectively. Idle runs on its own clock. Moving
  clips share a phase that tracks the next predicted touchdown. Limit phase
  corrections during acceleration so the arms keep swinging smoothly.
- Blend local rotations and pelvis sway on the CPU. Apply ankle lift and
  toe pitch during swing, then solve the legs against the course. Send one
  palette to the GPU. The controller supplies all root travel.
- Adapt the existing forward clips to the measured direction of travel in
  the chest's frame. Blend toward the opposite half-cycle for backpedaling
  so the arms oppose the legs. Retain the ankle timing for each foot.
  Shorten lift and spread the arms slightly for a sideways shuffle.
- Start a strafe with the leading foot. Keep one foot planted during a slow
  shuffle. Widen the landing stance and shorten the time between steps as
  lateral speed grows. Angle the feet into diagonals by up to 36° while the
  chest follows the view. Limit inward knee twist and separate overlapping
  swing paths during pivots. Recheck floor support if this changes a landing.
- Ease the chest around turns, including across ±180°. Lean in response to
  acceleration, braking and changes of travel direction. Shift the pelvis
  over the supporting leg during a stationary turn.
- Follow upward velocity with the takeoff clip and loop the airborne pose
  during descent. Use a short floor probe to extend the legs before impact.
  Replant the feet when the controller lands and blend the landing into
  the current gait. Small drops get less arm movement and knee compression.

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
running and jumping at 30, 60 and 120 Hz. They check loop and gait transitions,
arm swing, contact timing, planted feet, segment lengths, controller paths,
standing and running landings, small drops and independent state for eight players.
Directional checks cover foot order and clearance in strafes and reversals,
backward arm swing, diagonal hip alignment, sprint pivots, leaning into curves
and angle wraparound.

### After the feet feel right

1. **Prepare the production rig.** Replace the preview weights with an authored
   rig on the 650-vertex `Human+LowPoly1.fbx` and retarget clips to its skeleton.
   Keep source files private and encrypt only the derived character in the
   ordinary asset ZIP. Keep the contact markers when adapting the clips.
2. **Compare dedicated clips.** Use the directional replay to compare authored
   strafes, backpedals and hard pivots with the current procedural adjustments.
   Pay attention to arm timing when a reversal puts both feet down in quick
   succession. Keep the existing physical upper body and first-person camera
   independent of leg adjustments.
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
