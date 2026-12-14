# Punch controls on the player rig

**Try layout 1 first.** A left click starts the familiar straight punch immediately. Holding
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

The [preview](motion.cpp) generates the poses on the existing skeleton without extra
animation downloads. It uses temporary closed gloves because the
[rig](../../../src/player_rig.hpp) has a rigid hand on each side and no finger joints. A
matching closed-hand mesh would let bare fists use the same animation. First person displays
only the arms and gloves.

[Remote players](../../../multiplayer/client/remote_locomotion.cpp) already get palm and
elbow targets from the physical body. [First person](../../../src/player_body_renderer.cpp)
still draws the physical parts. The multiplayer
[client](../../../multiplayer/client/session.cpp) uses the confirmed arm pose with a
predicted eye position. That can delay visible movement after a click.

The [timing check](timing.cpp) played one existing straight punch per hand in a stationary,
empty scene at 60 Hz. It sampled every third tick with all three possible starting offsets
and compared equal timestamps. The rig's palm tracked the interpolated fist center to within
1 mm. The interpolated 20 Hz path differed from the original motion by up to 8.4 cm between
updates. This isolates sampling error. Live network delay, collisions and the new gesture
animations were outside this test.

With multiplayer enabled, reproduce the measurement with

```bash
cmake -S . -B build -DGD_MULTIPLAYER=ON -DGD_VIEWER=ON
cmake --build build -j4 --target player_punch_timing
./build/multiplayer/player_punch_timing
```

## Suggested implementation order

1. Replace the first-person boxes for the existing straight punch with skinned arms. Keep
   the existing fallback if the skin is unavailable. Use the same hand targets in both views
   and preserve the [server's](../../../multiplayer/server/world.cpp) contact and damage
   decisions.
2. Start local visual motion on press. Reconcile against an accepted action ID, start tick,
   hand and style. Blend to confirmed physical contacts on obstruction or interruption.
   Check both cameras while walking, crouching and turning near walls.
3. Share a small gesture recognizer between [standalone](../../../src/main.cpp) and
   multiplayer. The [command](../../../multiplayer/protocol.hpp) carries buttons and drag
   deltas, but the client currently filters out right-click for fists. Capture fresh
   movement only during an armed gesture, preserve quick press/release events, and cancel on
   focus loss, menus, switching items or entering a seat. Keep the existing tool animation
   state separate.
4. Add side and rising styles only once their physical paths agree with both views. The
   [current body](../../../src/player_body.cpp) checks the next alternating hand, so
   explicitly selected hands need server validation too. Test repeated input, early contact,
   rejected actions and delayed packets with two clients.

This is an isolated animation and input study. Mouse feel while aiming, movement, opponents
and hit detection still need an in-game trial. The demo leaves live controls and gameplay
rules unchanged.
