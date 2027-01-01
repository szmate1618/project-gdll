# Player locomotion

**Players only.** Every phase applies exclusively to local and remote player
characters, up to [eight per session](../multiplayer/protocol.hpp). This
includes movement, animation, IK, traversal and motion matching.
Keep zombie, dog and other NPC movement, navigation and animation unchanged.

## Player animation and traversal

- [x] Match [diagonal starts, stops and changes of direction](../tools/player_locomotion/diagonals.py)
  at walking and running speeds, including playback from 20 Hz snapshots.
- [x] Blend dedicated [crouch and prone clips](../tools/player_locomotion/postures.py)
  with live hand and foot placement.
- [x] Add hands-free hurdles, one-handed vaults, [ledge catches, drops and pull-ups](#ledge-grabs).
  Replay the same paths in the demo, client prediction and server simulation.
- [ ] Let players crouch on the near side of a [windowsill](../src/player_vault.cpp)
  when the exit is already blocked. Check the climb onto the sill and the
  crouched pose separately from the path out. A wall 10 cm beyond the window
  should block only the exit if the player fits. Refuse entry if the player
  would intersect the frame, a swinging leaf or the wall.
  - Press **S** to back out or **W** to continue once the exit clears.
    Keep clear crossings uninterrupted.
  - [Test](../tests/test_player_traversal.cpp) both directions, a sill too
    shallow to crouch on, and an obstruction that moves away while the player
    waits. Check that [multiplayer playback](../multiplayer/tests/test_replication.cpp)
    preserves the crouch and the chosen exit.
- [ ] **Tentative** — Evaluate fully automatic centering for window climbs.
  If the player starts a climb too far off-center for the current 12 cm
  assist, move them smoothly to the center of the clear opening. Only do
  this if both the sideways movement and the climb are unobstructed.
- [x] Adapt the [soles and body](../src/player_terrain.cpp) to curbs, uneven ground and steep grades.
- [x] Coordinate both hands, shoulders, spine, hips and knees with [full-body IK](../src/player_body_ik.cpp).
- [ ] Restore spinal flexion in the player ragdoll. The [physical pose](../src/player_fall_pose.cpp)
  currently drives both [spine and chest bones](../src/player_rig.cpp) from one rigid torso.
  Evaluate separate torso bodies or a skeletal blend so the back rounds during
  the fetal tuck without pushing the head forward. Check hand placement at the
  head and smooth uncurling mid-roll in first person and multiplayer playback.
- [ ] Prevent neck stretching in the [player ragdoll](../src/player_fall_pose.cpp).
  Check for separation at the head joint during [rolls and wall impacts](../tests/test_player_fall.cpp).
  When releasing X, distribute the bend across the neck and head as in
  [normal locomotion](../src/player_rig.cpp), even when the joint stays connected.
- [x] Inspect [clips, match costs, trajectories and foot targets](#inspect-a-step) in the demo.
- [x] Smooth [remote playback](#packet-loss-and-corrections) through packet loss and corrections.

## Turns and stairs

- [x] Match 45°, 90° and 180° [turns in place](../tools/player_locomotion/turns.py)
  to the requested angle. Mirror the turn to open with the leading foot.
  Reassess the angle when both feet are down and interrupt for travel.
- [x] Draw individual [steps](../src/stair_geometry.cpp) on streamed indoor
  staircases. Keep the ramp for movement, camera height and navigation.
- [x] Fit the [footfalls](../src/player_ground.cpp) to the same treads,
  clear the next riser and hold planted feet while adjusting the pelvis
  and knees. Ordinary ramps still use their surface normals.
- [x] Test both directions, interrupted turns, walking and running on stairs,
  diagonal approaches, stopping and turning mid-flight, crossing landings,
  and remote corrections inside a generated house.

## Run the prototype

The separate [punch study](../tools/player_locomotion/punch/README.md)
compares three mouse layouts with first-person and full-body views side by side.
The viewer and multiplayer use layout 1. Equip Punch, then left click for
a straight or hold the right button and drag sideways for a hook or up for
an uppercut. A downward drag cancels the gesture. Hold **B** to guard.

The standalone OpenGL demo uses the game's [FPSController](../src/fps_controller.hpp)
and collision system. It [blends 38 motion clips](../src/player_gaits.cpp)
and applies the [live foot solver](../src/player_locomotion.cpp) to a
[shared player rig](../src/player_rig.cpp). A vertex shader
skins the current pose. The [motion library](../assets/player/README.md)
stores joint keys and foot contacts without baking deformed vertices.
It requires the [viewer build dependencies](../docs/VIEWER.md#configure-build-and-run)
and an accessible display. It needs no generated map.

```bash
cmake -S . -B build
cmake --build build -j4 --target player_locomotion_demo test_player_locomotion test_player_adaptation test_player_vault
ctest --test-dir build -R '^viewer_player_(locomotion|adaptation|vault)$' --output-on-failure
./build/player_locomotion_demo
```

By default the demo uses a built-in articulated figure. For a local preview
with the detailed [CGTrader mannequin](https://www.cgtrader.com/free-3d-models/character/man/low-poly-human-14e42a91-2872-4de6-93f7-b83aef1e7bf3),
use the original 650-vertex FBX and Python 3 with the `cryptography` package.
The [launcher](../tools/player_locomotion/preview.py)
checks the exact file because the joint locations and skin weights are specific
to that mesh. It prepares the encrypted rig and key in a private temporary
directory under `build/` and removes both on exit. Keep the FBX, temporary
override and development key out of Git and game archives.

```bash
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx"
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx" --curves --no-contacts
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx" --transitions --no-contacts
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx" --interruptions --no-contacts
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx" --turns --no-contacts
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx" --stairs --no-contacts
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx" --stops --no-contacts
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx" --stances --no-contacts
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx" --vault --no-contacts
python3 tools/player_locomotion/preview.py "$HOME/Downloads/Human+LowPoly1.fbx" --traversal --no-contacts
```

| Control | Action |
| --- | --- |
| WASD, left Alt, left Shift | Move, slow down, run |
| Left Ctrl, C | Hold to crouch, toggle prone |
| Q/E, up/down arrows, G | Lean, look up/down, hold to preview a two-handed reach |
| Left drag or left/right arrow | Turn the player |
| Right drag, scroll wheel | Orbit independently, zoom |
| Shift + W | Run straight at a low barrier to vault automatically |
| Space | Jump, vault a low barrier or climb onto a platform while moving forward |
| Shift + W + Space | Catch a higher ledge |
| Space while hanging | Pull up after releasing the original jump |
| A / D while hanging | Move left or right along the ledge |
| S + Space while hanging | Jump away from the wall |
| S or Left Ctrl while hanging | Let go and fall |
| F | Toggle knee and contact markers. Teal marks planted feet. Orange marks landing targets or wrist targets. |
| F3 | Show or hide the animation inspector |
| F4, F5 | Pause or resume, advance one simulation tick and stay paused |
| P | Start or stop the stairs and jump replay |
| T | Start or stop the directional replay |
| Y | Start or stop the figure-eight replay |
| U | Start or stop the starts, stops and directional cuts replay |
| K | Start or stop the diagonal transitions replay |
| I | Start or stop the interrupted sprint, cut and reversals replay |
| O | Start or stop the turn-in-place replay |
| J | Start or stop the indoor staircase replay |
| M | Start or stop the acceleration and braking replay |
| V | Start or stop the stance and upper-body replay |
| B | Start or stop the low vault replay |
| N | Start or stop the running vault and platform climb replay |
| L | Start or stop the hurdle, speed vault and ledge replay |
| H | Start or stop the curb, cross slope and steep hill replay |
| Z | Start or stop the two-handed parcel carry |
| R, Esc | Reset to manual control, exit |

Walk straight ahead to climb three 18 cm steps. The left lane has a ramp,
the right lane has a blocking wall and the platform slopes down at the back.
Pass `--replay` to see a short tap, two turns, a slow stair climb, a jog,
a sprint, a stop and a jump in a 12-second loop. Pass `--directions` to see
slow side steps, a fast shuffle with a reversal, a backward diagonal,
backpedaling, a forward sprint, a 155° running turn and a turn in place.
Pass `--curves` for two loops in opposite directions, a diagonal step,
a sidestep and a retreat. Add `--blend-only` to any demo run to disable
motion matching and compare the same inputs with the original clip blend.
Pass `--transitions` for forward and lateral starts, walking and sprint
stops, a cut to the right at a walk and a cut to the left at a sprint.
Pass `--diagonals` for diagonal starts and stops in both directions, a
45° cut and a switch between diagonals at walking and running speeds.
Pass `--interruptions` to resume a sprint halfway through braking, cancel
a side cut, switch between running forward and backward, then change
directions repeatedly in a shuffle. Add `--no-inertia` to compare the
same inputs with motion matching and its normal crossfades alone.
Pass `--turns` for 45°, 90° and 180° turns, continuous rotation and
two turns interrupted by walking and sprinting. Pass `--stairs` to climb
a flight 18 m left of spawn, stop halfway up, turn on the landing and
descend. The 12 treads use the same generator as indoor stairs.
Pass `--stops` to see a 100 ms tap, a slow walk, walking and sprint stops,
a reversal and a stop while holding forward against a wall.
Pass `--stances` to see a crouch walk, two-handed reach, prone transition,
crawl, turn, lean and recovery to standing.
Pass `--terrain` to cross 17 cm curbs, pause on a 16° bank, then climb and
descend a 35° hill. Pass `--carry` for a low reach, lift, sideways carry
and release. The parcel follows a scripted path between two tables. Its
two moving grip frames drive the same rig as remote in-game interactions.
Pass `--ledge` for a 48 cm hurdle, a one-handed vault over 66 cm, then a
drop and a second catch with a pull-up onto a 2.10 m platform, 18 m right
of spawn. These loops last 12 seconds. Pass `--vault` for a 5.5-second run over
the 76 cm and 90 cm barriers in the outer lane, 12 m to the right of spawn.
Pass `--traversal` for a six-second run over an 86 cm barrier followed by
a climb onto a 1.45 m platform, 12 m to the left of spawn. The script sends
one jump press, at the platform. Use `--no-contacts` to hide markers. Add
`--record 360` for the traversal loop, `--record 330` for the vault loop or
`--record 720` for a longer loop to stream PPM frames at 60 fps from a
hidden window to stdout.

### Inspect a step

```bash
./build/player_locomotion_demo --diagonals --debug --no-contacts
```

Press **F3** during any replay or in manual mode to toggle the
[inspector](../tools/player_locomotion/debug_overlay.cpp). Press **F4**
to pause and right-drag to orbit the frozen pose. **F5** advances a single
controller tick at 120 Hz. **F4** resumes. The overlay appears in recorded
frames. **F** toggles the separate 3D knee and contact markers.

- During an upright search, the panel names the winning reference cycles
  and zero-based sample within the 24-frame track. A slash separates speed
  blends and a plus joins forward or backward travel with a sidestep.
  The line beneath shows an active transition and any mirroring, or the
  current speed and stride phase. The selected reference contributes to
  the final blend alongside the base gait and procedural adjustments.
- Each bar shows a share of the winning score. Lower totals win. The path,
  pose, phase and track-switch costs come from the last search, updated at
  10 Hz. When search is inactive the panel clears the scores and shows the
  current motion instead.
- Teal and amber traces compare predicted and selected root travel 160 and
  360 ms ahead in the live facing frame. Blue marks the left foot and pink
  marks the right. A filled centre means planted. A line connects the moving
  sole to its landing target.

## Try the rig in multiplayer

Build with graphics and multiplayer enabled. The full model is built in.

```bash
cmake -S . -B build -DGD_VIEWER=ON -DGD_MULTIPLAYER=ON
cmake --build build -j4 --target godollo_client godollo_server test_remote_locomotion test_player_playback test_players_render
ctest --test-dir build -R '^multiplayer_(player_playback|remote_locomotion)$' --output-on-failure
./build/multiplayer/test_players_render build/players
```

The last command checks the prepared model on an OpenGL display and saves
`build/players-rig.ppm`, `build/players-rig-moving.ppm`,
`build/players-rig-stances.ppm`, `build/players-rig-seats.ppm` and matching
`build/players-fists-*.ppm` and `build/players-remote-*.ppm` punch views.
Compare the injured walkers on either side of the healthy walker in
`build/players-limp-*.ppm`. The `injured`, `block`, `break` and `restored`
views show the [arm reactions](../docs/VIEWER.md#injury-animations). Without
a screenshot argument the same model is tested without saving images.
Join a [multiplayer session](../multiplayer/README.md) to see other players move.
The same model supplies first-person Punch arms in both the client and
standalone viewer. Weapons and object handling use [articulated hands](../src/hand_geometry.cpp)
that adapt to each grip.

- The preparation tool verifies the source hash, normalizes the model to
  1.8 m, binds the original edge loops and mirrors the joint weights across X.
  [Nineteen moving joints](../src/player_rig.hpp) cover the pelvis, spine,
  chest, neck, head, collars, arms, hands, legs and feet. Slot zero is reserved
  for static test geometry. The GPU reads up to four influences per vertex.
- Each [remote player](../multiplayer/client/remote_locomotion.cpp) gets its
  own gait and foot locks. [Snapshots](../multiplayer/client/snapshots.cpp)
  interpolate view and body yaw independently on the short arc, along with
  pitch, posture, lean, jump velocity, physical arms and feet. A stalled
  presentation clock freezes the gait while seats and hands can still follow
  their moving objects. Large corrections, long gaps, departures, reconnects,
  mission restarts and seat changes discard stale contacts.
- [Protocol 103](../multiplayer/protocol.hpp) carries the run-up, current
  traversal, optional grip, punch confirmation, guard and intermediate arm
  positions, along with per-arm injury and guard-break weights. Rebuild both client and server. An empty
  hand costs no grip bytes. A held prop adds a one-byte kind, a point in metres
  and, for replicated bodies, a stable ID. A grip editor with no body adds
  only the kind. Joint matrices and model data stay on the client.
- The [renderer](../multiplayer/client/players.cpp) projects the six existing
  painted surfaces in the bind pose and maps the front face stamp onto the head.
  Flat artwork can stretch or show seams on limbs. Living remote players use
  the rig on foot and in valid seats. Death and unavailable seats fall back
  to the original renderer. The [closed fists](../src/player_fists.cpp)
  attach to the same wrist seam in both views. The original open hands
  remain available for carrying, crawling and climbing. The local client
  [previews the strike](../multiplayer/client/punch_prediction.cpp) pending
  the server's contact and recovery poses.
- A grounded punch turns the pelvis and shoulders according to the solved
  hand extension. The [balance solver](../src/player_body_ik.cpp) shifts
  the hips, bends the knees and keeps each ankle at its gait target. The
  transfer decreases at running speed and releases in the air or on a vault.

### Packet loss and corrections

[Player playback](../multiplayer/client/player_playback.cpp) reads the same
confirmed 20 Hz snapshots as the world. The player clock normally trails the
newest packet by six server ticks (100 ms) at receipt. Late packets can
stretch the final 50 ms of confirmed travel over about 100 ms. If no packet
arrives, the body stops at its last confirmed position. A burst spends only
the elapsed render time, with up to 15% catch-up while the history remains
continuous. The rig advances by the same amount as the displayed root.
Local prediction and the other world objects keep their existing clocks.

A short symmetric average rounds changes in horizontal velocity over
adjacent grounded samples, up to 50 ms on each side. It preserves constant
travel and limits the adjustment to 10 cm. Physical arms move with the
body, while world grips and stair heights keep their own coordinates.
The filter never crosses a teleport, departure, death, jump, vault or seat
change. Gaps over 250 ms discard the missing segment. A late packet cannot
change a previously displayed endpoint, and a hard correction can replant
both feet even if the animation clock is stopped.

### Player model and packaging

The [converter](../tools/player_locomotion/prepare.py) packs the vertex and
index bytes into separate planes and compresses them with Zstandard. CMake
embeds `assets/player/skin.gdp` in the viewer and multiplayer client. The
[loader](../src/player_skin.cpp) reconstructs the triangles in memory. This
discourages casual extraction, but a running game still has readable geometry.
The client package carries the motion library, seat fits and credits. It
needs no separate model, asset ZIP or key for the character.

To regenerate the embedded data from the original mesh, run

```bash
.venv/bin/python tools/player_locomotion/prepare.py "$HOME/Downloads/Human+LowPoly1.fbx" --pack assets/player/skin.gdp
```

Without `--pack` the converter still creates an optional AES-256-GCM
override in `build/multiplayer/assets/player/human.gdr` and keeps its key
under `build/private-player/human.key`. The development build finds that key
automatically. To test the override in an asset ZIP, pass `--player-rig` and
the path to `human.gdr` to the asset packager, then set `GD_PLAYER_RIG_KEY`
to the matching key file's path on the test machine. Missing or invalid
overrides fall back to the embedded model.

## Current approach

The demo and remote players combine synchronized clips with a small
[motion matcher](../src/player_motion_matching.cpp) for upright travel.
The matcher selects poses and the step planner owns ground contacts.
The first-person camera, controller and network protocol are independent
of pose selection.

### Motion matching

The [clip library](../assets/player/README.md) builds a shared search
index when it loads. It samples 24 poses on each of 40 reference paths.
These paths use the existing walks, runs, shuffles and backpedals at
several speeds, plus mirrored, diagonal and curved variants. The in-place
keys contain no horizontal foot tracks. The index reconstructs these on
level ground with the live stride timing, then estimates foot and hip
velocities from neighbouring poses. It stores features in memory. There
is no additional animation download or precomputed mesh data.

Each player searches at 10 Hz on the presentation clock. The query compares
both feet, support state and hip velocity in the player's facing frame.
It also predicts displacement and facing 160 and 360 ms ahead from measured
travel, acceleration and turn rate. The search favours continuing the
current path and rejects frames far from the live stride phase.

The selected pose blends in over 100 ms. Its phase adjustment fades at
touchdown. Curved paths lead with the shoulders and bank into the turn.
The continuous blend retains at least 20% influence in this layer and
takes over near idle.

Brief changes can happen between the 10 Hz searches. On each upright
update the [transition sampler](../src/player_gaits.cpp) checks for a
sharp change in travel. It compares speed and direction at entry and
one key ahead against seven [straight and lateral transitions](../tools/player_locomotion/transitions.py),
ten [diagonal transitions](../tools/player_locomotion/diagonals.py)
and their mirrors. It favours a matching support foot and allows starts
only on the first step out of rest. A 45° and a 90° cut can begin
with the same braking motion. The matcher keeps the entry phase and selects
the diagonal exit once forward speed settles while lateral speed increases.
Switching between diagonals has its own cut. Reversals still use the pivot.

The selected transition shifts the hips and shoulders and changes arm
swing. It plays once, retaining the stride's ankle timing. Its influence
fades if the actual path or loaded foot diverges from the reference,
including on a short tap. Arm rotation is limited before pivot, reach
and grip adjustments.
Stance changes, jumps, traversal and landings keep their dedicated layers.
Resetting a player discards the previous match and movement history.

### Inertialization

The demo and remote players [smooth interrupted motion](../src/player_inertialization.cpp)
after matching, braking, pivoting and leaning. Each player tracks pelvis
sway and the rotations of the hips, chest, head, upper arms and forearms
in a common frame aligned with the body. This keeps a shoulder correction
from also rotating a forearm that was already moving smoothly.

A sharp change in a joint's velocity during a transition starts a short
correction. The same check stays active for 160 ms after the movement
change to cover the end of a crossfade and gaps between snapshots.
Large pose jumps are handled directly. The correction carries the
displayed pose and velocity into the incoming movement. Pelvis sway
settles in 100 ms and joint rotations settle in 160 ms.
An interruption during this interval starts from
the current result, including its remaining momentum.

The step planner keeps its stride clock, ankle motion and foot locks.
Leg IK, look and hand targets still apply to the resulting body pose.
Leaving upright locomotion, jumping, traversing, landing and resetting
the player clear the history. No extra animation files or packets are needed.

### Live animation for players

One `PlayerGaits` library serves all player instances. Each `PlayerLocomotion`
instance tracks speed, stride phase, idle time and world-space foot locks.
The demo bypasses the [crowd animation loader](../src/animated_model.cpp).

- Smooth the measured horizontal speed and blend idle, walk, jog and sprint
  at 0, 1.15, 3 and 6 m/s respectively. Idle runs on its own clock. Moving
  clips share a phase that tracks the next predicted touchdown. Limit phase
  corrections during acceleration so the arms keep swinging smoothly.
- On an upright start, shift weight onto the supporting foot and shorten
  the first swing. Scale foot lift and toe pitch with the distance to the
  landing on level ground. Keep the extra clearance on stairs.
- Estimate time to rest from the change in measured speed. During braking,
  shorten the remaining swing and limit its target to the predicted stop.
  Ease off the correction just before touchdown to avoid pulling a foot
  backwards at the last moment. Bend the knees and spread the arms for
  balance, then bring the trailing foot in. Use the same wall probe for
  the predicted target and toe clearance. These adjustments use only
  solved positions and leave the controller and camera unchanged.
- Blend local rotations and pelvis sway on the CPU. Apply ankle lift and
  toe pitch during swing, then solve the legs against the course. Send one
  palette to the GPU. The controller supplies all root travel.
- Blend [side steps, shuffles and backward strides](../tools/player_locomotion/directions.py)
  with the forward cycles using measured travel relative to the chest.
  Fade from slow to fast directional steps between 1.15 and 3.5 m/s.
  Mirror the side steps with a half-cycle offset for rightward travel.
  Keep the idle pose independent of the last direction.
- Compare world-space travel with the recent approach to detect a sharp
  reversal while moving upright. Load the supporting leg, dip the hips and turn
  the shoulders for a 0.4-second pivot. Let the arms follow through into
  the next stride. Keep the ankle timing and foot locks throughout.
- Start a strafe with the leading foot. Keep one foot planted during a slow
  shuffle. Widen the landing stance and shorten the time between steps as
  lateral speed grows. Angle the feet into diagonals by up to 36° while the
  chest follows the view. Limit inward knee twist and separate overlapping
  swing paths during pivots. Recheck floor support if this changes a landing.
- Ease the chest around turns, including across ±180°. Lean in response to
  acceleration, braking and changes of travel direction. Shift the pelvis
  over the supporting leg during a stationary turn. A 35° twist starts
  the turn. Use a short prediction for continuous input and the actual
  requested angle for a snap. Play two, four or six alternating swings.
  Synchronize the body keys to each swing and close the turn within 5°.
  Starting to walk or run hands control back to the moving stride.
- Follow upward velocity with the takeoff clip and loop the airborne pose
  during descent. Use a short floor probe to extend the legs before impact.
  Replant the feet when the controller lands and blend the landing into
  the current gait. Small drops get less arm movement and knee compression.

### Crouch, crawl and upper-body poses

The [posture layer](../src/player_posture.cpp) uses the controller's continuous
posture (0 standing, 1 crouched, 2 prone). It follows partial transitions,
reversals and blocked rises. The movement controller owns timing and clearance.

- Blend the crouched breathing, forward, backward and sideways cycles on
  the current stride phase. Mirror lateral steps with a half-cycle shift
  to preserve the planted foot. Keep the hip setback relative to the chest.
- Lower the hands and stagger the legs into prone. The controller's anchor
  stays near the head. Blend prone breathing into a crawl with opposite
  arm and knee recovery. One cycle covers 84 cm of travel. Turning advances
  the stroke as the body sweeps around the head. Probe under the pelvis, wrists and
  ankles on the local slope. Keep upright step targets separate for recovery.
- Distribute view rotation over chest, neck and head. In prone, the chest
  stays supported as the head follows the view. Apply lean at the current eye height.
- For a [world-space reach](../src/player_body_ik.cpp), resolve the palm
  orientations and wrist targets together. Six bounded passes share excess
  reach between the collars, chest, spine and pelvis. Hips can shift up to
  6.5 cm horizontally and lower up to 16 cm, subject to both leg lengths.
  Re-bend the knees around the original ankles and counter-rotate the head
  to preserve the gaze. Continue through the unsupported part of a running
  stride. Ease out on jumps and into prone, and leave climbing and seated
  poses to their own support constraints.
- Solve both arms using the model's bone lengths. The existing physical hand
  and forearm snapshots drive palm targets and elbow directions. Each arm
  can leave ground support independently. Unreachable targets stop at full
  extension. The model has rigid hands with no individual finger joints.
- For a [physical grab](../src/object_interaction.cpp), the left palm follows
  the grab point in the displayed box or ground item's local frame. A centre
  grab uses the first authored item grip when available or the near face of
  a box. The palms face the box surface. The right hand follows the closest
  point on the box, turning around corners as the box moves.
  A grab within 4 cm of an [authored grip](../src/inventory/item.hpp) follows
  its rotation while keeping the actual grab point. For a two-handed carry,
  put the left grip first and the right grip second in the item definition.
  The in-game grip editor still saves one grip per item.
  The local +Y axis points along the fingers and +Z into the object.
  The right hand engages on a primary grab when the contacts are more than
  11.5 cm apart. It returns to ground support during a crawl.
  Props without a replicated body, including individual canopy panels, use
  a buffered world point. The hand inventory, grip editor and missing bodies
  fall back to a general reach.
- [Seated poses](../src/player_seated.cpp) use the configured seat eye,
  [per-vehicle floor and rim estimates](../assets/player/README.md#vehicle-seat-fits)
  and the predicted chassis rotation, including pitch and roll. Passengers
  rest their palms face down above their thighs. The driver turns both hands
  with the front axle directions. Tire spin has no effect. The driver looks
  around mainly with the head and leans up to 12° sideways in the seat to
  keep both hands on the rim. The camera and steering controls are unchanged.

### Low vaults

Run upright toward a low barrier with **Shift + W**. After a metre of
uninterrupted forward travel above the configured walking speed, the
[controller](../src/player_vault.cpp) can vault automatically within 85 cm.
Release Shift before that range to stop against cover. Actual travel after
collision counts, so running in place against a wall cannot build a run-up.
For a manual vault, move forward and press **Space** within 1.2 m.
The approach can turn up to 25° toward the face without changing the view.
An ordinary step covers 30 cm. Moving upright and forward raises that
limit to 45 cm when the legs can support it. The eye eases up as the foot
plants. A jump press has 120 ms of grace after leaving support and can
queue for up to 150 ms before landing.

A barrier with opposing faces needs a level top 14–65 cm deep. The
[collision query](../src/collision_world.cpp) finds the upper edge of
single-sheet fences and guardrails at each palm, including on slopes.
The landing must support the feet within 18 cm of the starting height.
The controller checks the changing body shape along the route, then checks
each advance against live colliders. A new blocker interrupts the move.
The player falls from the last clear position.

Up to 1 m, the limit is ballistic jump rise plus 30 cm. Below 65 cm the
player hurdles. From 65 cm to below 72 cm one hand braces and the legs
swing past the other side. Higher barriers take both hands when available.
The player retains up to 80 percent of approach speed when continuing
forward. Above 1 m a deliberate jump can straddle a wall up to 1.55 m or
climb a chain-link fence up to 2 m.

### Platform climbs

Move forward upright and press **Space** within 1.2 m of a higher platform.
The controller checks that the top connects to the front face, supports both
palms and extends roughly a metre back with room to stand. The platform must
rise at least 55 cm. The upper limit is the player's current jump rise plus
85 cm, capped at 1.55 m. Running alone never initiates a platform climb.

The rig shortens the last stride, pulls up, lifts the knees over the lip
and stands 60 cm back from the edge. For a movable prop or parked bonnet,
the landing is 39 cm back. The controller checks the actual supporting
surfaces, including the uppermost box in a stack. Props must weigh at
least 10 kg and move slower than 0.35 m/s at the contact. Losing a moving
support during a climb releases the grip.

Window climbs use the folded pose from covered truck boarding. Breaking a
pane removes its half of the center strip. When both leaves are open or
broken, the controller projects the remaining edges onto the sill and treats
the space between them as one opening. A closed broken leaf raises the sill
by the height of its bottom rail. For both single and paired windows, the
controller requires a span of at least 55 cm and narrows the default 60 cm
torso box to 50 cm during a window climb. When starting against the sill,
the player eases back just enough to keep the corners of the folded torso
clear of the bottom rail.

The player takes the straightest route first. If the route or exit is
blocked, the controller tries nearby lines within 12 cm to either side.
Each attempt checks the full movement against the frame, sill, moving
leaves and other obstacles, including room to stand on the far side.
A nearby, stable floor lets the player lower onto it. Over a drop, steep
ground or uneven footing, the crossing ends at sill height and ordinary
gravity, collision and landing damage take over.
A new obstruction pauses the climb with the torso tucked inside the
frame. Holding **S** retraces the route.

[Passage assistance](../src/player_passage.cpp) ducks
under low beams, turns the shoulders between two walls and pushes outward
on hinged doors during a run. Only the server and standalone simulation
apply those additional impulses.

### Ledge grabs

Within 1.2 m of a platform above 1.55 m, hold **Shift + W** and press
**Space**. Reach is the current ballistic rise plus 1.53 m, capped at
2.25 m. Steering toward a nearby edge during ascent or early descent can
also catch it. A side approach reaches with the near hand.

Use **A / D** to move along a supported ledge. Release **Space** and press
it again to pull up. If the route is now blocked, the player can retry.
Press **S** or **Ctrl** to drop, or **S + Space** to jump away. A short
delay prevents immediately catching the same edge again. Hanging drains
stamina. Equipment, fatigue, muscle mass and injuries affect reach and
timing. A usable arm can take over from an injured one.

The first-person renderer draws the rig's arms and legs during traversal,
keeps the wrist targets in world space and lowers the weapon before hand
contact. The view direction stays under mouse control. Remote playback
uses the same hand supports and foot targets.

Prediction and authority each find a path from movement input and their
own scene. Protocol 115 checkpoints include jump timing, run-up, arm
impairment, surface, grip, effort, approach speed and the three route
points. A hang pauses at one quarter progress. Remote playback interpolates
the route points during a shimmy. Reconciliation can restore a hang, resume
a pull-up or cancel a prediction.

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
  the surface.
- On [uneven ground](../src/player_terrain.cpp), check the ankle and both
  corners of the heel and toe. Fit a plane across continuous grades and
  lift the sole clear of convex seams. Back away from a curb face, raise
  the toes before crossing and lower the heel after clearing the edge.
  A short loss of capsule contact can retain a planted foot when the next
  floor remains within a step. Use the filtered grade to shorten the stride,
  shift weight uphill and tilt the hips across a bank. The controller and
  camera still follow the original collision surface.
- On [indoor flights](../docs/FLOORPLANS.md#stair-treads), confirm the
  expected ramp under the target before using a horizontal tread. Adjust
  cadence to the speed along the flight. Aim for one tread at slow speed
  and allow longer strides at a run. Project the shoe onto the uphill axis
  so the toes clear the next riser in both travel directions and turns.
  Lift before travelling uphill and reach forward before lowering the
  heel downhill. Recheck support through touchdown.

The [regression tests](../tests/test_player_locomotion.cpp) cover short taps,
mirrored turns, interrupted turns, a walk into a wall, stair ascent and descent, slopes,
running and jumping at 30, 60 and 120 Hz. They check loop and gait transitions,
arm swing, contact timing, planted feet, segment lengths, controller paths,
standing and running landings, small drops and independent state for eight players.
The [terrain and carry tests](../tests/test_player_adaptation.cpp) check
all four skinned sole corners, locked feet, grip position and rotation,
leg lengths, gaze and release at all three rates. A separate sprint
checks both hands while neither foot is planted.
The stair replay compares skinned toe and heel positions with the actual
render mesh and checks that controller and eye paths match a second
controller. [Remote playback](../multiplayer/tests/test_remote_locomotion.cpp)
also covers a rotated house, a paused animation clock, corrections and
a player beneath the staircase.
Directional checks cover mirrored contacts, foot order and clearance in
strafes and reversals, backward arm swing, diagonal hip alignment, leaning
into curves and angle wraparound. The demo and tests share the same
[directional and braking replays](../tools/player_locomotion/course.cpp) to
check wrist speed, pivot timing, first contact, stopping distance and
recovery. Separate trials vary the release time near touchdown. The
transition replay checks clip order, mirroring, arm speed and return
to idle. It also checks playback at 30, 60, 120 and 144 Hz with root
positions interpolated between 20 Hz snapshots.
The interruption replay compares the sharpest change in arm swing
with smoothing enabled and disabled. It checks planted contacts and
return to steady running and idle. Separate checks cover equivalent
quaternion signs, repeated interruptions, varying frame times and resets.
Posture checks include a partial reversal, a diagonal
lean against a wall, alternating crawl reaches, a ramp and prone turns.
The [packet loss replay](../multiplayer/tests/test_player_playback.cpp)
runs at 30, 60, 120 and 144 Hz. It drops two consecutive updates, delivers
three in one frame, holds through a longer outage, rejects a stale packet
and exercises corrections, mission restart and reconnect.
[Remote playback tests](../multiplayer/tests/test_remote_locomotion.cpp) cover
pauses during braking, position corrections during a pivot, independent hand targets,
reach limits, stale contacts, mixed stances, rotating two-hand grips and
box corners. They check rim and floor contact through steering, looking
and leaning, along with seat swaps and same-frame exits.
[Traversal tests](../tests/test_player_vault.cpp) check run-up, stopping at
cover, route clearance, interruption, replay, landing, hanging, blocked
pull-ups, retries and drops. [Additional fixtures](../tests/test_player_traversal.cpp)
cover jump timing, fence ends, one-handed catches, shimmying, movable
supports, narrow gaps, doors and windows. The
[multiplayer tests](../multiplayer/tests/test_multiplayer.cpp) also exercise
delayed acknowledgement and a blocked landing known only to the server.

### Comparing pose selection

The [CPU benchmark](../tests/benchmark_player_locomotion.cpp) feeds the same
120 Hz controller samples to three modes. It reports the median time per
update for eight players across nine runs, maximum movement of a planted
sole between updates, time from first motion to first touchdown and peak
wrist acceleration relative to the moving root. The wrist measurement uses
the skinned joint positions. Timing excludes the controller, index
construction, skinning and drawing.

```bash
cmake --build build -j4 --target benchmark_player_locomotion
./build/benchmark_player_locomotion
```

Compare `matched_no_inertia` and `matched` on the `interruptions` rows for
the I replay. The `blended` run also disables the stride search and the
17 transition clips. On the `turns` rows it keeps the same footfall
timing and uses the procedural weight shift instead of the turn keys.
