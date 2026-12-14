# Punch controls on the player rig

**The game uses layout 1.** A left click starts a straight punch immediately. Holding
the right button selects a gesture, so normal clicks don't have to wait for the game to
decide whether you're dragging. Layout 2 is the closest to the existing axe gesture.

## Run the study

From the repository root with the viewer [build dependencies](../../../docs/VIEWER.md)
installed, run

```bash
cmake -S . -B build -DGD_VIEWER=ON
cmake --build build -j4 --target player_punch_demo
./build/player_punch_demo
```

The demo uses the [private model](../../../tasks/player-locomotion.md#private-model-and-packaging)
when the encrypted skin and key are both present in this build. Otherwise it
uses the built-in mannequin. The left panel shows the whole player and the right
panel shows the arms from the same pose. Teal marks the left hand and orange
marks the right. Use **1–3** to switch, **Space** for half speed and **Esc** to quit.

| Key | Straight | Side arc or rising punch | Trade-off |
| --- | --- | --- | --- |
| 1 | Press left, alternating hands | Drag right mouse button sideways or up | Immediate response. Requires the right button while unarmed. |
| 2 | Tap left, fires on release | Drag left mouse button sideways or up | Leaves the right button free. Holding left to aim can accidentally choose an arc. |
| 3 | Tap the button for the desired hand, fires on release | Drag with that button | Explicit hand choice. Uses both buttons and needs per-hand readiness checks. |

In layouts 1 and 2, dragging right selects a left-hand arc, dragging left selects a
right-hand arc, and dragging up uses the next hand. A downward gesture cancels an
uncommitted drag. The preview uses 12 pixels of fresh travel and accepts one action per
press. Releasing rearms input. It discards presses during the half-second recovery. These
settings are provisional.

Run `./build/player_punch_demo --check` to check the gestures without opening
a window. To record the scripted comparison at half speed, run

```bash
./build/player_punch_demo --record 1080 | ffmpeg -f image2pipe -framerate 60 -c:v ppm -i - -pix_fmt yuv420p build/punch-controls.mp4
```

## What the model can do

The [preview](motion.cpp) generates the poses on the existing skeleton
without extra animation downloads. It uses temporary closed gloves because
the [rig](../../../src/player_rig.hpp) has no finger joints. The live game
uses the physical body and closed hands described below.

The [timing check](timing.cpp) plays one straight punch per hand in a stationary
empty scene at 60 Hz. It sends every third tick through the snapshot codec with
all three possible starting offsets and compares equal timestamps. The peak
fist-centre error fell from 8.4 cm with linear interpolation to 0.70 mm with
[intermediate positions](../../../multiplayer/server/punch_history.hpp).
This measures sampling error in a lossless replay. The [playback test](../../../multiplayer/tests/test_player_playback.cpp)
also checks both hooks, the uppercut, recovery, planted feet and a dropped snapshot.

With multiplayer enabled, reproduce the measurement with

```bash
cmake -S . -B build -DGD_MULTIPLAYER=ON -DGD_VIEWER=ON
cmake --build build -j4 --target player_punch_timing
./build/multiplayer/player_punch_timing
```

## Live game

The [viewer](../../../src/main.cpp) and [multiplayer client](../../../multiplayer/client/session.cpp)
support the hybrid layout. [Gesture recognition](../../../src/player_punch.hpp)
starts with a fresh right press and picks a direction after 12 pixels of net
travel. Rightward travel selects the left hook, leftward the right hook, up
an uppercut and down a cancellation. A fresh left click throws a straight.
The [physical body](../../../src/player_body.cpp) checks whether the selected
hand has recovered and steers each strike toward the aim point. The
[server](../../../multiplayer/server/world.cpp) decides all contacts and hits.
Hold **B** to raise both hands while grounded. [Combat rules](../../../src/player_fighting.hpp)
charge stamina for accepted punches and successful frontal blocks.

Both views use [closed fists](../../../src/player_fists.cpp) attached to
the [prepared model](../../../tasks/player-locomotion.md#try-the-rig-in-multiplayer).
[First person](../../../src/player_body_renderer.cpp) brings the guard into
view and follows the solved hand through extension. The [local preview](../../../multiplayer/client/punch_prediction.cpp)
starts as the command goes out and blends to the server's reply. Other players
use the usual buffered poses. Run `test_players_render` with a screenshot path
to compare the two cameras on the same simulated strike.
