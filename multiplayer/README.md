# Multiplayer prototype

The original `godollo_viewer` remains independently playable for prototyping and
testing. The optional `godollo_client` game application provides Single Player,
Host Game and Join Game from one window. Single Player and Host Game run the
same authoritative server on an application-owned thread; no server executable
needs to be launched or installed. `godollo_server` remains available for
headless dedicated hosting. GameNetworkingSockets handles UDP transport; the
shared code owns commands, authoritative simulation, snapshots, prediction and
interpolation. The game builds on Linux and Windows; Windows compilation,
headless session checks and ZIP validation run in GitHub Actions. Interactive
Windows rendering still needs validation on Windows hardware.

## Main menu styles

The client main menu uses one RmlUi document with **Classic** and **Modern**
styles. Classic retains the original blue/green colors, layout and 5×7 pixel
lettering. Modern is the default. Its title screen plays
[Above Town](../gui/README.md#modern-menu-artwork), a 17-second loop of
zombies crossing a ridge in Gödöllő. A lightning strike reveals the crowd.
The rain uses the game audio settings, with distant thunder arriving
about 3.5 seconds after the flash. Use `--no-audio` for silence. The menu
draws rain at the window resolution over the video or its opening still.
Loading uses the still and leaves the audio device available for gameplay.
Controls share the in-game charcoal
surfaces, off-white text and coral selection accent. Click either
style at the top right, including in the character preview and loading screen.
The choice and connection fields survive menu/gameplay transitions during this
launch; the style is not saved between launches.

Use **1–6** or **Up/Down + Enter** to select a menu item. In Modern, hover over
**Join Game** or highlight it with the arrow keys to reveal the address.
**Tab** opens and edits the join
address, then returns to mode selection; **Shift+Tab** reverses that order.
**Enter/Escape** ends field editing. Loading supports **Escape**
or its Cancel button. The character preview retains its paint/orbit controls.

**5** opens **Settings → Privacy**. **6** quits. Click **Enable crash dump generation**
or press **Space** to change the default-on preference. **Escape** returns to the
main menu. The client saves changes immediately in `userdata/privacy.toml` beside
the executable, independently of the in-game **F12** graphics and audio controls.
This preference covers local dump generation and takes effect on the next launch.
See [closed beta diagnostics](#closed-beta-diagnostics) for the separate sharing controls.

The shared layout is [main-menu.rml](../ui/main-menu.rml), with common rules in
[main-menu.rcss](../ui/main-menu.rcss) and separate
[Classic](../ui/main-menu-classic.rcss) / [Modern](../ui/main-menu-modern.rcss)
styles. [MenuView](client/menu_view.hpp) owns UI interaction; `GameMenu` owns
the window and session actions. The HUD and menu share one RmlUi runtime with
separate contexts, allowing loading feedback while the HUD exists.
The bundled [pixel font](../ui/fonts/README.md) uses the original glyph shapes;
Classic retains it; Modern and the HUD use bundled IBM Plex Sans for content,
Plex Sans Condensed Medium for headings, and Plex Mono for numeric readouts.
`GD_HUD_FONT` overrides the content font. See the [font attribution](../credits/assets/FONTS.txt)
and [SIL Open Font License 1.1](../credits/assets/IBM_PLEX_OFL.txt).
Both Linux and Windows packages include the menu and font resources.

### Single Player and Host Game setup

**Single Player** and **Host Game** open a shared setup screen before starting the
session. Choose a category: **Test scenarios**, **Racing**, **Training missions**, **Arena**, or **Campaign**.
**Campaign** offers Máriabesnyő with separate named runs and host-owned mission
progress. Choose an operator in briefing. Retreat individually and rejoin while
the team is deployed. A full retreat or death before victory means retrying
from the mission starts with the saved world. A pause also saves the team's
positions and vehicle seats for later. After victory the host
can recall players who choose to keep playing. See the [briefing and campaign guide](../docs/CAMPAIGN.md).
**Arena** provides an enclosed futsal stadium with axe-only cooperative zombie
waves and saved personal bests. See the [Arena guide](../docs/ARENA.md).
Existing scenarios, including **Default session** for the launcher's ordinary
population, appear under **Test scenarios**. **Racing** offers installed courses
and **Random race**, with numeric seed, generator, shared car, and lap controls.
Racers start in separate cars in third person. See the
[racing format and generation guide](../docs/RACING.md). **Training missions**
shows an empty state until missions are installed; an empty category cannot
start a session.
Select a scenario from the list. The screen shows its population, initial
movement and navigation requirements. Malformed scenarios and missing navigation/placement images show
an explanation; starting rechecks the files and reports errors without losing the
draft. Scenario selection never edits the source TOML.

Standalone scenarios require `version = 9`. [Zombie groups](../docs/ZOMBIE_NAVIGATION_RUNTIME.md#independent-zombie-groups)
use independent random sequences and distinct travel goals. For groups with
`extra_per_survivor` and `cap`, setup shows the range from solo to a full team.
The server selects the active count at deployment and keeps it until the next
attempt, even if players join or leave. Single Player uses the solo count.

[Version 9 routes](../docs/ZOMBIE_NAVIGATION_RUNTIME.md#ordered-destinations-and-patrols-version-9)
let travel groups visit multiple destinations, retrace their steps or loop
back to spawn. The server plans the whole route before play starts.

Scenarios may include named dog packs, optionally using density PNGs.
Their authored dog count is displayed in the Dogs selector, which becomes
read-only for that scenario. Dog-only scenarios need no zombie groups; scenarios
without dog packs keep the manual count. See the
[dog scenario format](../docs/ZOMBIE_NAVIGATION_RUNTIME.md#density-placed-dog-packs).

Set **Birds** (flocks and bird attacks), **Starting time**, and **Day / night cycle**
(20-minute day or fixed time). Choose **Start playing** for a private offline
session. Host Game also offers **UDP port**; choose **Start hosting** to admit friends.
Launch-time bird/clock/port settings initialize the controls; custom launch-time
clock values remain selectable. **Restore option defaults** restores those bird
and clock defaults while preserving the selected scenario and port. **Tab** and
**Shift+Tab** move between controls; **Enter/Space** activates buttons and arrows
operate the dropdowns. **Escape** closes a dropdown or finishes port editing,
then returns to the main menu. Character selection, when required, returns to
the session setup. Startup cancellation, errors and leaving a local or hosted game retain
the draft for retry during this launch.

The scenario list reads `scenarios/` in the installed resource directory and
beside the map (or beside its containing `output/` directory), deduplicating
matching paths. Existing `NAME.toml` and `NAME/scenario.toml` definitions belong to
**Test scenarios**. Category folders use the same forms under
`scenarios/test-scenarios/`, `scenarios/racing/`, or
`scenarios/training-missions/`; for example,
`scenarios/racing/circuit/scenario.toml`. Prepared content packs already include
these files. Travelling groups need the map's `.navmesh`; the menu never downloads or generates one.
The menu does not edit scenario definitions.

After the first menu frame, a background worker loads the default map and
tree placements into RAM. Selecting another level in host or single-player
setup cancels the previous load. Starting early uses the work in progress.
The first scene checks the content again and takes ownership of matching
data. The game writes no extra cache files. See the
[startup measurements and memory use](../docs/ASSET_COMPRESSION.md#menu-preloading).

Joining clients read the host's world settings through a short-lived
connection. They discard incompatible menu data, finish loading local assets
and perform the normal fingerprint handshake. Population, spawn, clock,
vegetation, cars and birds follow the host. Asset paths, display and audio
preferences and explicit camera-look overrides remain local. The server
owns scenario definitions, placements and navigation.
Default random races include the server's final height grid and course samples
in this reliable discovery transfer (about 170 KiB). Clients reconstruct their
terrain, roads, collision and minimap from those samples; noise generation runs
only on the server. Installed scenario levels still come from local content.
The shared setup UI is in [host-game.rcss](../ui/host-game.rcss),
[HostSetup](client/host_setup.hpp) and [HostSetupView](client/host_setup_view.hpp).

## Characters

Choose **Characters** (key **4**) to open the roster. Select a character
on the left, then switch between **Painting** and **Clothes** above the preview.

With no character selected, the editor is a blank clickable area: click anywhere
inside it to start a new character, or use **New character** in the roster.
**Retire** is disabled until a saved character is selected. Enabled buttons
brighten on hover and show keyboard focus; disabled buttons stay muted and inert.

Both Classic and Modern styles support the same workflow:

- **New character** opens a fresh draft. Enter a name (up to 32 characters),
  customize it, then choose **Save character**. Names must be distinct within
  the current list; changing a name keeps the same stable save ID.
- Click a saved roster entry to edit it. **Save changes** updates that character;
  **Cancel** restores its saved appearance. Saving or inspecting a character
  does not change which one is used for gameplay.
- **Use character** selects a saved, clean character for the next session. The
  roster marks it **IN USE**. The menu requires an active character before
  Single Player, Host, or Join can start.
- Switching entries, starting a new draft, retiring, or returning to the menu
  with unsaved edits offers **Keep editing**, **Discard changes**, and
  **Save and continue**. Failed saves keep the draft and the prompt open.
- **Retire...** asks for confirmation and moves the selected save into the retired
  folder. It removes the current row without deleting the file. Retiring the
  active character clears the game selection; choose another before playing.

**Clothes** has six slots. Choose Head, Face, Upper body, Hands, Lower body
or Feet. Scroll the illustrated list and click an item to try it on. Drag on
the model to turn it, or use the arrow buttons. **Show equipped** compares
the trial with your current outfit. **Cancel preview** ends the trial.

- **Equip**, double-click a row or drag the row onto the player to wear it.
  Each item replaces just its own slot. A cap and a face covering can coexist.
  Click the equipped row and choose **Remove** to empty its slot.
- **Upper body** includes a jacket, a tactical vest over a T-shirt and a
  long sleeve with elbow pads. **Lower body** includes trousers with knee
  pads. The jacket and vest match the pocket layouts in
  [equipment.toml](../storage/equipment.toml). Selecting them here changes
  appearance only. Your session loadout still determines storage capacity.
- Select a primary, secondary or tertiary color where available. Each button
  names the part it changes. Pick a swatch or type a six-digit RGB hex value.
  **Reset** beside the swatches restores this item's original colors.
- Trying on clothes leaves the draft unchanged until you equip them. Editing
  colors on an equipped item changes the draft immediately. **Undo** reverses
  recent edits. **Save changes** stores only the equipped items and their
  colors, along with the character's name, face and paint.

In **Painting**, Base, Brush and Icon have independent swatches and RGB hex
fields. Choose any of the [20 face stamps](../gui/character-faces.json).
**Left drag** paints on visible skin and **right drag** rotates the preview.
The ring shows the brush radius, adjustable from 1 to 12 cm. Strokes wrap
across texture seams. **Eraser** reveals the original base and icon.
**Clear paint** removes all strokes. **Hide clothes** lets you paint underneath
without removing equipment. **Show clothes** restores the dressed preview.

**Show box** opens the original 0.6 × 1.8 × 0.4 metre canvas, including areas
hidden by clothing. **Show model** returns to the player. Both views edit the
same six images. Switching views does not change the draft or save it.
Existing saves still load. To keep strokes on separate limbs, the model now
uses the edges of the side images for arms and inner legs. Older strokes can
look different there. Changing the base or icon preserves paint, and brush
color affects new strokes.
In Painting, **Reset** clears paint and restores the default colors and
first icon, retaining the name and outfit. The reset is a draft change until Save.

**Tab / Shift+Tab** cycle through name and color fields; **Enter/Escape** ends
field editing. **Ctrl+S** saves and **Ctrl+N** starts a new draft. Escape outside
a field requests Back; inside a confirmation it cancels. Tab cycles dialog
buttons and Enter activates the focused choice, initially Cancel/Keep editing.
The 3D preview is rendered in RmlUi document order, so dialogs cover it and
prevent painting through them.

By default, saves live in **`userdata/` beside the game executable** on both
Linux and Windows, independent of the launcher's working directory. Development
builds use `build/multiplayer/userdata/`. The directory is created when needed.

`characters/current/<id>.json` contains each named character's icon, colors and
six paint layers plus an `outfit` object in profile version 2. Each equipped
slot stores a stable garment ID and one to three RGB triples in channel order.
An empty object means all six slots are empty. Saving uses compact painted-pixel runs and validated atomic replacement.
`characters/retired/<id>.json` retains retired saves unchanged.
`characters/library.json` records the active ID in its own versioned schema.

The library manifest requires both the stable library ID and an active ID
(empty when no character is selected). Session startup reads the manifest
and only the chosen profile. Opening Characters validates the current roster,
including names, outfits and paint runs. Unsupported profiles are reported
and retained. Single `character.json` saves are ignored.

`GD_CHARACTER_PROFILE` selects a base path. Its parent contains the `characters`
folder. For example, `GD_CHARACTER_PROFILE=/my/saves/character.json` stores
the library in `/my/saves/characters/`. An unset or empty override uses the
install-local default. To move a current library, copy the whole `characters`
folder including `library.json`, `current/` and `retired/`.

The active character's outfit supplies local first-person clothing, including
gloves and sleeves. Other players see the saved clothes, prints, dyes, face
and painted textures. Clothing has no effect on inventory or collision.

Clients upload their appearance on joining and when choosing a new operator.
The server validates the texture, clothing IDs, slots and dye channels before
publishing them. Interactive campaign deployment waits for the selected
operator's upload. Each fallen operator keeps an independent copy in the host
checkpoint. Nearby clients receive it even after the player changes operators
or disconnects. The renderer replaces only the face stamp with an X-eyed
expression in the operator's colors. The saved character stays unchanged.

Remote players use the [full player model](../tasks/player-locomotion.md#try-the-rig-in-multiplayer)
included in the client. The rig preserves the six painted textures and face
icons while players walk, crouch, crawl, lean and ride in vehicles. Punch
shows closed fists in both views. The [first-person hands](../src/first_person_hands.cpp)
wrap around weapons, open for Object handling and follow the selected prop.
The client uses the [motion library](../assets/player/README.md)
to animate strafes, backpedals and pivots from interpolated movement.
These clips require no additional network data.
Occupants follow the predicted chassis and use [vehicle seat fits](../assets/player/README.md#vehicle-seat-fits).
Drivers keep both palms on the steering wheel and passengers rest their
hands on their thighs. On foot, the rig follows physical hand poses, turns
palms against box faces and uses paired grips on held items within reach.
A missing contact falls back to a general reach. The original renderer handles
dead players and missing motion clips. The model requires no separate key.

Textures are opaque 256×256 RGB for each of six sides. Lossless run-length
compression is used when smaller than raw RGB. Fixed-size 8 KiB chunks use the
reliable, flow-controlled bulk lane; movement snapshots carry no texture data.
Clients publish a complete validated appearance together, so a partial transfer
keeps the existing placeholder. Upload ownership comes from the joined
session connection, and clients cannot change another player's appearance.
The appearance is cosmetic and is separate from collision and map fingerprints.
The editor and gameplay renderer share [the fabric shader](client/character_fabric.glsl)
so prints stay aligned with the mesh during motion and ragdoll simulation.
The RmlUi controls live in [character_editor.cpp](client/character_editor.cpp)
and [clothes_view.cpp](client/clothes_view.cpp), with styles in
[character-editor.rcss](../ui/character-editor.rcss) and
[character-clothes.rcss](../ui/character-clothes.rcss). [character_mesh.cpp](client/character_mesh.cpp)
shares the fitted mesh and texture coordinates with the game. [character_paint.cpp](client/character_paint.cpp)
picks visible triangles and maps the brush onto `CharacterCanvas`, which
composites the layers. Profile serialization lives in `character_profile` and
collection/selection handling lives in `character_library`. The embedded
preview is in `character_preview`.

Prepare the faces with `.venv/bin/python tools/prepare_hud_icons.py`; this reuses
the cached, fingerprint-checked HUD icon archive. Linux and Windows client
packages include the face textures, selection manifest, shaders and credits.
The standalone viewer and dedicated server have no character editor.

## Deterministic bird flocks

Birds are opt-in during this experiment. Start a server or local hosted session
with `--birds`; joining clients receive the flock state automatically:

```bash
./build/multiplayer/godollo_server output/godollo.glb --birds
./build/multiplayer/godollo_client --connect 127.0.0.1:27020
./build/multiplayer/godollo_client output/godollo.glb --single-player --birds
```

Only boid movement uses fixed-point math. The server chooses routes and attacks,
checks scene geometry and applies damage. Clients replay the same 60 Hz integer
steps from tick-stamped flock controls. A reliable ordered stream publishes
complete tick ranges at 20 Hz; clients wait for those ranges and interpolate
bird presentation using the existing remote-render clock. Movement prediction
for players and the numerical behavior of other systems are unchanged.

Full movement checkpoints are sent on join, checksum mismatch, or when retained
command history cannot cover a client. Four signed millimetre coordinates
carry the flock's flight limits, adding 16 bytes to each checkpoint. Normal
updates contain commands and a tick/checksum, with no per-bird poses. Each attack command identifies its
target. The targeted player gets the directional warning and sound cues as
soon as the command arrives. Use **C** when **DIVE** appears to duck below
the locked flight path. Only the server resolves hits, capped at 5% of base
health for the pass. See [BOIDS.md](../docs/BOIDS.md) for timing and checks.

## Team command wheel

In Single Player, Host Game and Join Game, hold **middle mouse** on foot to
open the command wheel. Move toward **Danger**, **Move there**, **Backup**,
or **Mark location**,
then release to send. Return to the center or press **Escape** to cancel.
Move farther out to select the outer ring's **Inventory**, **Skills**, **Health**,
**Map**, or **Settings** button, then release middle mouse to open that page.
Page selections create no team ping; **Escape** returns to gameplay.
Opening a loadout screen, releasing mouse capture, or losing focus also cancels.
While the wheel is open, mouse movement selects a command and firing, scope,
reload and hotbar input are suppressed. Held fire requires release before rearming.

Danger and Move there mark the first opaque camera-ray hit within 500 metres;
aiming into the sky creates no ping. Backup marks the sender's feet. The server
accepts at most one ping per second; pings last six seconds and expire
independently. All players, including late joiners, see the active set. Markers
outside the view sit at the screen edge. Disconnecting removes that player's pings.

**Mark location** uses the same aimed surface, but creates a persistent shared X
on the full map and minimap. Offscreen X markers stay at the minimap border.
Any player can select an X on the F4 map and click **Delete selected mark** to
remove it for everyone. Marks survive the sender leaving and are included for
late joiners. The session retains up to 256 marks; adding another replaces the
oldest. Mark creation shares the one-second command cooldown.

The wheel and labels use the shared RmlUi HUD runtime, font, scaling, and
[palette](../ui/palette.rcss); [command-wheel.rcss](../ui/command-wheel.rcss)
owns their layout. The legacy standalone `godollo_viewer` has no team signaling input.

## Voice chat

Hold **V** or **Mouse 4** for session-wide push-to-talk voice. In **F12 Settings →
Audio**, choose voice activation instead, adjust microphone sensitivity,
activation level, pause allowance and incoming voice volume, or turn voice off.
The microphone test shows input levels without transmitting. Settings save
immediately with the existing audio preferences.

The microphone and headphone icons beneath the minimap toggle local mute and
deafen when the cursor is free (**Tab**). The microphone lights green
while transmitting; slashes show mute/deafen. Current speakers' names appear
below. Deafen also stops your outgoing voice. Focus loss pauses microphone
capture, and `--no-audio` disables both voice playback and capture.

Voice uses pinned Opus 1.5.2 and the existing game connection, without Steam or
another chat app. It currently uses the default system microphone and volume-based
activation, without echo cancellation or noise suppression. Headsets are advised
for voice activation.
See [implementation and limits](../docs/AUDIO.md#multiplayer-voice-chat).

## Closed beta diagnostics

The graphical client starts the bundled **GodolloCrashReporter** helper before
opening the menu, unless **Settings → Privacy → Enable crash dump generation**
is off. An unreadable preference disables capture. If the helper is unavailable,
the game continues and the Privacy screen indicates the failure. Crashpad runs
under the game account with no upload URL. On Linux its client requests tracing
by the handler PID. Capture can still fail on restricted machines. Headless
clients and dedicated servers do not start a helper.

On a dedicated server, choose **Send report** from briefing or the **Esc** mission
menu. After a crash, restart, join the same server and open the form in briefing.
The form offers the latest interrupted launch found in the retained logs and a
switch to the current session. A missing clean exit can also mean a power loss.
Only a dump matching that launch's random ID can be included.

| Attachment | Default | Contents |
|---|---|---|
| Diagnostic logs | On | UTC launch, scene, connection, mission, frame timings, recovery and error events from the selected launch |
| Game settings | On | Current graphics and audio choices from an explicit list |
| System information | Off | Current OS, kernel or version, OpenGL driver and available OpenAL version |
| Hardware information | Off | CPU, logical processors, GPU, memory and available dedicated VRAM |
| Crash memory dump | Off | Matching binary minidump up to 16 MiB. May contain private data, including paths and in-memory credentials |

An optional comment appears in `manifest.json` alongside the report ID, build,
protocol, type, creation time and file sizes. **Preview report** freezes the
selected bytes. Choose a file to read it, scroll within a page, or jump through
long logs in 4 KiB pages starting at the end. Binary dumps show a size and privacy
warning. **Back** lets you change the selection. **Send** queues that report for
the server address shown. The last three checkboxes reset on every opening.

During gameplay the client flushes a `perf` line about once a second, even
when replay and crash dumps are off. Each line includes FPS, average CPU
simulation, render and presentation times, the available GPU sample count,
mean and peak, and local server time per tick when available. `gpu_ms=na`
means no GPU result arrived during the interval. The slowest frame includes
its render number, total time and a breakdown in milliseconds. Match
`worst_frame` to `frame` in the [saved clip's CSV](../docs/REPLAY.md#finding-a-slow-frame).
GPU results can arrive in a later interval. A crash can lose the current
partial interval. Timing summaries stop at 4 MiB to leave room for events.
Video and per-frame CSV files stay on the player’s machine.

**Future network errors** in the form is a separate, immediate preference,
off by default. It remembers one numeric server address and port locally.
Enabling it permits only recent diagnostic events from the current connection
(up to 7 KiB and the manifest) on unexpected network failures, such as a
snapshot timeout, malformed packet or invalid authoritative state. Turning it
off cancels pending automatic reports for that address. Clean quits, ordinary
resyncs and crash capture never initiate uploads. Events are constructed from
fixed messages and counters. Timing summaries, raw console output and
peer-supplied error text are excluded.

The client uses a low-priority reliable GameNetworkingSockets lane on the
existing connection. Only joined peers can submit reports. A failure report
gets a best-effort attempt without waiting for delivery before disconnect.
Approved reports retry on the next welcome from that address. Transfers use
8 KiB chunks, pause under congestion and are limited to 128 KiB/s per sender.
The client keeps the local copy until the server confirms the final directory
was published. A repeat report ID receives another receipt without a second copy.

### Operating the beta server

Run the dedicated server as usual. **Do not use this trust model for public
servers.** The server advertises support in its welcome. Address matching
prevents forwarding queued reports to a different address, but does not
authenticate who runs the server. Integrated hosts and single-player sessions
do not accept reports. Use `--reports-dir PATH` for a dedicated private folder
and `--report-retention-days N` to change retention (default 30, zero disables
reception). Treat received files as untrusted and private. Keep these paths
outside public shares, game distributions and Steam Cloud save rules.

| Path relative to the executable | Policy |
|---|---|
| `userdata/diagnostics/logs/` | One file per launch, last five, 5 MiB each |
| `userdata/diagnostics/crashpad/` | Local database, newest three dumps up to 14 days old, pruned at launch |
| `userdata/diagnostics/pending/` | Up to eight approved reports, expired after 14 days at startup or join |
| `userdata/received-reports/YYYY-MM-DD/<report-id>/` | Server receipt date in UTC, 30 days by default, up to 2,048 reports or 1 GiB |

The server writes on a worker and publishes a complete folder using fixed
filenames. It checks expiry on startup, periodically and when saving reports.
At capacity, failed writes remain unacknowledged. The client retries up to
three attempts per connection. The server console prints the report ID.

For symbolication, retain matching binaries and symbols for every distributed
build. Use `-DGD_CLIENT_SYMBOLS=ON -DGD_BUILD_ID=beta-001` with a unique ID for
local Release builds. Private **Build apps** runs archive matching Linux debug
files and Windows PDBs separately for 90 days. Preserve these in private
storage before expiration. Use the manifest's build ID to select the archive.
The report collector, encoding and transport live in [diagnostics/](diagnostics/).
Another backend can consume the same selected report without changing capture
or the consent form.

## Build

Use the [viewer dependencies](../docs/VIEWER.md#linux-dependencies), plus protobuf headers and its compiler.
On Debian/Ubuntu:

```sh
sudo apt install libssl-dev libcurl4-openssl-dev zlib1g-dev libprotobuf-dev protobuf-compiler
cmake -S . -B build -DGD_MULTIPLAYER=ON
cmake --build build -j4
```

Graphical multiplayer builds use the [pinned Crashpad CMake port](../cmake/Crashpad.cmake)
and its nested dependencies. Offline builders can set
`FETCHCONTENT_SOURCE_DIR_GD_CRASHPAD` to the complete pinned source tree with
its submodules. Keep the helper next to the executable.

CMake uses an installed GameNetworkingSockets package when available, otherwise
downloads pinned, SHA-256-checked v1.4.1 sources into `build/`. A normal build
with `GD_MULTIPLAYER=OFF` does not find/download/link networking dependencies.
The pinned source build applies the [Windows exclusive UDP binding patch](../patches/gamenetworkingsockets-README.md)
on both fresh and cached dependencies. It makes an occupied hosting port fail
startup consistently instead of allowing overlapping IPv4/IPv6 listeners.

For a server machine without OpenGL, GLFW, display or audio dependencies:

```sh
cmake -S . -B build-server -DGD_MULTIPLAYER=ON -DGD_VIEWER=OFF
cmake --build build-server -j4
```

This also builds a headless client for network checks. Existing viewer graphics
tests are excluded in this configuration; multiplayer tests still run.

Only scenario groups with `movement = "travel"` require the `.navmesh` beside
their `.glb` map. Idle groups are the default and need no navigation. For the
included horde scenario:

```sh
./build/multiplayer/godollo_server output/godollo.glb --scenario scenarios/test-horde/scenario.toml
./build/multiplayer/godollo_client output/godollo.glb --zombie-count 1600
```

The server plans routes at load for fixed populations and at deployment for
populations that depend on the ready team. Travel begins when play starts.
Ordinary zombies never request navmesh paths or
require a cache. Player perception can hand a scenario actor to original direct
behavior movement permanently; it releases the route and never searches again.
Clients receive positions through existing snapshots
and do not need a navmesh or scenario file. See the [scenario configuration](../docs/ZOMBIE_NAVIGATION_RUNTIME.md#test-horde-scenario)
for world X/Z meter rectangles, idle defaults and destination behavior.

## Display controls

[Experimental instant replay](../docs/REPLAY.md) uses the bundled FFmpeg libraries.
Press **F11** to save up to 60 seconds of clean gameplay and compressed
HUD data for future compositing. **Shift+F11** saves a single video with
the HUD and reticle baked in. **F6** toggles recording. Clips are silent
and stored in `userdata/replays/` beside the executable.

Client display controls work in Single Player, Host Game and Join Game:

```sh
./build/multiplayer/godollo_client output/godollo.glb --single-player --fullscreen --resolution 960x540
```

On Linux and Windows, the menu and game start maximized by default, with the title
bar and window controls visible. The window respects the desktop work area and
keeps its display mode. Switch live in **F12 → Graphics → Display mode**.
Use `--windowed` for a resizable window, `--maximized` to maximize with a title
bar or `--fullscreen` for the whole monitor at its current resolution and
refresh rate without a title bar. `--resolution` selects a fixed 3D target of `960x540`, `1280x720` or
`1920x1080`. The world and held weapon are scaled to fit without stretching;
different aspect ratios have black bars. The HUD, inventory/map screens and
crosshair are drawn at the window framebuffer resolution. Mouse input stays in
window coordinates. Screenshots include the final native-resolution GUI.
The 3D target defaults to 1280x720 in all three modes and stays fixed when
the window is resized. F12 opens the shared [Settings page](../docs/VIEWER.md#settings)
with Graphics and Audio tabs for live display, render resolution, distant scenery,
shadow-caster, LoD and master game-volume controls. An explicit resolution also works in
a resizable window. These are local settings and do not need to match the server.
`--hidden --fullscreen` uses a hidden desktop-sized window without occupying the
monitor, for captures and checks.

**OpenGL** is selected at launch, before the title menu. The default
`--opengl-version auto` requests the minimum 3.3 Core context. The client
uses the 4.3 target only when the driver supplies OpenGL 4.3 or newer and
GLSL 4.30 or newer. Otherwise it stays on 3.3. The title menu and all game
sessions share this context. The startup log shows both versions.

Use `--opengl-version 3.3` for the baseline shaders or `--opengl-version 4.3`
to ask for 4.3 explicitly with a 3.3 fallback. These options override the
[saved startup preference](../docs/VIEWER.md#settings) for one launch and
leave the multiplayer handshake unchanged.

New profiles leave the GPU queue to the driver. **F12 → Graphics → GPU queue**
or `--gpu-queue-limit 0|1|2|3` chooses driver scheduling (0) or a limit in frames.
New profiles cache distant scenery at 1000 m in a single image with
[turn prediction](../docs/DISTANT_SCENE_CACHE.md#predicting-turns) enabled.
Toggle **Predict turns** or use `--no-predictive-scenery` or `--predictive-scenery`. Choose
**Use texture atlas** under **F12 → Graphics → Distant scenery** to refresh
groups independently. F7 keeps that choice when toggling the cache.
The client culls distant scenery behind indoor walls. In small buildings it
also checks sight lines through interior doorways. The calculation uses the
local camera and the currently rendered floorplan. Use
`--no-indoor-wall-occlusion` to disable it for comparison.
Outdoors, the client also culls building batches hidden by terrain ridges
and limits sunlight shadow work to the visible receiver area. Both default
on. Use `--no-terrain-horizon` or `--no-sun-receiver-culling` for local
comparisons. The terrain test also works with the
[distant scenery cache](../docs/DISTANT_SCENE_CACHE.md#terrain-horizon).
With the single-image cache and terrain test enabled, `--scenery-occlusion` also
skips background geometry hidden by nearby walls, roofs and terrain.
Use `--scalar-scenery-occlusion` to force the portable CPU path.
The sun test requires sunlight shadows. Neither affects the server or map fingerprint.

[Changing weather](../docs/VIEWER.md#changing-weather) is on by default
outside the enclosed arena. Clients follow the [saved campaign calendar](../docs/CAMPAIGN.md#campaign-time)
or, in other modes, the session clock, including after a late join.
The same clock drives the [eight-night moon cycle](../docs/VIEWER.md#sky)
and road drying after showers. Use `--no-weather` to turn off the local forecast or
`--no-lightning` to disable storm flashes, bolts and thunder. Neither requires
a host setting. [Thunder](../docs/AUDIO.md#thunder) follows each strike after
1–6 seconds and softens indoors. Each client handles playback locally.

Use `--rain` for [constant rain, ground splashes and wet roads](../docs/VIEWER.md#rain).
Exposed asphalt shows puddles with expanding ripples. Nearby roofs drip
and moving cars throw spray behind their wheels. Disable these effects locally
with `--no-puddles`, `--no-roof-runoff` or `--no-tire-spray`. Your flashlight,
nearby players' flashlights and car headlights illuminate rain and spray
at any hour. Rain audio softens indoors. Rain skips the enclosed arena.
Use `--no-weather --rain` for fixed rain without storm flashes.

Use `--clouds` for [drifting clouds](../docs/VIEWER.md#sky), `--tree-wind`
for nearby tree and shrub movement, `--wind-debris` for
[wind-blown leaves and paper](../docs/VIEWER.md#wind-blown-leaves-and-debris)
and `--fog-patches` for [drifting ground mist](../docs/VIEWER.md#localized-fog-patches).
These switches keep individual effects on even with `--no-weather` and
affect only this client. The enclosed arena skips mist and debris.

Mapped streetlights turn on after sunset by default. Use `--no-streetlights`
to disable them for your client. Lamps illuminate nearby cars, zombies, dogs,
other players and your visible body, fading out from 40 to 50 m. The session
fingerprint excludes this local setting. Asset packs include the optional
lighting layer when present beside the matching pole manifest. See the
[streetlight guide](../docs/VIEWER.md#optional-streetlights).

**F12 → Graphics → Cosmetic detail** controls wall finishes, roadside gravel,
directional grass, vehicle wear and reflections. Cached (default) reuses nearby
wall and ground shading in daylight. Full shades those surfaces directly.
Low uses simpler textures and Off keeps base colours. Car paint choices and
damage remain visible at every level. This [local setting](../docs/VIEWER.md#settings)
is independent of distant scenery and does not affect the session fingerprint.

**F12 → Graphics → Sun shadow resolution** sets the sunlight shadow map to
1024, 2048 or 3072 pixels per side. The default of 3072 gives the finest
detail. Lower sizes reduce GPU work. Changes apply immediately on your
client and leave flashlight shadows and the caster selection unchanged.

**F12 → Graphics → Ambient occlusion** defaults to **Baked Only**, which keeps
existing surface shading. **Baked + Cars** adds live contact shading around
nearby cars. **Balanced** and **Full** shade the whole scene, with finer
detail on Full. All live levels exclude foliage cards. The [slider](../docs/VIEWER.md#settings)
applies immediately on your client and leaves the session fingerprint unchanged.

Graphics and audio changes save automatically to `userdata/settings.toml` beside the client
executable and load on the next launch. Explicit CLI display options override the
save for that launch. **Reset Graphics** and **Reset Audio** apply and save defaults for their respective tabs.
The client reads only shared settings schema 2, with `graphics.window_mode`.
Missing or unsupported settings use startup defaults. The old `graphics.toml`
file is ignored.

## Linux client package

The **Build apps** workflow also uploads `godollo-client-linux-x86_64`, a tarball
for Ubuntu 24.04 x86-64 and compatible newer desktop Linux systems. Extract it
and use `./run-client.sh`; the launcher selects its bundled libraries and resolves
relative scene paths from the package folder. Resources are located beside the
executable. The package includes the small sample scene, shaders, configuration,
and library notices. The full town uses the separate asset pack below.
See [Linux package instructions](linux/README.md) for requirements and commands.
CI checks the extracted package's real networking, resource lookup, and rendering
under Xvfb/Mesa software rendering. This does not validate hardware performance.

## Windows game

The **Build apps** GitHub Actions workflow also builds the graphical client on
`windows-2022`. It uses MSVC, GLEW for OpenGL loading, and the pinned vcpkg
manifest in `windows/`. The workflow also prepares the
[Windows replay libraries](../docs/REPLAY.md#building-and-redistributing-the-libraries).
Protobuf stays at 3.21.12 for compatibility with the existing GameNetworkingSockets
build. Linux retains its current OpenGL setup.

Download `godollo-client-windows-x86_64` from the workflow run, extract the
complete ZIP, and launch `run-game.cmd`. It opens the Single Player / Host Game /
Join Game menu with the installed town or the bundled sample scene. The full
game includes the embedded server, shaders, item/inventory/vehicle definitions,
audio, OpenAL and FFmpeg DLLs, licenses and sample scene. Windows looks for resources beside
the executable, with the source checkout as a development fallback. It needs an
OpenGL 3.3 driver and the Visual C++ x64 Redistributable. See
[package usage](windows/README.md) for commands and matching town assets.
Git attributes preserve LF endings in fingerprinted configuration files so
Windows checkout conversion does not create a content mismatch with Linux.
Scene settings use fixed-width little-endian values in the fingerprint, independent
of platform float formatting or locale. Both peers must use the updated format;
older builds are rejected as a content mismatch.

The Windows job builds the game, dedicated server and session checks. It tests
startup, cross-platform fingerprint reference hashes, private admission,
eight-player capacity, integrated hosting, joining, shutdown and dedicated
compatibility. It also extracts the ZIP outside the checkout and checks the
packaged modes and batch launcher from another working directory. Windows
checks use headless sessions; graphics and the original prototype viewer remain
covered by Linux CI, with interactive Windows graphics validation still pending.

The `multiplayer_assets` test loads an animated GLB under `Máté/Gödöllő game files`.
Only the MSVC test executable requests the `en-US` code page through its
[test manifest](tests/legacy-code-page.manifest). Windows versions that support
[locale selection](https://learn.microsoft.com/en-us/windows/win32/sbscs/application-manifests#activecodepage)
use Windows-1252. On older runners the system default applies. Windows CI sets
`GD_TEST_REQUIRE_LEGACY_ACP=1` so the test reports a setup failure if `GetACP()`
returns UTF-8. The package check also starts the unmodified game from
`Gödöllő game files` and waits for the player to spawn.

## Portable asset pack

The default preset is `osm-tuned2` in the viewer, client, server and asset
packager: OSM forest polygons plus a combined OSM tree/row and tuned2 layer.
Prepare it with `tools/prepare_trees.py` before packaging. The package includes
`output/trees.instances.json`, `output/osm/forest_patches.json`, and their shared
runtime assets. Separate raw tree inputs and orthophoto backups are excluded.
`--vegetation orthophoto|osm|sentinel-astra|none` selects another preset in both
the packager and client/server. Use the same preset on both peers;
`asset-pack.json` records the packaged choice.

Run `.venv/bin/python tools/prepare_crops.py` after publishing the town map
and water to prepare [fields, hedges, reedbeds and scrub](../assets/crops/README.md).
The packager includes each level's `osm/crops.json` when present, checks its
map and water fingerprints and includes the textures it uses. The graphical
client renders this cover automatically, including distant scrub clumps.
Levels without the file still work. Both `--no-trees` and `--vegetation none`
disable the layer. With `--no-forests`, mapped scrub still uses the shared
shrub and canopy textures. The host checks [zombie sight](../assets/crops/README.md#zombie-sight)
against the mapped plants, including when deciding whether to start an attack.
The host also generates audible rustles from players brushing through these
plants. Clients play the rustles from movement and animate nearby foliage
using the age and position of replicated grenade blasts.
The session fingerprint includes the placement file and the original side
images or shrub atlas used for sight. Distant clumps and GPU formats remain
local rendering choices.

To [bake compressed assets](../docs/ASSET_COMPRESSION.md) for both Linux and
Windows, build `prepare_map`, `prepare_vegetation` and `prepare_zombie_animations`,
then run `tools/prepare_runtime_assets.py` in the project Python environment.
Prepare each level, including Máriabesnyő if installed. The packager verifies
the original map hash and Zstandard frame, then ships the `.glb.gdmap` alone.
Levels without a prepared scene ship as a single `.glb.zst` or `.glb`.
Use a game build with standalone binary scene support. Hosts and joining
players can use different storage formats for the same original GLB.
Trees, forests and mapped plant cover ship with their
prepared KTX2 files and original sources for graphics fallback. Zombie
GLBs ship with optional `.glb.zanim` files
that let the server and client skip baking vertex frames at startup. Only
the renderer decompresses the animation buffers.

On Linux, package the already prepared town with

```sh
.venv/bin/python tools/package_multiplayer_assets.py
```

The same script works on Windows with `py tools/package_multiplayer_assets.py`.
It writes `build/godollo-assets.zip`, shared by Windows and Linux. It includes
the map (with embedded textures/geographic metadata), adjacent tree/pole/guardrail
and car-placement layers, referenced tree models/forest textures, zombie, dog and
vehicle models with their current LoDs, configuration and attribution. Published
navigation requires a `GDNAV02` mesh and both `.navigation.json` and
`.navmesh.json` companions. The packager verifies all three against each
other and the map. Maps without navigation may omit the entire set unless
the installed campaign requires it. The application build ships its synthetic
`assets/test.navmesh` directly with the test level.
Scenario TOMLs are included for Host Game
setup, dedicated hosting and prototype-viewer use.

The Actions application package already supplies executables, libraries,
shaders, weapon models and audio; the content ZIP does not duplicate those build
outputs. Raw generator datasets, preparation caches, old maps, previews and
backups are excluded. No local application build is required to make this ZIP.

Use `--map PATH`, `--zombies PATH`, `--dogs PATH`, or `--output PATH.zip` for other
prepared inputs/output. Input assets must stay within this checkout; runtime
references must be relative and use `/`, and model assets must be self-contained GLBs. The script
preserves all file bytes so existing fingerprints remain valid. Missing files,
stale provenance, and files changed during export prevent publication; a failed
export preserves the previous ZIP. No downloads or map generation occur.

Both client packages include the same `credits/assets/` folder and point to it
from their root README. The asset ZIP adds `credits/assets/MAP.txt`, built from
the published GLB's selected scene metadata and bound to its SHA-256. Sentinel
credits use the recorded acquisition year; adjacent reports or attribution
files may belong to another generation and are not used as the source of this
notice. Missing credit files or a missing Sentinel acquisition date prevent
publication. Existing attribution embedded in the map is retained in the notice.

The asset pack also generates `credits/assets/VEGETATION.txt` from its selected
tree, forest and plant cover documents. It records their hashes, counts and Sentinel
reference dates independently of the map texture. Generated-artwork provenance
and a runtime/preparation software inventory accompany both archives under
`credits/`; JSON/stb notices are also present in the client `licenses/` folder.
The preparation programs themselves are not distributed in the town asset ZIP.

The dog pack includes exactly the three approved runtime appearances and their
current three LoDs, with embedded textures and animations. Preparation archives,
editing scenes, comparison models and old LoDs are excluded. Both application
packages and content packs carry `credits/assets/UNDEAD_DOGS.txt`, crediting
Lowbit Lab's model and Petrov_the_blind's CC0 running animation. The model's
terms permit game/app use and prohibit raw asset redistribution; retain these
terms with game content and do not share it as a reusable model collection.

The pigeon flock descriptor and `credits/assets/PIGEONS.txt` accompany both
client packages and content packs. The notice credits Paul Spooner
(dudecon / Peripheral Arbor), records the listed CC BY 4.0 license and the
author's additional public domain declaration, and describes the palette,
texture, scale, animation and mesh modifications.

The notices cover OpenStreetMap, Sentinel-2, Copernicus DEM GLO-30, CC0 Durango
weapons, Paul Spooner's pigeon, and the conditional zombie/dog/audio assets.
They do not clear other licensing obligations. Before public distribution, present the OSM credit
visibly in the game or its credits, and address any ODbL adapted-database
share-alike/access obligations. The recorded zombie Standard license restricts
standalone/extractable model redistribution: confirm the acquired license and
permitted delivery method before sharing model-containing asset ZIPs, or use
`--no-zombies` for sessions with `--zombie-count 0`. The orthophoto-derived tree
and forest placement sources still need a separate license review before public
distribution; that review is deferred while those assets are being replaced.

For sessions with disabled layers, use `--no-trees` (also omits forests),
`--no-forests`, `--no-zombies`, and/or `--no-dogs`. The character options omit
their models and disable their populations in the launchers. `asset-pack.json`
inside the archive records the selected paths/options and SHA-256 of every included file. Spawn, zombie count/radius,
and vegetation options still need to match between server and clients.

To install the full town after pushing your source changes:

1. Download the packaged application artifact from **Build apps**:
   `godollo-client-windows-x86_64` or `godollo-client-linux-x86_64`.
   Extract the enclosed ZIP/tarball into a fresh folder. The separate
   `godollo-apps-linux-x86_64` artifact contains only binaries and is insufficient.
2. Extract the locally generated `build/godollo-assets.zip` **into that same game
   folder**, beside `godollo_client.exe` or `godollo_client`. Keep its subfolders;
   do not extract the ZIP inside `assets/`.
3. Start **`play-town.cmd`** on Windows, or **`./play-town.sh`** on Linux
   (`sh play-town.sh` also works). Choose Single Player, Host Game or Join Game.

The generated launchers apply this pack's map path, vegetation preset and disabled
layers, including custom `--map` or `--no-zombies` exports. Additional arguments
are forwarded, e.g. `play-town.cmd --host --port 27020`. They work when launched
from another working directory. `ASSET-PACK-README.txt` inside the ZIP repeats
these instructions; `asset-pack.json` records the launcher arguments and hashes.
Use the application artifact from the matching source revision; handshake
fingerprints still reject mismatched content. Every player uses the same pack.
The original prototype viewer still uses its build checkout's resource paths.
Windows compilation and runtime checks remain in GitHub CI.

### Ready-to-run ZIPs

[`tools/package_github_clients.py`](../tools/package_github_clients.py) downloads
the Windows and Linux client artifacts from the latest successful **Build apps**
run with both artifacts still available, combines each with the prepared town
content, and writes two ready-to-run ZIPs under `build/distribution/`:

```bash
.venv/bin/python tools/package_github_clients.py
```

Use Python 3.12 or newer. Set `GH_TOKEN` or `GITHUB_TOKEN` in the environment to
a GitHub token with **Actions: read** permission for the repository. The token is
used only for the GitHub API; the signed artifact-storage download receives no
authorization header. GitHub documents the required permission in its
[artifact download API](https://docs.github.com/en/rest/actions/artifacts#download-an-artifact).
The repository is inferred from `origin`; `--repo OWNER/REPO` overrides it.
The default branch is selected unless `--branch BRANCH` is supplied. Successful
push and manual workflow runs qualify; pull-request builds are excluded. Both
clients always come from the same run and source commit.

By default, the script creates a fresh asset ZIP in temporary staging using the
existing asset packager. It accepts the same `--map`, `--zombies`, `--dogs`, `--vegetation`,
`--no-trees`, `--no-forests`, `--no-zombies`, and `--no-dogs` preparation options. It uses
prepared local data and does not regenerate the map or download scene assets.
To reuse an existing asset ZIP and avoid recompressing it first:

```bash
.venv/bin/python tools/package_github_clients.py --assets build/godollo-assets.zip
```

`--assets` fixes the scene/layer settings, so do not combine it with preparation
options. Use `--platform windows` or `--platform linux` to download one platform,
and `--output-dir PATH` to change the destination.

The script verifies artifact checksums when GitHub supplies them and checks all
asset payloads against `asset-pack.json`. Shared configuration file sets and
bytes must match the downloaded client; conflicting shared resources are also
rejected. Credit notices may differ only in LF/CRLF line endings; their text must
match, and the asset ZIP's notice bytes and hashes are retained. Push
runtime/configuration changes and wait for their successful build
before packaging them. A mismatch names the file rather than overwriting the
build's configuration. Local configuration is checked before compressing fresh
scene assets. Neither input archives nor the checkout are changed.

Outputs are named `godollo-client-<platform>-x86_64-town-<commit>.zip`. Each contains
one game directory, its platform libraries and licenses, all town content, and
`client-build.json` recording the source commit, workflow URL/run ID and artifact
ID. Both ZIPs are completed and checked before either is published; download,
configuration or compression failures preserve existing output ZIPs. Safe Linux
library links are stored as ordinary files, retaining their loadable names, and
Linux executable permissions are retained in the ZIP.

Extract the Windows ZIP and launch `play-town.cmd`. On Linux, extract with
`unzip`, enter the game directory, and run `./play-town.sh`. No separate asset
installation is needed.

## Run

Open the game menu from the repository root:

```sh
./build/multiplayer/godollo_client output/godollo.glb
```

Click a menu item, press 1–6, or use the arrow keys and Enter. The main menu has the
join-address field; the UDP port is on Host Game setup. Backspace edits text and
Enter finishes editing. The map and initial scene options come from the command
line. Setup options apply to single-player and hosted sessions; joining follows the host's
world settings automatically.

- **Single Player** opens setup, then starts a private server on IPv4 loopback at an automatically
  selected high UDP port. It admits one connection and rejects additional
  clients, including clients on the same machine, while that player is connected.
  It needs neither internet access nor an online service and has no discovery
  advertisement.
- **Host Game** opens setup, then listens on the selected UDP port (27020 by default), connects the
  host locally, and admits up to eight total players. Give other players the
  host's numeric IP and port. Firewall/router configuration is still manual;
  there is no matchmaking, relay or automatic NAT traversal.
- **Join Game** connects to the numeric IPv4/IPv6 address and port in the field.
  It starts no server. For IPv6, use `[ADDRESS]:PORT`.

Startup shows loading/connection feedback. Gameplay starts after the initial
server-confirmed player state arrives. Leaving the hosted session or closing the
host window deliberately ends hosting. Guests see "Host ended the session".
Startup and connection errors also return to the menu for retry. Cancellation
waits for any current CPU scene preparation to finish, with feedback, before
releasing its resources. Campaigns also support saving and resuming a session.

### Reconnecting during play

A short interruption keeps the current connection open. The client retransmits
outstanding commands and pauses prediction when its 180-command buffer fills.
After five seconds without a world update or an advancing acknowledgement for a
full command buffer, the client starts a cancellable **30-second** reconnect
window. An unexpected transport disconnect starts that window immediately.
The loaded client connects directly back to the same host. [Instant replay](../docs/REPLAY.md)
keeps the existing footage and skips the wait when gameplay resumes.

The server reserves the existing player and their slot for **30 seconds** after
detecting the interruption. A private token issued at admission identifies the
player across sockets, including when the lobby is full. If the server accepts
a reconnect just before the cutoff, that connection has five seconds from
acceptance to deliver its first gameplay packet. New attempts still have to
arrive within 30 seconds. The character stays in the live world with their
position, health, inventory and mission progress and can still take damage.
Unattended controls go neutral and vehicles brake. An interrupted inventory
drag returns the item to its reserved slot. Gripped world objects are released.
The replacement connection starts with authoritative state and a fresh input
sequence. Explicit departure or expiry releases the reservation. Reconnect
tokens stay in memory and disappear when the application closes.

After a guest application crash, use **Join Game** to join normally. If the
server reports that the operator is still in use, wait for the reservation
to expire. In a campaign, a surviving operator keeps their equipment and
injuries. If the same mission is running and a slot is available, choose
**Rejoin Mission** in the briefing to return to the field.

In **Host Game**, automatic reconnect works the same way. After a recoverable
local client error, cancellation or retry timeout, the hosting-only screen
keeps the game running for guests. **Rejoin Game** tries the host's reservation
while available. Cancel a rejoin to return to this screen or choose **End
hosting** to stop the server. Host credentials stay in memory. Closing the
host application or a fatal process crash still ends the server.

If preparing or sending an update fails unexpectedly, the server interrupts
only that recipient's connection. Reconnecting rebuilds the player's update
queues and acknowledgements from authoritative state. Oversized messages
retain their separate size limits. A rejected grenade or Molotov launch
consumes no ammunition. An overflowing inventory queue cancels unfinished
transfers for that player and sends the committed inventory with the next
idle update.

Direct-start options remain useful for development and automated checks:

```sh
./build/multiplayer/godollo_client output/godollo.glb --single-player
./build/multiplayer/godollo_client output/godollo.glb --host --port 27020
./build/multiplayer/godollo_client output/godollo.glb --connect 127.0.0.1:27020
```

A graphical direct-start session returns to the menu on leaving or failure.
`--seconds N` instead ends the application after the timed session; `--headless`
runs without a window and also exits after its session. A headless invocation
without a mode flag retains the old join-client behavior.

Dedicated hosting still uses:

```sh
./build/multiplayer/godollo_server output/godollo.glb --port 27020
```

`server/runtime.hpp/.cpp` owns the server loop shared by dedicated and embedded
hosting; the dedicated entry point only parses options and handles signals.
`client/main.cpp` owns application/session lifetime, `client/menu.hpp/.cpp` owns
the window/menu, and `client/session.hpp/.cpp` owns one client session. Each
endpoint retains its own world and communicates through the existing protocol;
local play does not bypass server validation. Networking initialization is
shared for the process, and callbacks are routed to their owning endpoint.
Artificial packet lag/loss are process-wide GNS settings, so integrated client
and server use the same values.

Use the server's numeric IP for other machines. The server listens on UDP port
27020; change it with `--port` when hosting. `--connect` accepts numeric IPv4/IPv6 and a port.
These direct-IP sessions have encrypted transport but no account authentication
or matchmaking. Run this prototype with trusted peers; no relay service is set up.

Both peers must use matching scene options and files. The handshake verifies
protocol version, map, adjacent pole/guardrail layers, tree manifests/assets,
forest configuration, zombie GLBs, weapon definitions, inventory and spawn.
Existing manifest provenance checks remain enabled. A stale adjacent layer is
an error, so both peers load the same collision world. No town regeneration or
asset download occurs during startup. Model assets must be self-contained GLBs;
external buffer/image URIs are rejected even inside a `.glb`. Embedded BIN data
and data URIs are supported. Zombie assets may have at most 128 skeleton nodes
(including non-joint scene nodes); incompatible rigs fail before hosting.
Weapon definitions and starting inventory are loaded once per scene and copied
for each joining player, so changing files cannot change a running session.
The current wire protocol is version 150. Rebuild both client and server together.
Snapshots distinguish doors, windows and vehicle panels from other world-space
grips so the client knows when to keep the camera pitch fixed.
A box hidden while its interior is unloaded can reappear in its original slot.
Older clients treated every hidden slot as permanently removed.
Campaign snapshots carry elapsed campaign ticks alongside the session tick.
Commands carry the **X** hold. During a fall the server sends eleven rigid
body transforms and owns impacts and recovery. The client keeps sending
stance input and suspends walking prediction until the player gets up.
The authority and replica derive the same [invisible map walls](../docs/VIEWER.md#first-person-walking)
from the loaded terrain, including on generated courses. Player prediction
and vehicle, dog and zombie extrapolation respect those limits between snapshots.
Hotbar confirmations identify the selected item. Inventory snapshots carry
each gun's loaded rounds and cooldown so copies of the same model remain distinct.
Vehicle updates carry the shared radio switch and horn state in the flags byte.
They also include the position of each opening panel and the broken panes.
Cars with the original closed, intact body omit the panel payload.
Movement checkpoints carry swimming state, breath, time toward the next
hypoxia injury, arm strength for strokes and whether a climb started in water.
The client replays dives using the command's camera pitch. The server owns
drowning damage and sends the resulting injury in the player's medical records.
The server checks water depth for firing, reloading, melee timing and cloth
soaking. It also checks the submerged travel of reported shots. Local strokes
play immediately. Nearby players receive deduplicated splash events in the
sound history. Submerged blood clouds retain their age across snapshots.
The server resolves window grips, physical impacts and shots. The shooter's
view mode sets the building detail range for each shot. A nearby player
cannot extend another player's range. A double window has separate IDs for
its two leaves. Snapshots carry up to 128 changed leaves and retry until
acknowledged. Late joiners get the same angles, breaks and impact locations.
Clients animate and reconstruct the shards locally, including on indoor floors.
By default a new mission attempt starts with intact closed windows. Pass
`--window-save FILE` to the dedicated server to retain changes across attempts
and restarts. Only the server reads and writes this map-specific file.
Vehicle snapshots now include two bytes of panel damage.
Laser Sword, Axe, and gripped crafted items use left click and drag for swings and
right click for a forward thrust. Knives repeat a held thrust after recovery.
The server owns contacts and
damage. Snapshots publish attack kind, stopped contact pose, and latched
playback rate. Local prediction uses the same [upper-body strength rule](../docs/PLAYER_ATTRIBUTES.md#explosive-movements)
and equipped geometry as the server for the next swing or thrust.
For gripped items, both sides sample [fatigue](../docs/PLAYER_ATTRIBUTES.md#combat-fatigue)
when the attack starts. The pose direction carries the adjusted drag or
the thrust's horizontal aim. The server computes each attack's stamina
cost independently. The client stores predicted cost with the pending input
and replays it only while unacknowledged. No cost is sent over the network.
Player snapshots include confirmed melee-contact counters and the travel
direction of the latest damaging zombie/dog hit for local camera feedback.
Custom item records include per-component masses, tags, cutting edges, thrust
points and optional melee damage. Custom TOML saves require schema 6.
Runtime [family-house floorplans](../docs/FLOORPLANS.md) are generated separately
by each peer. Geometry is neither saved nor replicated; stable generated door
IDs use the existing authoritative door-angle snapshots.
The server places [physical contents](../docs/FURNITURE.md) once a deployed
player reaches a loaded building or comes within 3 m. Apartments retain
their per-flat activation rules. Clients receive the same authoritative
objects. Initial settling stays quiet for listeners and AI. Grabs, pushes
and external impacts restore normal sounds immediately.
Default player, zombie and dog health is 1.0 (100%). Authoritative player health
is base health multiplied by the remaining undamaged fraction, clamped at zero.
The server maps each damaging contact to a
[body region and injury type](../docs/VIEWER.md#injury-types-and-recovery).
A successful guard leaves a bruise on the closer raised forearm. The server
uses downward speed at touchdown to calculate one damage event per landing.
During a physical fall it splits that damage among the body parts that
absorbed the impact. Clients replay movement without applying landing
damage locally. Each private medical record carries the type in the low
four bits and the cause in the high four bits
of the same byte. This lets the client distinguish bird sounds from zombie
grazes without adding bytes to snapshots.
The server checks [arm injuries](../docs/VIEWER.md#arm-injuries) separately
for each punch and each block. It updates grip force and turning torque on held
props before physics runs. Healing restores these limits during the same grip.
For [injury animations](../docs/VIEWER.md#injury-animations), each player
snapshot carries one byte per arm for its current visual severity, plus one
byte for the guard-break reaction when the fists body is active. The renderer
derives the limp from the existing directional acceleration multipliers.
Peers interpolate the poses without receiving another player's wound records.
Untreated cuts and punctures add 1% and 1.5% of base health respectively to
systemic blood loss per game hour. The injury type and treatment determine
healing speed, with a further 2× multiplier for sleepers. Guards recover at
the awake rate. Healed injuries disappear.
A [Health page](../docs/VIEWER.md#hud) action sends the owned stack ID and
stable wound ID, or zero to take a painkiller for the whole player.
The server validates the target and supply,
consumes one unit, and refreshes movement in the same tick. The owner's medical
records include each dose's initial strength and time remaining, dressing
type, splint status and raw scores. The HUD uses these records for penalties
and recovery estimates. A player can take another painkiller while pain remains
and combined relief is below 60 points. Clients use a replicated direct-hit
counter for damage pulses on hits and hard landings. Blood loss never restarts
the pulse. Clients present health without resolving attacks. Movement owns
stamina and strain. Weariness remains reserved.
Ammo quantities, reload progress and inventory placements are authoritative.
The server checks the held item and intended destination as each queued move
runs. If a drop would swap or merge different items than the player selected,
the server cancels the unfinished move and sends the corrected layout.
Moving an ammo stack changes its reload access time. Empty stacks remain in storage.
Zombie setup carries persistent head and torso wound masks. Snapshots update
the [cavity contents](#cavity-contents). Clients render these without running
their own cavity physics.

Scene options:

- `--spawn X Z`: local east/south coordinates in meters; default is map center.
- `--zombies PATH --zombie-count N --zombie-radius METERS`: default is the existing
  zombie pack, 100 zombies within 100 m. Small scenes under 100 m in either
  horizontal dimension have no ordinary zombies unless a scenario supplies them.
  The maximum requested outdoor/scenario population is 100,000. Sessions with
  zombies and map doors also allocate a shared 10,000-slot
  [interior encounter pool](../docs/FLOORPLANS.md#interior-zombie-encounters),
  for up to 110,000 stable actor IDs; clients load that negotiated total once.
  Each client synchronizes at most 10,000 visible actors. Large populations still need
  enough safe placement ground and a suitable radius or idle scenario.
- `--no-trees`: omit detected trees and runtime forests on both peers.
- `--no-forests`: omit runtime forest generation on both peers.
- Server-only `--no-zombie-perception`: skip zombie activation scans, behavior
  creation, sight/hearing and attacks. Authored scenario routes, shooting and
  ragdolls remain active. Clients need no matching flag.
- `--seconds N`: end a session after N seconds, useful for checks.
- `--time-of-day H --day-length S`: shared day/night clock, starting at noon
  with a 1,200-second day by default. Zero day length freezes time. Use
  `--time-of-day 0 --day-length 0` on both peers for fixed night.
- `--lag-ms N --loss-percent N`: simulate outgoing packet delay and loss through
  GameNetworkingSockets. These testing options may differ between peers.

F1 opens Inventory, F2 Skills, F3 Health and F4 the full Sentinel map
without road overlays. Press the active
key again or Escape to close it. These screens block gameplay inputs while
visible. Click an item once to pick it up and again to place it. Hover to inspect
its details. The wheel rotates a held item. Confirmed moves and ammo merges finish even if
you close Inventory. Closing with an unplaced item or an unfinished swap
restores the original placements.

F5 opens the shared [Crafting frame](../docs/VIEWER.md#hud), keeping the world
visible with Object handling active, Inventory on the right and Crafting on the
left. The existing interaction-mode text remains at the bottom. F5 or Escape
closes it; Tab switches cursor and mouse look. Movement remains available with
either cursor mode. Scrolling adjusts the dragged object's distance, and
right-drag rotates the drag, pointed-at object, or last left-selected object.
Connected parts move and rotate together. Its item list includes carried
supplies tagged `crafting` or `bind`, with tape and wire quantities in metres.
Dragging an item out of either drawer immediately creates its 3D placement
preview. Set grip initially places the hand with its forearm perpendicular to
the contacted surface.

The lower right ground grid lists equippable items within two metres and
scrolls to the top each time Inventory opens.
Placing an item there drops it physically. Click a ground item and then free
compatible inventory cells to acquire it. While reloading or switching weapons,
you can rearrange stored items, but ground transfers must wait.
The server validates reach and ownership. Weapon magazines and ammo quantities
survive transfers.
See the shared [HUD layouts](../docs/VIEWER.md#hud).

Client controls: WASD, mouse look, Shift run, Space jump, Ctrl crouch, C prone,
1–9 hotbar preview and the physical key left of 1 (Hungarian 0 / US backtick)
or number-row 0 for slot 0; mouse wheel up previews the next assigned action and down the
previous, and left click confirms.
Weapon changes show server-timed progress. Select **7** and left-click to equip
[Kick](../docs/VIEWER.md#front-kick). Stand on solid ground, face a zombie and
left-click again. Aim level for a snap to the head, at the waist for a push
or steeply down for a stomp. The server locks the blend and heading at
windup, checks stamina, leg injuries and strength, and sweeps the animated
sole through extension. Observers receive the same aim, side and elapsed
time. The content check includes the shared player locomotion clips.
The same shortcut is available when starting a campaign.

The starter Punch shortcut is **1** in free play and **0** in the campaign.
Left click throws a straight punch. Hold the right button and drag right
for a left hook, left for a right hook, up for an uppercut or down to cancel.
The camera holds steady during the gesture. Each press allows one attempt
after 12 pixels of travel. Hold **B** to guard while standing or crouching.
The server checks facing, guard timing and [stamina costs](../docs/VIEWER.md#prototype-weapons-and-inventory).
Left click fires or throws. On foot, **hold right mouse** to aim the pistol,
SMG or shotgun and release for hip fire. The sniper cycles scope views on
right click. R reloads and L toggles the flashlight.
Other players' flashlights illuminate the scene day and night, following their aim and
stance. Each player's L toggle is replicated independently. Switching off your own
light leaves theirs visible. Remote beams use the same 40 m range and exposure
as the local light, without additional shadow maps. Flashlights are suppressed
while seated in a vehicle. Protocol 63 requires matching client and server builds.
Holding **Alt** on foot temporarily enables Object handling without changing the
equipped weapon. The weapon lowers and a centered hand pointer replaces the
crosshair. Tab centers the detached pointer and pauses camera turning.
Releasing Alt cancels the grip or charge and restores weapon controls.
Release held mouse buttons before firing again. In any vehicle seat, Caps Lock toggles first/third-person view.

Aim at a door or window within 1.5 m and press **Enter** or **keypad Enter**.
The server opens the leaf if it's less than 45° open and closes it otherwise.
Another player's grip takes priority. A fully closed window only opens from
inside. The server checks obstacles as the panel moves.

**Object handling** is the default skill in hotbar slot **0**. Hold left mouse to grab
one nearby door, window leaf or prop. The camera turns and tilts at half
sensitivity. Drag loose props up, down or sideways. Holding a door, window
or vehicle panel keeps the pitch fixed while you drag.
Only someone indoors can unlatch a
closed window. Pull down to open it inward or push up to close it. Outside,
you can push an ajar leaf further open or pull it shut until it latches. The grip
ends when left mouse is released. Hold right mouse and drag to turn or tilt a
held prop like the character editor; the camera stays still during rotation.
Tap **F** to drop, or keep left held and hold **F** and release to throw (full
charge and automatic release after two seconds). Without grabbing first, **F**
pushes the object under the crosshair within reach; holding **F** charges a stronger push. Switching
actions, opening menus or releasing input cancels grips and charges.
**G** picks up a held or targeted equippable item. The server chooses the
fastest compatible spot across body and backpack storage. **H** also equips
spray cans and swaps firearms and throwables. Both keys equip items with
saved grips only if the item is liftable and fits in inventory. The owner's
complete snapshot identifies the equipped item by ID. Other players and
owners mid-drag receive the active crafted model directly.
Firearms, melee weapons, HE grenades, Molotovs and spray cans take the
first free hotbar slot from **0** through **9**. Extra HE grenades or Molotovs
leave the remaining keys free while a carried copy of that type has a shortcut.
Failed transfers preserve both items. Outside
Object handling, **F** discards the equipped weapon.

In free play, aim at a [spray can](../docs/VIEWER.md#spray-paint) beside the
starting liquids and press **H** to equip it in a free storage cell. Hold
left mouse to draw on ground, walls and floors within 2 m. The client previews
the stroke immediately. The server checks reach and blockers, spends the
paint, emits the hiss for zombie hearing and keeps the ordered strokes for
this world. Snapshots retry unacknowledged ranges so late joiners can catch
up. Paint clears with the world and is never written to the character save.

With Object handling selected or Alt held, **Tab** frees/recaptures the cursor
without releasing the grip. Hover over the vertical **Inventory** tab on the
right to open the scrollable equipment list. Hold left mouse on an item to
retrieve it after its server-calculated access time. Release outside the drawer
to drop it, or inside to restore its original storage position. Closing and
reopening the drawer while continuously holding preserves that position. After
a ground drop and regrab, returning it searches all compatible storage. If
nothing fits, the released item stays on the ground. A rejected return briefly
highlights the list in red and displays “Can’t store item”. These transfers preserve ammo
and weapon magazines and use the same rules in standalone and multiplayer.

**Sleep planning:** the Sleep tab appears above Inventory with any action
equipped. Tab frees the cursor; click Sleep to see the current game day and
24-hour clock, choose 00:30–12:00 in half-hour steps, and suggest the duration.
Other players see a notification offering Accept, Stand guard, or another
duration. The server shares the proposal and each player's response, rejects
responses to superseded proposals, and asks everyone again when the duration
changes. Plans can be cancelled or responses withdrawn.

**Replenish ready-access storage** is checked by default. Each player chooses
independently. When the agreed duration ends, the server refills opted-in
sleepers' [ready-access slots](../docs/INVENTORY.md#ready-access-storage)
from their own backpacks. Standing guard and interrupted sleep skip this step.

**Treat injuries before sleep** is off by default. The server checks every
sleeper's current pain and supplies before spending anything. It applies
available dressings and the fewest extra doses needed to fall asleep when the
group starts resting. On natural completion it checks remaining injuries for
splints and at most one additional dose. Guards joining sleep later get their
own check at that point.

Live snapshots and campaign checkpoint version 12 preserve the strength and
remaining duration of each active dose independently.

Once everyone agrees, sleepers see a black screen with the remaining time
and a Wake up control.
Escape opens the mission menu without waking sleepers. Guards use the same blackout on automatic watch,
with Go to sleep and Wake up controls. Guarded sleep also targets 30× normal speed,
retaining fixed physics ticks and sending snapshots at 20 Hz of wall time. All participants'
input sequences continue to be acknowledged while gameplay actions are blocked.
Waking resets presentation timing so the client resumes at the new world time.
Members of scenario hordes configured with `movement = "travel"` within 60 metres
of a sleeper, fresh attack damage, group changes or the selected deadline end sleep.
Existing bleeding and accumulating blood loss do not interrupt sleep. Horde
membership still counts after arrival or a switch to pursuit. Ordinary/idle
zombies and dogs do not cause distance-only wake-ups; guard sightings and damage
remain independent triggers. Distant travellers use coarse path progress with no obstacle checks;
normal movement and terrain placement resume on waking. Stamina and strain
recover, and sleepers heal injuries at twice the base rate.
The handshake includes the selected character's name for
guard alerts. Each guard checks the nearest 20 living zombies every five simulated
seconds, within 50 m at night and 100 m by day with a twilight blend. A visible
head and movement roughly toward the guard wake the group. The spotting guard
faces the detected zombie; everyone sees the guard's name and compass direction.
Guards recover stamina at the standing rate. While stamina is above zero, strain
recovers by 75 percentage points per in-game day while awake (including guard
duty and car seats), doubled to 150 points per day when sleeping. These rates
follow the session's configured day/night cycle.
Any sleeper or guard receiving gameplay noise above 30 dB at their ear position
wakes the whole group. Source levels use distance-only attenuation. Door slams
emit no event below 0.8 rad/s; otherwise their level is 60 dB at 2 rad/s, scaled
logarithmically and capped at 70 dB. Door breaks and zombie strike impacts emit
player-only noise that zombies and dogs ignore. Audio settings do not affect
these authoritative checks; replicas never infer gameplay noise from poses.
Wake notices show a short story reason above **Sleep ended**
for eight seconds, with distinct radio announcements for arrivals and departures.

F12 toggles Settings and Tab releases or recaptures the mouse.
In campaigns, Escape offers **Retreat to briefing** or, after the win,
**Accept victory**. The host can choose **Save & Exit for Everyone** from
the field or briefing. Confirming saves the campaign and disconnects all
players. A failed save keeps the party in briefing for **Retry saving**.
Outside campaigns the menu offers **Resume** and
**Abandon mission**. Confirming abandonment sends the team to briefing.
Escape from confirmation goes back to the menu, then Escape resumes play.

Losing focus releases the mouse and cancels held actions. Returning restores
the previous cursor mode. An unfocused window keeps its normal frame rate.
When minimized, the client skips rendering and limits its loop to 60 Hz.
Simulation and networking continue, including in Single Player.
[Audio playback](../docs/AUDIO.md) continues when switching windows and pauses
while the game is minimized or the desktop is locked. The same rule applies
to the title rain. The microphone still pauses when the game loses focus.

The window title shows ammo, mode, rendered FPS, GPU render time,
CPU render time and client simulation time, refreshed about once per second.
CPU times are mean wall milliseconds per rendered frame; client simulation
includes network state processing, prediction/reconciliation and playback.
Render timings exclude presentation/VSync waits, and GPU queries never wait for
results. Single Player and Host Game also show the embedded server's mean
simulation milliseconds per tick, excluding networking and sleep. Client and
server run concurrently; these timings must not be added together.
Remote players are simple
colored bodies whose height follows their stance. With fists equipped, their
physical torso and arms replace that simple body.
Remote bodies, painted appearances and physical arms receive a display-space
tint from the shared day/night clock, as do birds. They darken smoothly at dusk
without additional draw calls or shadow maps.
The local client [previews a punch](client/punch_prediction.cpp) at the
predicted eye using an isolated copy of the physical arm simulation. The
preview uses the latest accepted upper-body muscle mass, hand injuries,
stamina and strain for launch speed and the server's readiness bits for recovery. It checks the path
against static scenery and blends into the confirmed pose on impact,
recovery or rejection. If the reply is late, the preview allows the slower
hand to finish extending before fading over 80 ms. Only the server can
award hits. Remote players use buffered poses and never run this prediction.

Firearm zombie intersections are trusted client reports. A fresh firing input
captures pellet hits against the last rendered zombie transforms and exact
displayed animation frames, including predicted movement and animation LoD.
The ray query reuses the renderer's two-level zombie visibility grid and checks
client scene occlusion; it adds no spatial index or historical pose buffer.
Reports contain pellet IDs, zombie IDs, hit classifications and bone-local
contact points. The report also includes scope mode and the combined sight
offset and random dispersion. Retries reuse that offset for every pellet.
For pellets that miss actors, the server checks window glass and intervening
geometry.

Reports travel inside numbered input commands, so retransmission cannot apply
a hit twice. The server accepts shots using its equipped weapon, switching and
reload timers, ammunition and firing interval. It validates the weapon slot,
pellet count and contact data, then applies server-defined damage and reconstructs
the contact under the current bone pose for wounds, blood and ragdoll reactions.
The reported bone selects the same head/torso/limb health multiplier as melee
and standalone shooting: 2x, 1x or 0.5x, including hand/foot descendants.
The shot origin remains the server player's camera; distant sniper targets need
no special origin allowance. The server trusts the reported intersection and
does not repeat the ray test against a newer zombie pose. This policy suits
trusted cooperative sessions; it does not independently prove client hit claims.
Protocol version 26 requires matching client/server builds. Melee, grenades and
standalone viewer shooting keep their existing authoritative collision paths.

Own firearm sound, recoil, scope kick and muzzle light share one immediate local
firing decision, including with `--no-audio`. Hit reports also retain world-space
impacts from the displayed pellet traces. Predicted bullet mist uses those points
and a bounded local clock, so it keeps fading during server stalls and survives
replicated mist replacement. The numbered shot marks mist already displayed;
accepted server mist is then omitted only for that shooter. Other observers and
unpredicted shots retain authoritative mist. These effects do not change ammo,
damage, wounds or ragdolls, and confirmations never replay local recoil or flash.

Blood spurts and environmental marks use client-side fixed pools. The server
sends a spurt-start event for every accepted zombie bullet/pellet hit, including
the shooter's predicted hits. Starts carry an ID, impact position, direction,
age and an optional bone-local wound attachment; 1.8 seconds of repeated history
covers packet loss. Clients deduplicate starts, project splatter onto nearby
static walls and follow replicated ragdolls to place drips, smears and growing
pools. Particles and environmental marks age locally during server stalls.
They add no records to the network stream. Late joins receive persistent
body stains, but floor and wall marks depend on locally observed events and
poses and may differ between clients.

Remote players render their equipped firearm without additional arm geometry.
The shared weapon meshes use the same eye-relative mount as the local view,
placed from existing replicated feet, stance and look direction. A shot report
carries only its world muzzle position as additional cosmetic geometry; the
server bounds that position and uses a nearby fallback when absent or implausible.
The existing gunshot event carries that muzzle position to other peers. One
deduplicated event starts remote sound, gun recoil and muzzle light on the shared
buffered playback timeline. Gunshot events reach distant observers for visuals,
while audio keeps its 40 m hearing range. No extra camera transform is transmitted.

At level load both peers validate the optional `abandoned_cars.instances.json`
beside the map and include its exact bytes in the content fingerprint. The server
spawns every parked car and chooses its type with fixed pseudorandom seed 42.
It fits each car to the terrain at its tire contacts before the first snapshot.
The same placement order and config catalog repeat those choices across sessions
and standalone loads; the fallback car uses the same seed. Clients
receive those types and poses from the server, including on late join; they never
rerandomize the population. Up to 1,024 cars fit the runtime/wire population limit.
The existing 256 KiB snapshot budget still bounds all entity populations together.
Joining clients receive the full current car population. Thereafter, snapshots
contain only changed car poses or velocity, repeated until a complete snapshot
acknowledges that state. Unchanged parked cars generate no recurring pose traffic.
Use `--no-cars` to disable parked cars and the fallback car for performance
comparisons. Single Player and Host Game apply it to the embedded server too;
when running separate clients and a server, pass it to all of them so their
scene fingerprints match.
If the sidecar is absent, the server places one random shared car near the initial
spawn when clear supported terrain is available within 25 m. An empty sidecar
suppresses this fallback. Aim at a painted door or luggage lid within 1.8 m
and press **Enter** to climb in. The door closes after you sit down. The
trunk lid stays open after you climb in. You can also open a door or lid, release it and
[walk into the opening](../docs/VIEWER.md#prototype-vehicles). The server
checks the approach, reserves the seat or luggage space during the climb
and sends the crossing and driving state to all clients. Hold **Ctrl** to
reach a rear seat through a front door on a two-door car.

In the front-left seat, look forward and press **Enter** to drive. WASD drives and
Space brakes. **Enter** stops driving and leaves you seated. Aim at your own
door and press **Enter** again. At rest you climb out and close the door.
Above running speed you [jump out](../docs/VIEWER.md#prototype-vehicles)
with the car’s momentum. Opening the door with **Alt** and an upward left
mouse drag in first person can also trigger the jump. Hold **X** to curl
up and release it to uncurl, even while rolling. From the trunk,
press **Enter** to get out and close the lid. Aim at a side window from inside
and press **Enter** to lower or raise the glass. Aim at its fully raised position
even when the glass is down.

Tap or hold **K** in the driver’s seat to [sound the horn](../docs/AUDIO.md#vehicle-horns-and-breaking-glass).
Nearby players hear it at the car, including while parked.

Each car’s radio starts off. The driver or any passenger can press **J** to
turn on [101.0 FM — Human Music](../docs/AUDIO.md#car-radio) for everyone
and press **J** again to turn it off. The server clock keeps the broadcast
in sync when someone joins mid-drive. If left on, the radio keeps playing when you get out.
Nearby players hear it more clearly through open windows, broken glass and open
doors. Leave a window down to lure idle zombies from up to 24 m away, or
close the car to limit the range to 10 m. The server checks once a second
even after the driver disconnects. Master volume only affects your own audio.

For manual control, stop driving and release the movement keys. Move toward your
door to push it open and climb out. Face the opening and hold **S** to close
it. Move across your row to change seats, then release and move again to
get out on that side. The server reserves both seats during the transfer.

For [blocked doors and rollovers](../docs/VIEWER.md#prototype-vehicles),
shoot the glass or aim at it in first person and press **F** to punch it.
Move toward the broken window to crawl out. If the car is on its side,
look up and hold **W** to reach the upper seat or climb out from it.
The server checks strikes at contact and verifies the crossing and landing.
In [deep water](../docs/VIEWER.md#driving-and-escaping-in-water), move
toward a side to swim out even while the car drifts. Caps Lock toggles
first/third person for any occupied seat. Tab toggles mouse capture and F12 toggles Settings.
Both drivers and passengers can select firearms with the hotbar or mouse wheel,
confirm with left click, reload with R, scope with right click, and fire in either
camera mode. Chase-camera shots originate at the occupant and aim toward the
crosshair, with intervening cover still blocking the shot. Passengers can
look around and climb out independently. Only the driver controls the car. The server owns seat reservations and releases
them on exit or disconnect. Clients share optional [vehicle LoD assets](../assets/vehicles/README.md#vehicle-lods) by type,
with a procedural fallback when the local cache is unavailable. See [vehicle definitions](../vehicles/README.md)
for names, masses, seat entry/exit points, wheels and headlights. Definitions are
loaded once per scene, fingerprinted, and shipped with client and asset packages.
Parked server cars and client replicas use the same fitted body and fixed tire
contacts. Starting to drive or receiving an impact activates suspension on the server. After
the driver leaves or disconnects, the car brakes and returns to static contacts
once settled. Passengers do not activate it. Walking players can ride on roofs
and cargo decks and [climb through the Ural's rear opening](../docs/VIEWER.md#prototype-vehicles).
The server and client apply the same grip limit at the rider's feet.
The server uses the chassis velocity there, and the client estimates turns
from successive poses. Movement checkpoints include the horizontal speed
gained through friction so a correction can replay a slide, a jump or an
airborne swing even if the car has since stopped.
Each updated vehicle carries one byte for the brake and reverse switches
and two bytes for [eight damage zones](../docs/VIEWER.md#vehicle-damage-prototype).
Changes to either trigger replication even at rest. Clients retain confirmed
damage and lamp states during extrapolation. The server simulates the radiator,
engine power, steering and grip.
The car has the same suspension, directional grip, steering response, reduced
reverse performance and zombie push/ragdoll impacts as [single-player](../docs/VIEWER.md#prototype-vehicles).

Combat normal view shows the same camera-local 1911, UMP, scoped M14 sniper and
pump shotgun as single-player, including the eye-height hand/shoulder poses.
The displayed model follows the server-confirmed equipped slot; a pending or
rejected selection keeps the current model. Scope and Object handling hide
the weapon. Only scoped weapons enable zoom, and a confirmed weapon change
resets zoom.

Held aim keeps the camera steady. The hands, crosshair and shot center follow
one [sight calculation](../docs/VIEWER.md#prototype-weapons-and-inventory).
The client predicts the slower aimed walk and the server applies the same cap.
The protocol carries the raise fraction and eye-relative sight direction for
the pistol, SMG and shotgun. Other clients interpolate the pose and fit both
palms to the displayed weapon, including recoil and shotgun pump travel.
Use matching clients, servers and weapon settings.

The starter HE grenade is on **6**. Equip it and left click to throw it.
The server consumes the exact equipped item on launch and retrieves the next
accessible grenade by ID. It controls the 3-second fuse, shared prop physics, 3 m occluded blast
and outward impulses.
Clients interpolate thrown bodies and show the short explosion point light;
the flashlight toggle does not disable that light. Grenade settings and starting
counts are in `storage/weapons/he_grenade.gameplay.toml` and `inventory.toml`.

Assign a starter Molotov to a hotbar slot in Inventory. The server launches
the selected bottle with its current fuel mass, removes it from inventory
and draws the next accessible fueled bottle. The server owns the bottle's
first physical impact, including hits on animated zombies, then replicates only
its impact ID, position, incoming flight direction and age. Each client casts
ten random rays in a 60° full cone,
with a two-metre reach, and renders ten-second fire at the surfaces those rays
hit. Misses produce no fire. Hits on local props/doors and actors follow their
poses; particles, hit positions and attachments are never sent to the server.
The fire is visual only. It keeps animating/fading during network stalls, and
late joins reconstruct remaining flames from ten seconds of impact history.
Protocol 58 requires matching rebuilt clients and servers.

Graphical client builds generate the six small weapon GLBs offline from the
tracked [CC0 mesh source](../assets/weapons/README.md). Linux and Windows client
packages include these models and attribution under `assets/weapons/`; no
separate weapon download is needed. Development clients use the build tree's
generated assets. Headless clients and servers do not load weapon graphics.

The existing single-player executable remains available:

```sh
./build/godollo_viewer output/godollo.glb --fps
```

## Simulation and ownership

The server owns player movement, weapon/ammo decisions, zombie perception and
target selection, door/prop interactions and ragdoll physics. Each zombie is
advanced once per tick across all players. It retains a visible target, or
selects the nearest visible player. Disconnects release grabs and invalidate
target identities. Two players cannot own the same grabbed object or driver seat.
Cars use the same shared rigid-body world, with one physics update per server
tick regardless of input traffic. Input timeout applies brakes while preserving
the driver's seat; disconnect releases the seat and applies brakes. Parked cars
remain available, including to late joiners.
Living zombies retain the normal indexed crowd and scene movement. The server
sweeps each actively simulated car's fitted body hulls between fixed-step poses.
A normal approach speed of at least **5 m/s** still kills immediately. Below
that, the server estimates transferred momentum at the contact point. The
[shared balance test](../docs/VIEWER.md#living-zombie-knockdowns) determines
whether the zombie falls or stays upright for a scene-constrained push.
Parked fleets do not activate upright zombie proxies. The standalone viewer
runs the same simulation. Clients receive authoritative movement and poses.

### Building bullet holes

The shooter immediately previews [building impacts](../docs/VIEWER.md#building-bullet-holes).
When the input resolves the client retires its preview. The server traces only
pellets left over after actor hits, using the accepted weapon and aim. The
existing shot input and snapshot acknowledgement carry all client information.

Each snapshot uses one count byte. A new mark uses 19 bytes for the server ID,
world position in metres and compressed normal. At most
16 marks fit in an update, after the gameplay budget. Confirmed marks stay in
the client's local cache. If an acknowledgement skips the update that carried
a mark, the server can send it once more. Peers deduplicate by ID. Losing both
copies can hide a cosmetic mark without affecting damage or glass breakage.

Marks have no time limit. The [server history](server/bullet_replication.cpp)
stores the latest 4,096 impacts in the current world. Each client keeps its
latest 1,024 received marks. Each buffer evicts the oldest ID when full, so a
delayed update cannot displace a newer mark. World resets clear the history.

On joining or approaching an area, a client can catch up on up to the 128
newest eligible marks within 60 m. The server also sends distant impacts to
the shooter during the first two seconds for scope feedback. The hit stays
in history after that delivery window closes. Spray drawings keep their
independent ordered replay.

### Snapshot delivery

The server runs at 60 Hz, including two existing 120 Hz player substeps. It
targets 20 essential world snapshots per second per player. The
[snapshot schedule](server/snapshot_schedule.hpp) assigns each new connection
to the least populated of three slots, about 16.7 ms apart. A join or
reconnection gets an immediate update. Existing players keep their slots.
The schedule uses wall time during accelerated sleep. Starting or ending
sleep sends the time change to everyone immediately. After a stall, several
slots can be due together. Each player gets at most one current update
instead of a backlog of old states.

The server and standalone viewer use half the reported logical CPU count
for Box3D, rounded down and limited to 1–4 workers including the simulation
thread. Set `GD_PHYSICS_WORKERS=1` for serial physics or choose an integer
from 1 to 32 at launch. This controls the shared simulation world. Replica
and prediction worlds stay serial. The 60 Hz physics step still uses four
substeps. See the [active ragdoll benchmark](../docs/BENCHMARKS.md#server-ticks-with-active-ragdolls).
For a dedicated server with six physical cores, the
[six-worker measurements](../docs/benchmarks/ragdoll-followup-2026-12-19.md)
show the effect of running with `GD_PHYSICS_WORKERS=6`.

One peer cannot advance the world by sending more commands.
Sequence numbers, bounded queues, redundant input
transmission, timeouts and rejection of malformed messages handle late,
duplicated and reordered traffic. Missing input is held briefly, then neutralized;
already queued commands still execute even after packets stop arriving.
After an input backlog builds up, the server processes two queued commands per
tick using one 120 Hz player substep each. This drains the queue without adding
movement time or speeding up the world. Button transitions stay ordered;
unreceived commands remain unacknowledged and are resent alongside the newest input.
Large replaceable messages use paced datagram fragments, keeping them out of
GameNetworkingSockets' automatic large-message reliable queue. Each connection
retains one active transfer and only its newest pending snapshot. A temporary
send failure resumes the active fragment; it never starts another incomplete
prefix. Queued essential data is bounded to roughly 10 ms of estimated link
capacity, capped at 16 KiB. Incomplete received snapshots do not block newer
complete ones.

Before fragmentation, the [snapshot encoder](snapshot_compression.cpp) tries
lossless Zstandard compression at level 1 with a checksum. It sends the original
bytes for updates under 256 bytes or whenever compression would save no space.
The client rejects compressed frames with a missing or invalid checksum.
It restores the encoded snapshot before normal validation.
The same records, precision and update schedule apply in either format.

The server can reuse a previous snapshot as a compression dictionary only
after the client acknowledges its exact tick in `Commands`. Both commands
and receipts must match the server's mission attempt exactly. Zero is valid
before the first deployment and in sessions without missions. The server prefers ticks
with the same distant or middle zombie groups, then the newest acknowledged
tick. Each endpoint keeps at most 64 snapshots and 2 MiB of encoded payload
per connection, restricted to the same mission attempt and 180 simulation ticks.
Losing an unacknowledged update leaves the earlier reference usable.

If an update refers to a snapshot the client already evicted or discarded
on a mission restart, the client drops the late update. For an unexpected
missing reference, it requests a fresh update over the reliable channel.
One request covers the missing references seen while waiting. A delayed
standalone update older than those references cannot end the wait.
The server clears that peer's compression history and sends independently
decodable updates until a new acknowledgement arrives. Losing the first
replacement can extend the gap. A prolonged outage
can still trigger the normal reconnect path. See the [100,000-zombie
measurements](../docs/benchmarks/zombie-loopback-2026-12-29.md).

The encoder enforces a 256 KiB limit while writing each message. If a player's
world snapshot exceeds that limit, the server logs the first occurrence and
skips that entire update. It tries the current world state again at the next
snapshot tick. A snapshot that fits resets the timer. If snapshots still exceed
the limit after two seconds, the server closes that player's connection with a
size-limit reason. Other players keep receiving updates. If the affected player
is hosting the game, the hosting screen stays open so guests can keep playing.
An oversized control message, such as a mission briefing, closes only its
recipient's connection immediately.

On foot, the local client predicts movement at 60 Hz using local collision checks
without waiting for a server response. It retains unacknowledged inputs; each new
authoritative snapshot restores the complete confirmed movement state and
replays those inputs to recover the current predicted position.

Run straight at a narrow barrier with **Shift + W** for an
[automatic vault](../tasks/player-locomotion.md#low-vaults). Release Shift
before reaching 85 cm to stop against cover. Hold **W** and press **Space**
within 1.2 m to clear a fence, go through an open or broken window or
[climb onto a platform](../tasks/player-locomotion.md#platform-climbs).
Above 1.55 m, use **Shift + W + Space** to [catch a ledge](../tasks/player-locomotion.md#ledge-grabs)
up to 2.25 m. In flight, steer toward a nearby lip to catch it.
While hanging, move along the edge with **A / D**, press **Space** again to
pull up, **S + Space** to jump away or **S** or **Left Ctrl** to drop.

The server checks the approach, path and landing independently. Snapshots
carry the jump timers, approach speed, surface type, supporting hands and
three world positions. A correction can restore a hang or pull-up, keep a
runner grounded or restore an ordinary jump. Other clients interpolate the
grips along the edge as the player moves sideways.

The camera interpolates position every rendered frame between the last two
predicted movement steps, using the remaining fraction of the client's fixed-step
accumulator. This smooths movement above 60 FPS and at uneven frame intervals,
adding one local movement tick (about 16.7 ms) of presentation delay. Movement
and collision simulation continue from the current predicted state. Mouse
orientation is applied directly each frame and has no interpolation delay.

Small server corrections shift both camera interpolation endpoints together and
ease through the existing visual offset. Replaying inputs does not advance the
interpolation history. Initial spawn, corrections of at least two meters, and
vehicle transitions reset that history so the camera does not blend across a
teleport or seat change. See [movement prediction](client/prediction.cpp) and
the [client session loop](client/session.cpp).

Other players, doors and boxes use buffered snapshot interpolation. The
[player clock](../tasks/player-locomotion.md#packet-loss-and-corrections)
slows at the end of the buffer and catches up gradually after a burst.
Grounded player motion smooths small horizontal corrections while the rig
keeps hand targets on the displayed props. The player clock never predicts
beyond the latest snapshot. Living zombies predict their current root and animation clocks without a playback delay;
ragdolls predict their physical poses without a playback buffer. Fixed asset
normalization stays separate from root motion, preserving size through turns.
Remote players draw in the opaque pass before glass and rain.
The server does not render, so ragdoll handoff and damage reactions use its
animation clock. Firearm hit selection uses the client's displayed pose as
described above, without historical rewind.
Cars replicate rigid chassis and individual wheel poses plus chassis velocity;
wheel steering, suspension travel and rotation remain visible to every client.
All cars (up to 1,024) are introduced with their current authoritative types and
poses, including parked placements loaded beside the map and cars moved before
a late join. Each peer retains that population; omitted records leave its state
intact. Pose or velocity changes repeat in essential snapshots until the existing
complete-snapshot acknowledgement confirms them. Newer changes replace pending
older states, so packet loss or coalescing cannot lose a final stop or build an
unbounded queue. After the final stopped pose is confirmed, a parked car stays
silent until it changes again. Moving, coasting and externally pushed cars all
retain their updates; driver occupancy alone does not control replication.
Clients keep each car's latest confirmed state, including across snapshots
omitting that car. Protocol 28 requires matching rebuilt clients and servers.

All cars bypass the six-tick (100 ms) world playback buffer. Every rendered
frame extrapolates each car's latest confirmed chassis position with the
reported linear velocity and estimated current server time (including RTT/2
incoming transit). Chassis orientation extrapolates measured angular velocity
from consecutive authoritative orientations, following the shorter quaternion
arc for yaw, pitch and roll. A first sample, gaps exceeding 250 ms, and turns
faster than 360 degrees/second reset angular prediction. A car omitted from a
newer complete snapshot holds its confirmed orientation.

Four wheel assembly poses follow the predicted chassis translation and rotation
while retaining their latest confirmed relative steering, spin and suspension.
Replica tire colliders follow changes in steering and suspension. Each rear
pose on the Ural positions two tire contacts at the actual rear axles.
Driver and passenger cameras follow their seats on the same displayed car,
including the driver's third-person view, with local mouse look and world-up
camera orientation. Position and orientation extrapolation hold at 250 ms of
unconfirmed motion if updates stop arriving.
The server simulates tire drag, buoyancy, cabin flooding and engine stalls.
Vehicle snapshots carry cabin fill and the stall flag, including changes
while stationary. Each passenger's movement checkpoint preserves breath
through seat updates and swimming exits. Clients use the replicated cabin
level to predict breath. The server applies hypoxia damage.

No vehicle physics runs on the client. New snapshots directly correct the
prediction, so abrupt motion changes can jump.

Cars use this prediction regardless of driver occupancy, including coasting and
externally pushed cars. Parked cars reuse their last published pose. Physics
runs at 60 Hz and snapshots arrive at 20 Hz. Throttle, steering and braking
remain server-authoritative, so their response still includes network and
server-update delays. Mouse look remains local. Driving commands are
retained/resubmitted normally but never replayed as walking movement. Lighting
uses the shared server tick and matching day/night settings. Headlights work at
any hour, even when stopped. Empty cars keep their headlights off.
Your car's headlights share a single 60 m beam. If one breaks, the beam
moves to the working lamp at half power. Brake and reverse lights reach 2 m.

Under **F12 → Graphics**, set **Other cars' headlights** to **Off**, **2 m**,
**10 m**, **30 m** or **60 m** (default) to limit these beams locally.
The 30 m and 60 m presets keep their full range within 20 m of your camera.
As the lamps move from 20 to 40 m away, their beams shorten smoothly to
half the selected range. Beyond 40 m they stay at 15 m and 30 m respectively.
The 2 m and 10 m presets stay fixed. Off also hides other cars' headlamp glow.
Your car keeps its full range while you drive or ride as a passenger.
As soon as you get out, the limit applies to that car too. Brake and
reverse lights are unaffected.
**Vehicle lights illuminate surroundings** under **Meshes and lighting**
controls projected light from all vehicles, including yours, while leaving
enabled lenses lit. Beams follow each car's
displayed chassis pose and configured lamp positions, independently of players'
held-flashlight toggles. Driver-seat occupancy selects the additional remote
lights.

Zombie replication uses a persistent client population with partial updates.
The server caches occupied 20 m cell coordinates around observers. Nearby
players can share a search across snapshots. Each player still gets a
separate distance order and [visibility check](server/zombie_selection.cpp).
The server tests groups using their current combined bounds. Groups crossing
an eligibility boundary receive individual tests for nearby threats, camera
visibility, zoom range and potential sun or flashlight shadows.
The [100,000-zombie benchmark](../docs/benchmarks/snapshot-scheduling-2026-12-18.md)
measures the work per update and per server tick.
A view margin retains actors during turns. Nearby offscreen
threats within 30 m remain eligible. At most 10,000 actors enter one client's
selected set. The first 256 update at 20 Hz, the next 768 at 5 Hz, and the
remainder at 1 Hz, with slower records staggered across send passes. Idle actors
use the same schedule. Cell order is approximate; members inside one cell are
not sorted by individual distance. Camera selection never disables server AI,
attacks, collision or physics.

Ordinary zombie records occupy 19 bytes: a 32-bit ID, one byte of state/cadence
flags, three signed 24-bit millimeter coordinates, one byte of yaw and float32
locomotion time. Coordinates use the shared runtime map origin; simulation
precision remains unchanged. Coordinates outside the fixed-point range use an
explicit 22-byte float32-position record. Asset identity, complete affine model
normalization, idle phase, wounds and body stains use versioned reliable setup
messages. Motion starts after the setup acknowledgement. Six four-bit regional
stain levels share a four-byte field with the update flag. Once the peer has
acknowledged the latest geometry, a stain-only change costs 16 bytes (ID,
version and packed appearance) before batch framing and acknowledgements.
Ordinary motion records keep their existing size. Setup changes coalesce and each
peer has at most 128 unacknowledged setup records, in batches of up to 64 and
16 KiB. Motion batches contain at most 1,024 records and also respect the shared
256 KiB world-message budget.
Setup packets can arrive before the welcome message on their independent
transport lane; clients validate and cache them before player initialization.

Clients load hidden ID slots and shared assets without generating placements
or navigation. Playback keeps per-ID sample histories on the heap and visits
only the tracked IDs in ascending order. A missing record leaves its previous
state intact; five seconds without a newer ordinary update hides the actor.
The oldest entries are evicted if new arrivals would exceed 10,000 tracked IDs.
Pose and setup messages alone do not restore an expired actor. Doors are
replicated near the observer; the bounded set of interior boxes is sent in full,
including to late joiners.
Geometry keeps the runtime X-east/Y-up/Z-south meter frame and positions denote
feet. See the [compact format and scaling task](../tasks/multiplayer-100k-zombies.md#proposed-compact-zombie-format)
for field precision and the remaining performance evaluation.

The multiplayer client interpolates living-zombie animation every rendered frame
through LOD1 (below 35 m at the normal 60-degree vertical field of view), keeping
the reduced LOD1 mesh. LOD2 and LOD3 retain approximately 10 Hz and 5 Hz animation.
Zoom scales these thresholds with apparent size. The standalone viewer uses
the same animation rates. These presentation rates are independent of the server's
20/5/1 Hz motion updates; displayed poses also drive client hit selection.

Living-zombie prediction derives root velocity, shortest yaw motion and the
locomotion-clock rate from authoritative motion samples. Estimated server time
includes half the transport's smoothed round-trip time; this is an approximation
on asymmetric links. A session-wide [zombie presentation clock](client/zombie_presentation_clock.hpp)
advances continuously from local steady time. Accepted snapshots update its target
offset instead of resetting displayed time. Offset errors ease out with a 250 ms
time constant, with clock speed bounded to 90–110% of real time, so delayed packets,
burst arrivals and changing transit estimates cannot rewind or jump the clock.
The first snapshot initializes it immediately; no playback buffer is added.
Position and animation advance together, with each actor's
idle clock sharing the prediction horizon. Extrapolation is bounded to the larger
of 100 ms and the advertised update interval, capped at one second: 100 ms for
20 Hz actors, 200 ms for 5 Hz actors and one second for 1 Hz actors. Beyond that
horizon the predicted pose holds. Small corrections ease over about 50 ms;
discontinuities reset prediction. This changes client presentation only, without
changes to its motion wire fields or server movement simulation.

Authored zombie attacks replicate a left/right variant and elapsed clip time in
ordinary motion samples. Clients advance that non-looping clock on the estimated
server timeline; only the server resolves swept hand contacts and health damage.
Attack, stagger and knockdown phase changes are urgent updates. The fourth
mode in the two high flag bits adds a four-byte living pose revision and a
one-byte phase to the ordinary record. Phase zero identifies a planted stagger.
Phases 1–3 indicate falling, down and rising. Clients release the standing
blocker on the motion update even while waiting for a matching pose. These
modes have no attack clip or clock. Assets without authored attacks retain
the lunge fallback.

Corpse poses carry independently versioned roots and palettes on a separate
reliable transport lane. All ragdoll poses update uniformly at **20 Hz**,
including ordinary corpses, explosion and car knockdowns, and living
attacks, staggers and knockdowns, at every observer distance. Palettes remain compressed
and immediate prediction for living physical poses is limited to 100 ms.
Acknowledgements and the existing bulk budget still bound delivery.
A shared revision in motion and pose messages prevents delayed poses from
replacing a later swing, stagger, knockdown or corpse. Playback history resets
on revision changes. Clients render these authoritative physical poses without
creating another local attack rig; baked playback covers the initial wait for a
matching pose. Recovery returns to ordinary animation. Damage stays server-owned.
Protocol 28 requires matching rebuilt applications.

Unchanged settled poses stop sending after confirmation. Slow car pushes
retain living behavior. The uniform cadence needs no additional wire fields
or protocol version.

The server prepares skeleton transforms once per asset. Peers requesting
the same authoritative pose on the same tick share the encoded packet.
The next tick discards the packet cache so the pose timestamp stays current.
Each connection retains its own selection order, send budget and receipts.

Each peer has at most 100 unacknowledged poses and a
32 KiB bulk transport budget shared with zombie setup messages. Changes while
a pose is in flight coalesce to the
latest version; round-robin selection prevents moving corpses starving others.
Protocol 27 compresses bone rotations to three bytes per joint: one byte per
XYZ Euler angle, with 256 steps per revolution. The shared skeleton supplies
fixed joint offsets and affine bases. Sparse millimetre translation deltas retain
physics joint movement and detached limbs: one index byte plus three signed
byte offsets normally, or three signed 24-bit offsets for larger displacements.
Root matrices retain float32 precision. Clients expand the complete palette
before existing prediction. Poses with unsupported changing scale/shear retain
the full matrix encoding. Matching rebuilt clients and servers are required.
Protocol version 6 includes the prepared joint-separation index in each complete
corpse pose, so the mesh variant and bone palette are applied together. Joint
definitions and referenced capped meshes participate in the scene fingerprint
and asset packaging. Clients use the server's detached-body motion directly.
The essential/bulk lanes share bandwidth at 4:1 when both are busy, so bulk
retries cannot block essential delivery and bulk still makes progress. An
explicit pose acknowledgement releases a transfer slot; snapshot acknowledgements
cannot suppress an unreceived palette. Late joins receive their own initial
poses. Clients retain complete root/palette pairs outside the display buffer.
Ragdoll poses carry authoritative simulation ticks and a sleeping flag. Changed
poses are sent at most twenty times per second per actor, retaining the bounded,
acknowledged reliable bulk transport described above. Clients display the newest
pose immediately and extrapolate world joint translations and rotations from the
last two server-timestamped poses, including estimated network transit time.
There is no playback buffer. Incoming prediction errors ease out over 50 ms in
world joint space while the new trajectory keeps advancing. This also eases the
first measured motion out of the initial held pose; steady motion gains no fixed
delay. A fast joint's predicted translation is limited independently to 20 m/s,
so one flying limb cannot freeze prediction for the whole body.
Prediction stops after 400 ms without a newer pose;
teleports, wake/re-entry gaps, and mesh-separation changes reset motion estimates.
A sleeping pose immediately stops prediction. Fixed scale, reflection and shear
are preserved. Corpses stay hidden until their first complete pose arrives.
The transfer window, acknowledgements and shared 32 KiB bulk budget can reduce
the achieved update rate on slow links. The 100-transfer limit does not guarantee
100 active ragdolls at twenty Hz. Compression reduces pose bytes, while achieved
cadence still depends on bandwidth, acknowledgements and other bulk traffic.

Physical melee runs at the shared server physics rate. The server validates
fist ownership, fresh clicks and gestures, the selected hand's readiness and
the 0.5 s cooldown. Punches can spend beyond available stamina and incur
strain. The server builds one set of
nearby zombie contact proxies for all players, reads every striking arm's solved
contacts, then applies the combined hit reactions. Guard and returning arms do
not damage zombies. Object handling, vehicle occupancy, traversal, weapon switching and
disconnect disable or release the player rig. Fists are always available and
cannot become dropped equippable items. Punches target zombies. A raised
guard can reduce damage from frontal zombie or dog attacks. Players cannot
damage one another with this system.

Essential snapshots include each enabled player's nine physical box poses,
hand readiness and style, guard height, recoil, the latest outcome, the next
alternating hand and the last accepted punch's command sequence and server tick.
The [server](server/punch_history.hpp) compares linear interpolation with both
intermediate 60 Hz solves between 20 Hz snapshots. If a forearm or fist centre
would deviate by more than 0.9 mm, it sends those two positions for that arm
relative to the eye, in millimetres. This costs 24 bytes per selected arm.
The [client](client/player_playback.cpp) uses those samples only for consecutive
snapshots three ticks apart. Wider gaps use the ordinary buffered interpolation.
Positions, quaternion orientations and dimensions
keep the maximum fleet, interested zombies, doors, boxes and eight melee players
inside the existing 256 KiB message limit. Invalid/non-rigid or oversized poses
are rejected. Remote body rotations interpolate as quaternions without changing
box dimensions. Punches interrupt attacks and normally stagger living zombies
for 0.6 seconds. Strong or closely spaced hits can trigger a living knockdown. The server sends the physical
reaction over the reliable pose channel, including to late joiners. Clients
preview their own arm movement in isolation. Only the server resolves hits,
blocks, stamina charges and positional punch sounds.

### Cavity contents

The server selects up to 512 contents from nearby selected zombies in interest
order. A persistent key combines the owner ID with the original slot, so a
pickup cannot change a surviving piece's identity. Each torso piece or brain
uses 20 bytes (key, float centre and compressed rotation). The rope travels as
one 36-byte update with a float endpoint and five relative points in signed
millimetres. Its rounded links share joint centres and omit axial roll. A
temporarily overstretched rope uses six float positions in 76 bytes.

The [server](server/wound_replication.cpp) retries each latest pose until the
peer acknowledges a snapshot carrying that pose. Unchanged pieces then use
zero pose bytes even if other pieces move. Movement resumes updates. Pickup,
cleanup and leaving interest send a four-byte removal key until acknowledged.
New observers receive the current poses, including sleeping ones. Clients
apply updates to their cache before acknowledging a frame, and clear the cache
on reconnect or a new mission attempt.

The two counts share four bytes per snapshot. Updates and removals share up
to 16 KiB of the remaining snapshot budget. A rotating cursor gives deferred
records another turn. Each peer tracks at most 1,024 keys including pending
removals. See the [measurements](../docs/benchmarks/zombie-torso-chain-2026-12-23.md)
for active bandwidth and the prototype's physics cost.

## Checks and current limits

```sh
ctest --test-dir build -R '^multiplayer_' --output-on-failure
./build/multiplayer/godollo_client assets/test.glb --no-trees --zombie-count 0 \
  --headless --bot --seconds 5
```

The second command requires a matching server. `--headless` never creates a
window. `--bot` walks forward for repeatable movement checks. A graphical client
can save its final framebuffer with `--screenshot build/multiplayer.ppm`.
`--hidden` keeps the graphical window invisible and uses the same unattended
mission startup as `--headless`. Visible clients still use the ready screen.
`--look YAW PITCH` selects an initial view for repeatable captures. Graphical
captures still require a display/GPU.

Unit checks include `multiplayer_melee` for two-player physical hits, duplicate
commands, alternating hands, late joins, body interpolation, disconnect cleanup
and the full snapshot budget. Graphics checks cover confirmed first-person
punches without firearm effects, the physical key binding, and remote physical
bodies behind glass. Other checks cover protocol validation, reconciliation across jumps/stances,
multi-player target selection, single-player equivalence, blocked shots, pose
replication, late-join corpses, command deduplication, fragment loss/reordering and
stale snapshots. Focused checks cover startup rejection of external GLB resources
and oversized rigs, the 128-node boundary, rigid turning through a 500 ms gap,
bounded/fair corpse transfers, reordered pose/state arrival, and interrupted
fragment sends. [Compression checks](tests/test_snapshot_compression.cpp)
cover byte-for-byte reconstruction, exact history limits, delayed mission
updates and malformed frames. The [UDP recovery tests](tests/test_snapshot_recovery.cpp)
discard a confirmed reference and the first replacement, then check that
dictionary reuse resumes. They also verify that repeated failures produce a
single request per burst and leave other clients' histories intact.
A real transport regression exercises large snapshots without
packet loss and continuous bulk transfers with 5% loss in both directions. A GPU
regression checks remote players behind and in front of transparent glass.
A scripted transport check covers Hello arriving before the
Connected callback and verifies that the later callback preserves the joined peer.
They also cover recovery from repeated half-second and 1.5-second input
outages, retained button actions, queue draining after a packet timeout,
command gaps and the movement speed limit.
The process integration
test connects two real clients under artificial packet loss and latency,
exercises late join, and checks content mismatch rejection.
Vehicle regressions cover exclusive seats, duplicate Enter commands, blocked
moving exits, timeout braking, disconnect/re-entry, late-join wheel poses,
interpolation, silent parked fleets, lost initial/final state retries, reordered
acknowledgements, velocity-only changes, sparse playback, zombie push/ragdoll
replication, and equivalence to single-player
physics. The graphical client regression also exercises Enter, Alt, Tab, F12,
cursor restoration, minimized updates and first/third person driving views.

This is a first playable networking foundation, with eight-player admission and
512 interior boxes per session. Capacity/performance at those limits is not a
benchmark claim. Audio uses the viewer's OpenAL backend and sound assets;
`--no-audio` disables playback. Own gunfire, reloads, empty clicks, footsteps,
landings and foliage rustles play from fresh local prediction, without waiting for
server confirmation or replaying during reconciliation. Other players' footsteps,
landings and foliage sounds are synthesized from their interpolated movement.
Ordinary zombie moans/steps are scheduled locally for a small random sample of
audible tracked zombies; no moan or footstep events are transmitted. Wind ambience
is local too.
Remote shots/reloads, door latches and zombie hearing/chase reactions use a bounded
half-second history of server events, filtered to 40 m and excluding the originating
player's own predicted actions. Clients deduplicate IDs, discard cues older than
0.3 s in the latest received state, and suppress startup history. Explosions reuse
existing grenade events; door slams are inferred from replicated door motion.
Audio never emits AI noise or changes authoritative gameplay. See
[audio behavior and limits](../docs/AUDIO.md#multiplayer-playback).
Historical shot lag compensation, player-player
collision, dynamic-prop prediction, general state delta compression, persistence and public
server authentication are not implemented. Shots use the current server pose
and respect map/door/prop occlusion. Dynamic objects remain server-owned, so
moving through or pushing them can cause client movement corrections.
Corpse poses still cost bandwidth and may update less frequently on slow links;
their packing and update frequency need profiling before scaling up. Essential
snapshots still use unreliable fragments, so loss can drop a complete world
update; the next complete snapshot supersedes it.

Implementation lives in `protocol.*`, `network.*`, `snapshot_compression.*`, `outgoing_snapshots.*`,
`asset_validation.*` and `scene.*` at this directory root. `server/replication.*`
owns per-peer interest and corpse transfers; `server/world.*` owns simulation.
`server/vehicle_seats.*` owns exclusive seat admission and driver-only controls;
shared `src/vehicle_access.*` handles approaches and crossings. `src/vehicle_config.*` and
`src/vehicle_player.*` define seats and camera behavior.
The remaining `server/` code hosts sessions, and `client/` handles input, prediction,
snapshot playback and rendering. Shared `src/` additions expose movement
save/restore and remote physics poses; existing single-player APIs and defaults
are retained.

## Session integration checks

After rebuilding, run `ctest --test-dir build -R '^multiplayer_' --output-on-failure`.
Local UDP socket access is required for transport/session tests. The Linux X11
menu check also needs an accessible display/OpenGL context; it skips without a
display. It drives the real application through repeated single-player sessions,
integrated hosting, dedicated-server joining, port conflicts, host loss and
window close. Captures and logs are written under `build/multiplayer/menu-fixture`.
The headless session checks exercise one-player admission, eight players plus
ninth-player rejection, content mismatch/retry, startup errors/cancellation,
shutdown notification and repeated actual client sessions. Separate-process
checks cover integrated hosting and abrupt host loss. Existing dedicated-server
loopback and packet-loss tests remain enabled. The Windows job runs headless
session and relocated ZIP checks; X11 menu automation remains Linux-only.
Internet router compatibility and interactive Windows graphics need separate
hardware validation.

### Undead dogs

The Host Game screen has a separate dog count. `--dog-count N` enables up to
1,500 dogs in local/hosted sessions or on the dedicated server; zero is the
default. `--dogs PATH` selects the three approved variant models. Joining clients
adopt the host count and verify matching model fingerprints. See the
[dog runtime guide](../docs/DOGS.md) for local asset setup, LoDs, synchronization
and current combat scope.
