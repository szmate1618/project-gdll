# Linux GLB viewer

Windows multiplayer client builds are described in
[the multiplayer documentation](../multiplayer/README.md#windows-game).

`godollo_viewer` is a small C++17 desktop viewer for glTF 2.0 scenes. It opens a
maximized GLFW window with its title bar visible by default, [selects the OpenGL
target at startup](#settings), and draws
the scene with a perspective free-fly or first-person walking camera and directional lighting. Startup
prints the OpenGL version, renderer, vendor, and GLSL version. The Python scene
generator remains a separate program.

The viewer and multiplayer client add [nearby ground detail](../assets/terrain/README.md)
to existing maps. Green terrain gains fine grass, dry patches and clusters
of blades that change appearance with the viewing angle. Looking down brings
in a fixed overhead texture of the same grass. Asphalt gets grain and hairline
cracks, while dirt and gravel paths have separate textures. Subtle normal maps respond to lighting.
Road shoulders collect dust, and soil darkens around tree trunks.

Surface textures fade from 25 to 65 metres. In daylight the sky-lit ground
gradually picks up a softer grass colour and cooler paths over this range.
Soil and dust fade from 16 to 24 metres. Blade contrast fades from 3 to 21 metres.
Grass coverage is estimated from the original
ground colour, so imagery can hide vegetation or mistake a green surface for
grass. The blades shade the terrain without changing its silhouette, collision,
the minimap, saves or network state.

New profiles use a single cached image for scenery beyond 1 km in both the
viewer and client. **F7** toggles caching. **F12 → Graphics → Distant scenery**
sets the distance and offers a texture atlas. Both modes bypass caching in
scopes. See [implementation, tradeoffs and benchmarks](DISTANT_SCENE_CACHE.md).

The default maximized mode keeps the title bar and window controls visible on Linux and Windows.
Use `--windowed` for a resizable window, `--maximized` to keep the title bar
or `--fullscreen` to cover the monitor without window controls.
`--resolution` selects `960x540`, `1280x720` (default) or `1920x1080` for the
3D scene.

```bash
./build/godollo_viewer output/godollo.glb --fullscreen --resolution 960x540
```

Maximized respects the desktop work area. Fullscreen uses the monitor's
current resolution and refresh rate. Both render the 3D scene and held
weapon at the selected resolution before scaling to the window. The reticle
and GUI are then drawn at the full window framebuffer resolution, keeping text,
inventory, and minimap sharp even at `960x540`. Black bars preserve the scene's
16:9 aspect ratio on other screen shapes; the GUI uses the full window.
Screenshots include the composed scene and GUI at window framebuffer resolution.
With `--windowed`, `--resolution` also sets the initial window size.
The 3D render resolution stays fixed when the window is resized; the GUI follows
the window framebuffer. `--hidden --fullscreen` uses a
desktop-sized hidden window with the same scene/GUI resolutions as fullscreen,
without covering the monitor.

The viewer also plays positional sound through OpenAL Soft, with a camera
listener, preloaded effects, streamed ambience, and a bounded nearby-zombie voice
pool. See [audio setup and replacement sounds](AUDIO.md). Use `--no-audio` to
disable playback while retaining simulation hearing.

## HUD

[Experimental instant replay](REPLAY.md) uses the bundled FFmpeg libraries.
Press **F11** to save up to 60 seconds of clean gameplay and compressed
HUD data for future compositing. **Shift+F11** saves a single video with
the HUD and reticle baked in. **F6** toggles recording. Clips are silent
and stored in `userdata/replays/` beside the executable.

The viewer and graphical multiplayer client share an RmlUi HUD. It displays
live equipment and ammunition, a scrolling compass ribbon using the rendered
camera heading (north = runtime -Z), local east/north
coordinates, control mode, stance, horizontal speed in km/h and cursor capture.
The layout is transparent: navigation at the upper right, vitals at the lower
left, mode/stance/speed along the bottom, and equipment/ammo at the lower right.
Multiplayer equipment and ammunition follow the server-confirmed
state. In the standalone viewer the HUD is drawn after scene upscaling, at the
window framebuffer resolution, and appears in screenshots. Inventory input
follows the full-window GUI, independently of any scene letterboxing; HiDPI
input remains in window fractions. The multiplayer client defaults to drawing
the scene at a fixed 1280 × 720 resolution and HUD at its window framebuffer resolution.
Its `--fullscreen`, `--maximized`, `--windowed` and `--resolution` controls use the same scene upscaling
and native-resolution HUD. See [client display controls](../multiplayer/README.md#display-controls).

Gameplay labels and status groups gain a charcoal backing over bright
scenery, using the menu backdrop color `#2b2d2f` from `palette.rcss`
(`hud-backdrop-color`), capped at 19.5% opacity. Each group adapts to the scene
behind its own bounds; the backing fades away over dark scenery. Panels have
flat fills without borders or feathered edges. Opacity follows presentation time,
with a faster rise (0.1 s time constant) and slower clearing (0.3 s). Empty
labels and hidden controls leave no backing; opaque menu and loadout screens
keep their existing backgrounds. The command dial's three sectors each sample
the scene within their own annular shape and adapt independently, leaving the
center and sector gaps transparent. Selection retains its highlight and coral arc.

[hud_backdrop.cpp](../src/gui/hud_backdrop.cpp) captures the pre-HUD framebuffer
into a reusable 128 × 72 GPU texture and estimates each group's luminance from
64 samples. Two tiny textures retain opacity between frames. Padded rectangular
panels and the three annular sectors are drawn in separate batches. Sampling,
fading and compositing stay on the GPU, with no CPU pixel readback or per-frame
resource allocation.
The estimate is intentionally approximate rather than a reduction over every
scene pixel. Bounds follow the current RmlUi layout, including scaled text.

The navigation area displays a north-up 300 × 300 m minimap centered on the
player's horizontal position (the camera in free-fly mode). Driving uses the
occupied seat, including with the chase camera. It reuses the satellite texture already
uploaded for the active published terrain: no separate image files, network
requests, extra texture copies, or per-frame image uploads are needed. The
terrain's transformed vertices and native glTF UVs determine alignment, including
the runtime Z-south axis. The imagery is unlit, with a 15% display contrast boost
around mid-gray in the minimap fragment shader. This changes only its on-screen
appearance; the source pixels and scene terrain are unchanged. The contrast
argument in `drawMinimap()` in
[hud_render_interface.cpp](../src/gui/hud_render_interface.cpp) is `1.15`; use `1.0`
to restore original colors.
Your green triangle stays centered. It follows the front of the vehicle while
you drive or use the chase camera. Otherwise it follows your view. Other
players use light triangles. Offscreen players appear as dots at the border.
Shared location marks use X symbols, also clamped to the border when offscreen.
Areas beyond the
published terrain are blank rather than stretched or repeated. Resizing the HUD
changes screen size only; its world coverage remains 300 × 300 m. The map has no
size caption beneath it.
The minimap uses nearest-neighbor filtering for both magnification and
minification, without mipmaps. Its own sampler leaves the terrain's scene
filtering unchanged.

Loaded `roads_*` surfaces are drawn over the imagery in a flat cream color,
using their existing widths without textures or lighting. At HUD setup, the
road node transforms are applied once and their X/Z triangles are uploaded to
one static buffer. The temporary CPU geometry is then released; GPU memory
is eight bytes per triangle vertex. No road geometry is uploaded during movement.
Triangles are grouped into 100 m cells, with a small BVH over their full bounds.
When the map center changes, intersecting cell ranges are selected for one
batched submission and clipped to the minimap rectangle. This index is separate
from the scene's coarse material-mesh visibility and collision indexes.

Only the road layer uses 4× MSAA to reduce thin-road flicker during scrolling.
It renders into a transparent RGBA8 target, resolves partial sample coverage to
premultiplied color/alpha, and composites over the nearest-filtered satellite
imagery. The two targets are allocated on first use and resized only when HUD
dimensions change; their color storage totals 20 bytes per minimap pixel
(about 228 KiB for the default 108×108 pixels, excluding driver overhead).
This reduces aliasing without enforcing a minimum road width or snapping map
movement; very thin roads can still show sample changes. The player square is
drawn above the resolved roads. See the
[isolated HUD benchmark](BENCHMARKS.md#minimap-road-overlay) for measuring cost.

Scenes without a single usable, textured `terrain` draw show a green fallback
and `NO MAP`, including the small sample scene. Tiled or non-affine terrain UVs
are not treated as satellite maps. Detail is limited by the imagery embedded in
the loaded map; newer processed raster caches are never consulted.

Gameplay HUD squares are replaced by downloaded Game-icons.net icons for vitals,
control modes, stances, vehicles, free fly, speed, player position and weapons.
The gameplay weapon selector reuses those weapon icons. The game application's
[team command wheel](../multiplayer/README.md#team-command-wheel) shares this HUD
and the loadout palette; hold middle mouse on foot to select a signal, or move
into its outer ring and release to open Inventory, Skills, Health, Map, or Settings.
Inventory and Skills share shortcut icons with the gameplay HUD. Health,
stamina and strain have tinted tracks at 60% opacity with white outlines at 80%.
Health shows the player's current percentage (100% at full health) and filled amount.
Damaging attacks and hard landings briefly pulse the screen edges red. Accumulating
blood loss does not trigger the hit pulse or interrupt sleep. Stamina shows its remaining
percentage and fill. Health uses a green Rod of Asclepius icon and green fill;
stamina uses a blue icon and fill. Strain replaces the inactive weariness row with
a red heartbeat icon, percentage and fill. Its value is unbounded (100% = one strain unit), and its
fill extends beyond the original frame above 100% (150% uses 1.5 times the frame
width). The frame's original 100% edge stays visible. Health, stamina and strain
labels round to whole percentages; their fills retain fractional precision.
Weariness uses its original yellow palette on the Health screen and remains
reserved in the player data. Coordinates use local metres
rather than inferred latitude and longitude. Prepare the ignored icon textures under `data/assets/game-icons/`
with `.venv/bin/python tools/prepare_hud_icons.py`; see [icon sources and credits](../gui/README.md).
The downloaded archive is reused, and no icon artwork is generated.

Layout lives in [hud.rml](../ui/hud.rml), [hud.rcss](../ui/hud.rcss), and
[loadout.rcss](../ui/loadout.rcss). [palette.rcss](../ui/palette.rcss) holds shared
color roles for gameplay, all loadout screens, and the Modern main menu. Classic
retains its original blue/green scheme. Warm white is
the main in-game UI color, with grey menu surfaces and coral red as the menu accent:

| Role | Color | Use |
| --- | --- | --- |
| Primary | White `#f5f6f2` | Text, item outlines and progress |
| Accent | Coral `#ec6962` | Active tabs, selection markers and strain |
| Vitals | Green `#59c49c` / blue `#65a9e7` / red `#ec6962` / yellow `#e7cd65` | Health / stamina / strain / reserved weariness |
| Placement feedback | Green `#59c49c` / yellow `#e7cd65` / red `#ec6962` | Free space, swaps and rejection |
| Surfaces | Grey `#2b2d2f` / `#383a3c` | Menu backdrop and panels |

Opacity variants provide hierarchy in menus. Gameplay vitals use green health,
blue stamina, red strain and reserved yellow weariness. Equipment keeps its
original tints (tan fists/shotgun, blue SMG, sage sniper, olive grenade).
The loadout reuses the same tints for equipped shortcuts. The Modern menu
and in-game controls ease hover colors over 100 ms. Placement feedback and
selection outlines update immediately.
Satellite imagery and terrain/road colors retain their map meaning.
The small GL backend supports flat geometry, text, cached premultiplied PNG textures and
rectangular clipping, plus a custom minimap element sampling the borrowed scene
texture and drawing cached road surfaces; RmlUi transforms, rounded clipping
and filter effects are not implemented. It restores GL state after drawing, and caches unchanged text
instead of rebuilding the document each frame. The HUD is informational and
does not intercept gameplay input.

The HUD and Modern menu bundle IBM Plex Sans Regular for content, Plex Sans
Condensed Medium for headings, and Plex Mono Regular for numeric readouts on
both Linux and Windows. Set `GD_HUD_FONT` to a `.ttf` path before launching to
override the content font; heading and numeric fonts remain bundled Plex.
Classic keeps the original pixel font. FreeType creates the glyph atlases.
See [font files and provenance](../ui/fonts/README.md),
[attribution](../credits/assets/FONTS.txt) and the
[SIL Open Font License 1.1](../credits/assets/IBM_PLEX_OFL.txt).

F1 opens Inventory; F2 opens Skills, F3 Health and F4 Map. F5 opens Crafting.
Click the tabs across the top of any of these pages to switch pages. Clicking
the current full-page tab keeps it open; clicking the active Crafting tab closes
its frame. Tabs brighten on hover; the active tab has bright
text and a thin coral underline.
Press the active key again, or Escape, to return to the gameplay HUD. Opening
the Inventory, Skills, Health, Map or Settings page cancels
held actions and blocks movement, camera look and gameplay inputs while it is
visible; simulation continues. F8 and F9 now select free-fly and walking modes.
F10 toggles the standalone viewer's collision overlay. These screens
are available in the graphical multiplayer client.

Crafting uses a transparent game view inside the normal menu frame. It enables
temporary Object handling, frees the cursor and opens the right Inventory drawer
and left Crafting drawer. Each drawer can be collapsed independently. The
existing interaction-mode text appears in the bottom frame; the other gameplay
HUD groups are hidden while this frame is open. Tab switches between cursor and
mouse look. WASD movement, jumping and stance controls remain available with
either cursor mode. F5 or Escape closes the frame and restores the prior cursor
state; placed parts remain suspended in the world. The Crafting drawer
lists carried items with the `crafting` or `bind` tag. Tape and wire quantities
are shown in metres, including fractional lengths.

Drag an item from either drawer or grab it directly in the game view. Crafting
uses the cursor's ray through the visible scene, so the camera stays still while
you select and position a part. The item becomes a rendered 3D part immediately
when the cursor leaves its source drawer; moving within the drawer does not
retrieve it. Releasing left mouse parks the item at its current position;
it keeps that position when you select another part or close the frame. These
parts do not push nearby objects or obstruct the player. F explicitly drops or
throws the selected item back into ordinary physics. Regular Object handling
outside Crafting keeps its hold-to-grab, release-to-drop behavior.

While dragging in Crafting or Object handling, scroll up to move the object
farther away and down to bring it closer, within 0.35–3 metres of the eye.
Right-drag rotates the active drag. With no active drag, it rotates the object
under the pointer, falling back to the last left-clicked object if the pointer
misses and that object is still within reach and visible. Connected movable
parts follow when any part is dragged or rotated, including assemblies fastened
with nails. Releasing a crafting assembly parks all its connected parts; an
ordinary grab restores physics for the assembly.

**Set grip** is always at the top of the Crafting drawer and does not consume
an inventory item. Drag its green, half-transparent PSX hand onto a prop. The
palm heel meets the surface, with the forearm initially perpendicular to it and
pointing outward; release left mouse to keep the marker attached,
and hold right mouse while moving to rotate it around that contact point.
Closing Crafting, selecting another item/tool, or pressing G/H finishes the edit.
The joined prop parts become one equippable item with their materials, primitive
orientations, and local grip preserved. Its complete definition is saved under
`userdata/crafted_items/<world-id>/<item-id>.toml` beside the executable.
Returning the tool to a drawer or cancelling the interaction discards the preview.

Press **G** on the finished item to acquire and equip it, including when the
backpack is full. Close Crafting to use **left click + drag** to swing or
**right click** to thrust forward. Rendering and melee contacts use the saved geometry and grip;
**F** drops that same item for another player to pick up.
Swing speed follows the weight distribution around the grip and the player's
[upper-body muscle mass](PLAYER_ATTRIBUTES.md#explosive-movements). Items without an
explicit damage setting use impact energy for ordinary hits. Faster tip contacts
hurt more than midpoint contacts, and glancing hits are weaker. Component weights
and damage overrides are described in the [swing model](CRAFTED_SWINGS.md).
The first solid part to connect stops the swing. Only a configured cutting
edge can sever a zombie joint. Dismemberment kills immediately.
For example, a knife bound to a broom can cut with its blade. The broom,
binding and knife handle still deal blunt damage.
Swinging also reduces movement speed with grip-relative inertia, reaching zero
at 17.4374 kg·m². Existing momentum brakes gradually at 19.2 m/s² multiplied by
lower-body muscle mass; impact speed includes player movement relative to the
struck zombie or dog.

Retrieving nails in Crafting takes one nail from the counted stack. Move its tip
onto a wood or cardboard part to snap it to the surface. Right-drag changes its angle about
the pinned tip. Click the pinned nail without dragging to drive it into the
surface; dragging the nail again repositions it instead. The nail moves 9.9 cm
inward and connects every intersected body with a revolute hinge around its
shaft. The remaining nails stay in storage.

Dragging an item tagged `bind` in Crafting activates five invisible vertical
30 × 30 cm rectangles at the item, facing the camera horizontally and spaced
1 cm apart. Amber lines show their intersections with physical geometry.
Each rectangle pulls its intersected movable objects together with bounded
spring forces; fixed geometry stays in place and ordinary collisions stop
objects passing through each other. Releasing creates rope constraints at the
reached separation. Connected objects keep colliding and cannot pull apart
beyond that tied length. Cancelling removes the preview and temporary pulls.
Previously suspended objects keep their placed height while tightening and
remain suspended after release; an ordinary grab frees the connected bundle.

Map tool buttons brighten on hover, retain a coral bottom edge while focused,
and mark the active measurement tool with a coral left edge. The radial signal
dial uses a 300dp signal circle inside a 440dp page ring, with 9–11dp labels
and hints, a neutral heading, and a coral outer arc on the selected wedge;
its fill stays neutral and translucent.
The gameplay hotbar selector marks the selected slot with a small coral bar.

[inventory.rml](../ui/inventory.rml) builds body storage and the backpack from
[storage/loadout.toml](../storage/loadout.toml) and the equipment/backpack catalogs
in that folder. The player starts with an 8×10 tactical backpack, a hip holster,
a tactical vest with six 1×2 pouches in two rows of three, a utility belt with
four 1×1 slots holding grenades and two shoulder slings with vertical 2×5 grids.
The SMG starts vertically in the right sling and the shotgun vertically
in the left. The 4×5 sling bag remains
available in the catalog. Body Storage shows the player from the front, with
the player's right on screen left. The vest pouches sit together over the chest,
the belt runs across the waist and the holster sits by the right hip.
Hover any grid to check the pocket's name, dimensions and access time.
If gear extends beyond the panel, scroll
with the wheel. While carrying an item, hold the pointer over the panel heading
or footer to scroll and use the wheel to rotate. See
[body anchors and backpack coordinates](../storage/SCHEMA.md#coordinates-and-layout)
for editing and validation rules.
The application reads the files once when creating the player inventory at startup;
restart to reload changes. The GUI borrows that model. See
[inventory code and queries](INVENTORY.md) for the ownership and module boundaries.
Root `inventory.toml` places the 2×1 pistol in the holster and the sniper vertically
in the backpack. Ten ammo stacks and two HE grenades fill the twelve vest cells.
Occupied N×M footprints appear as tinted rectangles on the grids. References, bounds and overlap
are validated against the equipped storage. Hovering over an item shows its details.
Compartment `allowed_tags` restrict the hip holster to `handgun` items, both
shoulder slings to `long_gun` items and the scabbard to `sword` items.
Other starter compartments accept any tag.
Storage placements determine weapon-switch access times; ammo remains separate.

The **Arming Sword** starts in the scabbard at the upper left of the backpack.
Open Inventory with **F1**, drag the sword to an action shortcut and select
that shortcut to equip it. It already has a grip. Left-click and drag to swing,
or right-click to thrust. Both attacks use impact damage and stop at the first
solid contact, like the gripped Reference Axe. Both edges can sever joints on
a swing, including along the taper. The separate thrust point can puncture
without severing. The handle and crossguard deal blunt damage.
Picking the sword back up returns it to an empty scabbard.

Inventory releases the cursor. Click an item once to pick it up; it follows the
pointer after releasing the mouse button. Click again to place it. Details follow
the hovered item until pickup, then stay on the held item. A text hint describes
the current placement, swap, merge or rejection alongside the colored preview.
Each mouse-wheel notch rotates the held item 90°;
the opposite direction reverses rotation. Green previews indicate free space,
yellow indicates a swap, and red indicates a rejected placement. A drop must fit
entirely inside one compartment and may overlap at most one other item. Pickup
is instant; a valid drop charges each distinct source/destination compartment's
base once, plus both backpack footprint adjustments. Returning to the exact
pickup compartment, cell and rotation is free if no other item is displaced.
A pending item stays at the destination with a progress bar, and other inventory
moves/rotation wait until completion. The world and game/session time keep running.
At completion, swapping immediately holds the displaced item; its next placement
charges its source and destination costs. Click again to place it next.
Closing Inventory or changing pages lets a confirmed move into free space or
a stack merge finish in the background. Reopen Inventory to see any remaining
time. Leaving with an item still on the pointer or a swap awaiting another
destination restores the original placements. Right-click or loss of focus
while in Inventory also cancels the unfinished chain.
A completed free-space placement finishes the chain. Cancellation requires no
time. Backpack main compartments start from their former bottom-row base times
(sling bag 1.22s, tactical backpack 3.08s, hiking backpack 4.45s). Access adds a
linear penalty for the largest occupied-cell count above the item and subtracts
a bonus for the mean count below it. Item details show the adjusted time.
Swaps use the incoming item's destination scores and save the outgoing item's
source scores for its next placement. The exchanged pair is excluded from scoring.
Body slots and external pockets keep fixed access times.
See [the scoring rules](../storage/SCHEMA.md#catalog-fields) for the formula and
configurable penalty/bonus values.
Completed moves update session state. In multiplayer the server validates
the moves and sends back the resulting inventory. Neither mode edits the
starting TOML file.

[skills.rml](../ui/skills.rml) uses the character studio's neutral panels and
controls while retaining the in-game tabs and shortcut strip. Available melee
actions and saved combos are on the left; the wider center panel has a combo
name field, six compact numbered steps, Reset and Save Combo. The right panel
shows the action-details placeholder and an inactive Add to Combo button.
Group headings, step numbers and hover fills stay neutral, with coral reserved
for navigation highlights. Skills-specific layout and colors live in
[skills.rcss](../ui/skills.rcss). Combo editing, saving and execution remain
layout placeholders; they do not change melee combat.
Inventory uses the upper half of the right column for compact item details.
The lower half is a scrollable ground grid showing equippable items within two
metres of the player's feet (distance to each item's collider). It starts at
the top each time Inventory opens. Click a carried item, then the ground grid,
to drop it physically. Weapons use their actual models. Ammo stacks use small
olive boxes. Dropping commits the placement chain
and removes the item from usable equipment/ammo. Click a ground item, then a
free, compatible inventory footprint, to acquire it. Ground transfers are
immediate once any reload or weapon switch finishes. You can still move items
between carried compartments during either action. Their access timers apply.
Right-click or leaving the screen before placing a ground item leaves it in the
world. Multiplayer checks reach and ownership on the server; another player's
pickup can invalidate an item shown locally. Grabbable scenery props are separate
from equippable items and do not appear in this grid.
[skills.toml](../skills.toml) registers the available melee actions in `[melee]`:
`punch = "Punch"` uses the empty definition
[skills/melee/punch.skill.toml](../skills/melee/punch.skill.toml). To list another
action, add an ID/display-name entry and a matching `skills/melee/<id>.skill.toml`
file. IDs use lowercase ASCII letters, digits and underscores. Empty definition
files are valid; missing or malformed registered files are errors. Unregistered
files are ignored. The list loads when Skills first opens and is cached for the
session. Display names are shown without stats or attack descriptions.
Both screens use
[loadout.rml](../ui/loadout.rml) for the header and identical 0–9 action shortcuts,
styled by [loadout.rcss](../ui/loadout.rcss) and the HUD stylesheet.
The shared hotbar reads owned weapon IDs and slots from
[inventory.toml](../inventory.toml), using inventory labels from
[storage/weapons/*.inventory.toml](../storage/weapons/README.md). The starter shortcuts
include Object handling, Punch, Kick, firearms, an HE grenade, a stake and Axe.
Their positions come from that configuration. Item descriptors carry N×M grid
footprints separately from gameplay settings in `storage/weapons/*.gameplay.toml`.
Ownership and shortcuts are loaded with the player inventory at startup.
Picking up a firearm, melee weapon, HE grenade, Molotov or spray can assigns
it to the first empty slot from **0** through **9**. Additional HE grenades or
Molotovs need no extra shortcut while a carried one of that type has a binding. You can still
bind each copy yourself. A full bar lets you pick up the item. Existing assignments
stay in place. Reserve ammunition leaves the bar unchanged.
On Inventory or Skills, drag an item or skill onto a hotbar slot, or select it
and press **0–9**, to assign it instantly. The item keeps its storage position
and rotation. Drag between hotbar slots to swap assignments; right-click an idle
slot to clear it. Finish or cancel an unfinished storage swap before assigning
its held item. Assignments are shared between both pages and last for the session.
In gameplay, number keys and the mouse wheel preview shortcuts; left click
confirms and starts the normal timed equipment change. Combo execution remains
unimplemented.
Inventory cells, ground items, drag previews, item details, medical supplies
and inventory drawers show cached item images. The tactical backpack uses
24 dp cells, with pocket names and access times beside the upper and lower grids.
Hover over an item to see its compartment name and exact quantity. A compact
unit badge marks litres or metres in narrow cells. Authored items ship
with [prepared images](../storage/previews/README.md). Generated items receive a
local preview when first stored, or when within ground-inventory reach while
Inventory is open. Changes to crafted geometry create a new preview. Images use
consistent lighting and rotate with inventory placement. The Skills list reuses
the HUD's fist artwork for Punch and an amber running figure for Kick. Bundled fonts and
the HUD backend are shared; each screen is cached until the session ends.

After building `test_hud`, capture the screens without loading town data:

```bash
./build/test_hud build/loadout
# Writes build/loadout-{inventory,skills,health,map}.ppm, plus small captures.
```

[health.rml](../ui/health.rml) shows health, stamina, strain, weariness, pain
tolerance and temporary pain relief alongside all 29 medical body locations.
Hover over a region of the silhouette to see its name. The player's right
appears on the left. Each region is tinted green through yellow to red using the highest felt pain
or weakness on that part. Recorded injuries have a minimum display score of 15%;
bleeding or swelling raises that minimum to 50%, and infection to 75%. These
presentation scores introduce no medical effects. Injury notes beside the
relevant parts show every injury, pain, weakness and condition, with connecting
lines. Crowded notes scroll without overlapping. Percentages retain unbounded
strain values; the Health page's compact tracks cap their visual fill at 100%.

On **F3**, click an injured region to cycle through its wounds, or click a
specific note. Blood loss and minor bruises appear below the diagram as
selectable systemic records. The initial selection prioritizes bleeding.
Selection stays on the same wound as it heals. Unknown stats show `--`.

**Injury effects** shows the combined changes to speed, forward and lateral
acceleration, punch strength, grip, punch return time and block stamina cost.
These percentages isolate injuries from equipment and fatigue. The limp label
uses the same severity as the walking animation, split into thirds for mild,
moderate and severe. The label adds no speed penalty.

**Injury details** shows the selected wound's cause, damage, pain, weakness,
conditions and treatments. The blood loss rate totals all active bleeds.
Recovery estimates show the remaining game time at the current
rate if the player stays awake or sleeps throughout. They update as wounds
heal and account for the injury type, the player's regeneration and any advanced dressing.
Ongoing bleeding makes the systemic blood-loss estimate unavailable until
bleeding stops. A frozen calendar, disabled regeneration or death also prevents
a countdown.

**Carried supplies** lists nonempty items tagged `medical`, with quantities and
locations. Choose **Apply** for a dressing or splint, or **Take** for a
painkiller. In standalone and multiplayer, each successful treatment
consumes one unit immediately.

| Supply | Starting count | Effect |
| --- | ---: | --- |
| Bandage | 4 | Stops bleeding |
| Advanced bandage | 2 | Stops bleeding and speeds healing by 100% for punctures or 50% for cuts |
| Painkiller | 3 | Reduces pain across all injuries by 20 points at average muscle mass. Each dose fades linearly over four game hours. |
| Splint | 2 | Reduces current limb weakness by 75% for sprains, 60% for fractures and 50% otherwise |

Both kinds of dressing require active bleeding. A wound can receive one dressing
and one splint. Splints require positive limb weakness. Both effects last until
the wound heals. Systemic records recover through regeneration alone.

**Pain relief** applies to all present and new injuries. A dose starts at
17–21.5 percentage points depending on [muscle mass](PLAYER_ATTRIBUTES.md#muscle-mass).
You can take another while you still feel pain and total relief is below
60 points. Each dose fades independently. At average muscle mass, taking a
second dose two hours after the first gives 30 points of relief. Two hours
later the first dose expires and the second still gives 10 points.

The Health page shows the combined relief, number of overlapping doses and
time until the last dose expires. Relief leaves weakness, bleeding, regeneration
and pain tolerance unchanged. A paused game clock pauses all doses.

### Injury types and recovery

Player default health is **1.0 = 100%**. Its base capacity lives in
[player attributes](PLAYER_ATTRIBUTES.md). Zombie and undead dog maximum health
remains **1.0**. Current player health is
`base health * max(0, 1 - sum(injury damage))`. The [injury profiles](../src/player_injury_profile.hpp)
set initial pain and weakness as multiples of the fraction of base health lost.
Both scores cap at 100% and decrease in proportion to remaining damage.
Times below use the default regeneration rate while awake, without treatment.

| Cause | Injury | Pain | Weakness | Blood loss per game hour | Recovery |
| --- | --- | ---: | ---: | ---: | ---: |
| Direct zombie hit | Cut | 3× | 1.5× | 1% | 48h |
| Glancing or weak zombie hit | Abrasion | 1× | 0 | None | 16h |
| Dog bite | Puncture | 4× | 2.5× | 1.5% | 64h |
| [Bird pass](#bird-flocks) | One abrasion per pass | 1× | 0 | None | 16h |
| Successful block | Forearm bruise | 3× | 0 | None | 24h |
| Hard landing | Ankle or wrist sprain | 4× | 6× | None | 60h |
| Severe fall | Limb fracture | 3× | 5× | None | 96h |
| Body impact | Blunt trauma | 3× | 2× | None | 60h |

A zombie hit grazes if it carries less than 75% of normal attack damage or
travels across the edge of the body within 30° of a tangent in the horizontal
plane. Grazes cost at most 0.05 health. A direct 10% hit causes 30% pain and
15% weakness. Blocking that hit leaves 3% damage, 9% pain and no weakness.

All landings use [one damage curve](../src/player_landing.cpp) based on
downward speed just before contact. Ordinary jumps and vaults onto nearby
ground are safe. Falling after a window climb can injure you.

| Downward speed | Damage as a fraction of base health |
| --- | --- |
| Below 7 m/s | None |
| 7 to 9 m/s | Rises by 1.5 percentage points per m/s from 6% to 9% |
| 9 to 10 m/s | Blends smoothly into the fracture curve at 18% |
| 10 to 11.5 m/s | Rises by 2 percentage points per m/s to 21% |
| Above 11.5 m/s | With `x` in m/s above 11.5, `0.21 + 0.02x + kx²`, up to 100% |

During ordinary movement, **7 m/s** causes an ankle sprain and **10 m/s**
causes a lower leg fracture. These speeds correspond to drops of roughly
2.5 m and 5.1 m from rest. Moving left at touchdown injures the left leg.
Other ordinary landings affect the right leg.

In a [physical fall](#prototype-vehicles), the game samples the whole body's
downward speed before the first ground contact. It groups the next 0.30 s of
ground contacts into that landing. Each site carrying at least 5% of the
normal impulse receives its share of the damage. Two equally loaded feet
split the same total that one foot would take. A head-first fall can injure
the head without hurting either leg.

The coefficient `k` averages the contacted regions by their share of the load.
It is 0.002 for limbs, 0.003 for the torso and pelvis, and 0.006 for the head.
A successful roll lowers the coefficient for regions other than the head to
0.0005. At 15 m/s, a feet-first landing costs about 30% of base health and a
head-first landing costs about 35%. At 11.5 m/s both cost 21%.

At 10 m/s or more, a limb carrying at least 9 percentage points of damage
can fracture. An ankle or wrist carrying at least 3 points can sprain.
Other contacts that take a share of the landing cause blunt trauma.
These injuries cause swelling without bleeding.
For a typical fall, a splint eases the limp first. Pain relief can help
further once pain is the larger remaining penalty.

The [location resolver](../src/player_hit_location.cpp)
uses the first swept hand or bird position, the dog's mouth at its bite frame,
or the contacting side of a fallback lunge at torso height. It compares the
contact to 29 body regions using the player's body yaw, posture and lean.
It uses the solved arms when active and estimates the remaining anatomy
from the movement pose. These estimates leave collision and reach unchanged.
A successful guard assigns the reduced wound to the nearest raised forearm.

Leg wounds affect movement. [Arm wounds](#arm-injuries) affect punches,
blocking and grip strength on the injured side. Bleeding wounds contribute
to one accumulating systemic blood-loss injury that also regenerates.
Minor bruises are a separate systemic record.

Current blood loss above **25%** causes tunnel vision. The fully clear area
shrinks linearly from the full screen at 25% blood loss to a central oval covering
one quarter at 100%: 50% blood loss leaves 75% clear, and 75% leaves 50% clear.
A smooth gradient fades to black outside the oval. This uses current blood-loss
damage, so the opening widens again as blood loss heals; other injury damage does
not trigger it. Standalone and
multiplayer apply it over the world and weapon view, including scopes, before
drawing the HUD so health information and controls remain readable.

**Base health regeneration** defaults to 50% of each wound's original damage
per game day before its type and dressing modifiers. Sleeping doubles healing
speed. Guards heal at the awake rate even while the shared clock runs faster.
An advanced bandage brings both a fresh cut and a fresh puncture down to
32 awake game hours or 16 sleeping hours. Healing continues while menus are
open, follows the configured day length and pauses with a frozen calendar.
At zero damage the injury disappears together with its bleeding and limb
penalties. Dead players do not regenerate. Bandages never restore health directly.

### Map

[map.rml](../ui/map.rml)
fits the entire Sentinel image using its width and height in world metres.
A metre has the same scale on both axes even for square textures covering
rectangular terrain. The map borrows the same terrain texture as the minimap, uses
nearest filtering and original RGB colors, and draws no road overlay.
Health and Map omit the action hotbar. Scenes without satellite imagery show
`NO MAP AVAILABLE`.

The F4 **Layers** checkboxes start with only the satellite image enabled.
Selections survive closing the map during play and leave the minimap unchanged.
Forest shows mapped patches with clearings. Low vegetation covers fields, reeds,
hedges and the 8 m cells occupied by scrub. The standalone viewer needs
`--crops` for this layer. Water follows the surface shoreline. Fences appear as
orange lines with pale diamonds at likely openings. The exported panels lack
gate tags. Each loose end can match multiple other ends and nearby fence
runs, including corners, from the sideways squeeze width (46.4 cm including
collision padding, with 1 mm rounding tolerance) through 12 m. At overview
scale, nearby diamonds merge in favour of narrower openings. Zoom to 16× or
more to see all candidates. Markers estimate horizontal gaps only. Obstacles
and the angle of approach can still prevent passage.

On the F4 map, wheel scrolling zooms around the pointer (up to 32×), and a
left-button drag pans without placing a measurement point. Zooming out fully
fits the original image again. Opening the map centers on your current position
as far as the image boundaries allow. While it stays open, **Center on me**
recenters it explicitly.

Your filled green triangle shows your position and facing direction. While you
drive, it points toward the front of the vehicle on both maps, even when you
look around or reverse. The chase camera keeps this behavior for passengers.
On foot or seated in first person without driving, the triangle follows your
view. The compass always follows the camera. Light triangles show other players
and point toward the front of their vehicle when they drive. Hover over a
marker to identify it.

Visible players keep a filled triangle right up to the image boundary. The
map shifts the symbol inward just enough to keep its tip and base visible.
Only players outside the visible area get hollow arrows pointing toward their
location. The client uses existing player and vehicle snapshots.
Measurements stay local. The radial **Mark
location** action creates a shared persistent X at the aimed location. Click an X
on the map, then **Delete selected mark**, to remove it for everyone.

Select **Measure**, then click successive corners to draw connected straight
segments. A dashed preview follows the pointer, with committed distance and
preview distance shown separately. Click the last point again to finish (at
least two points); right-click while drawing removes one point, and removing
the starting point cancels. **From me** starts a new measurement at your current
position, which stays fixed as you move. Distances sum horizontal runtime metres,
without terrain slopes, road snapping, or pathfinding. Point numbers and segment
lengths appear where they fit without overlapping.

Drag a finished point to adjust it. **Clear** removes the measurement and
**New measurement** replaces it. Esc, F4, or switching screens discards an
unfinished line, while a finished line and the zoom/pan view survive reopening
within the same HUD session. Losing focus also cancels unfinished drawing;
closing or losing focus during a point adjustment restores that point. A drag
threshold of four design pixels prevents panning from adding measurement points.

### Settings

**F12** opens/closes Settings; its tab sits on the far right of the shared
in-game header. **Tab** toggles mouse capture during gameplay. **End** frames
the scene in the standalone viewer. Gameplay continues while Settings is open.
The **Graphics** tab contains display and rendering controls. The **Audio** tab
contains game volume.

Switching to another application releases the mouse and cancels held actions.
Returning restores mouse look or the free cursor, whichever was active.
An unfocused window keeps its usual frame rate and sound. Minimizing the
window stops drawing and limits the loop to 60 Hz while simulation continues.
[Audio playback](AUDIO.md) pauses while minimized or while the desktop is locked.

**Display mode** switches live between **Windowed**, **Maximized** (the default)
and **Fullscreen**. Fullscreen attaches the existing GLFW window to the monitor
and hides the title bar. Returning to Windowed restores the window size and
position. **Render resolution** selects 960x540, 1280x720 or 1920x1080 for the
world and held weapon. Menus, HUD and pointer coordinates retain native window
resolution.

**OpenGL** is selected once at startup. The default `--opengl-version auto`
requests a 3.3 Core context. If the driver supplies OpenGL 4.3 or newer and
GLSL 4.30 or newer, the renderer uses the 4.3 target and compiles the shared
shaders as GLSL 430. Otherwise it uses the 3.3 target and GLSL 330. Startup
prints both the selected target and the actual context version.

Use `--opengl-version 3.3` to stay on the baseline shaders. On a driver that
returns exactly the requested version, `--opengl-version 4.3` asks for the
newer context explicitly. If creation fails the application retries with 3.3.
Both overrides apply only to that launch. OpenGL 3.3 Core is the minimum.
The experimental viewer-only `--gpu-trees` option remains independent.

**GPU queue (frames)** defaults to **Driver** (`--gpu-queue-limit 0`).
The game adds no limit in this mode. Select **1**, **2** or **3** to limit
outstanding OpenGL frames. For example, `--gpu-queue-limit 3` waits for
the first frame's GPU work to finish before starting a fourth. Smaller
limits can reduce queued work but leave less overlap between CPU and GPU.
This setting is independent of VSync and imposes no fixed FPS target.

**Distant scenery** offers 250 m, 500 m, 750 m, 1000 m and Disabled. The
default uses one image at 1000 m. It usually refreshes at 15 Hz, slowing to
5 Hz in steady views and speeding up during sharp turns. **Predict turns**
is on by default. It [aims a wider distant image into smooth turns](DISTANT_SCENE_CACHE.md#predicting-turns)
so more frames can reuse it. Nearby objects still follow the live camera.
Use `--no-predictive-scenery` or `--predictive-scenery` at startup.
Ordinary captures can briefly expose gaps at the edges. **Use texture atlas** updates distant groups
independently as you move. Edges can shift or soften. Changing the checkbox
preserves the distance. Disabled renders distant scenery live in either mode.
During gameplay, **F7** toggles distant scenery caching. Turning it back on
selects 1000 m and keeps the selected cache mode. F7 has no effect while
Settings is open.
`--distant-scene-cache` overrides the saved distance with 1000 m on startup.

Shadow casters uses cumulative stops: None, Buildings, +Trees, +NPCs, +Objects.
Trees includes vegetation; NPCs includes zombies and dogs; Objects includes cars,
boxes, forest props and grenades. Changing the level applies the same policy
to sunlight and flashlight shadows. Other live settings, including F7 and sun
shadow resolution, preserve individual viewer shadow overrides for the session.
Pigeons remain non-casters.

**Sun shadow resolution** switches immediately between 1024, 2048 and 3072
pixels per side. The default of 3072 gives the finest shadow edges. Lower
sizes reduce GPU work and memory use. The setting preserves the caster
selection, shadow distance and flashlight resolution.

**Lower detail for NPCs and cars** defaults off. When enabled, NPC and car meshes with
prepared LoDs start at LOD1 even up close, while farther levels keep their normal
selection. Wounded/severed zombie surfaces retain their required original
vertex topology, and assets without a prepared lower mesh retain their fallback.

**Cosmetic detail** changes foliage, wall, ground and vehicle finishes
immediately in both applications. All four stops preserve tree silhouettes,
canopy shade from neighbouring trees, car colours, lamp signals, crash
damage, sunlight, sky and haze. Mesh detail, AO, shadows and distant
scenery remain separate settings.

| Stop | Trees and shrubs | Walls and ground | Cars |
| --- | --- | --- | --- |
| Off | Original leaf colours with canopy shade | Base colours, eaves and plinths | Original finishes and paint variants |
| Low | Warm treetops and cool lower branches | Simple wall texture, grass colour and road grain | Faded paint, baked panel shading and dust |
| Cached (default) | Low plus softly grouped leaves | Full weathering, gravel and directional grass. Reuse nearby wall and ground shading in daylight | Detailed wear, moving highlights and glass reflections |
| Full | Cached plus dappled light across the crown | Same effects with wall and ground materials evaluated directly each frame | Same as Cached |

Cached may soften fine patterns on a wall or road. Select Full for close
inspection. Both preserve sharp gravel and stains near the base of a wall.
The [foundation treatment](../assets/terrain/README.md#shoulders-soil-and-grass-blades)
follows the existing facade wear. Pristine houses have no added grime.
Off and Low skip the nearby ground capture, including weeds and soil borders.
Off uses separate shaders for the base materials. All four settings have
dedicated tree shaders in clear daylight. The distant ground tint follows
the ground textures and switches off with them. Changing the slider
invalidates cached scenery and vegetation so the new colours appear immediately.

During loading, both applications draw hidden 128×72 views of the starting
scene, a nearby car, a facade and the ground where available. These draws
prepare the main scenery and vehicle shaders even when the player starts
in the forest. The loading views also draw a solid mesh followed by an
instanced item to prepare the first furnished interior. The sample never
enters the inventory or physics world.
Loading also exercises the selected shadow casters. The first player
render target prepares bullet decals, combat effects and both the
[close crowd depth pass](benchmarks/crowd-depth-2026-12-27.md) and its
daylight colour pass. Drivers can compile separate variants for car bodies
and moving wheels, and for intact and severed actors. The hidden views
exercise those layouts with the startup material setting, including the
streetlight programs when the map has working lamps. See the
[first-use and replay measurements](benchmarks/replay-2027-01-01.md).
Changing to Cached reuses the loaded programs and wall index. The first
visible frames populate material pages for the current view.
See the [loading and first-use measurements](benchmarks/cache-warmup-2026-12-27.md).
In daylight, nearby opaque facades can write depth before the building
colour pass so walls behind them cost less to shade. The original meshes
retain their window openings and draw order. See the [residential lane
measurements](benchmarks/residential-lane-2026-12-27.md).
The [Off measurements](benchmarks/cosmetic-off-2026-12-27.md) cover frame
times with both AO settings and the cost of the first frame after a switch.
The [foliage measurements](benchmarks/foliage-detail-2026-12-27.md) compare
the four stops against the original crown lighting.

**Ambient occlusion** controls extra shading where nearby surfaces meet.
The slider applies immediately in both applications.

| Stop | Live shading |
| --- | --- |
| Baked Only (default) | Keep existing surface shading and contact shadows. Skip live AO and release its render targets. |
| Baked + Cars | Use Full sampling around visible cars, including the ground beneath them. Fade out within 65 cm of the body. Skip both passes when no cars are close enough. |
| Balanced | Prepare depth at half width and height, then estimate shading at quarter width and height. Shadows on thin edges can soften or disappear. |
| Full | Shade the scene at half the render width and height, retaining finer detail. |

“Baked” refers to the shading already in the assets and materials. Cosmetic
detail still controls finishes such as soil around tree roots. The slider
requires no new map bake. Tree and crop cards neither cast nor receive
live ambient occlusion. Grass receives the ground’s occlusion and lighting.
Individual blades add no depth or shadow casters.

Each live estimate uses four occlusion samples plus nearby depths for the
surface normal. A depth-aware filter smooths the result at render resolution.
Balanced skips foliage while preparing a separate depth image, then uses
four fixed filter offsets. It fades unreliable samples along thin silhouettes
to limit flicker in motion. The final depth and foliage checks still use the
original render resolution.
Shading fades between 20 and 35 m of camera depth. Only visible geometry
contributes, so shading can change near the screen edges.

The viewer accepts `--ambient-occlusion baked-only|baked-cars|balanced|full`.
Both applications save the same names in `graphics.ambient_occlusion_quality`.
A missing setting selects Baked Only.

**Other cars' headlights** limits the range of other drivers' beams in your
view. Choose **Off**, **2 m**, **10 m**, **30 m** or **60 m** under
**F12 → Graphics**. Off hides their headlamps' glow and removes their beams
from surfaces and rain. It leaves brake and reverse lights alone. Your car
keeps its full 60 m beam as a driver or passenger. When you get out, the
limit applies to that car too. The **30 m** and **60 m** presets
[shorten distant beams](#prototype-vehicles) to 15 m and 30 m respectively.
The **2 m** and **10 m** presets stay fixed.
The game saves `graphics.remote_headlight_range_meters` in metres, with
`0` for Off. Older settings keep the 60 m default.

**Vehicle lights illuminate surroundings** is on by default. Turn it off under
**F12 → Graphics → Meshes and lighting** to stop all vehicles, including
your own, from lighting nearby surfaces and rain. Enabled lenses still glow.
The change takes effect immediately and applies only to your view.

In multiplayer, the Audio tab also controls Opus voice mode, incoming voice volume,
microphone sensitivity, activation level and pause allowance, with a microphone
test. See [voice controls and limits](AUDIO.md#multiplayer-voice-chat).

The Audio tab adjusts master game volume from 0% (muted) to 100%, with the existing
60% volume as the default. Changes apply immediately to ambience, effects and voices,
including sounds already playing. **Reset Graphics** and **Reset Audio** reset only
their own tab. Volume never changes gameplay hearing or other applications.

Graphics and audio settings save automatically to `userdata/settings.toml` beside the running
executable: `build/userdata/settings.toml` for the development viewer, or
`build/multiplayer/userdata/settings.toml` for the client. Installed games use
`userdata` in their own executable directory, regardless of the working directory.
Character-profile overrides do not relocate this shared settings file.
Under `[graphics]`, `window_mode` accepts `"windowed"`, `"maximized"` or
`"fullscreen"`. The startup preference `opengl_version` accepts
`"auto"` (default), `"3.3"` or `"4.3"`. Automatic selection runs on every
launch. Optional fields default to `predictive_scenery = true`,
`gpu_queue_limit = 0` and `sun_shadow_resolution = 3072` for missing fields.
The slider saves `cosmetic_detail` as `"off"`, `"low"`, `"cached"` or `"full"`.
It defaults to Cached. Only shared settings schema 2 is supported.
`window_mode` is required. The former `graphics.toml` file is ignored.

Saved preferences load before explicit command-line options, which take precedence
for that launch. The client also retains saved choices when starting another session
from the menu. Missing saves use defaults; malformed or unsupported saves are reported
and left untouched until a setting is changed or defaults are reset. Writes validate
a temporary file and replace the previous save atomically.

**Reset Graphics** preserves the startup OpenGL preference and restores Maximized,
1280x720, driver-managed GPU queue,
single-image caching at 1000 m with turn prediction,
+Objects shadow casters, 3072 sun shadow resolution, highest mesh detail allowed,
Cached cosmetic detail, vehicle lighting on, a 60 m limit for other cars'
headlights and Baked Only ambient occlusion.
F7 cache changes are saved too. Preferences are local and do not change collision, AI, networking or fingerprints.

For reproducible in-game captures, use `--hud-screen inventory`,
`--hud-screen skills`, `--hud-screen health`, `--hud-screen map` or `--hud-screen settings` with the
viewer's normal map, camera and screenshot options:

```bash
./build/godollo_viewer output/godollo.glb --spawn 100 100 --hud-screen inventory \
  --hidden --fixed-step --frames 3 --screenshot build/inventory-ingame.ppm
```

## Linux dependencies

Install a C++17 compiler, CMake 3.22 or newer, Bash, Python 3, OpenGL development
headers/libraries, OpenSSL development headers, and X11 development packages. A GPU driver supporting OpenGL
3.3 and a working desktop display are required for normal interactive use.
Python 3.12 can generate the tiny test asset and build the [pinned FFmpeg
libraries](REPLAY.md#building-and-redistributing-the-libraries) for instant replay.
The library build also needs NASM and libva development headers.

Ubuntu / Debian:

```bash
sudo apt install build-essential cmake python3 pkg-config libgl1-mesa-dev nasm libva-dev \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libssl-dev fonts-dejavu-core
```

Fedora:

```bash
sudo dnf install gcc-c++ cmake python3 pkgconf-pkg-config mesa-libGL-devel nasm libva-devel \
  libX11-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel openssl-devel dejavu-sans-fonts
```

CMake downloads pinned versions of [GLFW 3.4](https://github.com/glfw/glfw/releases/tag/3.4),
[GLM 1.0.1](https://github.com/g-truc/glm/releases/tag/1.0.1), and
[tinygltf 2.9.7](https://github.com/syoyo/tinygltf/releases/tag/v2.9.7), verifying
each archive's SHA-256. It also fetches a pinned Box3D commit for door and ragdoll physics.
The [compressed asset pipeline](ASSET_COMPRESSION.md) uses KTX-Software 4.4.2
and pinned stb headers. CMake uses an installed static Zstandard library or
builds version 1.5.7. Server-only builds skip KTX and the texture baker.
Audio uses [OpenAL Soft 1.24.3](https://github.com/kcat/openal-soft/releases/tag/1.24.3),
also pinned and hash-checked, with its built-in HRTF data.
The HUD uses [RmlUi 6.3](https://github.com/mikke89/RmlUi/releases/tag/6.3).
It uses an installed FreeType development package when available, otherwise
CMake builds pinned, hash-checked FreeType 2.13.3. Headless/server-only builds
(`GD_VIEWER=OFF`) do not fetch or link either UI dependency.
Portions of this software are copyright © 2024 The FreeType Project
(www.freetype.org). All rights reserved.
The first configure needs network access. Downloads live
under `build/_archives/`; extracted dependencies and their build products live
under `build/_deps/`. Their examples, tests, and install targets are disabled.
Subsequent builds reuse these files. No global C++ dependency installation is
performed.

OpenSSL's crypto library verifies the map and tree asset fingerprints in a
placement layer. The viewer reads local files; this does not enable downloads.

The default backend is X11, including XWayland in Wayland desktop sessions.
For native Wayland, additionally install `libwayland-dev libxkbcommon-dev
wayland-protocols extra-cmake-modules` on Ubuntu/Debian or `wayland-devel
libxkbcommon-devel wayland-protocols-devel extra-cmake-modules` on Fedora, then
configure with `-DGLFW_BUILD_WAYLAND=ON`. Set `-DGLFW_BUILD_X11=OFF` if you only
want the native Wayland backend.

## Configure, build, and run

From the repository root:

```bash
cmake -S . -B build
cmake --build build -j
./build/godollo_viewer
```

The default build is Debug and requests an OpenGL debug context. Use
`-DCMAKE_BUILD_TYPE=Release` for an optimized build. All compiler output,
executables, CMake files, and dependency code stay in `build/`.

The default build generates `assets/test.glb` from
`tools/create_test_asset.py`, using only Python's standard library. This tiny
textured model can be regenerated at any time:

```bash
python3 tools/create_test_asset.py --output assets/test.glb
```

Open a scene generated in this repository or any other glTF 2.0 scene:

```bash
./build/godollo_viewer output/godollo.glb
./build/godollo_viewer ../generator/output/godollo.glb
./build/godollo_viewer /path/to/scene.gltf
./build/godollo_viewer --help
```

Paths supplied on the command line are relative to the current working
directory. The default asset and shader directory are recorded as absolute
source paths at configure time, so the executable can be launched from another
directory. Reconfigure if you move the checkout. The executable is intended to
run from the checkout; it is not a standalone install bundle.

### Experimental Vulkan scene viewer

OpenGL is the default on every launch, including builds with both renderers.
The standalone viewer can also draw a live daytime map with Vulkan 1.3.
The Vulkan path uses a GLFW window without an OpenGL context. It shares
the map loader, camera rig, walking collision, visibility queries, tree
cards and terrain texture preparation with the normal viewer. See the
[Vulkan development plan](../tasks/vulkan-renderer.md) for what remains.

The Vulkan option is off in a fresh build. In addition to the usual
dependencies, install Vulkan 1.3 development headers including Vulkan-Hpp,
the Vulkan loader, a suitable graphics driver and `glslangValidator`.
On Linux the additional development packages are commonly named
`libvulkan-dev` and `glslang-tools`. Keep the normal build in `build/`
and use a second CMake directory for experiments. This keeps the Vulkan
loader dependency out of the default executable. Each directory produces
a `godollo_viewer` executable. The experimental build includes both paths.

```bash
cmake -S . -B build-vulkan -DGD_VULKAN=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-vulkan --target godollo_viewer -j4
./build-vulkan/godollo_viewer output/godollo.glb --renderer vulkan --spawn -526.465 296.095
./build-vulkan/godollo_viewer output/godollo.glb --renderer vulkan --spawn 2354.35 -1250.22
```

The two examples start in town and in the forest. Omit `--spawn` for the
overview or use `--fps` for a central walking spawn. **F8** enables flight
and **F9** switches to walking. Use the mouse to look, WASD to move, Shift
for speed, Q/E to descend or ascend, and the wheel to change flight speed.
Right click changes zoom. Space, Ctrl and C control jumping, crouching and
prone movement while walking. **Tab** releases or captures the pointer.
**End** frames the map in flight. **Escape** exits.

This preview renders scenery, forest volumes, instanced trees and shrubs,
sun shadows, a sky gradient and haze. It uses simplified lighting, ground,
walls and water. Doors and windows are static. Gameplay actors, vehicles,
streamed interiors, interaction, weather, the HUD and audio remain in the
OpenGL viewer. Multiplayer is unchanged. Select the backend at launch.
To return to the full game, restart without `--renderer` or pass
`--renderer opengl`. The choice is never saved.

- The renderer uses the window framebuffer size. Use `--windowed` with
  `--resolution` for a fixed capture size. Maximized windows render at
  desktop resolution. The compiled SPIR-V files live in the build tree
  under `shaders/vulkan/`.
- The default uses 2×2 fragment shading on terrain if the GPU supports
  it and 1×1 otherwise. `--terrain-material full` forces 1×1. In Vulkan,
  `half` also requests 2×2 with the same fallback. Coverage and depth
  remain full resolution. The startup log reports the selected rate.
  See the [live viewer measurements](benchmarks/vulkan-materials-2026-12-20.md#live-vulkan-scene-viewer).
- `--no-shadows`, `--no-tree-shadows`, `--sun-shadow-resolution`,
  `--no-sun-receiver-culling`, `--no-trees`, `--no-forests`, `--old-forest-distance`, `--no-haze` and
  `--no-sky` are useful comparisons. `--profile` reports wall time
  including presentation, sun draw ranges and tree caster counts. On
  timestamp-capable graphics queues it also reports mean sun GPU time.
  Runs of at least 60 frames report the 30 warmup frames separately.
  Screenshots add a synchronous readback on the last frame.
- An unavailable Vulkan backend gives an error. A Vulkan-enabled executable
  needs the Vulkan loader at launch. Reconfigure with `-DGD_VULKAN=OFF` and
  rebuild to remove this dependency.

The graphics regression checks texture orientation, alpha masking, offscreen
shadow casters, depth, both terrain settings and framebuffer resizing. Like hidden captures,
it needs an accessible display. The test target requires `BUILD_TESTING=ON`
(the default).

```bash
cmake --build build-vulkan --target test_vulkan_viewer -j4
ctest --test-dir build-vulkan -R '^viewer_vulkan$' --output-on-failure
./build-vulkan/godollo_viewer output/godollo.glb --renderer vulkan --windowed \
  --resolution 1280x720 --hidden --fixed-step --frames 4 \
  --spawn -526.465 296.095 --screenshot build-vulkan/vulkan-town.ppm
```

### Optional cached ThinLTO on Linux

For a Release build with cross-file optimization, use a separate build
directory and set `GD_THINLTO=ON`. The option defaults to off. This path
requires Clang, GNU gold (`ld.gold`), the matching LLVMgold plugin,
`llvm-ar` and `llvm-ranlib`. The example uses LLVM 19.

```bash
cmake -S . -B build-thinlto -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang-19 -DCMAKE_CXX_COMPILER=clang++-19 \
  -DGD_THINLTO=ON
cmake --build build-thinlto --target godollo_viewer -j4
./build-thinlto/godollo_viewer output/godollo.glb
```

For the [multiplayer builds](../multiplayer/README.md#build), add
`-DGD_MULTIPLAYER=ON` to the configure command and build the
`godollo_client` and `godollo_server` targets. Use `--config Release`
when building with a multi-configuration generator.

The [CMake option](../cmake/ReleaseOptimizations.cmake) applies only to Release targets
in the project and multiplayer directories. Dependencies keep their own
settings. The first link compiles the optimized modules. Subsequent links
reuse matching objects in `build-thinlto/thinlto-cache/`. Keep using the same
build directory to benefit from the cache. To compare plain Clang, set
`-DGD_THINLTO=OFF` in a second Clang build directory.

ThinLTO needs no training run. See the [runtime and link measurements](benchmarks/clang-thinlto-2026-12-19.md)
for the cost of a cold link and the effect of profile-guided optimization (PGO).

### Linux distribution with ThinLTO and PGO

Ordinary Release builds and the GitHub **Build apps** workflow leave both
optimizations off. For a Linux distribution from a prepared checkout, run
the [distribution builder](../tools/build_linux_distribution.py) from the
repository root. It builds the viewer, dedicated server and client and
creates the [Linux client package](../multiplayer/linux/README.md).

Use the [multiplayer dependencies](../multiplayer/README.md#build), the
ThinLTO tools above, GNU BFD (`ld.bfd`), Clang's profile runtime and a
matching `llvm-profdata`. The client packager expects a Debian-compatible
x86-64 system. Prepare the [HUD icons](../gui/README.md) and the standard
Gödöllő town with its runtime assets first. The training walks need a
working OpenGL display even though their windows are hidden.

```bash
python3 tools/build_linux_distribution.py --llvm-version 19 -j 4
```

Omit `--llvm-version` for unsuffixed LLVM tools. Use `--map` for another
path to the prepared town and `--build-dir` to change the output root.
For a custom Protobuf build pass `--protobuf-license /path/to/LICENSE`.

1. The script instruments project code in `build-distribution/training/`.
   It links with BFD because gold can discard sections that profile
   counters still reference.
2. It creates fresh window fixtures, runs the regular and damaged street
   walks, simulates four clients on the server and runs all four CPU
   visibility cases. Each run has isolated saves and settings. Only these
   four profiles enter `build-distribution/game.profdata`. A failed run
   stops the build before the optimized stage.
3. The script builds with the new profile and cached ThinLTO using gold
   in `build-distribution/release/`. That directory contains
   `godollo_viewer`, `multiplayer/godollo_server`, `multiplayer/godollo_client`
   and `godollo-client-linux-x86_64.tar.gz`. The town asset pack remains
   separate.

Clang can report a hash mismatch for `main` in the multiplayer client and
server. Training uses the viewer and benchmark entry points, so Clang
discards the mismatched counters for those two functions. Matching shared
game code still uses the profile. Investigate mismatches in that shared
code and ensure the sources stay fixed between the two builds.

Rerun the command after changing compiler versions or important workloads.
To reuse a merged profile manually, add
`-DGD_PGO_PROFILE=/absolute/path/to/game.profdata` to a Clang Release
configuration. To instrument a separate build, use `-DGD_PGO_GENERATE=ON`
instead and set `LLVM_PROFILE_FILE` for each training run. The two PGO
options are mutually exclusive and work independently of `GD_THINLTO`.
Clear the profile with `-DGD_PGO_PROFILE=` and disable instrumentation
with `-DGD_PGO_GENERATE=OFF`. These settings affect project Release
targets only.

## Trees

After [preparing tree placements](TREES.md), open the map normally:

```bash
./build/godollo_viewer output/godollo.glb --fps
```

The viewer automatically finds `trees.instances.json` beside the map. It checks
the manifest version and the map/asset SHA-256 fingerprints before loading each
shared tree or pine GLB once. Instance matrices preserve position, independent
horizontal scales, image orientation, and shear. If the adjacent layer is
incompatible, startup explains why it was skipped; an explicitly selected
invalid layer is an error. Regenerate placements after changing the map or
the shared GLBs.

Default preparation combines OSM trees/rows with tuned2 outside OSM forests:
`tools/prepare_trees.py` or `python -m src.generate --trees-only --offline`.
Preparation updates this separate JSON without rebuilding the town. The first
previous dataset is preserved as `trees.original.instances.json` beside the map
and can be selected with `--trees`.

```bash
./build/godollo_viewer output/godollo.glb --trees output/trees.instances.json --fps
./build/godollo_viewer output/godollo.glb --vegetation orthophoto --fps
./build/godollo_viewer output/godollo.glb --vegetation osm --fps
./build/godollo_viewer output/godollo.glb --vegetation sentinel-astra --fps
./build/godollo_viewer output/godollo.glb --no-trees --fps
./build/godollo_viewer output/godollo.glb --no-tree-culling --fps
./build/godollo_viewer output/godollo.glb --no-tree-collisions --fps
```

`--vegetation osm-tuned2|orthophoto|osm|sentinel-astra|none` selects a complete
vegetation preset. The default combines OSM forests, OSM trees and rows, and
additional tuned2 trees, suppressing tuned2 centres within 6 m of OSM trees.
Orthophoto mode uses the preserved CSV detections and original forest polygons.
OSM mode uses only OSM data; Sentinel-Astra generates trees from its polygons.
None disables both forest and individual vegetation. Repeated selections and
combinations with `--trees` overrides are errors. `--forests` was removed. See
[vegetation selection](FORESTS.md#select-one-vegetation-source) and
[OSM preparation](FORESTS.md#optional-openstreetmap-vegetation).

For the optional [fields, hedges, reedbeds and scrub](../assets/crops/README.md), run
`.venv/bin/python tools/prepare_crops.py` against the published map, then
`./build/godollo_viewer output/godollo.glb --crops --spawn 1743.107 1625.182`
to walk in the southeast maize. Try `--spawn -1734 -2329` for Úrréti-nád
or `--spawn 1818.780 575.473` for a roadside hedge. Rebuild the layer
after adding or replacing `water.glb` so stream widths match the map.
The standalone viewer enables rendering, [zombie sight cover](../assets/crops/README.md#zombie-sight)
and [movement noise](AUDIO.md#undergrowth-contact) with any active vegetation
preset. Both `--vegetation none` and `--no-trees` suppress the layer.
Try `--spawn 303.76 1873.19` for scrub along the stream. In daylight the
renderer draws nearby shrub depth before colour by default. Add
`--no-fast-scrub` to compare with the original shader. The optional
`--scrub-clumps` enables the layer and replaces overlapping bushes in
distant blocks with low textured mounds. Gaps between groups stay open.

For dense woodland, try `--vegetation-cache 10` in the standalone viewer.
It reuses colour and depth beyond 10 m while the camera is still. The other
distances are 15 and 20 m. The default is off. This works independently of
`--crops` and the F7 setting. See [eligibility and costs](DISTANT_SCENE_CACHE.md#stationary-vegetation).

Trees use GPU instancing to share geometry and textures. Nearby trees use
four draw calls per species per pass for the current four-card assets. A static
spatial index and per-instance bounds cull trees outside the camera frustum. Bounds include
the complete transformed cards, so a tree can remain visible when its trunk is
outside the view. Materials remain alpha-masked and unlit; opaque
parts write depth while transparent texels do not block the background.
When the scene contains tree instances, the renderer compiles a camera shader
for these unlit masks at load time. It omits actor animation, wounds and
surface-normal lighting while retaining billboard rotation, canopy shading,
local lights and fog. In full daylight without extra point lights or blast-driven
vegetation motion, the camera streams one 32-bit ID per visible tree. The shader
reads the transform and canopy values from a static texture buffer. If the
layer exceeds the device's texture buffer limit, the renderer streams the
full records as it does for twilight, night and blast motion. Direct
rendering and distant captures use the same selection.

When every tree material has a texture and a fixed alpha cutoff, the
renderer compiles a clear daylight colour shader for each cosmetic detail
level during loading. The compiler can remove unused crown lighting calculations.
Low keeps the colour gradient without sampling groups of leaves. Cached
and Full retain their [distinct crown lighting](benchmarks/daylight-tree-detail-2026-12-28.md).

In full daylight above water, with sky lighting and ground fog starting
at the eye, the renderer chooses between these programs and a
[shared daylight shader](benchmarks/daylight-tree-weather-2026-12-30.md).
Scattered clouds, wind, the local flashlight and one car's headlights
can all use the clear program. Overcast, mist, rain, other players'
flashlights, additional headlights, brake or reversing lights and muzzle
flashes use the shared program. It reads the current detail level every
frame. The general shaders cover other conditions, including twilight and
explosions. Tree depth and shadow passes use their own programs.

Flashlights and vehicle lights work in the daylight shader. Up to eight
cars contribute their lights in the same surface lighting pass. The
renderer determines each beam's origin and power from the working lamps
before checking visibility. Looking past one lamp leaves the beam stable.
Each headlight beam fits inside a truncated cone with a wide near end,
except at the 2 m setting, which uses a sphere like the rear lamps.
The renderer tests these volumes against
the camera frustum with a 1 cm margin. Looking back can
skip the forward beam while retaining the brake and reverse lights.
Rain uses the same beams before clipping because the centre of a visible
spray particle or streak can lie outside the frame.

The renderer also bounds the camera distances of lit surfaces. A chase
camera can skip surfaces closer than the start of the beam, half a metre
behind its origin. Rear lamps and other cars can lower this cutoff. The
shader checks each beam's range and a separate sphere enclosing each
car's active rear lamps. It adds the brightness of overlapping headlights
before applying their common color once per pixel. A distant observer
can still see the lit road. The shader skips the local flashlight outside
its cone when no other player is using a flashlight.
The daylight shader also handles the local gun's muzzle flash. The renderer
uses the general lighting shader for additional point lights such as
explosions, torches and other players' muzzle flashes.

In first person, the renderer writes the fitted cabin and steering wheel
to the depth buffer before shading the scenery they hide. Glass stays in
the transparent pass. The optional daylight surface buffer already delays
lighting until after opaque geometry, so it skips the extra depth draw.
The cabin and wheel ignore their own headlights while keeping light from
other cars and handheld flashlights. **Caps Lock** restores the ordinary exterior
rendering path even if a wall pushes the chase camera close to a seat.

For the normal CPU camera view, each branch of the tree index keeps a
limit on how far the camera can move or turn before its visibility needs
another check. A branch near one edge can often test just that plane.
The foreground distance limit has a separate movement budget, so a full
distant capture and a foreground frame can share the same index. Shadow
maps still query their own light volumes.

On OpenGL 3.3, sun and flashlight shadows reuse the tree shader that
accepts full instance records. It tests the authored alpha mask and skips
color shading. Wind already used this shader. The [measured savings](benchmarks/tree-shadow-shader-2026-12-20.md)
apply when tree shadows are on and both changing weather and explicit
tree wind are off.

Distance haze and ground fog apply to their visible texels, so cards blend with
the rest of the scene. Trees also cast alpha-masked sun shadows into the local
shadow map, using a separate query of the light volume. They retain their unlit
color shading and do not receive sun shadow maps. The renderer calculates
neighboring canopy cover once at load. This darkens the lower foliage in
dense stands. With the sky enabled, [Cosmetic detail](#settings) at Low
or higher warms the crown and cools lower branches, including on isolated
trees. Cached and Full sample a coarser mip level to group leaves while
the original sample controls transparency. Nearby branches retain more
fine detail. Full varies the height of the sunlit patches. These effects
fade at dusk and preserve instancing. At night the same cover mutes moonlight
on the lower branches. On terrain and other lit surfaces, a separate cover
and height map dims diffuse light below the trees. The effect fades out
over the last 4 metres below the crowns, leaving higher surfaces exposed.
See [forest canopy shading](FORESTS.md) for the approximation and costs.
`--no-tree-canopy-shading` disables canopy shade and crown lighting for comparison.

[Changing weather](#changing-weather) drives nearby trees and shrubs by
default. Use `--tree-wind` to keep wind at full strength. The wind moves
the tops in waves across the landscape while
keeping the trunks anchored at ground level. Sway fades between 45 and 100 m.
The camera, sun shadows and flashlight shadows use the same animation time.
Wind preserves batching, daylight instance IDs and static trunk collision.
With `--no-weather` and no explicit `--tree-wind`, the tree shaders omit
wind calculations and the renderer retains the original visibility bounds.

Visible trees are ordered near-to-far in stable **8 m camera-depth bands** before
being split into species and LoD batches. Depth is measured along the camera's
view direction using each instance's conservative bounds center, including for
aerial views. Trees at 1,016 m or farther share the last band. Sorting keeps
the same geometry and draw-call count for the color pass.
The renderer stores the final authored bounds centers at upload, including wind
padding. Each center occupies 16 bytes. SSE2 builds compute four depth bands at
once and handle remaining entries individually. Other builds use the scalar
calculation throughout. Both visit only selected trees each frame, reuse about
9 bytes of scratch per selected instance on 64-bit builds and preserve order
within a band. Shadows retain their light-query order, and collision and
placement data remain unchanged. Use
`--no-tree-depth-ordering` to compare CPU and GPU time with ordering disabled.

The standalone viewer has an experimental `--gpu-trees` option for dense
daylight forests. Both OpenGL targets select trees on the CPU by default.
With a 4.3 or newer context, the option allocates extra buffers at startup.
The GPU selects and orders individual cards and writes indirect draw counts
for the camera, sun shadows and optional flashlight shadows. The title
shows `Trees GPU` while this path is active. The viewer reads back counts
only for the final summary.

The switch counts instances in detailed forest patches whose bounds overlap
a 96 m cube centered on the camera. GPU selection starts at 160 instances
and stops below 128. Looking around in place keeps the same density.
Scopes, night, extra point lights, blast motion, indoor occlusion, the scenery
atlas, the vegetation cache and disabling tree culling, ordering or
billboards retain CPU selection. Older contexts or insufficient buffer
capacity also retain CPU selection. See the [dense forest measurements](benchmarks/dense-forest-gpu-2026-12-20.md)
before enabling this option, especially with changing weather.

In dense views, a preliminary depth pass lets the GPU skip shading leaves
hidden behind closer branches. With CPU selection, depth ordering and
billboards enabled, the renderer draws full-detail trees and shrubs in three
groups. For each asset it counts roots within **16, 32 and 64 m** of the
eye. Those cumulative counts divide the front of the sorted list into three
slices. The renderer finishes all assets and card orientations in one slice
before starting the next. This costs a few extra draws and keeps distant
billboards out of the depth pass. Every visible tree still reaches the
color pass, which writes the final depth.

The [daylight pass](benchmarks/gameplay-rendering-2026-12-19.md) uses indexed
trees. At [night](benchmarks/tree-visibility-reuse-2026-12-20.md), the previous
eligible frame's count within 64 m also caps each asset's streamed instances.
Both paths use the current camera, wind, transforms and alpha masks. The
[grouped pass](benchmarks/adaptive-foliage-2026-12-21.md) starts at **24
visible full-detail trees or shrubs within 80 m**. This keeps it active
under a dense canopy even when the camera faces an open field. With the
old-forest distance limit active, the threshold stays at 32 and the depth
shader applies the same per-pixel radius as the color shader.

An open street or a view from above can have few nearby roots and many
overlapping billboards. Below the grouped threshold, the indexed daylight
path draws the whole list into depth when more than half are billboards
and at least 2,048 instances are visible. With distant scenery cached,
the live foreground needs only 1,024 instances because the distant cards
are already excluded. This requires the sky, canopy shading and depth
ordering, with no forest radius limit. The regular colour pass still
determines the final depth and resolves ties.

With grouping disabled, the CPU depth pass requires at least 2,048
visible instances and 32 nearby full-detail roots.
Shadow maps, distant captures and GPU selection keep their own draws.

The standalone viewer and multiplayer client use **polygonal tree cards
by default** on OpenGL 3.3. During upload the renderer fits full-detail
canopies and horizontal cards to the padded alpha mask, using up to six
sides on pines and eight on healthy broadleaf trees. Trimming transparent
corners reduces fragment work. The trunk and canopy share one instanced
draw. Texture mapping, placement, culling and collision bounds stay the same.

On upright cards, green foliage and row widths locate the narrow trunk.
The split and trunk edges have four source texels of padding. The canopy
guard spans at least four texels or 1/64 of the longer texture dimension.
The scan ignores alpha below 16/255, lowering that threshold when the
material cutoff requires it. Coarse mip levels can still show small changes
at leaf edges. Unsupported cards and asymmetric dry trees keep their original
geometry. Distant side billboards keep the trunk split and full-width canopy.
Distant top billboards use a [cropped rectangle](benchmarks/plant-silhouettes-2026-12-20.md#distant-trees)
around the padded canopy mask. They still use two triangles and rotate
about the original card center.

The standalone viewer accepts these comparison switches. Choose one per run.

- `--tree-card-outlines` explicitly selects the default polygons.
- `--no-tree-card-outlines` restores the previous trunk split with full-width
  canopies and original horizontal cards.
- `--tree-card-rectangles` also uses rectangular alpha bounds for full-detail
  canopies and horizontal cards.
- `--no-tree-card-splitting` restores the original unsplit tree cards.

Add `--shrub-outlines` independently to fit the three old-forest shrub
cards. This affects the rendering copy of the atlas geometry only. The
original mesh still defines zombie sight through leaves and gaps. Mapped
scrub uses a separate renderer. Both tree and shrub fits share their index
ranges across color, depth and shadow draws. See the [measurements and
image checks](benchmarks/forest-card-outlines-2026-12-20.md).

Tree, shrub and dry-tree cards use **nearest filtering by default**: nearest
texels and nearest mip levels, retaining the existing mipmap chain. This applies
to visible cards and their sunlight/flashlight shadow alpha masks. Use
`--no-tree-nearest-filtering` to restore each asset's authored filters (normally
trilinear minification and bilinear magnification on generated cards). Wrapping,
alpha cutoffs and geometry stay the same. Town and forest volume textures retain
their authored filters. Nearest sampling can produce jagged edges and shimmer
during camera or shadow movement.

At **100 m** from the tree root to the camera in three dimensions, normal
broadleaf and pine trees switch to a **single-sided, camera-facing card**.
At elevation angles up to 45° in either direction, the front card rotates around
the world vertical axis at the root. Above 45°, the lower horizontal canopy card
rotates around its center so its normal faces the camera. Looking from below
also uses this canopy texture. Distance and angle transitions are sharp.
Shrubs and asymmetric dry trees retain their authored cards. Both scope views
and all shadow passes retain authored card orientations with double-sided rendering; collisions
and placement matrices are unchanged. Forest patches still switch to their
volume representation at the existing distance.

`--tree-billboard-distance M` changes the transition distance; `0` disables it
for comparisons. The GPU rotates the existing vertices, with at most two extra
instanced draws per species (side and top) alongside the nearby cards. Camera
culling bounds cover every rotated orientation, with nearby full-card trees
checked against their original bounds. Shadow and full-detail scope queries
retain the original bounds. No new meshes, textures or vertices are
allocated for the distant representation.

The title shows visible/total tree counts alongside the existing FPS, GPU time,
and CPU render time. These render timings include tree culling/submission and
drawing, and exclude VSync presentation. `--no-tree-culling` is useful for an
A/B comparison from the same camera position; it does not alter collision or
shadow caster culling. Use `--no-tree-shadows` to compare tree casting costs.

Inside an old-forest region, the normal view uses a sharp **100 m horizontal
cutoff** by default for vegetation, town geometry and shadow casters.
`--old-forest-distance M` changes that horizontal radius; `0` disables the cutoff.
For example, `--old-forest-distance 75` selects 75 m, and omitting the flag retains
100 m. This setting is independent of `--tree-billboard-distance` and ordinary
frustum culling. Leaving the region restores normal range.
Both scope views bypass this cutoff; returning to normal
view reapplies it. No surrounding/new forest is required. Camera membership is
spatially indexed and shared by all passes; it does not scan tree instances.
See the [old-forest visibility contract](FORESTS.md#old-forest-visibility-contract)
for geometry clipping, vertical bounds and region-authoring requirements.

Walking uses separate vertical capsule colliders for trunks, indexed
independently of camera visibility. Their height is the placement's visible
tree height. Radius is estimated as 3.5% of the smaller crown dimension,
clamped to 0.10–0.50 m and at most half the tree height. These are approximations,
since the detector does not measure trunks. The textured canopy cards never
enter the town collision world, and trees add no walkable canopy surfaces.
F10 displays nearby trunk colliders; `--no-tree-collisions` disables them.

Walking through forest shrubs, mapped crops, hedges, reeds or scrub produces
short rustles that can alert nearby zombies. Running is louder, and dry forest
shrubs can also crack twigs. Crouching and prone movement are quieter.
Stopping or leaving lets the current sound finish without starting another.
The plants allow free movement. Muting audio leaves AI hearing active.
See [undergrowth audio](AUDIO.md#undergrowth-contact) for timing and tuning.

The tree layer supports static instances of the supplied double-sided,
alpha-masked impostors. There is no tree animation or occlusion culling.

Matching georeferenced maps also load [runtime forest polygons](FORESTS.md).
Beyond 350 m, woodland patches use terrain-following boxes with repeating side
and canopy textures. Nearby patches and both scope views show deterministic
individual trees calculated during scene load. Detector trees inside those
patches share their detail choice. `--vegetation` selects the polygon source;
`--no-forests` disables this layer while keeping detector trees. `--no-trees`
disables both. Placement spacing, height, textures, seed, and switch distance
are configurable in the JSON's `runtime` object.

## Mapped pole columns

Add mapped streetlights and utility poles to the published town without
regenerating terrain, buildings, or trees:

```bash
.venv/bin/python tools/prepare_pole_instances.py
# Reuse the independent pole query cache without downloading:
.venv/bin/python tools/prepare_pole_instances.py --offline
./build/godollo_viewer output/godollo.glb
```

Preparation queries the configured geographic bounding box for OSM nodes with
`highway=street_lamp`, `power=pole`, `man_made=utility_pole`, or `power=tower`.
Only mapped locations are included. A node carrying both a streetlight and
power-pole tag produces one column. Source tags, OSM IDs, attribution, query
timestamp, and map georeference are retained in the placement manifest.

Mapped objects are opaque, lit grey rectangular columns with square footprints.
Usable OSM `height` values between 0.5 and 100 meters take precedence; otherwise
these approximation defaults apply:

| Kind | Height | Width/depth |
| --- | --- | --- |
| Streetlight | 7 m | 0.20 m |
| Power pole | 9 m | 0.30 m |
| General utility pole | 8 m | 0.25 m |
| Electricity pylon | 25 m | 1.00 m |
| Approximate HÉV catenary mast (muted green) | 8 m | 0.30 m |

Preparation also reuses the town's recorded OSM extract to place a single row
of desaturated dark green HÉV masts approximately every 50 m, centered between
the two mapped main tracks. `src/hev_pole_placements.py` joins way seams and
pairs nearby parallel HÉV tracks; crossovers, yards, unelectrified tracks, and
the MÁV railway do not attract the row. Unpaired stretches receive no masts.
Their positions and dimensions are visual approximations, not surveyed poles.
The recorded railway extract must remain available in `data/raw/osm/` or at
its provenance path. The viewer requires pole manifest version 2.

Bases sample the published GLB's rendered terrain triangles through
`src/tree_map.py`, using runtime X east / Y up / Z south meters. The column foot
extends slightly below ground to cover slope gaps. Pylons use the same solid
column approximation; lamps do not emit light and no overhead wires are drawn.

The viewer automatically loads `poles.instances.json` beside the map. Its
version and map SHA-256 must match; an incompatible adjacent layer is skipped
with a diagnostic. Regenerate placements after replacing the map. Use
`--poles FILE` for an explicit layer (validation errors are fatal), or
`--no-poles` to disable columns, shadows, and collision together. Preparation
accepts `--config`, `--map`, `--output`, and `--refresh`; publication is atomic
and never rewrites the town GLB.

Runtime geometry is baked into 128 m X/Z cells with shared grey and green
materials. Each cell and material keeps its own mesh for visibility, walking
collision and sight obstruction. The OpenGL renderer stores their index ranges
in a shared buffer so adjacent visible cells with the same material can use one
multi-draw call. Sun and flashlight shadows select their cells independently.
Pole tops are excluded from terrain-only ground queries.

### Optional streetlights

Mapped streetlights turn on after sunset by default. Use `--no-streetlights`
to disable them. To add lighting to a map, first prepare its poles, then bake
the lighting layer once from the published terrain, pole manifest and cached
OSM extract. The tool works offline and leaves the map and its poles unchanged.

```bash
.venv/bin/python tools/prepare_streetlights.py
./build/godollo_viewer output/godollo.glb --fps --night
```

The tool writes `streetlights.instances.json` beside `poles.instances.json`.
Use `--map`, `--config` and `--poles` for custom inputs. Rerun it after
changing the map or pole placements. The viewer checks the pole file's SHA-256
before drawing lights and skips missing or stale lighting data with a warning.
`--no-poles` also disables streetlights.

Mapped lamps qualify regardless of location. Power and utility poles qualify
within 5 m of a drivable road surface, including service roads. The measurement
uses the same widths and flat ends as the road generator. Tracks, paths,
transmission towers and railway masts are excluded. Stable pole IDs select
roughly 35% steady lamps and 5% flickering lamps. The remaining 60% stay dark.

During scene loading the viewer and game client validate the lamp layer,
upload its geometry and prepare the lighting programs. Two hidden 128×72
night draws exercise Off and Full. When the player starts away from a light,
these draws use a mapped lamp and a nearby vehicle if available. They do
not advance the simulation or change the time of day. The local and remote
player renderers also prepare their lamp shaders here. With streetlights
disabled, the night draws still prepare ordinary night lighting and skip
the lamp layer. See the [sunset measurements](benchmarks/streetlights-2026-12-27.md).

During play, daylight skips lamp visibility queries, animation and drawing.
At night a single batched submission draws nearby visible bulbs, halos and amber pools.
Bulbs and ground patches fade out from 100 to 150 m. Ground patches follow
terrain triangles and avoid building footprints.

Nearby zombies, dogs, cars, other players and the local physical body also
pick up warm light. Surfaces facing the bulb brighten most. The light falls
off toward the edge of each 6 m pool and fades with camera distance from
40 to 50 m. The bulb, pavement and moving surfaces share one flicker
function and animation clock, so `--animation-time` freezes all three.

The renderer samples the clipped ground triangles into a 128 m square map
at 0.5 m spacing. The map recenters in 16 m steps with overlapping margins
to avoid repeated updates near boundaries. Its two 256 × 256 RGBA32F layers
use 2 MiB on the GPU and another 2 MiB in CPU staging memory. Each nearby
vertex looks up one lamp, using the strongest steady pool where two overlap.
Lighting fades out between 3 and 4 m above the ground. This approximation
can soften building boundaries and does not model shadows or reflections.
It adds no object draws. Daylight and disabled streetlights use the original
shaders and skip map updates and lookups.

## Mapped water and crossings

The full generator publishes `water.glb` beside the town. For an existing
map, run `.venv/bin/python tools/prepare_water.py` from the repository root.
Use `--offline` to reuse the cached OSM water extract. For another playable
area, pass its `--map`, `--config` and source `--workspace`. Re-run preparation
after a separate tool changes the base GLB. The companion records its map
fingerprint and OSM provenance and is included in multiplayer asset packs.

OSM shorelines, islands and waterway centre lines determine where the water
goes. Lake surfaces sit level and streams follow the terrain. Missing depths
and widths use gameplay dimensions. Rákos-patak defaults to a 4 m wetted
channel, a 3 m bank-to-bed drop and 35 cm of water. Open banks target a 57%
grade (about 30°) for walking in and out. The terrain mesh follows the edges
of paths, roads and railway beds. Where a route crowds a channel, the bank
on that side steepens to keep the pavement on solid ground. A nearly vertical
edge can require walking out on the opposite bank. Where a road covers an
entire narrow ditch, the water can disappear beneath the road.
Long buried conduits, intermittent waterways and infiltration basins without
mapped standing water are omitted.

At crossings, the original road, path or track surface stays at its published
height. Road and path spans use at least the wider of the two connecting
approaches. Preparation follows joined ways across the cut, choosing the
straightest continuation at a fork. The water companion fills any missing
pavement and tapers the extra width into narrower approaches. Concrete
underneath follows the widened surface and its bends. At angled road or
path joints, exposed wedges take the pavement material of the wider way.
Vehicle roads and railways use 60 cm slabs with 30 cm of overhang per side.
Footways, cycleways, other paths and roads explicitly closed to motorcars use
30 cm slabs with 15 cm of overhang. A path tagged as a bridge defaults to a
5.5 m surface on a 5.8 m slab when OSM provides neither a usable width nor
a lane count. Preparing water for an older town adds the extra pavement
beside its original path. Players and vehicles use the deck above,
while characters can follow the bed below where there is headroom. The shared
collision world uses the carved terrain and solid decks.

Dark green handrails follow both exposed sides of a crossing. They stand
1.1 m above the slab and use a separate painted steel texture with crossed
braces. On shared decks the rails follow the outside edge, with openings
where roads, paths and tracks join. Like fences, the panels block movement
and sight even through the gaps in the texture. The viewer's `--no-fences`
option also removes bridge handrails. Re-run water preparation to add them
to an older map.

Water draws in the opaque town pass. Looking across it picks up the sky
color and a streak of sunlight broken by ripples. The glints receive the
town's sun shadows, and fine ripples fade as they approach pixel size.
The map generator bakes a silty olive tint along banks and islands, and a
downstream coordinate along connected waterway centre lines. This lets
ripples follow creek bends while lakes carry gentler wind ripples. The
material uses the existing water draws and shadow samples. Older water
companions receive the lake reflections immediately. Re-run water preparation
to add their shoreline tints and downstream flow.

As the camera crosses a mapped water surface, a waterline follows the
intersection with the camera’s near plane. The submerged part of the view
gets olive-brown distance fog immediately, even when the surface is too close
to draw. Only split views need an extra depth copy and shading pass.
Once submerged, nearby bed detail loses half
its contrast in about 1.2 m and 90% in 4 m. The viewer samples the water
triangle at the eye's horizontal position, so the transition follows sloping
creeks and the edges of lakes and islands. Surfacing restores the current
weather and time-of-day haze.

In direct daylight views of open water, the viewer can draw terrain depth
first and shade the visible banks after the water. A nearby opaque water
triangle must cover the middle half of the screen in both dimensions.
This saves shading the bed beneath the lake and adds one terrain draw.

### Wading, swimming and diving

Walk into a creek to wade. Deeper water slows each step, reduces jump height
and takes more stamina to cross. Walking upstream is slower than walking
downstream. At about 1.2 m of immersion the player tucks
their legs and starts swimming. Moving back up a sloping bank restores walking.
A fall into deep water loses speed over the submerged distance, so a shallow
creek can still leave you with a landing injury.

To try swimming on the prepared Gödöllő map, start in the lake at X 528.404,
Z 2845.81. With the default loadout, you start on the bed in about 2.2 m of
water and rise to the surface within a few seconds.

```bash
./build/godollo_viewer output/godollo.glb --spawn 528.404 2845.81
```

| Input while swimming | Action |
| --- | --- |
| W / A / S / D | Swim relative to the camera. Look steeply down and press W to dive. |
| Ctrl | Swim down without changing the view. |
| Space | Swim up. At the surface, face a reachable bank, hold W and press Space to climb. |
| Shift | Swim faster at a higher stamina cost. |

An unladen swimmer moves at about 1.2 m/s on the surface and 0.9 m/s
underwater. Release the controls to drift and rise. Equipment weight reduces
flotation and swimming speed. A heavy load can pull you under. Arm and leg
injuries and exhaustion weaken strokes. The bed, bridge slabs and walls
still block movement.

The HUD shows **SWIM** at full breath and **AIR** with the remaining
percentage when breathing is limited or recovering. The mouth sits 9 cm below
the eyes, so lying prone in shallow water can cut off air while you can still
see above the surface. Resting breath lasts 25 seconds. Sprinting and
exhaustion shorten it. Each second without air after that costs 10% of base
health through a non-bleeding hypoxia injury. Breathing restores four seconds
of reserve per second. The server applies damage in multiplayer.

Zombies follow the bed and slow to about a third of their usual speed when
fully submerged in still water. [Dogs](DOGS.md#runtime-ownership) paddle near
the surface. Both lose direct sight beyond 4 m when either set of eyes is
underwater. They can still pursue a remembered position or investigate noise.
These changes affect movement on existing routes. Route planning uses the
existing navigation mesh.

### Water queries and floating objects

The standalone game, server and predicting client read the mapped surface
triangles in scene coordinates. The water sheet supplies elevation and flow.
The carved terrain supplies the bed. The surface has no solid collision, and
standing on a bridge keeps you dry. Mapped creeks use a nominal 0.46 m/s
current along the baked downstream direction. Lakes and older maps without
flow data have still water.

Each moving prop receives buoyancy and drag at points across its submerged
parts. The forces can roll a partly submerged object and carry it downstream.
Light crates float, dense gear sinks and the fill level changes a container's
mass. Weapon displacement accounts for the empty space inside the pickup
bounds. [Loose cloth](INVENTORY.md#cloth-bindings-and-soaking) takes up water.
Zombie and dog ragdolls receive forces on individual body segments.

### Sound, combat and equipment in water

Water entry, wading and active swim strokes make [splashes](AUDIO.md#water)
that nearby zombies can hear. Drifting is quiet. A fast fall makes a louder
splash than walking in. Surface splashes throw up spray and leave a brief
ripple. Submerged listeners hear muffled sound.

Once the water reaches the chest, punches, swings and thrusts start at 55%
of their usual speed. A submerged mouth prevents firing and throwing
grenades, and interrupts reloading without consuming ammunition. You can
still grab objects. Inside a vehicle these checks use the cabin water level.
A shot fired from air can reach a shallow target. The game traces the ray
through the mapped water and stops it after two metres of total underwater
travel, even across separate channels. Thrown grenades slow through fluid drag.

Blood from a submerged wound spreads into a cloud that follows the current
and fades over three seconds. Water douses Molotov flames. Chest-deep water
[soaks carried cloth](INVENTORY.md#cloth-bindings-and-soaking), including
absorbent torch bindings. Wet bindings stop burning.

### Driving and escaping in water

Shallow water adds resistance at each wheel and reduces grip. As the body
enters deeper water, buoyancy unloads the suspension. A floating car can
pitch, roll and drift with the current. Steering and braking still work
through tire contact, so turning the wheels in open water has little effect.

After 0.6 seconds with the intake underwater, the engine stalls. The exit
prompt shows **Engine flooded** and the percentage of the cabin filled.
To restart, get the intake above water, let the cabin drain below 10%, and
release the throttle for five seconds. Collision damage can still disable
the engine independently.

A closed Corolla floats for roughly 25 seconds in deep water in the test
basin. Submerged windows and crushed doors speed up flooding. The kei truck
loses buoyancy sooner, and the Ural's cargo bed traps too little air to
support its weight. An abandoned car continues to flood and sink. See the
[vehicle settings](../vehicles/README.md#water).

Each occupant can breathe until the rising cabin water reaches their mouth.
First-person fog follows the cabin level. The chase camera follows the water
outside, and switching views preserves your breath. Stop driving with **Enter**,
then move toward either side to swim out, even while the car is drifting.
On its side, look up and hold **W** to reach the upper opening. You keep your
remaining air and inherit the car's motion at the opening. The existing
**Ctrl + Space** emergency shortcut also works while driving and tries other
openings if the nearest one is blocked.

## Mapped guardrails

Add only explicitly mapped OSM `barrier=guard_rail` ways without rebuilding the
town or changing the fingerprints of its tree and pole layers:

```bash
.venv/bin/python tools/prepare_guardrails.py
# Subsequent preparation can reuse the separate guardrail extract:
.venv/bin/python tools/prepare_guardrails.py --offline
./build/godollo_viewer output/godollo.glb
```

The viewer automatically loads `guardrails.glb` beside the town. The sidecar
embeds its texture, source attribution, OSM IDs, map SHA-256, and versioned
metadata. Stale adjacent layers are skipped with a diagnostic. `--guardrails
FILE` selects a layer explicitly and treats validation failures as errors;
`--no-guardrails` disables its rendering, shadows and collision. Preparation
supports `--config`, `--map`, `--output`, and `--refresh`, and validates the
exported float32 geometry before atomic publication.

Geometry is a vertical double-sided strip, using two triangles per straight
section. Additional sections retain bends, terrain slope changes and 128 m
batch boundaries. Both fences and guardrails use `src/terrain_profile.py` to
follow the published terrain triangles. When the game loads mapped water, it
splits crossing panels at bank creases and fits them to the new ground or the
top of a bridge slab. Panel height, post spacing and gate openings are preserved.
Rendering and collision use the same fitted mesh in standalone and multiplayer.
Geometry is exported in runtime X east / Y up / Z south meters.

The rail and posts are painted into the shared
[source alpha texture](../assets/guardrails/README.md); posts have no additional
geometry. The default height is 0.75 m with an 8 cm textured post every 2 m.
Usable OSM heights from 0.3 to 2 m override the default. Opaque texels write depth
and cast shadows; transparent texels are discarded. Spatial batches use the
existing town BVH culling and collision. Walking and sight use the continuous
strip, including transparent space beneath the beam, as with existing masked
fences. Mapped breaks remain actual gaps in both rendering and collision.

## Town visibility

The viewer culls town draw instances outside the camera frustum by default.
The `Town V/T` title shows visible and total source draw instances. Static terrain,
fitted paths, roads, railways and fences spanning more than 256 m use the 128 m
chunk index for opaque and alpha-masked surfaces. The camera,
sun and flashlight each query full triangle bounds against their own frustum. Direct
draws keep the original triangle order and combine adjacent visible index ranges
into one multi-draw per mesh. This preserves road junctions and terrain overlays
with equal depth. Use `--no-town-culling` for a same-camera comparison with full
mesh draws. Both shadow passes keep their own chunk selection in either mode.

In full daylight outdoors, town geometry skips the extra point-light loop
and interior shadow checks. With the cache off, the first opaque terrain draw
also skips alpha and forest clipping tests when neither can discard a pixel.
It retains sunlight, shadows, fog and the same ground detail. A camera inside
a resident building shell, twilight, night or an additional point light such
as a torch selects the full lighting shader. The renderer compiles these programs
at load time. See the
[daytime town measurements](benchmarks/daytime-town-2026-12-09.md).

Large town meshes use four normalized bytes for vertex color when every
component, including alpha, converts back to the original float. Other
meshes retain full precision. Position, normal and UV data stay unchanged.
The [uncached town comparison](benchmarks/town-typical-2026-12-09.md)
reports completed frame times and the moving camera results.

Before the camera pass submits opaque geometry, it restores ascending source-ID
order so coplanar surfaces keep the same depth winner. Up to 256 opaque entries
use comparison sorting. Larger lists mark one bit per source ID and enumerate
the set bits in ascending order when the scan costs at most four machine words
per selected ID. Sparser lists and repeated IDs use byte-wise radix sorting.
The near and distant lists reuse the same scratch buffer. Glass retains its
far-to-near distance ordering. See the [tree and town ordering benchmark](benchmarks/tree-town-order-2026-12-14.md)
for CPU costs and completed frame times.

```bash
./build/godollo_viewer output/godollo.glb --fps --no-town-culling
```

The viewer and multiplayer client choose wall finishes at load time using
the map's OSM building type. Apartments and dormitories get precast concrete
panels, industrial buildings and warehouses get ribbed metal cladding, and
garages get concrete blocks. Houses and buildings of unknown type get plaster.
Each generated building's stable ID determines its paint and degree of wear.
Both wall detail levels share the same base color. Pitched roofs use clay
and slate colors, while flat roofs use muted grays. Authored landmarks
retain their original finishes.

The simple exterior uses flat normals on each wall. During upload the
renderer separates corners where walls meet or touch the underside of
the building. This prevents diagonal shading across a flat facade.
Individual draws and distant batches use the same normals. The original
closed mesh stays intact for collision and floorplans. Existing maps
pick up the change without regeneration.

On generated terrain, adjacent underside triangles can share a downward
normal when every point is at least 2 cm below the ground. This check
runs at load time against both triangles of each overlapping terrain cell.
Shoreline cuts, unverified terrain, incompatible transforms and exposed
foundations retain their individual face normals. All triangles remain
available to depth and shadow passes.

Solid wall and exterior pages with zero UVs and byte-exact colors use
20 bytes per vertex. A scene-wide table stores each distinct normal as
three full-precision floats. If the driver lacks [RGB32F buffer textures](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_texture_buffer_object_rgb32.txt)
or the table fills, the renderer stores those floats directly in 28-byte
vertices for the remaining pages. Textured surfaces and colors that need
higher precision keep their existing layouts. See the [wall lighting
measurements](benchmarks/distant-wall-normals-2026-12-28.md) for buffer
sizes and frame times.

Detailed walls have fine grain, uneven paint, rain streaks and damp patches
near the ground. On older-looking plaster, chips can expose the brick beneath.
Panel joints follow the spacing of the generated window columns. These
patterns fade between 48 and 100 m. Foundation, corner and roofline shading
remain through the facade detail range (normally 120 m, extended by zoom).
The foundation band follows the main floor on sloped sites.

All finishes use one repeating 512 × 512 texture for surface detail. Single
and paired windows share four 128 × 128 textures (light and dark frames for
each layout), with 40% opacity at pane centers. The building identity selects
the layout consistently because most generated openings have the same size.

The OpenGL viewer and multiplayer client draw intact windows from a shared
[buffer of 36-byte records](benchmarks/procedural-windows-2026-12-23.md).
The vertex shader reconstructs each pair of triangles in its original order.
Opening or breaking a leaf switches the affected building's glass to its
dynamic mesh. Closing the last open leaf on an undamaged building restores
the static draw. The map, collision geometry and saved window IDs stay unchanged.

At load time the renderer merges fixed roofs, entrance ramps and landings, and
balcony railings by material and 128 m world X/Z cell. Roofs and entrances use
opaque materials. Railings can also use cutout materials, with the same texture,
alpha cutoff and sidedness in the color and shadow passes. Each batch preserves
the source transforms, normals, UVs, vertex colors and reflected winding.
The camera queries complete batch bounds, including geometry beyond a cell
edge. Fully visible batches emit one representative. At boundaries the camera
checks individual members to find the earliest visible source ID and count the
visible objects. Sun and flashlight shadows select batches independently.
A selected batch addresses a range in shared building geometry. Consecutive
compatible ranges from different cells share an OpenGL draw call in source
order. For untextured opaque surfaces with uniform or per-building color,
vertex RGB holds the color and the unused alpha channel records whether the surface is
double-sided. Walls and roofs can then share one call. The color and shadow
shaders discard back faces of one-sided triangles. Textured railings keep
their mask, and authored gradients keep their original vertex colors.

At load time the renderer checks the small mip levels of railing masks.
If every texel at a level and all coarser levels falls below the alpha cutoff,
the camera can skip a whole railing cell once even its nearest point is far
enough away. The bound accounts for the UV mapping, render resolution, scope
zoom and the wider field of a predictive scenery capture. Skipping a mask
also lets consecutive opaque ranges share a draw. Shadow maps and atlas
tiles continue to draw the masks. See the [pole and railing comparison](benchmarks/poles-railings-2026-12-21.md).

The [daytime motion comparison](benchmarks/town-motion-2026-12-09.md)
reports draw counts and slow-frame timings during walking and turning.
The [cross-cell benchmark](benchmarks/building-cell-multidraw-2026-11-18.md)
measures the frame-time effect at a shop entrance and in the standard town views.
A selected cell can submit extra geometry. The title and exit log report
actual color-pass draw calls alongside the source counts.
The [direct roof visibility trial](benchmarks/direct-roof-visibility-2026-11-02.txt)
records battery and AC timing comparisons and extra camera-index storage.
The [exterior and ground benchmark](benchmarks/fixed-exteriors-ground-chunks-2026-11-18.md)
includes in-game frame times, terrain and road triangle counts, and capture comparisons.
Doors, facade detail alternatives, transparent surfaces, and collision keep
their original geometry and behavior. No map regeneration is needed.

The [world shading cache](benchmarks/world-space-shading-2026-12-13.md#adaptive-cache)
uses 13.5 MiB of texture storage for four wall faces and two ground layers.
Both applications retain this allocation and the CPU wall index at every
detail level. Only Cached selects, fills and samples these pages. Switching
away from Cached discards page assignments and resets the pitch threshold.
The renderer still draws the original triangles and computes lighting, fog
and shadows every frame. In the standalone viewer, use
`--cosmetic-detail off|low|cached|full` to override the [saved setting](#settings)
at startup. The old `--world-shading-cache` and `--no-world-shading-cache`
switches select Cached and Full respectively.

Simple static opaque building walls also merge by material and 128 m cell.
For camera and flashlight passes, a cell uses its merged mesh only when every
building in that batch is beyond its facade detail distance. This conservative
check uses the union of the complete alternative-group bounds (including moving
door padding), the largest member distance, and the current projection's scope
magnification. Cells containing nearby buildings use the individual source
draws, so simple walls cannot fill detailed door or window openings, even when
the nearby member is offscreen. Sun shadows retain their existing simple-shell
policy and may batch these walls at any distance.

The camera also selects distant wall batches directly. Each batch owns detailed
alternatives only when their named group and source transform identify one
unambiguous simple-wall batch. Wholly distant batches omit those alternatives
and emit the earliest visible simple-wall source ID. Near batches expand to
individual sources before the existing facade detail filter; scopes and offscreen
nearby members therefore preserve their detailed openings. Groups spanning multiple
wall batches keep their detailed alternatives individually selected. Batch bounds
include all owned sources and moving-panel padding; partial batches check source
bounds to preserve exact visibility counts and coplanar draw order.
The [distant-wall selection trial](benchmarks/direct-wall-visibility-2026-11-02.txt)
records timing, ownership rules and near/scope regression coverage.

Eligibility is checked per selected cell; no town population scan
or geometry upload is needed each frame. Camera, sun and flashlight reset their
batch selections independently. Sun and flashlight shadows retain their original
source BVH queries. Camera range clipping uses complete batch bounds, resolving
members at the range boundary. As with roofs, drawing a complete cell may submit
some extra geometry outside the view, and merged GPU meshes require extra storage.

Use `--no-roof-batching` to compare the same view with individual roofs,
entrances and balcony railings.

```bash
./build/godollo_viewer output/godollo.glb --no-roof-batching
```

Use `--no-wall-batching` for the corresponding wall comparison. The two switches
are independent; selected source counts and collision remain unchanged.

The standalone viewer and multiplayer client first test whether a nearby
opaque indoor surface covers the entire screen. A successful test limits the
exterior scenery search to that depth. When the camera looks through an
interior doorway in a rendered floorplan, the renderer can also follow sight
lines through the adjoining rooms. On the first eligible view it builds a
small grid from the actual detailed facade and static partitions, floors and
ceilings. Both open and closed doors, windows and gaps transmit sight in the
grid. Scenery beyond the building can be culled when masonry blocks every
route to it. A direct window view or an outdoor camera skips this traversal.

The renderer keeps one building's grid. It releases it when the camera leaves
the interior and invalidates it when streamed geometry changes. Large layouts
use the whole-wall test. The portal result applies to town geometry and
vegetation. Actors, furniture and shadows retain their usual visibility rules.
See the [connected-room measurements](benchmarks/connected-room-portals-2026-11-18.md).

Use `--no-indoor-wall-occlusion` in either application to disable indoor
camera culling. In the standalone viewer, `--indoor-wall-occlusion` selects
the whole-wall test alone. Two experimental switches are available there.
`--indoor-occlusion` tests partially covered screen regions and
`--general-occlusion` tests nearby opaque building walls and roofs outdoors.
See the [whole-wall and outdoor measurements](benchmarks/camera-occlusion-2026-11-18.md).

Independently of portal culling, the OpenGL renderer seeds the camera depth
buffer with opaque, fixed [floorplan geometry](../src/floorplan_renderer.cpp)
when the camera is inside a building. This lets the GPU reject hidden town
and interior surfaces before shading them. The prepass biases depth away from
the camera so the ordinary colour pass still resolves seams and writes final
depth. Moving doors keep their normal draw order. Shadow maps and the
experimental surface buffer skip this prepass.

For renderer comparisons, call `Renderer::setFloorplanDepthPrepass(false)`
to disable it. `sceneStats().floorplanDepthDraws` counts the extra draws.
See the [monastery walk and image checks](benchmarks/floorplan-depth-2027-01-01.md).

For visible surfaces, the [indoor sunlight mask](FLOORPLANS.md#indoor-sunlight)
lets the shader skip repeated polygon tests deep inside irregular buildings.
Courtyard edges and uncertain cells retain the exact test.

### Outdoor rendering experiments

The standalone viewer and multiplayer client enable terrain horizon culling
and sunlight receiver culling by default. Both are local rendering choices.
Use `--no-terrain-horizon --no-sun-receiver-culling` to compare with both off.
Neither switch changes saved graphics preferences.

Both apps also clip the compact center overlay to its screen area, draw
nearby fully opaque zombies before the town, and adapt the refresh rate
of enabled distant scenery. Fading and wounded actors keep their later
pass. In the viewer, `--street-trial control` disables these three changes
without changing the horizon or sunlight settings. See the
[crowded street comparisons](BENCHMARKS.md#crowded-street-rendering-trials).

- Terrain horizon culling tests complete fixed exterior and distant wall batches
  against ridges on the generated terrain grid. It needs ordinary camera
  projection and town culling. It skips clipped forest views,
  active indoor or general occlusion results and unsupported meshes. Water
  patches interrupt the horizon only where original terrain triangles are
  missing. Direct rendering also requires intact ground around the eye and
  enough clearance above it. Trees and shadow casters keep their own queries.
  The [distant scenery cache](DISTANT_SCENE_CACHE.md#terrain-horizon) uses
  only ridges within the captured scenery. Between refreshes it skips
  distant static batches already handled by that image, even on terrain
  without a usable horizon. `--no-terrain-horizon` disables both checks.
- With sun shadows enabled, receiver culling restricts the caster query and raster area
  to shadow texels that could affect visible surfaces within 120 m. It retains
  the light's full upstream range, texel snapping and filtering margin.
  See [local sun shadows](#local-sun-shadows) for the dense-tree case.
  Flashlight shadows use their normal volume.
- In daylight the [single-image cache](DISTANT_SCENE_CACHE.md#live-terrain-and-buildings)
  can draw nearby terrain depth first, then shade only pixels still visible
  after buildings, roads and water. Direct and atlas views use this order
  over large foreground water surfaces. The standalone switches
  `--deferred-terrain` and `--no-deferred-terrain` force the order on or
  off for eligible terrain. A separate daylight building shader keeps wall
  finishes and cutouts while omitting ground textures and water effects.
- Both clients default to [adaptive terrain shading](benchmarks/adaptive-terrain-2026-12-19.md).
  Eligible ground starts at full resolution, including when a few distant
  zombies draw first. When visible terrain reaches
  20% of the screen, its colour switches to half width and height. It returns
  to full resolution below 12%. Grass can look softer and change sharpness
  during a turn. Depth, road detail, vegetation and distant captures keep
  their usual resolution. In the standalone viewer, use `--terrain-material full`
  for consistent sharpness, `half` for constant reduced shading on eligible
  frames or `adaptive` to select the default explicitly.
- The viewer and multiplayer client default to [`shading`](benchmarks/terrain-order-2026-12-18.md).
  They draw tree cards after opaque buildings and roads but before deferred
  terrain colour. With direct, full-resolution daylight terrain, they move
  the [tree depth pass](benchmarks/terrain-behind-trees-2026-12-26.md)
  ahead of the ground in dense stands and large billboard views.
  Opaque leaves can hide terrain while holes still
  show it. Tree colour keeps its place after the ground. When measuring
  coverage for adaptive single-pass shading, both tree draws stay later.
- The standalone viewer accepts `--before-terrain normal` to restore the
  previous order. To draw objects before terrain depth, use `trees` for
  cards including street trees and shrubs, `columns` for forest volumes,
  `forest` for both vegetation passes, `buildings` for opaque buildings and
  cutouts, or `both` for buildings and forests. These modes affect the live
  forward pass on maps with terrain first. Glass, shadows, background
  captures and the optional surface buffer keep their existing order.

The [outdoor benchmark](BENCHMARKS.md#outdoor-rendering-experiments) compares
terrain horizon culling, sun receiver culling and deferred terrain shading
individually and in combination. The [gameplay walk](BENCHMARKS.md#first-person-gameplay-walk)
measures the complete game loop with the normal walking controller.

## Forest ground doodads

The experimental single-player layer streams branches, stones and occasional
beer bottles around the player in runtime forest polygons, including the
forested parts of boundary cells. Select **Object handling** in slot **0**, then hold left mouse to grab and carry
them; release left to drop. Right-drag rotates the held object; hold **F** and release to throw. Moved
objects retain their identities across cell boundaries, including destinations
outside woodland, and their poses are saved beside the map.

Use `--no-doodads` to disable them or `--doodad-save FILE` for a separate save.
See [placement, streaming and persistence](DOODADS.md) for details and checks.

## Bird flocks

The standalone viewer automatically adds six flocks of 192 animated pigeons to
terrain at least 100 m wide and deep. No downloads or map generation are
needed. Use `--no-birds` for comparisons, or change the population:

```bash
./build/godollo_viewer output/godollo.glb --fps --bird-flocks 8 --birds-per-flock 512
./build/godollo_viewer assets/test.glb --birds --hidden --fixed-step --frames 120
```

Each flock flies between random 3D waypoints. Birds move freely within the flock,
using nearby-bird separation and alignment, loose cohesion and smooth individual
steering variation. They exchange positions instead of returning to fixed
formation slots. A bounded spatial hash samples local neighbors without an
all-pairs search. A static BVH over the loaded tree canopies and the scene's
existing collision indexes validate spawn points, waypoints and shared flight
corridors. Placement uses world meters with Y up. Failed placement attempts have
a fixed budget, so crowded scenes can produce fewer flocks.

Boid movement uses integer millimetres and fixed 60 Hz steps. Only the boids
use fixed-point arithmetic; scene queries and rendering retain their float
interfaces. At most one randomly selected bird checks for a player per boid tick.
When an exposed player is spotted, **four to six birds** peel away while the
rest circle overhead. Smaller test flocks can send fewer. A screech and a
camera-relative **BIRDS** warning give the target 1.5 seconds to prepare.
The birds can still adjust their destination during this warning.

When the warning switches to **DIVE**, the flight path locks. The first bird
arrives about 1.5 seconds later. **Press C to go prone** and stay down until the
last bird passes, move sideways out of the path, or take shelter. The six
possible flight lanes cross 0.91–1.39 m above the original foot level, spaced
0.1 seconds apart. Crouching avoids only the higher lanes. Players already
prone, in vehicles or in free flight are ignored when choosing a target.

Only the warned player can take damage. Each actual contact costs **1% of base
health**, up to **5% for the whole pass**. Hits extend one minor abrasion at
the first contact location. It does not bleed. The attackers climb out and
rejoin the flock. No flock can target that player again during the 20–30 seconds
of recovery.

Birds use the approved low-poly pigeon with the 16×16 yellow-beige palette atlas
and nearest filtering. Velocity sets heading and pitch; the shared baked wing
animation runs on the GPU with individual phase offsets. Screen-size LoD selects
710, 240 or 62 triangles, keeping the full mesh for close views and zoomed birds.
Visible birds share at most three instanced draws and write normal scene depth.
Their existing directional shading receives a display-space tint from the
shared day/night clock, including fixed `--night` mode, so birds darken smoothly
at dusk and retain their daytime palette at noon.
The tracked `assets/pigeon/flock.json` contains all runtime geometry, animation
and texture data; see the [pigeon asset guide](../assets/pigeon/README.md).
With NPC sun shadows enabled, only diving birds cast moving shadows, in one
additional instanced draw. During loading, the viewer and multiplayer client
submit one fully clipped pigeon to the sun shadow map. This prepares the
same mesh and depth-only draw state before the first dive without adding a
visible shadow or advancing the flock. Birds need no rigid bodies or individual navigation queries.
Collision avoidance uses a shared approximate corridor; individual birds can
clip obstacles at formation edges. Multiplayer servers can enable the same
simulation with `--birds`. Clients replay integer flock commands, with an
initial checkpoint and recovery checkpoints when needed; individual bird
positions are not streamed during normal play. See [BOIDS.md](BOIDS.md) for
timing, replay, protocol and numerical rules.

`--birds` enables flocks on small fixtures. Counts are limited to 64 flocks,
4,096 birds per flock and 65,536 birds total. The default seed is repeatable.
CPU regressions are `viewer_bird_flock`, `viewer_boid_simulation` and
`multiplayer_birds`; GPU silhouette, depth and GL-state
checks are `viewer_bird_renderer`. A fixed-step CPU scaling check is available
with `cmake --build build --target benchmark_bird_flock -j4` followed by
`./build/benchmark_bird_flock`.

## Zombie crowd

The viewer and multiplayer client use a specialized forward shader for
fully opaque daylight zombies drawn before the town. Fading and wounded
actors keep their normal passes. Within each model and detail level, the
renderer draws consecutive groups of clean and stained actors in their
original order. Stained actors use the ordinary shader. A masked material
or more than five groups keeps that entire model at that detail level on
the ordinary shader. Other eligible groups still use the fast shader.
The local muzzle flash lights both groups without changing shader selection.
Actor shaders branch on the animation format flag so drivers can reuse a
variant across meshes with different vertex counts. See the
[first-shot timings](benchmarks/first-shot-2026-12-26.md) and
[mixed crowd measurements](benchmarks/mixed-crowd-shading-2026-12-13.md).
The standalone viewer accepts `--no-opaque-crowd` to disable the
specialization and `--opaque-crowd` to select the default explicitly.

When a crowd fills the view, the daylight renderer draws a few nearby
zombies into depth first. It uses their current animated meshes and then
draws every actor in the original color order. The extra pass requires
at least three eligible actors within 1.85 m horizontally, in front of
the camera with a 35 cm allowance at the sides. It skips scopes and any
model and detail level containing a masked material or a stained early
actor. The [crowd overdraw comparison](benchmarks/crowd-overdraw-2026-12-21.md)
reports the extra geometry and the reduction in fragment shading.

The [zombie assets](../assets/zombies/README.md) live separately from the generated
map in `assets/zombies/models/`. With these files installed, opening terrain at
least 100 m wide and deep automatically places **300 zombies evenly across the
Grassalkovich Royal Palace gardens** (Felső park / Kastélypark) when the published
map covers them. The sourced park outline is converted using the map's recorded
projected origin in EPSG:32634, so changing `--spawn X Z` does not move the crowd.
Other scenes retain the 1,000-zombie crowd near the map center or spawn. The small
built-in test scene does not automatically load the crowd.

```bash
./build/godollo_viewer output/godollo.glb --fps
./build/godollo_viewer output/godollo.glb --zombie-view
./build/godollo_viewer output/godollo.glb --no-zombies
./build/godollo_viewer output/godollo.glb --zombie-count 1000 --zombie-radius 150
```

`--zombies PATH` selects one animated GLB/glTF or a directory of individual
characters. Directory files are sorted and assigned evenly to the crowd. Each
character needs an animation named `idle` (preferred), an exporter-prefixed
terminal `idle`, or a single clip whose name contains `idle`. Unsupported
animation inputs fail with a diagnostic instead of displaying a static pose.
Character height is normalized to 1.8 m and the animation's lowest point is
placed on the rendered ground surface. Park placement selects well-separated
positions across the whole outline from a deterministic safe-ground grid, with
randomized facing. It keeps at least 2 m between centers and rejects steep ground,
buildings, and tree trunks. `--zombie-count N` overrides the population.
`--zombie-radius M` selects the original radial crowd near the map center or spawn,
using a jittered grid with a 2 m center clearing; its default radius is 100 m.
Insufficient safe ground reports an error with the accepted count. Increase the
radial radius or reduce the count for a smaller or densely built scene.

The viewer prefers [prepared animation buffers](ASSET_COMPRESSION.md#zombie-animation)
beside each zombie GLB. If a file is missing or stale, it bakes that mesh
from source at startup. Both paths use 30 samples per second for idle, walk
and run. The GPU interpolates adjacent positions and normals. Every zombie
has its own phase offset. Meshes, textures, and animation samples are shared by
all instances of a variant, with one instanced draw per character primitive.

The renderer also shares identical zombie textures across characters, reduced
meshes and severed variants. It compares all RGBA bytes, dimensions, format
and sampler settings during upload. Each model retains its own material
bindings. The renderer owns the shared textures until teardown.

After graphics initialization the standalone OpenGL viewer and multiplayer
client release decoded tree, forest, zombie and dog pixels. They keep the main
scene and ground item images for runtime use. They also compact building
geometry and severed meshes while retaining full-precision positions. On
glibc they return free heap pages to the OS before and after compacting the
buildings. See the [viewer measurements](ASSET_COMPRESSION.md#standalone-viewer-after-upload)
and [client texture measurements](benchmarks/client-textures-2026-12-21.md).

Animation data is packed during preparation or at upload for source-only
meshes. When vertices share a position in every baked frame, the renderer
can store that trajectory once while keeping
the original per-vertex shading, UVs and skin weights. Each frame stores an
RGBA16F texel per distinct position and two octahedrally encoded normals per
texel. The shader decodes each normal before blending poses. This introduces a
small lighting approximation. Shadow draws only need the positions.

Meshes without shared trajectories, severed variants and meshes ineligible for
indexing use three RGBA16F texels per pair of samples (12 bytes per sample,
with padding for a final odd sample). This keeps all six position and normal
components at their previous precision. Nonfinite or out-of-range values and
nonzero normals that would round to zero select RGBA32F for the whole primitive.
CPU animation samples, world transforms and live bone palettes remain FP32.
Animated culling bounds enclose both original and half-rounded positions across
all LODs. See the [storage and image comparisons](benchmarks/zombie-animation-layouts-2026-12-21.md).

The title reports visible/total zombie counts, and shutdown logs the visible
count and instanced draw count. Camera-frustum culling compacts each character
batch before upload and drawing. Bounds include every idle/walk/run/attack sample and
live ragdoll bone transforms, so animated limbs crossing the view edge remain
visible. Mesh-local bind bounds (possibly centimeters) are transformed through
the ragdoll palette before use; living bounds use scene-space baked frames.
Nearby visible zombies blend between movement and idle poses over 180 ms,
including interrupted transitions and recovery from physical attacks. Attack
physics starts from the current pose and eases into its windup over the same
interval. Hit tests and corpse handoffs follow the displayed blend; attack
timing and damage are unchanged. These temporary skinning palettes apply within
16 m, while ordinary distant crowds retain their shared baked animations.
Sun shadow casters use the light frustum independently: an offscreen
zombie can still cast a visible shadow. `--no-zombie-culling` disables only
camera-frustum culling for a same-camera comparison; distance settings remain
active. AI, shooting, and physics continue for the full crowd regardless of
render visibility.

Generate lower-detail assets once using the commands in
[the zombie asset guide](../assets/zombies/README.md#reduced-detail-meshes).
The viewer discovers the hash-checked `lods.json` alongside the original models.
At the normal 60-degree vertical field of view, the automatic defaults are:

| Camera distance | Mesh | Animation |
| --- | --- | --- |
| Below 12 m | Original | Continuous interpolation of 30 Hz baked poses |
| 12–35 m | LOD1, about 50% triangles | Continuous interpolation of 30 Hz baked poses |
| 35–80 m | LOD2, about 20% triangles | About 10 Hz, single pose |
| 80–200 m | LOD3, about 7% triangles | About 5 Hz, single pose |
| 200 m and beyond | Camera draw omitted | Simulation continues |

Player eyesight also controls zombie, undead dog, and bird saturation and opacity.
The default `1.0` keeps actors fully opaque through 100 m, fades linearly to zero
at 200 m, and keeps normal saturation. Values down to `0.25` proportionally shorten
both limits and reduce saturation; values up to `2.0` increase saturation while
keeping the 100/200 m unscoped limits. Scopes multiply those ranges by optical
magnification. Use `--eyesight V` for a standalone preview. See
[player attributes and eyesight](PLAYER_ATTRIBUTES.md) for the shared policy,
ownership, and checks. Rendering remains unsorted, with depth writes enabled.

Mesh LOD distances use the conservative animated world-bounds center; eyesight
opacity uses the actor root. Zoom scales these thresholds with projected size,
keeping original detail for distant scoped
targets and extending the camera cutoff. From 35 m onward, animation steps snap
to the existing baked frames on a lower-rate cycle grid; they avoid interpolation
and the second pose's texture fetches. Playback below 35 m remains smooth in both
the viewer and multiplayer client. Stored animation clips are preserved at every
LOD; this is a rendering rate reduction, not removal of
animation data. The renderer publishes the exact camera frame/clip for head hit
tests and ragdoll handoff, so a shot matches the displayed pose.

Sun shadows use LOD3 independently of camera detail and camera distance cutoff.
An offscreen or distance-culled zombie can still cast into the existing light
volume. Camera-visible casters use the camera pose; other casters use a single
baked pose. Shadow silhouettes are deliberately coarser. A ragdoll's camera and
shadow meshes share one persistent bone-palette cache, including settled bodies.
Bounds and simulation continue to use the authoritative original asset.

The standalone viewer offers `--persistent-zombie-instances` for large crowds.
It writes the regular camera list for each model's lowest available mesh detail
directly into a persistently mapped OpenGL buffer. The earlier opaque pass,
wounds, shadows and other mesh levels retain their normal uploads. OpenGL 4.4
or `GL_ARB_buffer_storage` enables the option. The viewer keeps the standard
path when mapping is unavailable and prints the final mapped instance count
when the flag is set. The three frame segments reserve 30 MB per 100,000
allocated slots, including any dormant slots.
See the [comparison and limits](benchmarks/zombie-instance-streaming-2026-12-20.md).

`--zombie-draw-distance M` adds a normal-FOV cutoff (default 200 m); `0` disables
that additional limit while retaining LOD and animation stepping. Player eyesight
still controls fading and invisibility. `--zombie-view` defaults to raw rendering
without player eyesight or a distance cutoff, so its overview can show the entire
crowd; an explicit `--eyesight` enables the eyesight policy in that diagnostic
view. An explicit `--zombie-draw-distance` still takes precedence as an additional
limit. `--no-zombie-lod` disables mesh selection, animation stepping and the extra
LOD distance cutoff for comparison; supplied player eyesight still applies.
`--no-zombie-shadows` disables only zombie casting for GPU cost comparisons.
Camera distance rejection first skips occupied zombie groups outside a
conservative, projection-scaled region, before frustum testing and sorting.
The visibility grid groups 8 x 8 of its 20 m cells into 160 m blocks. Each block
encloses its children's full geometry bounds; rejecting a block skips its cells.
Changed cells and their parents are refitted before querying, while stationary
bounds are retained. Camera, sun-shadow and flashlight tests remain independent.
The exact distance/LOD decision still follows; sun and flashlight candidates
remain independent of camera distance. Shutdown reports early rejected groups
separately from individual distance rejections after the frustum query. Early
counts include groups skipped by a whole block's camera-region rejection;
frustum-rejected blocks are not descended solely to count more range rejections.
`--profile` prints the existing asynchronous GPU and CPU render timings once per
second, including during hidden runs. The title also reports `CPU sim` for
physics, camera movement and zombie behavior before rendering. Console profiling
separates behavior time and renderer preparation (door/instance/bounds updates),
and reports the behavior-pool entry count and the last step's perception/sight-ray
counts. Pool entries track perception/behavior activity, not the total number of
scenario travelers.
The zombie breakdown also reports inclusive gameplay-behavior and scenario-travel
times per simulation step, processed behavior-state counts, and chase starts.
Inclusive phase times overlap the exclusive query stages; do not add them together.
Separate coarse timings cover weapons (including shot/hearing work), rigid-body
physics, wound preparation, zombie physics synchronization, blood effects, and
audio. CPU render details cover zombie visibility/pose preparation, shadows,
town and vegetation camera passes, zombie draws across all passes, props,
effects, overlays, and HUD. These are inclusive CPU wall times: nested stages
overlap, and driver stalls can occur inside a draw. Those timings are per
rendered frame. Zombie visibility additionally separates bounds refitting,
traversal/tests, and sorting with three coarse timers, enabled only by profiling.
Its counters report the last frame's occupied blocks, visited/total fine groups,
refitted groups/members/blocks, and actual fine-group tests for each view.
The zombie breakdown is per fixed simulation step: slower rendering can increase
the number of steps per frame without increasing the cost of each step. These
coarse stages cover part of simulation outside behavior; they are not a complete
simulation breakdown.
`--frame-profile FILE` writes per-frame GPU and CPU timing CSVs independently
of `--profile`; use it alone to avoid fine zombie-query timing overhead.
GPU samples are asynchronous, so CSV row order can differ from frame order;
missing samples are NaN. The CPU columns include driver/submission waits.
See [benchmark guidance](BENCHMARKS.md#real-map-zombie-update-substeps).
CPU render time covers submission; hidden-run FPS omits presentation/VSync waits. Shutdown
also reports camera LOD counts, submitted camera/shadow triangles and the number
of frustum-visible zombies rejected by distance.

For a repeatable 10,000-zombie overview comparison:

```bash
./build/godollo_viewer output/godollo.glb --zombie-count 10000 --zombie-radius 300 \
  --zombie-view --zombie-draw-distance 0 --hidden --frames 300 --profile --day-length 0 \
  --animation-time 0.5
# Repeat with --no-zombie-lod for original geometry and continuous playback.
```

Zombie rendering first culls groups in a renderer-owned 20 m X/Z grid, shared
across character variants. An instance belongs to one cell according to the
center of its full world-space rendering bounds. Each group's bounding box
encloses all members' complete boxes, including animation, fallen ragdolls,
and geometry extending beyond the cell. A group outside the frustum skips all
members; a group wholly inside accepts all members; only boundary groups need
individual tests. Camera, sunlight, and flashlight classification are independent, retaining
offscreen shadow casters. Results retain original instance-ID order before asset
batching, so draw ordering and palette assignment remain stable. Lists of at most
256 results use comparison sorting. On builds with SSE2, at least 4,096 results
covering at least 5% of the population trigger a scan in stable ID order.
The visibility index stores the three pass flags in one byte per slot and
checks 16 slots at a time. Other large lists use byte-wise radix sorting.
Both methods reuse scratch memory owned by the index. Ordering keeps the
following instance-state reads mostly sequential. The
[sort-removal benchmark](benchmarks/zombie-visibility-no-sort-2026-10-29.txt)
records the rendering cost of losing that locality, and the
[radix comparison](benchmarks/zombie-visibility-radix-2026-10-29.txt) measures
cheaper ordering while retaining it.

Preserve zombies' initial instance-array order (ascending stable source IDs)
through visible selection and within each asset/LoD batch when optimizing this
path. It keeps source-state, staging and bounds reads mostly sequential in
memory. Measure downstream preparation and full rendering as well as the query:
removing sorting can make the query faster while losing more time to scattered
instance reads afterward.

Selection reads a compact renderer-owned record for each source ID. It holds
asset and local indices, bounds center, animation clock, clip, pose flags and
the previous camera list and slot. The gameplay instance remains authoritative.
Full refreshes also replace cached clip timings. The renderer still uses the
gameplay records to publish displayed poses and obtain live ragdoll palettes.
An actor that keeps the same camera slot can reuse its 100-byte draw record
when the staged fields have stayed the same. See the
[camera selection comparison](benchmarks/zombie-camera-selection-2026-12-13.md).

Camera poses are published only when their authoritative frame or clip changes.
A merge of the previous/current sorted camera lists retires departed actors,
preserving their last clip and setting the displayed frame to -1. Both lists
reuse storage. Comparing the actual layer fields also lets multiple renderers
restore poses overwritten by another camera; simulation updates keep the last
displayed pose available until the next render. See the
[pose-publication benchmark](benchmarks/zombie-pose-publication-lod-2026-10-29.txt).

Idle clip time is reduced once per asset per rendered frame, then each actor's
own phase is applied. Locomotion keeps independent clocks. The shared base stays
unwrapped until phase addition to retain the original floating-point result at
cycle boundaries. See the [render-state and idle-timing comparison](benchmarks/zombie-render-state-2026-10-29.txt)
for before/after costs and the added work when every actor changes.

`Renderer::updateZombies()` marks groups dirty when an instance's bounds change,
moves membership across cell boundaries, and removes corpse tombstones. Before
the next camera/shadow query, dirty groups rebuild their aggregate boxes once,
including shrinking after removal or a pose change. Empty group slots are reused
without retaining historical cells in the query. Animation time alone does not
dirty living bounds, which already cover every baked clip sample; unchanged
settled corpses also retain their groups. Camera movement still queries the
groups every frame, independently of instance preparation.

Instance preparation is incremental. `ZombieLayer` publishes deduplicated changed
IDs, and `Renderer::updateZombies()` refreshes only those entries after the initial
full upload. Locomotion, turns, animation-state/time changes, shooting, physics
pose changes, external palettes, and corpse removal notify automatically.
Each frame still selects camera and shadow instances, samples the selected
clips, chooses LODs and uploads the same instance buffers. Shared idle playback
continues to advance from render time.

After editing public instance fields, notify the layer before the next renderer
update. The broadest change wins when notifications for the same ID overlap.

* `markRenderChanged(id)` refreshes the instance and its world bounds. Use
  it for physical poses, visibility changes or edits to multiple fields.
* `markTransformChanged(id)` refreshes the transform, animation clock,
  replication bounds and camera visibility bounds. It preserves the clip,
  phase, appearance and local pose bounds. The next camera draw copies the
  new transform. `ZombieUpdateStats::transformOnly` counts this subset of
  `bounds`. A simultaneous clip or appearance change requires full staging.
* `markRenderChanged(id, false)` refreshes the instance while keeping its
  bounds. Use it for clip switches, phase and appearance changes.
* `markAnimationClockChanged(id)` updates only the current clip's time.
  Use it only when the edits are confined to `idleSeconds`, `walkSeconds`
  or `attackSeconds`. The renderer preserves the camera slot and staged
  record. `ZombieUpdateStats::clockOnly` counts these updates within
  `instances`. A renderer that missed an acknowledged batch still gets a
  full refresh.

After bulk replacement use `invalidateRenderData()`, or `rebuildSpatialIndex()`
when gameplay indices also need rebuilding. Population and asset topology stay
fixed after renderer creation. A full refresh also resets retained palette slots,
so an explicitly replaced pose cannot inherit stale GPU data.

Each renderer retains its own publication cursor. Changes are retired only after
successful preparation; a consumer that missed a retired batch performs a full
refresh. Replacing a layer at the same address also invalidates cached data.
All operations run synchronously on the existing thread. `--profile` reports
the last update's instance and bounds counts, including full versus incremental
refreshes, through `Renderer::zombieUpdateStats()`.

The group index borrows the existing per-instance bound boxes; their vectors
and asset/population topology must remain fixed after upload. Changed boxes must
be reported to the index through `update()`, and removed IDs through `erase()`;
the renderer centralizes both in `updateZombies()`. It refits before publishing
visibility on the existing render thread, adding no concurrency. Additional
storage is CPU-only membership, group boxes/member IDs, batch lookup, and query
results. Group slots and query capacities can remain allocated for reuse;
empty member buffers are released, and oversized member buffers shrink during
refit after a crowd disperses. This adds no GPU resources. `Renderer::zombieVisibilityStats()` reports
occupied/refitted groups and camera/light group and individual test counts for
the last rendered frame. `--no-zombie-culling` bypasses camera group/individual
tests while retaining shadow culling.

Ragdoll bone palettes are uploaded for the union of camera-visible,
sun-shadow-casting, and flashlight-shadow-casting instances before the draw
passes. A corpse needed by several passes uploads once. The light volumes remain
conservative, so they can include casters whose shadows ultimately do not affect
visible pixels. Disabled shadows and nighttime do not request sunlight caster
palettes.

Each asset batch lazily assigns persistent GPU palette slots. Unchanged poses
remain in their slots, including hidden corpses; changes outside all active
frusta wait until the corpse is needed again. Adjacent dirty slots are combined
into one buffer update. Storage grows geometrically and copies existing slots
on the GPU, preserving hidden settled palettes. Removal releases a slot for
reuse, which always requires an initial upload. Allocated storage remains until
renderer destruction; it uses 64 bytes per bone per allocated slot, with spare
capacity from growth, subject to the GPU's texture-buffer limit.

Ground collision is shared in 100 × 100 m sections built from the published
terrain/road triangles. The viewer and authoritative server prewarm nearby
sections at spawn and as players move. Prepared sections remain resident for
the session; crossing triangles are retained whole and shared between sections.
Other static scene geometry keeps its smaller tiles. This preparation runs
in memory during loading/movement and does not require regenerating the map.

Runtime corpses and living physical attack rigs use these scene contacts.
Their private flat fallback floor is removed after collision preparation;
isolated physics fixtures retain the fallback. Each awake part prepares its
own swept region before a fixed step, including detached or carried limbs.
Sleeping parts retain support without repeating terrain extraction.

When the last player leaves an [interior](FLOORPLANS.md#streaming-and-multiplayer),
a sleeping zombie corpse unloads with its floor. Moving or held parts,
external attachments and parts split across the building boundary retain
their supports. On return the game rebuilds the joints and restores each
part's position and rotation, including severed limbs. Wounds, blood stains
and remaining loose contents stay with the same actor. This lasts for the
live session. Campaign checkpoints continue to omit dead zombies.
Runtime collision uses stable geometry chunks, so changing an unrelated chunk
does not replace a sleeping corpse's supporting collider.

Corpse knees have 0.2 N·m of passive rotational resistance. Elbows retain their
2 N·m resistance; neither pulls toward an authored pose. Held or driven attack
rigs use their pose springs, and release restores corpse resistance.

Supported corpse groups may also sleep after every part's actual translation
and rotation stays below 5 mm/s for two seconds. This handles nearly stationary
piles whose contact and joint corrections still produce internal solver velocity.
The check follows live contacts and joints, stopping at static terrain, and
rejects groups containing held parts, driven rigs, other dynamic objects, or
bodies with sleep disabled. Changes to support, connectivity, or externally
modified poses and velocities restart qualification. Collision shapes remain
active, with native wake-up on collisions, impulses, grabbing, and carrying.
Sleeping populations are skipped until movement events wake them.

`PhysicsWorld` consumes body movement events after **every** fixed step,
including the final pose when a body sleeps. `ZombieLayer::synchronizePhysics()`
rebuilds a corpse's skinning palette only when its physics revision changes.
Ordinary collisions and impulses that wake a corpse therefore invalidate it
automatically. These operations and GPU updates run synchronously on the
existing simulation/render thread; they add no concurrency. Rendering still
streams compact instance transforms for each pass. `Renderer::zombiePaletteStats()`
reports the last frame's needed/resident palettes, uploaded palettes, update
calls/bytes, and retained GPU storage bytes.

The standalone viewer and authoritative server retire escaped physics ragdolls
below `model.boundsMin.y - 10 m`, using the loaded scene's runtime Y-up bounds.
If any body's entire collider is below that plane, including a detached part,
the complete owning corpse is removed through `ZombieLayer::removeRagdoll()`.
This releases its bodies, joints, fallback floor and owned cavity contents, and
keeps a stable tombstone while updating rendering/replication membership. Camera
visibility does not control this cleanup. Unchanged sleeping poses skip repeated escape checks;
changing the configured cleanup height also checks already-published corpses.
Standalone physics fixtures leave cleanup disabled until explicitly configured.

The same whole-collider plane also removes loose wound contents, dropped
equippable weapons and ordinary crates after physics steps. Contents are checked
independently of the owning zombie's movement, so an escaped piece is removed
while its owner and surviving contents remain. If any rope segment crosses
the plane, the whole rope and all four joints are removed. Later wounds do
not replenish removed pieces. Dropped-weapon removal also releases its inventory record and
keeps surviving bodies paired with their weapon/ammunition metadata.

Ordinary crates retain a stable slot and last pose after their physics body and
constraints are destroyed. Retired slots skip rendering, collision, terrain
preparation and door activation. Since multiplayer protocol 145, the removed
flag in a snapshot means the box is absent from that snapshot. Clients can
recreate a hidden slot when its building returns. A campaign checkpoint sets
the flag only for permanent removals. Ground items retain stable IDs when
their owner's live body storage is compacted. Existing grips become invalid
when their body is destroyed and release their hand anchors on the next update.

There is a small maintenance contract: **changes made outside normal physics
simulation must go through the ragdoll's owning API**. This includes:

- Teleporting or resetting a corpse: use `ZombieLayer::translateRagdoll()` for
  translation. Any future reset API must update physics and invalidate the pose
  revision together; direct body-transform or palette edits bypass the cache.
- Replacing its skeleton: perform replacement through an owning API that
  invalidates the palette and bounds. Asset skeletons, weights, and population
  topology are currently fixed after renderer creation; replacing a rig requires
  rebuilding the renderer's asset buffers and palette slots, even if bone counts
  match. This change does not add live skeleton replacement.
- Destroying a corpse and reusing its GPU slot: use
  `ZombieLayer::removeRagdoll()`. It destroys/unregisters physics bodies and leaves
  a tombstone at the stable instance ID. The next `Renderer::updateZombies()`
  releases its slot; reuse never inherits the previous owner's palette revision.

`ZombieLayer::applyRagdollImpulse()` is the owning entry point for external
forces. `setRagdollPalette()` supports externally driven rigs and fixtures,
validates the palette and advances its revision, and rejects physics-owned or
removed corpses. Initial placement/fixture construction may populate instance
fields directly, followed by `rebuildSpatialIndex()` to rebuild shooting,
activation, and corpse membership. Subsequent ragdoll changes must respect these
APIs. After simulation or owning API changes, call `Renderer::updateZombies()` before
`render()`, as the application already does. The renderer borrows the most recent
layer for palette data, so that layer must remain alive and unchanged throughout
rendering. Removing a corpse also discards its dormant pose if its building
has unloaded.

`ZombieLayer` maintains a dense, unordered list of active corpse IDs exposed through
`ragdollIds()`. Shooting and external palette activation add IDs once; removal
swap-removes them without moving the actual instances. Door activation around
corpses and physics synchronization iterate this list, while `ragdollCount()`
reads its size. Sleeping corpses remain listed until they unload. Reentry
registers the same IDs and publishes fresh pose revisions without replaying
the original impact or restarting bleeding. Unchanged poses skip reconstruction.
Creation, removal, streaming and explicit index rebuilds invalidate the
borrowed view.

### Zombie vision and pursuit

Living zombies normally play idle. Within **100 m**, including the boundary,
each receives an initially idle behavior object. Distance uses player feet in
3D; free-fly supplies a virtual body with its eyes at the camera. The dense
behavior vector has a hash map from instance IDs to slots for fast membership
and lookup. Removal moves the last member into the vacated slot. Instance IDs
are stable indices in the crowd; the instance vector must not be reordered.

Activation queries the living population's 20 m X/Z spatial grid. Hearing uses
a separate grid containing living zombies with behavior entries, then applies
the original idle-state and exact 3D audibility checks. Behavior creation takes
the current feet position and indexes it immediately; removal clears membership.
Locomotion updates both grids before noise handling. Dead zombies leave the
grids. Loud sounds therefore gather active behavior entries rather than the
entire living population, while quiet sounds retain local queries.
External code that edits instance
feet/transforms, instance normalization, or asset skeleton/clip data directly
must call `ZombieLayer::rebuildSpatialIndex()`. It refreshes grid membership
and prepared shooting geometry. Changing the population or asset count triggers
a rebuild automatically.

Only members of this pool perform perception. A **100-degree horizontal FOV**
uses the character's forward direction (+Z), ignoring height for the cone test.
New visual detection is limited to **50 m**. An existing chaser can keep
tracking the same player beyond that distance. Darkness limits the player's
view. Zombies use identical sight rules at every hour.

The simulation samples the player's full-body pose once per step and shares
the world-space points across all zombies. The first three rays run from the
zombie's eyes (1.65 m) to the head, chest and pelvis. If any ray is blocked
within **30 m**, both shoulders and both knees are checked too. This catches
a player peeking around a corner even when all three central points are hidden.
Limbs crossing a ray provide no cover. A virtual player without a rig, such
as in free-fly, uses the controller's head, middle and feet instead.

The scene and trunk collision BVHs test occlusion by
double-sided triangle surfaces and trunk capsules. Runtime forest bushes also
provide cover where a sight ray intersects an opaque texel on one of their
cards; transparent gaps remain clear. The bush's material alpha cutoff applies
to native-resolution texels, matching default nearest filtering without tying
AI to camera mip levels or graphics settings. Tree canopy cards and other
zombies do not block sight. Scene geometry and trunks are checked before live
door panels: already-blocked long rays skip the door query over the endpoints'
bounding rectangle. This preserves occlusion while avoiding large door-candidate
lists when free-fly takes the perceived player far from activated zombies.
Bush cover is checked after solid occluders through a separate immutable BVH
over shared card geometry and alpha masks. It uses the original placement,
independent of render culling, LoD and temporary blast bending. Both standalone
and authoritative multiplayer zombies use it, including attack eligibility.
When mapped plants are enabled, zombies also check individual scrub bushes,
hedges, reeds and planted rows. Gaps and the height of each plant matter.
All this cover remains passable and allows bullets, melee contacts and blasts through.

Parked and moving vehicles block zombie sight at the bodywork, roof,
pillars and metal parts of doors and hatches. Each sight ray passes through
glass, whether intact, lowered or broken. It can reach a seated occupant
or pass through two aligned windows to a player on foot. A far door or
pillar can still block it. Opening a door moves its cover with it.
These checks use the [fitted vehicle panels](../src/vehicle_panel_query.cpp)
independently of rendering. Bullets still hit intact glass.

Each zombie accumulates suspicion for one player at a time. Changing players
resets it. The first glimpse establishes the sample time. Continued exposure
adds points per simulated second, up to 100.

| Clear points | Through 30 m | Over 30 through 40 m | Over 40 through 50 m |
| --- | ---: | ---: | ---: |
| All three central points | 100 | 60 | 30 |
| At least two, with some cover | 35 | 21 | 10.5 |
| One | 8 | 4.8 | 2.4 |

At **20** the zombie turns to look. At **50** it walks to the suspected
position. At **100** it runs. Beyond 30 m, starting a chase also requires
two consecutive full views. Within **12 m**, a full view starts a chase
immediately and a partial view prompts at least an investigation. A single
point cannot start a chase. Hidden ambushers need a full view and recognition
to leave hiding in response to sight.

Beyond 12 m a lone visible point can draw a look, but cannot update the
remembered position or velocity. During pursuit it counts as lost contact.
Missing contact costs 20 points per second. After **three seconds** without
a reliable sighting, a chaser slows to a walk toward its last known goal.
Reaching the goal earlier can end pursuit sooner. A reliable view during
the chase refreshes the goal and restores full recognition.

Sight observations run at **10 Hz within 10 m**, **5 Hz over 10 m through 30 m**,
and **1 Hz beyond 30 m**, using 3D distance between feet. Activation gets an
immediate first observation; later checks use deterministic offsets from stable
zombie IDs to spread work across frames. Moving into a faster band shortens the
next deadline. A late frame performs one check rather than replaying missed
observations. Everything is polled synchronously on the existing simulation
thread using `SimulationClock`; there are no worker threads, background tasks,
or timer callbacks.

Perception has a separate **100/150 m** activation/suspension boundary, using
3D distance between feet in both walking and free-fly. A chaser can keep
observing through 150 m, including that boundary. Beyond 150 m it suspends all
sight checks and clears cached visibility. The remembered goal and normal
three-second timeout still apply. Investigating/chasing zombies continue terrain-following movement
and their walk/run animation toward that target, without tracking the current
player or stopping short based on a stale clear view. Looking zombies finish
their existing turn. Idle entries beyond 150 m are evicted immediately, including
entries that become idle on arrival or after finishing a turn in the current step.

A suspended entry stays suspended while returning through the 100–150 m band.
On the first update within 100 m, including the boundary, its perception clock
resets and performs an immediate observation, then returns to the normal
10/5/1 Hz schedule. The gap avoids repeated suspend/resume transitions near one
boundary. Evicted living zombies remain in the spatial index and can receive a
fresh idle entry with immediate sight when the player returns within 100 m.
Range suspension also applies with `--no-zombie-staggering`; that option changes
observation cadence, not activation/suspension distances. No concurrency or
ragdoll-physics policy is added. Distant pursuers still incur movement and terrain
query costs until arrival; their sight queries are skipped entirely.

Between observations, zombies retain the last observed visibility and target;
cached sight never copies the player's current position into that target.
Movement, looking turns, the cheap attack-distance guard, and idle expiration
still run every simulation step. Attack visibility has its own fixed 10 Hz
schedule within 1.5 m. Zombies hear individual noise events immediately. Sight can
take up to roughly 100/200/1000 ms plus frame scheduling to react, and brief
glimpses between checks may be missed. `--no-zombie-staggering` restores
every-step sight checks for comparison. Both modes use the same exposure rates
and count all clear points when testing partial cover.

`--no-zombie-perception` disables the perception-driven behavior system entirely:
no nearby activation scans, sight/hearing queries, pursuit or
attacks. Ordinary zombies remain idle and still render, take damage and enter
ragdoll physics. Authored scenario routes continue independently, including
their movement/crowd collision work. The disabled ordinary-population update
returns before spatial activation queries or behavior-pool traversal; noise
events also return before any spatial query. The owning API is
`ZombieLayer::setPerceptionEnabled(false)`, which also clears existing behaviors
and stops their pursuit if changed after startup. Reenabling allows fresh
activation. Interior encounters still record their spawn behavior, but it does
not execute while disabled. Pending hiding/midnight policies survive behavior
clearing. The same flag is available on the multiplayer server; clients follow
the server's simulation.

### Zombie hearing and investigation

`ZombieLayer::makeNoise(position, decibels)` creates a silent simulation noise
at an X/Y/Z position. Source levels are dB at **one meter**. Perceived level is
`source dB - 20 * log10(max(distance in meters, 1))`, using 3D distance. This is
a simple game model: walls, vegetation, and materials do not attenuate noise.
At the **20 dB hearing threshold**, **40 dB walking** carries 10 m and
**48 dB running** carries about 25 m. A running [twig snap](AUDIO.md#undergrowth-contact)
can carry about 40 m. Footsteps and brush contact are separate stimuli.
Standalone and multiplayer firearm shots emit **110 dB**, independently of audio
playback, once per accepted shot including shotgun volleys. Misses and cover do
not suppress this noise. Grenades emit **130 dB** on detonation, not on throwing.

Ordinary idle, living members of the behavior pool have a **10% chance** to
investigate an individual noise, remembering its actual world position without
seeing a player. The other 90% store its horizontal direction and enter **looking**, turning in place along
the shortest yaw arc at **90 degrees/s** (180 degrees in two seconds) while
playing idle. Further noises do not redirect a looking zombie. Visibility can
interrupt the turn and start investigation or chasing. Finishing the turn
without seeing the player returns to idle with a fresh ten-second timer.
Noise choices are deterministic by stable zombie ID and event sequence for
repeatable simulation. A source directly above/below has no turn direction,
but can still trigger investigation. Hiding ambushers retain their turn-only
policy, and midnight actors ignore hearing before activation.

An investigator searching along a fence listens for new sounds using the same
rules as an idle zombie once its last evidence is at least **3 seconds** old.
Other investigators can do the same after **3 seconds** without progress or
fresh evidence. Following a sound in the same building still takes precedence.
A fresh sighting interrupts recovery. Radio listeners, swings in progress
and timed room searches retain their own behavior.

**Stalled investigations** can involve an occupied position, an object or
an inaccessible route. [Recovery](../src/zombie_investigation_recovery.cpp) tracks net
movement of **1.25 m** in any horizontal direction. A confirmed physical
strike also counts. Starting an attack or pushing a stationary body does
not. A blocked investigator can inherit the original time of the blocker's
last activity. In a packed queue, bodies within **5 cm** of contact also
share this time, even while waiting without a push. A circular queue
cannot keep itself interested by passing the same time around.

Within **1 m** horizontally of the goal, an investigator gives others room
after **7–11 seconds** without progress. Farther away it waits **20–24
seconds** to allow for traffic, backs up to **1.5 m** and retries the route
for **20 seconds**. If that fails, it withdraws again. The investigator
looks around for **3–5 seconds** before returning to idle. Movement uses
normal collision checks and the retreat leaves the remembered position intact.
Fence detours retain their own deadline.

After **four minutes** within **3 m** horizontally of the same spot,
shuffling, strikes and borrowed activity stop renewing interest. The normal
recovery sequence can then run. This allows for doors that take minutes to
break. If changing attack timing, restraint strength or queue spacing, check
slow breaches and congested stair landings alongside sealed routes.

Once a second, active idle zombies listen for [car radios](AUDIO.md#car-radio).
They walk to the closest audible car, face it and wait beside it. They stop
investigating when they lose the signal. Seeing a player takes priority.

A surviving damaging hit puts an idle zombie into normal **looking**, facing
back along the incoming hit direction. Sight can interrupt the turn normally.
Damaging a midnight actor wakes it permanently into this ordinary behavior,
without waiting for midnight. Existing pursuit and hiding behaviors retain
their current state when hit; lethal hits still enter ragdoll physics.

Zombies can follow sounds and last sightings into and out of loaded buildings.
They use supported entrances, interior doors and stairs. A zombie leaving a
building continues to the remembered position after it reaches the street.
Closed doors still obstruct movement. Within a shared house, a cached inside
player enables **house investigating** routes to the sound's room.
While the player is out of sight, a new audible sound in
that building can redirect an investigator or searcher to another reachable
room. Footsteps in the destination room update the remembered position without
restarting the walk. During a scan, sounds in that room turn the sweep toward
the source without resetting the timer. Recognizing the player switches the zombie
to ordinary chasing. See
[interior navigation and membership](FLOORPLANS.md#interior-navigation-and-player-house-membership).

Standing footsteps follow the locomotion planner’s base stride interval.
At steady forward speeds of 3 and 6 m/s, successive steps are about 290 and
220 ms apart, respectively. Fixed physics steps measure displacement and
sideways speed, so the server can reproduce the cadence without rendering
a character. Crouching, crawling, standing still, pushing against a wall,
jumping, falling and free flight produce no footsteps. Water splashes and
foliage contacts have separate triggers.

Dry landings use the downward speed immediately before contact. The
[landing curve](../src/noise.cpp) converts that speed to an equivalent drop
in metres using `speed² / (2 × 9.81)`. Settling below 5 cm is silent. The level
interpolates between 35 dB at 5 cm, 40 dB at 20 cm, 47 dB at 50 cm, 52 dB at
1 m and a maximum of 60 dB at 3 m. A scripted vault or pull-up plants the
feet once at running-step volume. The separate [audio layer](AUDIO.md)
plays these actions independently of AI hearing.

Investigating zombies walk at **1.2 m/s** and chasing zombies run at **3 m/s**
with faster strides. When sight is lost, they continue to the last seen position.
In a loaded interior, reaching that position or finishing a room investigation
without sight starts **searching**. The zombie looks left and right, then faces
ahead. Its stable ID determines how long it searches and how many neighboring
rooms it can visit.

| Approximate share | Scan per room | Extra rooms | Total search limit including walking |
| --- | --- | --- | --- |
| 25% | 2.5 s | 0 | 2.5 s |
| 50% | 5 s | 0 | 5 s |
| 20% | 5 s | 1 | 18 s |
| 5% | 6 s | 2 | 30 s |

Searchers favor doorways along the last observed direction of travel and avoid
immediately doubling back. They give up early if there is no suitable exit.
Outside a loaded interior, or with perception suspended, arrival still returns
the zombie to idle. Every return to idle starts a fresh **10-second**
countdown, including initial creation. Within 150 m, an idle entry can expire
after that interval once suspicion reaches zero. Beyond 150 m, idle eviction is immediate.
Leaving idle cancels the countdown. A nearby zombie can receive a new idle
object on the step after expiration. Active zombies within **1.5 m** of the
player can start attacks only when the player is in the normal horizontal FOV
and a fresh ray to the head/eye height, middle of the body or feet is clear.
The check stops at the first clear point. It also checks the exposed shoulder
when the player leans. Eligible zombies approach to **1 m** before
playing an authored left/right hand attack, keeping their physical root stationary.
Once they reach that spacing, they hold position through cooldown and small
retreats, resuming pursuit beyond **1.2 m** or when attack eligibility is lost.
They can start the next swing within that buffer after cooldown. The behavior
enters **attacking** only when a swing actually starts. For stationary targets,
cooldown waiting retains the pursuit state with locomotion stopped.

A retreating player moving at roughly the zombie's pursuit speed or faster can
trigger a swing anywhere within the existing **1.5 m** eligibility range. This
avoids waiting forever for a matching-speed target to enter the exact stopping
distance. Slower or stationary targets still use the normal approach distance.
While waiting for cooldown against a visibly moving target, pursuit continues
rather than repeatedly stopping at old approach points. Between sightings,
movement predicts at most **100 ms** from the last observed horizontal velocity,
preserving the recorded height and remembered target. It never reads unsampled
motion for that prediction and never advances into idle just because a moving approach
point was reached. Moving closer than the stopping distance does not make the
zombie back away.

Started swings finish their windup, strike and recovery even if the player
moves out of reach or closes a door. They keep their initial aim; physical
contact and fresh obstruction checks determine whether they hit or miss.
Death, ragdoll, disabling perception and the existing disconnect handling can
still interrupt attacks.

Chasing and investigating zombies (including house investigations) stop at
arm's reach when the route crosses a door panel. The shorter of the two
authored wrist reaches plus the hand radius sets the distance to the live
panel face, capped at **88 cm**. A zombie already too close steps back at its
normal speed where the scene and crowd permit. It holds that spacing through
cooldown and resumes movement when the passage clears. Glancing body contacts
can still trigger a swing while sliding along a door.

Door swings face the contact point, alternate hands and retain the remembered
destination and house route. The pursuit timeout continues during swings.
They finish even without a
visible player. Physical hands can push and strain the panel. Player injury
still requires the usual fresh contact and visibility checks. Idle or hiding
zombies and custom rigs without authored melee clips do not initiate door swings.

#### Attacks on occupied vehicles

When a zombie sees an occupant of a stopped car within **5 m**, it can
approach a window. It favours the occupant's side and windows with fewer
attackers. A bonnet, cargo bed, high cab or nearby wall can put a window
out of reach. The zombie keeps the player's last observed position as its
pursuit target. Leaving the seat or driving away releases the approach
after any committed swing finishes.

Each pane breaks after **three** strikes. Attackers share progress on the
same pane. Only a physical contact by the striking arm during the forward
swing counts, at most once per swing. The breaking blow cannot injure the
occupant. Broken panes persist with the vehicle. Partial progress resets
on checkpoint restore. Bullets and other hard impacts retain their normal
glass-breaking rules.

At a lowered or broken window, zombies keep using the alternating swipes
and torso lean described below. An arm can pass through the clear part
of the opening. The remaining glass, sill and pillars can still stop it.
The hand has to make contact with the player, so a swing can miss even
when the zombie sees the occupant clearly.

#### Attack timing and contact

Player-attack eligibility is sampled at **10 Hz**, with stable-ID phases in simulation
time, independently of normal perception and `--no-zombie-staggering`. Entering
or reentering range checks immediately, then follows those slots; missed slots
never cause a catch-up burst. Leaving range clears eligibility immediately
without rays. Closing a door can take up to 100 ms plus frame scheduling to
prevent a new swing; an existing swing finishes. A newly blocked attack observation
invalidates stale clear sight while preserving the last seen target. Reopening
restores eligibility on a subsequent scheduled check. `ZombieBehaviorStats::attackChecks/attackRays`
report this work separately from ordinary perception.

`canZombieAttack()` in `zombie_attack` checks current range, facing and
visibility again at contact, independently of cached eligibility. It rejects
removed, staggered and ragdolled zombies. Starting an attack and landing a
body lunge both require the normal **100-degree** horizontal field of view.

Prepared zombie assets include the pack's `attack_left_70f` and
`attack_right_70f` clips for both skeleton types. Attacks alternate hands and play
once over their authored **2.33 seconds**, followed by a **0.5 s cooldown**.
Playback starts at frame zero, independently of the random idle phase, and clamps
to its exact final frame. Rendering, shadows, shooting and ragdoll handoff share
the selected clip and pose. Humanoid rigs use a temporary **active ragdoll**:
Box3D angular joint springs follow the clip's changing torso, neck, shoulder and
elbow targets (10 Hz critically damped springs; neck 5 Hz). The pelvis and legs
are kinematic supports following the authored lower-body frames; this is an
upper-body attack controller, not a balancing/walking controller. Dynamic arms
and torso respond to scene geometry, doors, props and player fists. These are
joint spring drives capped at **120 N·m for the torso, 45 N·m per shoulder,
25 N·m per elbow and 15 N·m for the neck**. The cap bounds accumulated spring
impulse per physics substep, including warm starts. Passive joint-limit and
anchor reactions remain independent of the muscle caps.
Other existing spring-held rigs retain unlimited spring torque. The living attack
category imports nearby scene collision independently of the unchanged corpse floors.

At windup a physical swipe locks its vertical aim using the player's current
body height and the difference in floor height. A standing target on level
ground keeps the original motion. For a lower target the torso leans forward
and the striking shoulder pitches down, with the elbow still following the
clip. The correction eases in before the damage window and out in recovery,
with limits of 40 degrees down and 20 degrees up. Ducking after commitment
can dodge a high swing. Staying crouched gives the next swing a lower target.
Door strikes always use the original motion.

Attacking, [staggered](#punch-physics) and [downed](#living-zombie-knockdowns)
zombies use temporary physical rigs.
They stay alive, indexed and shootable, retain behavior and wounds, and release
the bodies, hand colliders and local floor on cancellation or recovery. Death
releases the same rig's supports and springs, preserving its solved pose and
velocity for the corpse handoff.

Each lower arm carries a **10 cm hand sphere**. Prepared rigs also cover the
fingers with a **9 cm sphere** at the captured knuckle and use continuous
collision detection to keep fast swipes on the near side of doors and jambs.
Player damage uses the original wrist sphere. During the forward swing
(25–55% of the clip), the solved hand path from successive physics steps is
swept against current player body capsules. Hits use physical deflection rather
than the desired animation path. Assets with named hands/clips but no complete
ragdoll mapping keep baked playback and sweeps in at most 1/120-second segments.
The first hand contact consumes the swing. A player sliding past either
shoulder can take **0.1 base damage** anywhere in the forward **180-degree**
arc, including directly beside the zombie. The arc uses the player's current
feet position and the zombie's planted facing. Moving behind the zombie
before contact dodges the swipe. Range and visibility checks still apply.
Scene contacts and hand/torso visibility prevent strikes through walls, current
doors and props. Windup, recovery and idle contacts cannot injure. Dodging,
crouching and separate floors use current body dimensions and positions. A miss
still plays recovery. Disabling perception cancels the clip and further damage.

Custom rigs without both attack clips and named hand bones retain the original
collision-limited body lunge: 0.3 s windup, at most 1.5 m over 0.15 s, 0.4 s
return, then 0.5 s cooldown. That fallback retains its idle animation and
velocity-scaled body-contact damage.

`PlayerVitals` owns each player's medical state and weariness.
Health starts at **1.0**, derives from injury damage, and clamps at zero. Weariness starts at zero and remains reserved for future mechanics.
`FPSController` owns stamina, movement load and the separate strain stat through
`PlayerExertion`; these travel with movement checkpoints for prediction and replay.
Zero health does not introduce death, control restrictions or respawning.
Standalone applies lunge hit events locally. Multiplayer applies them on the
server and transmits authoritative health; clients only present the result.

`PlayerHealth` in `src/player_health.hpp` stores localized injuries inside each
player's `PlayerVitals`.
It derives current health from the player's base health and an owned list of
`PlayerInjury` records. Base health, health regeneration, stamina, stamina
regeneration and pain tolerance are [attributes](PLAYER_ATTRIBUTES.md). Pain
tolerance remains on **0–1**. Each injury has a required
`InjuryBodyPart`, `InjuryType` and damage, plus independent **0–1** pain and
weakness scores (**1 = 100%**). Systemic injuries use the `None` location.
Several injuries can affect the same part. Invalid ranges and non-finite values
are rejected. New state starts at 1.0 health, zero pain tolerance and no injuries.
For arm and leg penalties and sleep eligibility, the game subtracts temporary
relief and one fifth of pain tolerance from each wound's raw pain, down to zero.

Health locations have left/right hand, forearm, upper arm, wrist, elbow, shoulder,
foot, lower leg, upper leg, ankle, knee and hip, plus pelvis, lower torso, upper
torso, head and neck. These 29 locations are separate from physics/render parts.
Injury types are cut, abrasion, puncture, bruise, blunt trauma, sprain (including
a rolled joint), strain, dislocation, fracture, crush, burn, blood loss and minor bruises. Bleeding, swelling
and infection are independent modifiers attached to each injury.

Combat damage continues through `PlayerVitals` and updates its owned `PlayerHealth`.
Contacts and hard landings create [distinct injuries](#injury-types-and-recovery)
with individual recovery rates. A bandage stops one wound's bleeding immediately.
The server owns multiplayer damage. Snapshots carry derived movement multipliers
for prediction and replay and send each player's medical records only to their
own client.

The custom-rig lunge fallback uses incoming world-space velocities in meters/second:
`0.1 * length(zombieVelocity - playerVelocity) / baseLungeSpeed`, where
`baseLungeSpeed = 1.5 / 0.15 = 10 m/s`. Use the velocity immediately before
contact, rather than the stopped velocity or displacement divided by a whole
collision-truncated step. The player velocity comes from the last solved
simulation step. A direct hit against a stationary player costs 0.1 health.
Moving away along the lunge at 3 m/s gives a raw hit of 0.07, reduced to
0.05 as a graze. Moving toward it at 3 m/s gives a direct hit of 0.13.
The full vector length also accounts for sideways and vertical movement.

`SimulationClock::instance()` provides elapsed in-game seconds throughout the
viewer. The app advances it once per simulation step using the same capped
delta as movement/physics, including while minimized. Animation uses
this clock too. `--animation-time` overrides visual animation time while AI and
physics continue simulating.

Locomotion faces the direction of travel and follows rendered terrain triangles.
Living zombies use **0.30 m radius, 1.8 m tall upright body cylinders** for cheap
crowd collision. Their centers stay at least 0.60 m apart on the same level;
animated arms and other extremities can still intersect. Movement sweeps the
whole proposed segment, stops at a body, and slides along an oblique contact.
Direct pursuit adds gentle lateral separation within **1.2 m** and a passing
bias for bodies ahead within **1.5 m**. Off-center blockers favor the nearer
passing side; stable zombie IDs choose left or right for nearly aligned bodies,
so a head-on queue can fan out instead of waiting behind its front member.
Steering fades over the final meter to the movement destination and leaves the
last 15 cm direct, allowing arrival and attacks. It reads current crowd positions
without additional visibility rays or pathfinding, and keeps the same speed cap.
When crowd steering would change the heading, one nearby-contact query checks
for **3 m of extra horizontal clearance** around the body. Floors and ceilings
do not count. Nearby walls, doors or props suppress spreading so followers keep
their direct approach through narrow openings. This is a collision proximity
check and adds no visibility rays.

**Fence searches.** A direct approach that stays within **55 cm** of one
spot for **2–3 seconds** checks the first static surface toward the remembered
goal, up to **6 m** away. If a mapped fence blocks the way, the zombie picks a
side using nearby crowd positions, its goal and a stable tie break. It follows
the panel with short local probes, clears the post and tries to cross before
resuming its original approach. Body, terrain and obstacle collision still
decide whether the opening is passable. A second jam prompts a step back and a
change of direction. Zombies have no advance knowledge of gates.

A chaser that turns away looks back toward its last sighting. A player still
in view draws it back along a long fence. Ordinary perception, attack checks
and the three-second loss of contact rule still apply. Without new evidence,
zombies spend **22–40 seconds** on fence detours, including **4 seconds** of
walking away before returning to idle. Time spent walking freely between
obstacles does not count against this limit. Stable IDs spread out decisions
and departures. House routes, doorway queues and radio waits take priority.

Congested chasers can also make a brief flanking approach within the existing
**chasing** state. Within **1.3–7 m** of their remembered target, less than
**0.8 m/s** of inward progress for **0.45 seconds** prompts a decision. Roughly
one third of decisions choose a side; the rest keep pressing forward. Stable
zombie IDs and attempt numbers make choices repeatable, with **4–5 seconds**
between attempts. A flanker keeps its side and follows an outer arc toward
a new attack angle, then resumes direct pursuit after **100 degrees** or at
most **2.5 seconds**. The remembered target is preserved, including if turning
temporarily takes it outside the zombie's FOV. No unseen live player position
is read by the flank planner.

Normal attack checks take priority over flanking. House routes retain their
existing movement, and the same **3 m** scene-clearance test suppresses flanking
near walls, doors and props. Moving the observed target more than **3 m** also
cancels an arc. Movement still uses ordinary terrain, scene and crowd collision
at the same speed. Decisions use previous solved progress, adding no neighbor
scans, visibility rays or navigation requests. This distributes approaches;
physical body clearance still limits how many zombies can attack at once.

Direct pursuers within **4 m** of a suitable doorway along their approach use
temporary approach and exit points centered outside the panel's swing. The
nearest requesting zombie gets crossing priority, with stable IDs breaking ties;
once aligned, it keeps priority until clear. Other requesters back away from
the opening and wait to either side, rather than entering it abreast. Each
door coordinates at most **64 requesters**; excess requests retain ordinary
collision-constrained movement. Missing requests expire after one skipped step,
removed bodies release immediately, and a winner stalled for **2 seconds**
yields priority for a second. Intact panels opened at least **80 degrees** can
admit crossings. An established queue waits outside an intact closing panel.
After the restraint breaks, zombies give one attacker room to finish opening
the door at **40 degrees**, or from **15 degrees** if the group fails to gain
another **2 degrees in 8 seconds**. Below 15 degrees they resume pushing
together. The leader can line up laterally inside a packed entrance.
Current panel and wall collisions always remain authoritative.
This local guidance adds no behavior states or visibility rays,
and never changes the remembered player location. It does not find another
entrance around a building or make a physically obstructed doorway passable.

Idle and inactive living zombies also block movement; ragdolls and removed
bodies do not.
Characters on vertically separate floors do not block each other. Blocked
pursuers keep their target and stop advancing their locomotion animation.

`ZombieCrowd` maintains a separate **1 m X/Z spatial grid**, updated incrementally
alongside the perception/shooting index. Only active behavior IDs are sorted and
stepped, in stable ID order, so pool swap removal and hash iteration do not
choose collision priority. Given the same initial data and simulation steps,
movement is repeatable; different frame timesteps need not produce identical
crowd paths. Each crowd segment allows up to three sliding contacts, with **64
neighbor checks total across all segments of one zombie's movement**.
Exhausting that collision budget stops at the last verified position instead
of skipping unchecked bodies. This bounds dense-cell neighbor work, including
malformed piles, without rigid bodies or all-pairs crowd checks.
Short sweeps within the same 8 m sector can [reuse live candidate
cells](SIMULATION_QUERIES.md#reusing-live-crowd-cells). Each slide still
checks the current positions and heights of the same neighbors.
Direct-pursuit steering independently tests at most **64 neighbors** in the same
grid; an overflowing neighborhood falls back to the direct heading. Its result
always passes through the existing scene and crowd collision checks. Nearby
bodies across walls may influence steering, but cannot grant passage through a
wall. Local steering does not guarantee escape from a packed group or corner.
`--profile` reports collision/steering neighbor checks and collision budget stops;
`ZombieLayer::crowdStats()` exposes those counters. The existing deterministic
spawn placement starts bodies well apart. This constraint preserves that
separation; it does not untangle arbitrarily overlapping spawn data, although
outward escape is allowed.

Moving zombies also collide with **walls, current door panels, interior boxes,
pole columns, fences, guardrails, and tree trunks**, using the same accelerated
`CollisionWorld` queries as player walking. The world body is a **0.30 m radius,
1.8 m tall upright capsule**. Movement uses segments no longer than **0.10 m**
and at most four contact corrections per segment; normal app timesteps need one
or two segments. A hard 2,048-segment limit stops excess displacement from huge
external timesteps. Stable contact tie-breaking, bounded correction, and retaining
the last safe position keep tight corners deterministic. Glancing wall/jamb
corrections are shortened to the allowed travel and checked again, allowing
sliding without extra speed or repeated rejection at a clear doorway. A crowd
slide is checked against the world again before acceptance, so corrections cannot move a body
through another zombie or a wall. Only moving zombies query obstacles.

Zombies keep an additional **0.05 m clearance from steep building wall faces**
on either side, including doorway jambs. This leaves room for animated limbs
without changing wall meshes, rendering cost or the 0.30 m crowd body radius.
The same margin applies during step-up and crowd-slide validation. Player
collision, horizontal floors/foundation caps and other props retain their
existing clearance. Door panels use the separate 2 cm margin described below.
A 1 m doorway still accommodates the 0.60 m body plus
the two 0.05 m wall margins.

Zombies and grounded players can step onto walkable surfaces up to **0.30 m**
higher, including road overlays, low curbs/props, and exposed building foundation
caps. An upright player moving forward can take a higher step up to
**0.45 m**. `character_step` supplies the shared lift/forward/lower check. It probes
within the rounded foot's forward radius so a raised edge can be found before
the feet center crosses it, checks headroom throughout the lift, and settles
onto capsule support without adding horizontal speed. Steeper surfaces, taller
steps, low ceilings and intervening walls remain blocking. Ordinary movement
uses its existing collision path; the extra step checks run when that motion
is obstructed. Zombie crowd checks still share one budget across the movement.

Zombies follow downward steps up to **0.30 m** immediately, matching their
step-up limit and the player's ordinary ground snap. For a larger drop, the
rounded foot first clears the lip. The zombie then keeps its horizontal
momentum and falls at **9.81 m/s²** until contact, including the last 30 cm.
A 3 m fall takes about 0.78 seconds. The walking or running pose holds in
midair and pursuit resumes on landing. A shove can also send a zombie over
an edge. The viewer and server track airborne actors separately so a fall
continues even if the actor stops pursuing a target. Grounded movement uses
the existing support query to detect drops.

Walking support includes the upper side of downward-facing foundation caps
within the permitted height range, without changing their mesh or winding.
`CollisionWorld::walkingGroundAt()` provides that query; ordinary `groundAt()`
and terrain-only placement retain their previous cap exclusion. Ceiling and
roof undersides are not reclassified as floors. Road clearance, map geometry,
and the generator configuration are unchanged.

The movement solver treats doors and boxes as obstacles at their current
physical poses. Opening a door reveals the existing doorway without rebuilding
the collision world. Living zombies near activated door sweeps also have lightweight
kinematic capsules in the shared physics world. Door forces still apply normally;
the existing hinge/contact solver stops the panel against a zombie instead of
swinging through it. This includes idle zombies. An outward-opening door may
remain blocked until the zombie clears its swing path.

`ZombieDoorCollision::prepare()` runs after door activation and before each
fixed solve. It selects nearby living bodies from the zombie spatial index,
sharing a proxy across adjacent doors and moving props. Proxies follow
accepted zombie feet in stable ID order. Both walking and the door proxy
reserve **2 cm** for contact slop and impulse compression. A lone walker
can stand against a closed panel without continuously loading its hinge.

A door swing uses the living rig's physical arm. Once the striking forearm
or hand transfers an impulse to the intended panel, one short follow-through
adds **1,700 N** for up to four fixed steps (67 ms). This is a gameplay
estimate of the torso's contribution. Each swing can trigger it once. A
released panel moving away faster than **0.45 m/s** loses that support.

Crowd pressure can pass through a front body at the panel or an attacker
braced within reach after a confirmed swing. Each mover records the body
that stopped the largest fraction of its attempted step. Only the blocked
component toward the panel counts. A step back to make swinging room adds
no pressure. A fully blocked follower supplies **230 N**. The first three
following rows contribute at **100%, 70% and 49%**, capped at **800 N** per
door. The load builds over **0.2 s** and drops immediately when contact
breaks. The combined force acts at the weighted contact point on the panel.

Each engaged door refreshes its local candidates within **3 m** at **10 Hz**
and considers up to **16** bodies including the front row. Each physics
step checks current movement, spacing, height and intervening obstacles.
Gaps, falls and staggers break the chain. Distant members of a horde and
nearby bystanders contribute nothing.

Living zombies retain their scene/crowd-constrained movement near vehicles.
They do not acquire dynamic Box3D capsules or native crowd motors. Car impacts
use the swept-chassis contacts described below; door-only blockers and melee
bone surfaces keep their separate responsibilities.

The rendered fence/guardrail panels are solid for movement,
including transparent texels, while actual mesh entrance gaps remain open.
`--no-poles`, `--no-fences`, `--no-guardrails` and `--no-tree-collisions` also remove
those respective zombie obstacles. Pole/guardrail sidecar fingerprint checks
remain the same as for rendering and player collision.

Direct pursuit does not plan routes around buildings or packed crowds,
operate objects, or collide with the player; door contacts use the melee
prototype described above. Within a
vehicle physics group, contact can push an unlatched door or movable box. Outside those groups, standing
zombies retain the original non-dynamic movement and door-blocking behavior.
The movement module keeps scene constraints, crowd constraints, terrain sampling and transform publication
separate for later navigation and player interaction work.
Outside the map zombies retain their last ground height. Walking and running play
the creator's walk/run clips using shared baked vertex animation. Investigating
uses walk; chasing uses run, falling back to walk when only that clip is available.
Custom idle-only models retain idle playback while moving. Tiny collision slides
retain facing, including backward/sideways slides under 2 cm that achieve less
than half the requested movement. Larger locomotion turns follow the shortest
arc at up to 180 degrees/s. Animation starts above 0.20 m/s and continues down to
0.10 m/s of forward progress. Brief obstruction holds the current gait pose;
after 0.15 s it settles into idle, with a 0.15 s restart hold to avoid rapid
idle/run switching. Explicit idle, looking and attack transitions stop immediately.
Locomotion clip time advances by actual travel time during meaningful movement;
the CPU does not evaluate or upload a skeleton for each moving zombie. These
presentation rules leave accepted collision positions unchanged.
Distance LOD affects rendering and displayed poses; zombies
still have no occlusion culling.

While the mouse is captured, a firearm shot casts one ray per
pellet from the camera center and damages the nearest living zombie along
each ray. Prepared characters use `NAME.capsules.json` beside the original GLB:
bone-attached capsules fitted once to the reference mesh, with a robust near-full
surface fit that avoids inflating for a few protruding vertices. Skirted Female A/E
use estimated underlying pelvis/thigh anatomy. Unused helper bones have disabled
records. The loader validates source fingerprints; the capsules follow the
displayed idle, walk or run pose, with head descendants classified as headshots.
Shooting first queries the same spatial grid along the forward ray. The query
tests occupied X/Z cells expanded by the maximum hit-region reach, avoiding
arbitrarily long walks through empty space. It then rejects candidates with
cheap 3D bounds covering all hit regions through every animation
sample and interpolated frame, including wrap. Only remaining candidates sample
their skeleton and intersect the posed bone capsules, including limbs, fingers
and feet. The nearest surface determines ordinary damage and world occlusion.
Queries have no shooting
distance limit or camera-visibility dependency; equal-distance hits retain
original instance-ID order. Conservative roundoff padding preserves the existing
hit decisions on long rays. Capsule rays preserve world distances through
instance/bone scale, reflection and shear; rays starting inside return zero.

Custom assets without capsule definitions retain their original body/head
sphere fallback. For this fallback, head vertex membership is prepared once per asset at grid initialization:
vertices with at least 50% combined weight on the head or descendant bones are
retained, including hair and all eight skin influences. Detailed head queries
pose only those vertices using their complete weights. The original body/head
spheres and aiming allowances remain unchanged, so a body miss can still be a
headshot. Locomotion updates shooting bounds along with cell membership, without
sampling a skeleton. `ZombieLayer::shootingStats()` reports candidate count,
sampled poses, and posed head vertices for the last shot. Everything runs on the
existing simulation thread.

Unmapped fallback rigs use a standard head region. Each zombie starts at 1.0 health. The
`ZombieDamage` class stores a record by stable zombie ID only after a confirmed,
unblocked hit. Low-caliber bullets/pellets deal 0.1 base damage; high caliber deals 0.2.
Head hits use twice the base damage, torso/pelvis hits use the base damage, and
arm/leg hits use half the base damage (0.05 low caliber, 0.1 high caliber).
Hands, fingers, feet and toes inherit their mapped limb's multiplier. Melee
health damage uses the same regional multipliers. If multiple damage volumes intersect the ray, the first
surface entered determines the region. Each shotgun pellet applies damage
separately, including repeated hits on the same zombie. Surviving zombies retain
their behavior, navigation and living collision membership. At zero HP the layer
activates the ragdoll and erases its injury record. Grenade deaths also erase
existing injury records; their blast behavior is unchanged.

Prepared torso surfaces receive geometric wounds. After the usual spatial-grid
and bounding-box checks, torso candidates use the remaining posed torso
triangles to place a shot on the visible surface. Each hit removes every
triangle incident to a torso vertex within **10 cm in world space** of that
point. This is a vertex-distance rule: a large triangle can disappear entirely,
or remain intact if none of its vertices is close enough. Repeated hits add to
the same persistent wound mask; subsequent shots can pass through an opening
and hit an intact back surface. Other body regions retain their capsule tests,
and joint-hit precedence remains unchanged. Corpses retain their existing
non-targetable shooting behavior.

For firearms, only **high-caliber rounds** open head wounds using the same
10 cm vertex-distance rule. Low-caliber bullets and shotgun pellets still deal
normal doubled headshot damage, without opening or enlarging the head mesh.
The first head opening creates **one** loose, grey-pink brain inside its own
hollow head collider. Later wounds preserve that same object. The first torso
opening creates six loose pieces and a folded rope. Neck joint hits retain dismemberment precedence. Head and
torso cavities follow their respective bones during animation and ragdoll motion,
share one persistent wound mask, and use the same dark red interior closures.
Their contents support the normal prop grab controls. Shadow geometry remains
unchanged for both regions.

Melee weapons always test the intact head and torso in the zombie's current
pose. A blade can stop at a visible opening and deal normal damage there.
Cutting edges and thrust points can still open or enlarge wounds. Kicks,
thrown bottles and stake projectiles still use the remaining surface.

Wound state is separate from health and survives ragdoll activation. The camera
fragment shader discards those exact original triangle IDs, including their
depth writes. Wounded camera instances use the original mesh so LOD changes
cannot close a hole. Prepared severed meshes match wounded reference vertices
when selecting their visual triangle mask. **Sun and flashlight shadow casting
keep their existing geometry and LODs**, without wound removal or shadows from
the loose contents.

The intact torso's anatomical boundary loops are closed before damage is
applied. Camera-only dark red cap triangles follow their original rim vertices
through baked animation and live ragdoll skinning. Shots remove incident cap
triangles using the same vertex mask as the outer surface and inner collider;
new bullet openings are never capped afterwards. Surviving torso triangles
are double-sided for wounded actors, with dark red inward-facing surfaces.
These closures are prepared from torso boundaries independently of the
precomputed dismemberment caps. Cap GPU resources are shared per mesh variant
and allocated on its first wound; intact crowds retain hardware backface culling.

The first wound creates an inward-facing torso collider, contracted to 80% of
the reference surface around its center. Its fixed shape follows the torso's
rigid animation/ragdoll frame. Anatomical boundary loops are capped; shot
openings are left open. The collider is partitioned below Box3D's per-contact
triangle-cache limit and rebuilt only when damage changes. Six loose pieces
share a faceted mesh with asymmetric lobes and dark red, plum and brown folds.
The torso meshes use 1.62× their original linear scale to cover roughly the
same visible area as the old boxes. Alternate pieces show the opposite side.
The lobes can extend beyond the 7.5 × 9 × 7.5 cm box colliders. The head piece
keeps its original size. Grabbing and pickup preserve the mesh and colours.

A **45 cm rope** starts folded 16 cm below the torso centre. Four ball joints
connect five 9 × 2 × 2 cm segments. The two ends are free. Grabbing a segment
pulls the rest of the rope along. The articulated rope stays in the world
during handling and cannot be stored as an inventory item. The brain, torso
pieces and rope collide with their own cavity and streamed
terrain and building surfaces. They ignore the solid ragdoll capsules.
Physics determines whether they fit through an opening.
Crates, dropped weapons and torso contents share `BoxLayer` body ownership;
their appearance, equipment metadata and cavity collision settings remain separate.
The shell is an approximate fit during animation; rapid motion also inherits
Box3D's moving-mesh continuous-collision limitations. Removing a corpse releases
its cavity, objects, wound record and GPU mask slot. Unwounded actors do not
create these extra physics bodies. Multiplayer clients receive packed vertex
masks and [server poses](../multiplayer/README.md#cavity-contents) for the
contents. Each acknowledged pose stays on the client until it changes or is
removed. Clients do not simulate these bodies.

Hits also build up persistent stains on the head, torso, left and right arms,
and left and right legs. Each region has 16 saturation levels. The renderer
anchors the mottled pattern to the original mesh, so it follows skinning,
ragdoll motion and detached parts. Stains can accumulate without opening any
geometry and clear when the corpse is retired. Detail blends into a cheaper
tint between 13 and 22 m, then fades out between 35 and 50 m.

Accepted bullet hits emit one camera-facing blood-mist quad: ordinary hits use
a 36 cm burst, dismemberment uses 70 cm, and shots that open more torso geometry
use 110 cm. The quad expands slightly and fades over one second. All sizes share
one small cloud-mask texture generated at first use, with per-hit rotation and
an ambient-tinted dark red color. A bounded 128-event history feeds one sorted,
instanced draw with depth testing, alpha blending and no depth writes. There is
no particle physics, shadow casting or per-burst lighting pass. Misses and
occluded shots emit nothing; shotgun pellets retain separate hit bursts.
Multiplayer carries event IDs, positions, sizes and ages, retaining 1.8 seconds
of history to cover interpolation and packet loss without restarting the fade.

The standalone viewer and multiplayer clients also emit ten small ballistic
blood droplets per hit.
Dismemberment activates a wound-attached emitter at 60 droplets/second for one
second. The fixed pools hold 1,024 droplets, 16 emitters and 256 floor stains;
full particle/emitter pools skip excess emission, and stains replace the oldest
slots. Particle and emitter updates use no heap allocations or physics bodies.
Launch position, velocity and age drive gravity in the vertex shader. Droplets,
stains and the original mist share a texture and a sorted instanced draw;
render scratch storage and the instance buffer have fixed capacity.

Each hit queries static ground/floor once, excluding movable boxes, and caches
a local plane. Predicted landings retire droplets and leave randomly rotated
splats aligned to that plane, offset 8 mm to reduce depth fighting. Stains fade
over their final three seconds and expire after twenty seconds. This deliberately
approximates uneven terrain, stairs and ledges. Emitters retain their initial
floor plane while following the ragdoll. Two short projections per spurt find
the nearest static surface in each direction. Steep faces receive splatter
with downward runs and scattered drops. Individual droplets use the cached
floor plane throughout their flight.

The viewer samples up to 128 recent corpses at most ten times per second for
12 seconds. Stained or severed bodies and detached parts drip above the floor,
leave directional smears while sliding, and start a pool after 0.55 seconds
at rest. A fresh cut restarts bleeding. Straight strokes join, large jumps and
changes of floor break the trail, and nearby resting contacts share a pool.
Pools spread for ten seconds. Pools, smears and wall splatter share 512 slots
in the existing blood draw. They darken as they dry, fade beyond 35 m and
disappear at 40 m. They fade over their last eight seconds and expire after
five minutes or earlier if newer marks replace them. The flat marks can
overhang corners and ledges. They do not attach to movable objects or cast
shadows.

Multiplayer carries bounded spurt-start history (ID, world position, direction,
age and optional bone-local wound attachment). The server retains starts for
1.8 seconds to cover packet loss. It tracks body stain levels but leaves
cosmetic surface queries and particles to clients. Each client starts an event once
when its timestamp reaches buffered presentation, queries its local static floor,
and follows available replicated ragdoll poses. Droplets and stains advance on
the client's monotonic clock, including during server stalls. Confirmed starts
also reach the shooter whose mist was predicted, without replaying that mist.
Late joins receive the current body stains and recent starts. Floor and wall
marks are local, so their timing and placement can differ between clients.

Prepared characters also load `NAME.hitboxes.json` beside their original GLB.
These spherical colliders follow the authored waist, neck, shoulders, elbows,
hips and knees. A joint hit overrides the ordinary damage volumes on
that actor and checks world occlusion to the joint collider. It immediately
kills regardless of HP, removes the health injury record, selects a precomputed
separation mesh and releases the matching ragdoll constraint. Both opaque cut
faces share a projected texture with an uneven dark rim, creases and a lighter
core. The projection preserves prepared vertices, skin weights and triangle IDs.
Joint dismemberment uses its colliders and prepared meshes. The hit physics body
receives a random impulse along the shot direction: 4–8 N·s for low caliber or
10–16 N·s for high caliber. Non-head parts also receive an equally strong impulse
away from the posed pelvis center toward the severed body's center; the two
impulses add without renormalizing. Heads keep shot-direction-only launch.
Distal sections follow through their joints, so larger
assemblies tend to move more slowly. The hit body also gets a random spin axis
at 1–4 radians/second; connected sections respond through their remaining joints.
Rolling resistance slows the capsule/sphere colliders on contact, and linear
drag of 1.5/s on the severed hit body limits travel across its local floor.
The remaining body and detached pieces use the original shared bone palette
and physics bodies. Custom assets without these definitions keep
the body/head damage path. See [prepared zombie assets](../assets/zombies/README.md#joint-hits-and-prepared-severed-meshes).
Box3D then simulates an 11-body capsule/sphere ragdoll with
constrained ball and hinge joints. Idle, walking, and running instances use shared
baked vertex-texture animation; only ragdolls use live GPU skinning with retained
bind-pose weights. Activation stops pursuit and samples the displayed idle, walk,
or run skeleton on demand, capturing its pose, including each zombie's phase and
interpolated animation frame. Bodies start in that pose, with their dimensions
and joint axes derived from the reference rig;
hands, fingers, and other unmapped joints retain their captured local poses.
At activation, a second skeleton sample 1/30 second earlier in the same clip
estimates a separate linear velocity for each physics body's center. The sample
follows the displayed clip/frame when available, including wrapping across the
clip boundary. Estimates use world meters/second and are capped at 20 m/s to
limit animation discontinuities. This runs only at death, for health damage,
grenade deaths and dismemberment, and adds to the existing shot/blast velocity.
Every body also inherits the instance's actual world-space travel velocity from
the last accepted movement step, including walking/running, terrain height
changes and collision/crowd sliding. Blocked actors inherit their actual reduced
travel rather than the requested speed; explicit stops clear travel velocity.
This travel component also applies to unmapped fallback rigs, and is separate
from the 20 m/s cap on clip motion. No animated angular velocity is
transferred; severed bodies still receive their separate random spin.
The neck's spherical joint has a zero-speed rotational motor with a 4 N·m
torque limit, providing strong friction against relative head/torso rotation.
Both shoulders use the same 4 N·m rotational brake; elbow hinges use a 2 N·m
zero-speed motor to suppress continued arm flailing. These brakes have no target
pose or restoring spring. Severing a joint removes its brake along with the
connection, preserving detached-part launch and spin; joints still connecting
parts of a detached arm retain their friction.
Capsule ends are inset to avoid starting below ground, and activation adds no
automatic angular launch. Each ragdoll starts with a 6 m × 6 m × 0.1 m
fallback floor that supports only its own parts, including severed limbs.
Runtime scene preparation replaces this floor with actual map contacts.
Collisions between different ragdolls remain enabled. Ground placement and
existing town/tree collision remain independent from animated rendering.

For matching-camera animation captures, use `--animation-time S` to freeze the
idle cycles at a chosen elapsed time:

```bash
./build/godollo_viewer output/godollo.glb --fps --hidden --frames 3 \
  --animation-time 0 --screenshot build/zombies-idle-0.ppm
./build/godollo_viewer output/godollo.glb --fps --hidden --frames 3 \
  --animation-time 0.5 --screenshot build/zombies-idle-1.ppm
```

## Prototype vehicles

The viewer loads `abandoned_cars.instances.json` beside the selected map at level
startup, when present. Every placement receives a pseudorandom configured car
type using fixed seed 42. The same placement order and catalog repeat the choices
across runs, including authoritative servers. The loader verifies the map SHA-256
and converts the stored ground pivot and orientation to a starting chassis pose.
An empty file intentionally places no cars.
If the file is absent, the viewer tries one random car near the initial FPS spawn,
or near the map center in free-fly, on a supported clear footprint within 25 m.
This fallback type uses the same fixed seed. For six nearby parked cars and a
300-zombie approach, run the [car-park horde scenario](../scenarios/car-park-horde/scenario.toml):

```bash
./build/godollo_viewer output/godollo.glb --scenario scenarios/car-park-horde/scenario.toml
```

Use `--no-cars` to disable both the parked population and the fallback car
for performance comparisons.

On foot, aim at a painted door or luggage lid within 1.8 m of a stopped
vehicle and press **Enter** once. The player steps clear of the door,
opens it, climbs into the corresponding seat and pulls the door shut.
Hold **Ctrl** when pressing Enter for the rear seat in a two-door car.
Entering the trunk **leaves the lid open**. The player stays outside if
the seat is taken, the panel can't open far enough or the route is blocked.

For manual control, hold **Alt** or select **Object handling** (default slot **0**).
Stand within 1.8 m of a stopped or slow car, point at the part you want and
hold the **left mouse button**. Release it to leave the part where it is.

| Grab | Drag down | Drag up |
| --- | --- | --- |
| Painted side door | Pull open | Push closed |
| Side glass | Lower | Raise |
| Trunk lid or hatch below the glass | Close | Lift |

You can also tug a door by walking. A lowered window leaves a narrow strip
above the sill so you can grab it again. The rear glass moves with a lifting
hatch. The Fiat 126p variants have their luggage lid at the front. The trucks
have cab doors and no luggage lid.

When an open side door strikes a solid obstacle at a closing speed of at
least 8 km/h, the impact can swing it partly or fully shut. Hits near the
outer edge have more leverage. A blow in the opening direction leaves
the angle unchanged. The door remains attached to the chassis.

Bullets, hard melee strikes and fast prop impacts can break the glass.
The crash of a breaking pane can attract nearby zombies.
Each side pane, each half of the windshield and each half of the rear window
breaks separately. The Ural has no rear cab pane. A shot stops at the first
intact pane. Shoot again through the opening. Positions and broken panes
stay with the vehicle for the session, including for players joining later.

These controls move and mask the existing model surfaces. Some cuts can
cross painted trim. The twelve passenger cars that came as empty shells
now have a floor, wheel covers, dashboard, engine partition, rear bench
and separate trunk. The kei truck has raised wheel covers around a lower
footwell and a rear wall ahead of its open bed. All thirteen have front
seats with headrests. In these [simple interiors](../assets/vehicles/README.md#simple-interiors)
the steering wheel turns with the front tires. Look down slightly to see
your hands follow the rim. A drawn firearm takes priority in first person.
The view from the seat clears the painted windows even when intact.
The chassis still supports players and props. A player climbing through an open panel
can cross that part of the shell. The moving leaf, nearby cars, walls and
props still block the path.

The kei truck uses separate seat cushions, backrests, floor, walls and
roof for loose items and ragdolls while someone is aboard or the cab has
contents. Restoring a saved truck checks for these contents before physics
resumes. Exterior walking and chassis contacts keep using the solid shell.
The cabin sides still block physical objects even when a window is down.
See the [vehicle interior follow-up](../tasks/vehicle-interiors.md).

**Walking in.** In walking mode, open a door wide, release it and walk into
the opening. Keep moving inward for about a quarter of a second. Walking
past the door or tapping a movement key leaves you on foot. You can also
strafe into the opening. The car must be nearly stationary, the route clear
and the seat free. On a two-door car, hold **Ctrl** as you walk in for the
rear seat on that side. At an open luggage lid, walk in to tuck into the
trunk. The player crouches under tall hatches and lies prone in smaller boots.
This position travels with the car and has no driving controls.

**Getting out.** While driving, **Enter** always releases the controls first.
You stay seated while the car brakes. Aim at the painted part of your door.
Once the car settles, press **Enter** to open it, climb out and close it. In the trunk, press **Enter** to climb
out and close the lid. A closed lid opens first.

**Jumping out at speed.** As a passenger or after releasing the driving
controls, press **Enter** on your own door. In first person you can also
hold **Alt**, hold the left mouse button on the door and drag upward.
If the doorway opens far enough while the seat is still moving faster
than running speed (6 m/s), you lean forward and jump outward. The jump
carries the speed and turn of the car. A blocked opening cancels the jump.
At lower speeds wait for the car to settle before climbing out.
Opening the window leaves you seated. Hold **X** if you want to curl up.

For a manual exit, release the movement keys, then move toward your door
as you would when walking in. Face it and hold **W**, or strafe toward it.
After about a quarter of a second you start pushing the door open. Keep
moving to climb out. To pull the door shut, face the opening and hold **S**.
In the trunk, move toward the lid to get out or away from it to close it.

**Side windows.** From a seat, aim where the fully raised side glass would
be and press **Enter** to lower or raise it. This works even when the
crosshair points through the empty space above the lowered glass. The door
stays put. Broken panes stay broken.

**Changing seats.** Move toward the free seat across your row. For example,
when facing forward in the driver's seat, hold **A** to get out or **D**
to slide over to the passenger seat. Release the key after changing seats,
then move again to leave through that door. Both seats stay reserved until
the transfer finishes.

**Blocked doors and rollovers.** In first person, aim at a reachable pane
and press **F** to punch it, or left-click with **Punch** equipped. You can
also shoot the glass. Move toward the broken window to climb through it.
If the door is ajar, your character pulls it into line with the frame first.
Front seats can use the windshield and rear seats can use the rear glass
on their side. Moving toward a blocked opening leaves you in your seat.

If the car is on its side, look up in first person and hold **W**. From
the lower seat you move to the upper seat. Release and hold **W** again
to pull yourself out. If the car is upside down, move toward a clear opening
to crawl out low. A crossing stops if the car moves or the landing becomes
blocked. In deep water you can [swim out](#driving-and-escaping-in-water)
while the car drifts.

**Driving.** In the front-left seat look forward and press **Enter** to start driving. Press
it again to apply the brakes and stay seated. Stop driving before climbing
out. Only the driver can steer, accelerate or brake.
See [vehicle definitions](../vehicles/README.md) for the per-type TOML fields.
**W/S** accelerate forward or brake into reverse,
**A/D** steer, and **Space** brakes the wheels. **Caps Lock** toggles first/third person
in any occupied seat. On foot, holding Alt temporarily enables Object handling
and lowers the equipped weapon.
Mouse look follows chassis turns. In third person it orbits the car from above,
and the camera pulls closer when a wall, tree trunk or prop blocks the view.
Returning to first person restores the seat view. Exiting resets to first person.
Occupants can use firearms and switch camera views. Grabbing objects outside
the car and switching to free flight are disabled while inside.

**Horn.** Tap or hold **K** in the driver’s seat, including while parked.
The [horn](AUDIO.md#vehicle-horns-and-breaking-glass) can attract nearby enemies.

**Radio.** Each car’s radio starts off. The driver or any passenger can press
**J** to turn on [101.0 FM — Human Music](AUDIO.md#car-radio) for everyone
in the car. Press **J** again to turn it off.
The HUD shows the station or **RADIO OFF** above the speedometer while seated.
If left on, it keeps playing when you leave. Open a door or lower a window to hear it
more clearly outside and lure idle zombies from up to 24 m away. A closed
car reaches about 10 m. Stay out of sight as you leave.

Each [vehicle collision profile](../src/vehicle_collision.cpp) follows the
fitted model. Small objects can pass beneath the raised body between the tires.
Bonnet, sloping glass and roof contacts follow the same shapes used by loose
objects and the player.

On a roof or cargo deck, friction pulls you toward the speed of the surface
under your feet, including the effect of turning. Grip limits that
horizontal acceleration to 0.6 g (about 5.9 m/s²). Gentle driving
lets you stand or walk on the vehicle. Hard braking can slide you toward
the windscreen, and a sharp turn can throw you over the side.

Jump or slip off and you keep the speed you actually reached. Jump straight
up while cruising at 90 km/h and you keep moving forward at 25 m/s, even
if the driver brakes. Swinging a weapon slows your own movement and leaves
that momentum intact. Sliding more than about 42 cm relative to a vehicle
while standing can tip you into a fall. The threshold increases as you lower
your stance. Jumping straight up and landing on the same coasting roof
keeps your footing. Coming down fast relative to the road can start a roll.

**Falling and curling up.** Descending faster than 11.5 m/s, losing your
footing or jumping out at speed gives control to the physical body. The
joints yield to contact. Ground contacts share [one landing's damage](#injury-types-and-recovery).
A separate collision with an obstacle can still injure the struck body part.
Sliding speed alone causes no damage.

Hold **X** to bring the knees up and cover the sides of the head, even
from standing, crouching, prone or midair. To soften a hard landing, the body
must transfer load between contact points while tucked and turn the torso at
least 45° through the roll. Release **X** to uncurl during a
roll. You can tuck again at any point. Once settled with **X** released,
you get up according to the current **Ctrl** hold and **C** prone toggle.
Low ceilings can keep you in a lower stance. The existing nearby overlap
search is a fallback when geometry blocks every stance at the landing.
The camera follows the head through the roll. Zombie attacks still use
the existing player hit shapes and grant no special head protection.

To climb onto the kei truck’s 0.65 m open deck, stand close to the stopped
truck facing the rear or either side of the bed squarely. Hold W and press
Space. Both hands need room on the rail and the landing must be clear.

The Ural has a 1.42 m deck
under a solid canvas roof. To get in or out, face the rear board squarely at
close range while the truck is stopped. Hold Ctrl until crouched, hold W and
press Space. The player pulls through the narrow opening prone and lands in
a crouch. A blocked crossing cannot start. There is room to crouch or crawl
inside, and loose objects can rest on the deck or on the cover.

At spawn the game samples the road or terrain under the selected vehicle's
tires. It keeps the parking spot and heading, adjusts the chassis height and
tilt, then fits each wheel within its suspension travel. This also applies to
the nearby fallback car and campaign truck. [Parking details](../vehicles/README.md#parked-positions)
cover uneven surfaces and unsupported spots.

Parked cars use one static body with fixed tire contacts. They need no wheel
joints, traction sampling or surrounding terrain-mesh preparation. Starting
to drive activates rolling tires on four suspension points while
retaining the body shapes. Passengers alone leave the parked representation intact.
Before each fixed physics step, moving cars query the physics spatial index over
their chassis/wheel bounds swept by one step's velocity, with a rotation allowance
and a 10 cm margin. Parked cars in those bounds activate before contact is solved;
cars pushed by the impact can wake others on subsequent steps. Applying throttle
also wakes a car immediately against the bumper when starting from rest. Idle
cars do not spread activation through a parked fleet. Grenade detonations also activate
exposed cars whose chassis centers lie within the blast radius, applying one
outward impulse per car using its total configured mass. Throwing a grenade
against a car without detonating it leaves the parked representation intact.
Unoccupied cars brake after driver exit, disconnect, or environmental activation
and retain detailed physics until flooding or draining stops and the car has
settled on a support for half a second, then
return to static contacts without changing their poses. Explicit gameplay
impulses can also activate detailed physics temporarily.
Only detailed vehicles trigger nearby terrain/door preparation and physical
zombie group activation. Replicated client cars retain server wheel poses and
velocity without constructing a second suspension simulation.

Vehicles use GPU instancing for opaque/masked parts, with transparent parts sorted
individually. A refittable spatial BVH culls by range and independently by camera,
sun and flashlight frustums; motion and replicated poses invalidate cached bounds.
`--no-vehicle-instancing` enables individual draws for comparison.

Prepared [vehicle LoDs](../assets/vehicles/README.md#vehicle-lods) replace the
procedural body when available. The [muted vehicle palette](../assets/vehicles/README.md#default-vehicle-colors)
is baked into all four levels for both the viewer and multiplayer client.
The zoom-aware levels switch near 20/50/100 m
with hysteresis; `--no-vehicle-lod` retains the near level. Missing or stale
assets use one blue box and four dark 12-sided tires. On 13 imported variants
the viewer builds [rounded wheel meshes](../assets/vehicles/README.md#close-wheel-meshes)
for nearby LOD0 cars. They appear within 18 m and switch back at 22 m,
even when zooming. [All 18 vehicles](../assets/vehicles/README.md#moving-wheels)
use the same range for steering, spin and suspension animation. Nearby cars
of the same type share one wheel mesh. Distant wheels follow the chassis.
Driven cars retain independent wheel bodies and suspension.

The viewer and multiplayer client draw soft contact shadows beneath the
chassis and each visible road wheel, including both rear axles of the Ural.
One instanced draw covers nearby cars. Patches follow the static ground
slope, fade as the wheels lift and disappear between 14 and 22 m from the
camera. These short-range shadows remain available with sun shadows off.

All 18 prepared bodies use [paint variants](../assets/vehicles/README.md#paint-variants).
Each vehicle keeps a consistent color across detail levels and multiplayer
clients. The original muted colors remain in the mix, with a separate
military palette for the Ural.

Paint fades more on exposed roofs and hoods. A vehicle's [finish and road
grime](../assets/vehicles/README.md#body-finish-and-road-grime) stay with
it as it moves. Cars with the same paint can have different dust patterns,
scuffs and rust. Loading the fleet prepares one shared wear texture per
model and simplifies photographic details on seven vehicles. The [cosmetic
detail slider](#settings) controls how much of that wear is visible.
Cosmetic wear has no effect on driving or crash damage.

The bodies use [fitted window and lamp bounds](../src/vehicle_appearance.cpp).
Blue-grey glass picks up a view-dependent sky and a green horizon that fade by
42 m. The window tint stays fixed while the reflections move with the
camera. The shader approximates the landscape without capturing nearby
objects. Glass materials retain their original transparency.
The Ural has open cab frames. Its exterior reflections share the contact
draw and 22 m cutoff, leaving the view from inside the cab unobstructed.
The red brake lights follow braking, including automatic braking during a
direction change. White lights follow the engaged reverse gear. Both can
light together. Each working lamp brightens its lens. With vehicle
lighting enabled, the brake lights cast a soft, wide red glow and the
reverse lights cast a stronger, more focused white light. Both point
rearward and slightly down, reaching up to 2 m from each lamp.
Leaving the driver's seat switches off both rear lights.

Vehicle definitions set per-type length, fitted bounds, tire dimensions and
approximate seats/lights; see [source scale and fitting](../assets/vehicles/DIMENSIONS.md).
The configured total mass defaults to a 1,000 kg chassis plus
four 25 kg wheel assemblies. Wheel mass is configurable per type. Tires use
24-sided cylinders, except for extra-wide tires such as the Corolla's, which
use a 16-sided hull with beveled shoulders. Each of the four suspension points
has a damped spring and travel limits. [Vehicle definitions](../vehicles/README.md#suspension-and-tire-grip)
set front/rear body ride frequencies and damping, compression/droop travel,
center-of-mass height and front axle weight fraction. Springs use each corner's
sprung mass and preload to preserve the loaded ride height. The body can squat,
dive and roll under physical load; no cosmetic body tilt is applied.
[Vehicle definitions](../vehicles/README.md#engines-automatic-gears-and-road-resistance)
provide individual torque curves, idle/launch/redline RPM, gear ratios, final
drive, automatic shift thresholds and delays, engine braking and road resistance
for all 18 types. These are selected gameplay variants and estimates. `W`
controls engine torque. The automatic launch clutch slips to avoid stalling;
engine RPM then follows the average signed spin of driven wheels through the
selected ratio. There is no independent flywheel simulation. Shifts cut torque
briefly and ramp the clutch back in. Road-speed checks prevent unloaded wheelspin
from repeatedly triggering shifts. Redline cuts engine drive; actual ground
speed follows power, gearing, grip, drag, terrain and load.

[Drivetrain layouts](../vehicles/README.md#driven-wheels-and-differential) select
front-, rear- or all-wheel drive, sharing torque equally among driven wheels.
Inside/outside speeds can differ; one slipping wheel can consume the open
differential's RPM budget and limit torque at its partners. AWD has an ideal open
center differential. Torque acts about each wheel's actual axle, with an equal
and opposite chassis reaction. Undriven wheels coast freely. Airborne driven
tires can spin without supplying horizontal propulsion.

Releasing throttle produces engine braking through the selected gear, with the
clutch opening near idle. Holding S while moving forward applies service brakes
until nearly stopped, then selects reverse after a shift delay. Reverse uses its
own gearing and RPM cap. W similarly brakes reverse motion before selecting
forward. Space brakes all wheels, including undriven and airborne tires, and
opens the clutch. Aerodynamic drag grows with speed squared; rolling resistance
scales with supported tire load. These replace generic linear/wheel-spin damping.
The [wheel-motor correction](../patches/README.md#wheel-motor-impulse-correction)
keeps service-brake torque within its configured limits. Drive uses direct
wheel/chassis torques. Limited-slip/locking differentials are not simulated.

The [Ural-4320 military truck](../vehicles/README.md#ural-4320-military-truck)
joins the seeded vehicle catalog with an 8,020 kg empty mass, two usable cab seats,
diesel gearing and stronger per-wheel brakes. Its complete mesh has 3,000 near
triangles, increasing to 3,791 with all six road wheels animated. Physics uses
six tire contacts while parked and driving. Each rear pair shares a suspension
point and rolls on two separate hinges. The central frame clears the road by
0.40 m at rest. Wheel mass and
load-scaled steering torque support its larger tires.

Each wheel independently samples its rotating contact-point velocity relative
to the supporting body. Longitudinal slip detects wheelspin or locked-wheel
skids; lateral slip detects sideways sliding. Rolling-direction grip fades
smoothly from 1.6 to 0.85 with increasing longitudinal slip; sideways grip fades
from 1.35 to 0.8 with lateral slip. Each curve uses slip speed divided by forward
speed (with a 4 m/s denominator floor for parking stability), retaining peak
grip below 0.08. Longitudinal sliding grip is reached at a ratio of 0.35;
lateral sliding grip at 0.25 (about 14 degrees of slip above parking speed).
A lateral skid therefore
retains the higher forward grip if the wheel is still rolling along its length.
Both axes follow each wheel's actual axle, including front steering, camber and
chassis rotation. Longitudinal and lateral slip classifications have independent
hysteresis; those flags do not switch the force coefficients. Support normal
impulses from the final solver substep divided by that substep's duration measure
wheel load. Relative to static support load, a mild `load_ratio^-0.12` correction,
bounded to 0.8–1.15,
reduces grip per newton as load increases. These are tire shape coefficients;
the physics engine combines each with the ground material's friction. The solver
limits their combined impulse with an
ellipse, so diagonal motion shares the available grip budget.

On the standard 0.6-friction scene ground, geometric material mixing gives
ideal pure-axis limits of about 0.98 g longitudinal / 0.90 g lateral at peak
grip and 0.71 g / 0.69 g in a developed skid, before tire load correction.
These are gameplay road-tire estimates, not measured tire specifications.
Service brakes use per-wheel slip control above 3 m/s. Torque is limited to
`0.75 * normal_load * tire_radius` N·m, capped at 1,400 N·m, leaving tire grip
for steering. Pressure fades from full at 8% braking slip to zero at 20%,
allowing an over-braked tire to resume rolling. Excess powered wheelspin still
receives braking torque. Below 3 m/s and on airborne wheels the full holding
torque remains available. Steering and braking still share the physical grip
budget, so excessive speed or steering can cause a skid. There is no separate
rear-wheel handbrake; the arcade corner assistance below uses the same brake input.
Reduced tire grip also limits pushing power against a dense crowd. Low-speed
living-actor resistance is capped at the impulse needed to stop the contact
point, accounting for chassis rotation, so repeated blocked actors cannot kick
a nearly stopped car backwards. Engine torque and tire grip bound pushing power;
there is no artificial collision thrust reserve.

Box3D's pinned version has a local [directional-friction patch](../patches/README.md)
for these independent contact limits, applied automatically by CMake to fresh
and cached dependency sources. Its scalar and SIMD solvers both implement the
same limits; ordinary shapes keep their existing isotropic friction. The
upstream MIT license and notices are retained.

`VehicleLayer::wheelTraction()` exposes each wheel's latest fixed-step contact
state, slip speeds and normal force in newtons in front-left, front-right,
rear-left, rear-right order.
Grip limits, rolling wheel rotation and rigid-body momentum
still allow coasting and sideways drift. Full held steering requests an equivalent
center steering angle of 30 degrees at every speed. Speed assistance slows the
initial response rather than reducing the final steering angle, so short key
taps make small corrections and sustained input can reach full lock.
Ackermann geometry uses each type's wheelbase and front track: the inside front
wheel turns farther than the outside wheel so both follow the same turn center,
reducing low-speed tire scrub. Individual wheel travel is limited to 45 degrees.
The steering target moves into a turn at `3 / (1 + (speed / 10)^2)` rad/s,
with speed in m/s and a minimum rate of 0.4 rad/s. At constant speed, center-to-lock
travel takes about 0.66 s at 60 km/h and 1.31 s at 100 km/h; parking turn-in
retains 3 rad/s. Centering remains 4 rad/s, including the centering portion of
direction reversals, so release and corrections remain responsive. At road speed,
service braking multiplies turn-in rate by 1.65, fading back to the ordinary
response near parking speed.

For a GTA 1-inspired arcade feel, larger held steering angles also receive
bounded cornering assistance above 4 m/s, reaching full strength at 10 m/s.
A world-up torque helps the body rotate into the turn; braking permits stronger
rotation. A limited horizontal force at the center of mass helps the actual
travel path follow the nose, with more assistance during braking. The force is
perpendicular to horizontal travel and requests no forward thrust. This allows
brake turns to tighten the path while retaining a visible sideways slide.
Assistance requires at least three supported tires and a sufficiently upright
body. Small key taps, parking maneuvers and airborne vehicles receive no corner
assist. Excess sideways slip tapers the extra rotation; releasing steering
removes the assistance as the wheels recenter. This is arcade handling on top
of the tire simulation, rather than a tire-only realism model.
Critically damped 90 Hz steering springs hold the
requested wheel angles against loaded tire contacts, with a 1,800 N·m torque
limit. Their stiffness prevents tire contacts and compliant steering from
feeding persistent heading oscillations into each other after a short tap.
Physical contact forces still determine the actual wheel response.
The car can pitch, roll and overturn; the driver camera retains world-up mouse
look.

Nearby published scene triangles and indexed tree-trunk capsules provide
collision, independently of foliage visibility. Cars also contact doors, boxes
and existing ragdolls in the shared physics world. Living zombies use the normal
indexed crowd controller. After each fixed physics step, the fitted body hulls
are swept in translation and rotation against nearby living capsules. Vertical
support alone does not count as a strike. At **5 m/s or more** of approach
along the contact normal the hit kills immediately. Below that, a car can
[knock a zombie down](#living-zombie-knockdowns) without killing it. The game
divides the relative closing speed by the sum of the inverse zombie mass
(72.6 kg body) and the chassis inverse mass at the contact point, including
rotation. It averages equally deep bumper contacts to estimate the hit height.
At 0.6 m this usually takes about 1.5 m/s (5.4 km/h) against a stationary
zombie. A high bumper, glancing approach or moving victim changes the result.
Weaker contacts push through the usual scene and crowd constraints. Blocked
crowds resist the car more strongly. Approach considers chassis point velocity
and the captured movement over the step, preserving a hit if another obstacle
stops the car during that step. Walls, doors, props and trunks can shield a
zombie from a chassis through the scene visibility test.

`VehicleZombieCollision` visits only actively simulated cars and queries the
living spatial index independently of camera visibility. Parked fleets do not
create zombie bodies, wheel joints or per-car impact work. The standalone viewer
and authoritative multiplayer server use the same capture/resolve sequence.
The original approximate slow-push response is restored; it is not a full
Box3D crowd-pressure solver.

The two headlight lenses glow independently and project one beam from
their midpoint. If one breaks, the beam moves to the working lamp at
half power. The [beam profile](../shaders/headlight.glsl) spreads down
and sideways near the bumper, blending into a 25° half-angle cone at 8 m.
All beams aim about three degrees down and fade over the last quarter
of their range, except for the 2 m preset which starts fading at 1.06 m.
Your car always gets 60 m. For other cars, the 30 m and 60 m presets
use their full range when the working lamps are within 20 m of the camera.
As the lamps move from 20 to 40 m away, the range shortens smoothly
to half the selected distance and stays there beyond 40 m. The 2 m
and 10 m presets stay fixed. Choose a range or turn off other cars'
headlights in [Graphics](#settings). Empty cars keep their
headlights off. The beam follows the chassis day and night, illuminates
rain and uses no separate shadow map. Sitting in a car switches off your
handheld flashlight.
The sun and flashlight shadow passes include the car.
The multiplayer server uses the same swept chassis response and
replicates accepted zombie transforms and ragdoll poses; clients do not run
car/crowd collision response. Cars and driver occupancy are also
replicated; see [multiplayer controls and ownership](../multiplayer/README.md).

The implementation separates fleet ownership (`vehicle_layer.*`), parked/detailed
body transitions (`vehicle_physics.*`), mesh generation
(`vehicle_geometry.cpp`), wheel contact/slip sampling (`vehicle_traction.*`),
steering response and turn geometry (`vehicle_steering.*`),
per-wheel brake slip control (`vehicle_braking.*`),
sprung-mass suspension tuning and preload (`vehicle_suspension.*`),
driven-axle torque sharing and open-differential speed (`vehicle_drivetrain.*`),
engine torque/RPM, automatic clutch/gears and road resistance (`vehicle_powertrain.*`),
placement loading (`vehicle_placement.*`), parked wheel fitting (`vehicle_ground.cpp`),
climbing, seating and driving controls
(`vehicle_access.*` and `vehicle_player.*`),
swept living-zombie contacts (`vehicle_zombie_collision.*`), and rendering
(`vehicle_renderer.cpp`). `viewer_vehicle_parking` checks the 1,000-car collider budget, parked contacts,
forward/reverse/lateral and angular activation, pileups, settling, re-entry and
replica poses. `viewer_vehicle_ground` checks slopes, uneven tire support,
the Ural's rear pairs and the first frames after activation.
`viewer_vehicles` checks driving, suspension, collision,
entry/exit and zombie reactions without a GPU. `viewer_vehicle_traction` checks
rolling, continuous slip curves, load sensitivity, measured support force,
moving support bodies, shared solver grip limits and airborne transitions.
`viewer_vehicle_rolling` checks freely rolling tire momentum on mesh, convex and
scalar overflow contacts, both shape orders, reverse rolling and varied timesteps.
`viewer_vehicle_powertrain` checks curves, shift delays, redline, distinct catalog
acceleration, ten-percent hill starts, engine braking and reverse selection.
`viewer_vehicle_drivetrain` checks torque routing, the total torque budget,
different inside/outside speeds, an unloaded wheel spinning against a stopped
partner, four-wheel service braking and airborne linear/angular momentum conservation.
`viewer_vehicle_cornering` checks assisted path/heading changes and controlled
brake slides at 54 and 90 km/h in both directions, FWD/RWD recovery, disabled
airborne assistance and course forces perpendicular to travel.
`viewer_vehicle_steering` checks turn geometry, gentle high-speed taps, held full
lock, centering and reversal response;
`viewer_vehicle_handling` checks all catalog ride heights and axle loads, body
response to soft/firm springs, acceleration squat, braking dive, road humps,
moderate-load grip and overload breakaway, developed skid stopping distance,
power-on axle slip and rear-grip use across FWD/RWD/AWD layouts,
slip-controlled braking, gentle/sharp fast corners and recovery, actual wheel angles
under brief and sustained road-speed input, loaded wheel angles,
low-speed turning radius and recovery
from lateral slips on mesh ground.
`viewer_vehicle_stability` checks recovery after 100 ms steering taps at 54 and
90 km/h, controlled hard-braking turns in both directions, and brake release
for locked tires while preserving parking and airborne braking.
`viewer_vehicle_zombie_collision` checks low/high-speed impacts, ordinary
acceleration into a victim, swept and scaled/rotated chassis contacts, wall
shielding, spatial updates, parked fleets, and normal scenario movement without
allocating native bodies for the living crowd. `viewer_vehicle_renderer` checks
the body, tires, headlights and GL state and writes day/night captures under the
build directory when run by CTest.

### Vehicle damage prototype

The viewer and multiplayer server apply damage after a fixed physics step.
Try the same collision and rendering code in the small crash yard with
`cmake --build build --target vehicle_damage_demo -j4` followed by
`./build/vehicle_damage_demo`. It uses the existing prepared vehicle assets.

| Crash yard control | Action |
| --- | --- |
| Enter | Launch a fresh car at the offset barrier at 75.6 km/h |
| W / S, A / D, Space | Drive forward or reverse, steer and brake |
| Left drag, Up / Down | Orbit and zoom |
| 1 / 2 / 3 / 4 | Preview a scrape, dent, crushed corner or wreck |
| Shift + 1–4 | Preview a side impact |
| 0, R, Tab | Repair in place, reset the run or cycle models |
| N, Esc | Toggle night or close the yard |

The [damage model](../src/vehicle_damage.cpp) stores four levels for eight
panels in two bytes. It measures closing speed along the contact normal and
reduces the speed for lighter movable targets. A rigid wall causes scuffs at
8 km/h, dents at 25, crushing at 50 and a disabling hit at 80. Center hits can
affect both adjacent panels. Each panel keeps its worst hit for this session.
Tire contacts and vertical landings are excluded. Swept zombie hits use 75 kg.
Exposed cars receive a blast hit using the existing grenade falloff.

A dented front cuts available torque to 82%. A crushed front corner disables
that lamp, emits smoke, cuts torque to 52% and starts a radiator leak. After
45 cumulative seconds at full throttle, or the equivalent at part throttle,
the engine stops. A crushed wheel area weakens grip, with a steering pull
at the front. Two crushed front corners or three crushed panels anywhere
disable driving immediately. Unoccupied wrecks return to static contacts
when settled. Parking preserves damage and the authority's radiator timer.

The vertex shader bends the fitted shell, including shadows and glass.
The original rigid hulls, walking surfaces and wheel joints stay in place.
At a severe dent the collider can project past the visible panel. Window
cracks use the fitted glass colors, so individual assets vary. The farthest
LoD uses a tint. Up to eight nearby engines contribute nine smoke quads
each to the existing vehicle contact draw. There are no loose body parts.

The fleet shares a 512 KiB noise texture for chipped paint, scratches and
glass cracks. The renderer builds it once when loading prepared cars. In
daylight, solid panels can skip the pixel rejection tests so the GPU can
discard hidden surfaces before shading them. Cars that need wheel cutouts
or alpha masks retain those tests. Night lighting, interior sun occlusion,
forest clipping and shadow passes keep their existing rendering paths.

Run `./build/vehicle_damage_demo --capture build/yard` for preset stills and
a real crash, or replace `--capture` with `--replay` for 180 frames at 30 fps
with slow motion around impact. Both accept an optional vehicle ID after the
output directory. `--benchmark` cycles through 0, 9 and 96 damaged cars in a 96-car yard at
1280×800 with shadows disabled and reports GPU time and draw counts. It
measures the cost of showing damage within this build.

## Camera and coordinates

Leaning tilts the upper body about the waist, moving the head and one shoulder
roughly 35 cm sideways at standing height while keeping the feet in place.
Crouching scales the reach; prone disables leaning. Head and shoulder clearance
limits the pose against walls, doors and props without snapping to cover.
Shots and enemy sight checks use the leaned eye. Vehicle occupants can lean
and select, reload and fire firearms from either seat in both camera modes.
Third-person shots originate at the occupant and converge on the crosshair;
cover between the seat and target still blocks bullets. Number keys and the
mouse wheel preview a hotbar item; left click equips it before a later click
fires. Seated lean ignores vehicle hull collision.


| Input | Action |
| --- | --- |
| W / S | Move forward / backward; driving: accelerate / brake into reverse |
| A / D | Strafe left / right; driving: steer left / right |
| Q / E | Hold to lean left / right when walking or seated; release to return. Free-fly: move down / up along world Y |
| Mouse | Look around while captured; held props move sideways/up/down; held doors move sideways or push/pull |
| Left mouse button | Confirm hotbar preview, fire, throw a straight punch or grab a nearby prop/door with Object handling |
| Right mouse drag with Punch | Drag right for a left hook, left for a right hook, up for an uppercut or down to cancel |
| Hold B with Punch | Raise both hands to guard against frontal zombie strikes and dog bites |
| Hold right mouse on foot | Aim the pistol, SMG or shotgun. Release to return to hip fire |
| Right mouse button | Grenade: tap to drop, hold to charge a throw (maximum 2 seconds); Scoped weapon: cycle normal, 10°, and 1° fields of view; Object handling: hold and drag to rotate a held prop |
| 1–9 | Preview the corresponding configured hotbar slot; left click confirms |
| Key left of 1 (Hungarian 0 / US backtick) | Preview hotbar slot 0 (also available on number-row 0) |
| R | Reload equipped weapon from its matching reserve ammo |
| F | Object handling: tap to drop a held object or push, hold to charge a throw/push (maximum 2 seconds); otherwise discard the equipped weapon |
| G | Pick up a held or targeted equippable item; equip crafted items with a saved grip |
| H | Pick up a held or targeted item; equip weapons or items with a saved grip |
| Shift | Free-fly: move four times faster; standing: run at 6 m/s forward, 4.5 backward, 5.25 sideways |
| Mouse wheel | Scroll up for the next assigned hotbar action, down for the previous |
| F1 | Open / close the Inventory visual prototype |
| F2 | Open / close the Skills visual prototype |
| F8 | Switch to free-fly mode |
| F9 | Switch to walking mode at the camera position. [Hard landings](#injury-types-and-recovery) can injure a leg. An invalid position falls back to safe ground |
| Space | Jump, vault a low barrier, climb onto a platform, pull up from a hang, get up from prone or brake while driving |
| [While swimming](#wading-swimming-and-diving) | Hold Ctrl to descend, Space to rise or Shift for faster strokes. At a bank, press W + Space to climb. |
| Shift + W + Space | Catch a [high ledge](../tasks/player-locomotion.md#ledge-grabs) |
| A / D while hanging | Move along a supported ledge |
| S + Space while hanging | Jump away from the wall |
| S or Left Ctrl while hanging | Let go and fall |
| Walk into open door or luggage space | Climb inside. Hold Ctrl for a rear seat in a two-door car |
| Enter or keypad Enter on foot | Open or close a building door or window, or board through a vehicle door or lid |
| Enter while seated | Aim at your door to exit, or at the full side window to raise or lower the glass |
| Enter in trunk | Climb out and close the lid |
| Enter in driver seat | Look forward to start driving. While driving, stop and stay seated regardless of aim |
| J in a driver or passenger seat | Toggle the car radio (starts off) |
| K in the driver’s seat | Tap or hold to sound the horn |
| Move toward your door or trunk lid | Push it open and keep moving to climb out |
| Face your open door and hold S | Pull the door shut |
| Move toward the other seat in your row | Change seats if the seat is free |
| F in first person while seated | Punch the window you are aiming at within reach |
| Move toward broken glass | Climb through that window |
| Look up and hold W in a car on its side | Move to the upper seat or climb out from it |
| Move toward a side in deep water | Swim out of a drifting car |
| Ctrl (hold) | Crouch on the ground; tuck legs in the air without lowering the camera |
| C | Toggle prone in walking mode; an airborne press waits for landing |
| F3 | Open / close Health: vitals, body injuries and medical supplies |
| F4 | Open / close the full Sentinel map |
| F5 | Open / close the Crafting frame with Object handling and Inventory |
| F10 | Toggle collision visualization |
| Alt | Hold for temporary Object handling on foot or drag your own door open while seated |
| Caps Lock | Toggle first/third person in a vehicle |
| X | Hold to curl up on foot, in the air or while rolling. Release to uncurl |
| F12 | Open / close Settings |
| Tab | Release / recapture the cursor for the Sleep and Inventory drawers |
| L | Toggle the flashlight on/off |
| End | Frame the whole scene again in free-fly mode |
| Escape | Close the active screen or open the mission menu |

The mouse is captured when the window opens. Movement uses elapsed frame time
and normalizes diagonal input. Mouse pitch is
limited to avoid flipping the camera. The camera initially frames the imported
scene's transformed bounds, including scenes away from the origin, and chooses
a movement speed based on scene size.

Aim at a building door or window leaf within 1.5 m and press **Enter** or
**keypad Enter** once. The leaf opens if it's less than 45° open and closes
otherwise. Aim at the moving panel itself. Obstructions can stop the swing,
and other players retain control of leaves they are holding. A fully closed
window can only be opened from indoors. Either side can move an ajar window.

For manual control, select the **Object handling** skill (default hotbar slot **0**), then aim the
center crosshair at a door within 1.5 m and hold the left mouse button.
Release left mouse to let go; right click can also drop the grip. Walls and
solid trunks block the grab. The selected
point stays attached to the door as it swings. Dragging right/left moves a
horizontal grip target sideways; dragging up pushes it forward along the
camera's horizontal heading, and dragging down pulls it back. Moving with WASD
also moves the grip target and tugs the door. Mouse look remains active while
grabbing, so mouse motion rotates the camera and moves the grip together.
A click that misses all reachable objects keeps normal mouse look. Skill
clicks never shoot. Switching actions or camera, opening a full page, or
losing window focus cancels the grip and any charged throw.

**Windows** use the same 1.5 m reach and left-button grip. Aim at the
glass or the movable frame of one leaf. From inside, pull down to swing
it into the room (up to 90°) and push up to close it. From outside, you
can grip only an already open leaf. Push up to open it further or pull
down to close it. Closing it releases the outside grip and latches it.
Grab the remaining frame to move a broken leaf. Each half of a double
window has its own hinge, latch and glass. The frame splits at the
center seam and swings inward with the two leaves.

A bullet shatters the entire pane it hits and stops there. Fast rigid bodies,
axe and sword swings, and crafted tools can also break glass at a normal
speed of at least 2.5 m/s and an impact energy of at least 8 J. Breaking a
pane of a double window also removes its half of the center strip. The
top, bottom and hinge-side rails stay solid.

Eight large fragments spread from the hit and settle on nearby surfaces,
including streamed upper floors. They are visual debris with no pickup or
collision. Nearby debris is reconstructed from the impact when you return.
The viewer keeps settled fragments for openings within 40 m of the camera.
It updates individual panes as you move or as their supporting floors load
and unload.

Changes last for the session. Use `--window-save FILE` to keep them across
viewer runs. The viewer saves changes every five seconds and at normal exit.
Use a separate file for each map. A save from a different map is rejected.

You can also **hold either Alt key** for temporary Object handling on foot.
The equipped weapon stays selected and is lowered while Alt is held; firing,
punching, reloading and scope clicks are disabled during this gesture. Releasing
Alt cancels any grip/charge and raises the weapon. A mouse button already held
when Alt ends must be released before it can fire. Seated Alt dragging is
limited to your own door after you stop driving.

While Object handling is selected or Alt is held, a vertical **Inventory** tab
appears on the right edge. Press **Tab** to free the cursor while preserving
the grip; press it again to resume mouse look. Hover over the tab to slide open
a scrollable list of all carried equippable items, with their current storage
access times. Hold left mouse on an item to retrieve it. It becomes a physical
held object only after its calculated access time has elapsed. Releasing early
cancels retrieval; releasing outside the drawer afterwards drops it to the ground.

The Inventory and Sleep drawers share the Modern menu's charcoal surfaces,
off-white text, thin rules and coral tab/selection accents. Plex Condensed
headings and Plex Mono readouts match the full pages. Sleep's primary action
uses a light button; disabled controls, pending proposals and rejected item
returns retain distinct feedback.

Move the held item back over the drawer and release to return it to its exact
original compartment, cell and orientation. Closing and reopening the drawer
while keeping the mouse held preserves this return location. Once an item has
been dropped, grabbing it again and releasing over the drawer searches for
the quickest compatible storage. If nothing fits, it drops to the
ground. A rejected return highlights the scrolling list in red for 1.4 seconds
and displays “Can’t store item”. Losing focus, changing actions and opening a
full page end the grip. Tab and hover-closing the drawer preserve it.

G, H, and returning a freehand object to the drawer also acquire liftable world
props such as crates, branches, stones, bottles, and loose wound contents. They
become ordinary inventory items with their shape, materials, and mass preserved.
Their storage footprint uses an oriented bounding box, ignores the thinnest
dimension, and rounds the other dimensions up using a scale fitted from existing
items. Turning an object does not change its storage cost. Authored item sizes
stay unchanged. H equips a weapon or an item with a saved grip; otherwise it
stores the object. Objects that are too heavy or do not fit remain in the world.

The **Sleep** tab sits above Inventory and is available with any equipped action.
Press **Tab** to free the cursor, then click Sleep to open the panel. It stays
open while choosing a duration; use its close button or click outside to dismiss
it. Inventory moves lower while this panel is open. The clock shows the current
game day and 24-hour time. Since maps do not define a calendar date, sessions
start on Day 1 at their configured time, and the day changes at midnight.
The 330 × 396 dp panel pairs the duration selector with the proposal
button and combines the title, day and current clock in its header. It retains
the wake-time preview, proposal status, three visible roster rows and all
response controls; larger groups scroll within the roster.

Use **− / +** to choose **00:30–12:00**, in 30-minute steps. The panel previews
the time and day after that duration. **Suggest sleep** shares the duration with
the group. Other players receive a persistent notification with **Accept**,
**Stand guard**, and **Suggest another duration**. The notification does not
release the cursor or interrupt movement; Tab makes its controls available.
The panel lists everyone's response, with a scrollable roster for larger groups.
A counterproposal clears previous responses, so acceptance always applies to
the displayed duration. Players can change or withdraw their response; the
proposer can cancel the plan. A departing proposer cancels their proposal,
and newly joined players must answer before the plan is agreed.

**Replenish ready-access storage** starts checked for each player. Completing
sleep refills your [ready-access slots](INVENTORY.md#ready-access-storage)
with matching backpack supplies, including ammunition, grenades, Molotovs
and stones. Uncheck it to keep your current layout. Standing guard or waking
early skips replenishment.

**Treat injuries before sleep** starts unchecked. The two lines below it
preview supply use at the start and estimate what will still be needed at
wake-up. Enabling treatment spends nothing until sleep starts.

- If any injury causes more than 50% pain after relief and tolerance, the
  player needs relief to fall asleep. Treatment uses the fewest additional
  painkillers that bring every injury to 50% or less. If supplies fall short,
  the drawer shows how many are missing and nobody spends supplies. A player
  can stand guard while in pain.
- At sleep onset, dress the fastest bleeds first, using standard bandages
  before advanced ones. Take painkillers only if pain would prevent sleep.
  Relief wearing off does not itself wake the player.
- On completing sleep, splint the weakest remaining limbs first. Older wounds
  win ties. Take at most one more painkiller if pain remains and relief is
  below 60 points. An interruption leaves initial treatment in place and skips this step.
  A guard receives care only upon joining sleep.

Agreement starts sleep for players who accepted. Their screen goes black, with
the current clock, remaining duration and a **Wake up** button. **Escape** also
wakes the group. Sleeping players stay still and cannot use weapons or inventory.
Standing guards use the same blackout with **STANDING GUARD**, **Go to sleep**
and **Wake up** controls. They remain stationary on automatic watch and cannot
use weapons or inventory. Both guarded and unguarded sleep target **30×**
normal simulation speed using repeated unchanged 1/60-second physics ticks.
Rendering of the world is skipped for sleepers and guards. Actual acceleration depends on
CPU capacity; the day-length setting still determines how much simulation time
each game hour represents. A frozen calendar cannot start sleep.

Sleep restores stamina using prone recovery and removes **150 percentage points
of strain per game day** (**50 points per eight game hours**) while stamina is above zero.
Guards receive ordinary standing stamina recovery and the base strain recovery
of **75 percentage points per game day**. Sleep doubles base injury regeneration;
dressings stop active bleeding immediately. Untreated cuts and punctures bleed until healed. The group
wakes when the duration ends, a sleeper or guard takes damage, a player joins/leaves, or
a living member of a scenario horde configured with `movement = "travel"`
approaches within **60 metres of a sleeper**. This distance-only wake-up represents
the horde's noise, so membership still counts after arrival or a switch to pursuit.
Ordinary/idle zombies and dogs do not trigger it. Guard sightings and damage
remain separate wake-up triggers. Manual waking restores
normal time immediately; completing sleep never automatically starts another.
Gameplay sounds also wake everyone if any sleeper or guard receives a level
**above 30 dB** at their ears, after the existing distance-only attenuation.
This covers footsteps, foliage, shots, explosions, item impacts and speed-scaled
door slams. Zombie strike impacts and broken door restraints use **player-only**
events, so the player can hear them without attracting zombies or dogs.
Door breaks emit 75 dB at one metre; ordinary slams emit 60 dB at 2 rad/s,
scale logarithmically with speed, cap at 70 dB, and stay silent below 0.8 rad/s.
These checks run on the authority even with audio muted and no world rendering.
After waking, an eight-second notice gives the reason in a short story message,
followed by **Sleep ended**. Arrivals and departures use distinct radio announcements;
nearby threats interrupt rest with the sound of shuffling feet.
Each arrival notice randomly chooses between the boots-on-the-ground and operative
announcements, keeping that wording for the whole notice.

Each guard observes immediately on entering watch, then once every **five simulated
seconds**. The living-zombie index selects the **nearest 20** within **50 metres
at night** or **100 metres by day**, interpolated using the day/night lighting's
twilight blend. Only zombies moving at least 0.1 m/s within 45 degrees of a direct
approach to the guard qualify. At most **20 line-of-sight rays** are cast per scan,
from the guard's eyes to the current animated heads; walls, terrain, trunks and
live collision geometry can block them. A sighting wakes the whole group and
turns the spotting guard toward that head. Everyone sees the guard's saved
character name and a 16-point compass direction, for example
**Bandi: Enemy spotted! Approaching from the north-northeast. Wake up!**

During accelerated sleep, scenario travellers advance on their individual stored
paths every half simulation second, at their ordinary 1.2 m/s route speed.
They skip steering, crowd and obstacle collision, and retain their previous
height until waking restores terrain placement. No paths are searched at runtime.
Every traversed path leg is checked against sleepers, including intermediate
corners; a threatening slice is withheld and wakes the group. This can wake up
to about 0.6 m early and intentionally approximates offscreen obstacles and
crowd spacing. Ordinary travel and perception resume on waking. Guard positions
are excluded from this unoccluded sleeper tripwire; their zombie alerts use the
bounded head-visibility scans instead.

An open door, an open or broken window, or a crawl gap under a raised
entrance can load a building's structure at 20 m. Furniture and crates
appear when you enter or come within 3 m of the building. Apartment blocks
[furnish individual flats](FURNITURE.md)
as you approach on the same storey. Residential rooms receive household
furniture first. Buildings without usable household furnishings receive
untextured brown boxes. The game attempts to place 12–36 props, with
75% small crates (25–65 cm per side), 18% medium boxes, and 7% tall cabinet-sized
boxes (1.65–2.15 m high). Placement may yield fewer in cramped buildings. Boxes
stay inside the roof footprint, avoid courtyards and walls, clear all door hinge
sweeps and approaches, and rest on the published terrain. Grabbing another door
in the same building preserves the existing objects; populations last for the
current viewer session.

When furnished, residential rooms receive
a sofa, dining table and chairs, beds with separate pillows, and kitchen
cupboards where they fit. Wardrobes, refrigerators, cookers, washing machines,
toilets and freestanding shelving units extend the household set. Mugs, plates,
plants and framed photographs sit on furniture; separate slippers appear beside
beds. Sink cabinets, pedestal washbasins, bedside cabinets, lamps, CRT televisions,
rugs, laundry baskets and teddy bears add fixtures and belongings. Radiators and
wall clocks mount only against solid walls and detach when grabbed or collected.
Furniture follows room walls and keeps stairs and
door approaches clear. Box3D leaves the gaps between table and chair legs
open. Patterned rugs have one smooth contact surface. The bed has one mattress
with no separate sheets. You can push or grab furniture using Object handling.
Settled furniture unloads with its building and returns in its last position.
Standalone and multiplayer use the same [models and placement](FURNITURE.md).

The boxes are dynamic Box3D bodies. Walk into a side to push it, or jump onto a
crate to stand on its top. Boxes can rotate, tumble and stack, and collide with
the surrounding terrain, walls and live doors. The player keeps its existing
capsule controller: it reads oriented box contacts and support surfaces, then
applies bounded, time-scaled impulses during walking. Ordinary clearance,
support and sight queries do not move boxes.

With Object handling selected, aim at a crate, dropped equippable weapon or
loose torso object within 1.5 m horizontally and 2 m vertically of the camera,
and hold left mouse to grab and drag it. Release left to let go. The nearer
door or prop wins. Walls, trunks, doors and other props block grabs behind them.

The camera turns and tilts at half sensitivity with empty hands or a loose
prop. Drag up or down to lift or lower the prop and left or right to move it
sideways. A diagonal sweep can lift a loose crate lid clear of the rim.
While you hold a door, window or vehicle panel, the camera still turns at
half sensitivity but keeps its pitch fixed so you can push and pull.

Object handling keeps a normal-speed hand pointer for the equipment drawer. It replaces
the crosshair and starts at screen center on entry, including when you hold
Alt. Aim with the longest fingertip. Click the world to grab, or release over
the drawer to store the item. The icon disappears while you have a grip and
returns on release. WASD moves the grip with the player.
Tab centers the detached pointer and pauses camera turning. Crafting retains
its cursor-directed placement. One object can be held at a time.
Removing the owning body ends the grip; body identities prevent two multiplayer
players from grabbing the same prop.

Each grip owns a shapeless hand anchor and a critically damped Box3D motor joint
at the clicked point. Its positional spring is solved during physics substeps
using the body's mass and rotational inertia. Bounded rotational friction
settles spin. At grab time, spring stiffness and damping account for the connected
movable mass, so a light canopy panel can carry the full sheet with little grip sag.
Hold right mouse and drag sideways to turn a held prop, or
vertically to tilt it, with the same drag directions as the character editor.
During rotation, mouse motion leaves the camera and grip target still; walking
continues to move the grip. A bounded angular spring turns the body while
keeping collisions active, and holds the chosen
orientation after right mouse is released. A hand's normal force budget is
180 N, enough to suspend about 18 kg. For heavier props the joint's combined
force budget increases toward 90% of the prop's weight, capped at 420 N,
so one hand can drag or tip them without lifting them clear of the floor.
[Hand and wrist injuries](#arm-injuries) reduce the left hand's lift and
drag force or the right hand's turning torque. The limits update on the
existing grip as wounds heal. Crafting placement and inventory eligibility
retain their usual rules.
Mouse offsets are bounded, and a
large camera teleport or an object too far from its target ends the grip.
Existing collisions remain active while holding objects.

Tap **F** to drop the held object without adding momentum. While keeping
left held, hold **F** and release it to throw along the camera's aim.
Taps up to 0.2 seconds drop the object; longer holds add momentum proportional
to the time held, reaching full strength after two seconds. At two seconds the
throw happens automatically; continuing to hold cannot throw or push again.
At default strength, free props use a mass-dependent throw curve anchored to
the 450 g grenade's 14 m/s launch and small upward component. A 10 kg prop gains about
7.2 m/s forward speed when aimed horizontally at full charge. Heavy props
receive less speed but more momentum, up to a 90 N·s full-charge ceiling.
The [upper-body speed multiplier](PLAYER_ATTRIBUTES.md#explosive-movements)
at the start of charging scales the added impulse, including its ceiling.
Existing body motion is preserved. See
[the formula and research citations](../ATTRIBUTION.md#mass-dependent-object-throwing).
Hinged doors keep their existing maximum shove of approximately 6.4 N·s.

You can also press **F** without grabbing first: release pushes the nearest
reachable object under the crosshair. A tap gives a small shove; holding **F**
charges the same mass-dependent impulse as a throw and pushes automatically at two
seconds. Reach and occlusion are checked when the push happens. Charging never
grabs an object or applies a throw/push impulse before release or the time cap.
Switching actions or suspending input cancels the charge without throwing.

The viewer follows glTF's right-handed coordinate system: Y is up, and the
camera looks toward negative Z before orientation is applied. Distances are
interpreted as meters. The vertical field of view starts at 60°. Each
right-click with a scoped weapon selects 10°, then 1°, then
returns to 60° in either camera mode.
The normal crosshair follows the weapon while aiming. Both zoom modes show scope markings
and a circular tunnel-vision vignette whose opening spans nearly the full screen
height. Mouse sensitivity scales with perspective
magnification at both zoom levels: turning is approximately 6.6 times slower at
10° and 66 times slower at 1°, keeping mouse movement consistent on screen.
Normal sensitivity returns when zooming out. Near clipping is 0.1 m in normal
view, 1 m at 10°, and 10 m at 1°. The distance-view near planes preserve depth
precision for closely spaced head surfaces through the scope; geometry closer
than these distances is clipped until zooming out. Far clipping is at least
10,000 m, expanded when framing larger scenes. The
generator's existing root transform maps its east/north/up geometry
to glTF X=east, Y=up, Z=south; no scene-specific rotation is needed in the viewer.
Framebuffer resize updates the viewport and projection aspect ratio.

## Prototype weapons and inventory

In the viewer and multiplayer client, number keys **1–9** preview the matching
hotbar position; the **physical key immediately left of 1** (Hungarian **0**, US
backtick) or number-row **0** previews position zero.
The compact upper-left overlay shows all ten numbered positions and expands
the highlighted one to show its action name and icon. The mouse
wheel cycles assigned actions, wrapping over empty positions. **Left click**
confirms and consumes a fresh left-button press; holding fire while opening or
browsing the selector never confirms a weapon change. Primary fire stops when
the selector opens and requires a fresh press after cancellation. Right-click
continues to operate the equipped action, including scope zoom and grenade charging,
while the selector stays open. Selecting the equipped action does nothing;
Escape cancels the preview. The initial slots are 0 Object handling, 1 Punch, 2 pistol, 3 SMG,
4 shotgun, 5 sniper, 6 HE grenade, 7 Kick, 8 Stake, and 9 Axe. `inventory.toml` accepts owned item IDs and
`skill:<ID>` references registered in `skills.toml`. Preview **1** and confirm
with **left click** to see both fists. Click again to punch or hold **B** to guard.

The [first-person hands](../src/first_person_hands.cpp) follow the equipped
weapon through sway, recoil, pump travel and melee swings. Crafted weapons
use their saved grips. Confirm **0** for open hands, or hold **Alt** to handle
an object temporarily. The left hand follows the grab point on a prop, door
or window. Fingers curl around small parts and palms rest against broad
surfaces. A second contact on a large box or paired grip frees the right
hand by hiding the lowered weapon. Release the object to restore it.

Open **F2 Skills** and drag **Laser Sword** to a hotbar slot, or assign
`skill:sword` in `inventory.toml`. Select the slot and confirm with **left click**.
The legendary sword has a hexagonal metal handle and a hexagonal blade that
casts blue light on nearby surfaces. Other players see the glow too.

Hold **left click** and drag in any direction. Dragging left snaps the sword 90 degrees right of
forward, then cuts through forward to 90 degrees left. Right, up, down and
diagonal drags work the same way, with a 180-degree total arc. A
12-pixel threshold filters jitter. Each cut has a 0.09 s windup, a 0.36 s cut,
and recovery finishing at 0.65 s. The wider arc preserves the original angular
speed and damage calibration. The hands sweep across the body with a mostly
extended arm: 135 degrees of arm movement plus 45 degrees of wrist rotation.
The palm moves 0.68–0.72 m from the body centreline instead of remaining fixed
in front of the camera. Physical contacts include this hand translation.
The Laser Sword keeps its configured damage. Keep holding left click and make a fresh drag
after recovery to swing again in the new direction. Holding still does not
repeat attacks; movement during recovery is discarded. Cancelling an attack
requires releasing and pressing again before swinging. Mouse look pauses during
a held sword drag. Damage follows the
blade within its physical reach and cannot pass through walls. Each cut applies
ordinary damage once per actor, then continues checking severable joints. A
later joint contact can sever one joint even if the first body hit was fatal;
the existing corpse rig keeps its pose and wounds. Only corpses created by that
same cut remain eligible. The skill uses no ammunition or storage. Switching
away removes the sword; switching or cancelling stops further joint checks.
Multiplayer uses server-owned damage and publishes the sword pose to other players.

**Right click** makes the Laser Sword, Axe, or a gripped crafted item thrust along the
view direction. **Hold right mouse with a knife** to stab again after each
recovery. Release to finish the current stab and stop. Other weapons require
a fresh press after recovery. The
palm draws back, extends **0.48 m**, then returns to guard. The item's saved
grip determines which end points forward, so a gripped spear-like assembly
uses its actual shaft and tip geometry. Gripped items use the same upper-body
speed multiplier for swings and thrusts. Greater total item mass slows the thrust.
At default strength the
1.25 kg Laser Sword reaches **4 m/s** peak palm speed, with a **0.325 s**
complete attack. This work-budget approximation and the impact formula are
documented in the [thrust model](CRAFTED_SWINGS.md#forward-thrusts).
Swept physical parts stop at the first solid contact and hold there until
recovery. Contacts use the item's explicit damage override when present,
otherwise normal closing speed and finite item/target mass determine blunt
damage. A configured point adds piercing damage when it hits tip first.
Thrusts cannot sever joints, even with a blade.
Initial-overlap exclusions and wall occlusion also apply to thrusts.
Switching, handling, or cancelling requires releasing right mouse before
another thrust. Multiplayer publishes attack kind, contact stop, and the
latched speed, so strength changes do not change an attack already in progress.

At the start of the damaging strike, the Laser Sword, Axe and crafted weapons ignore any
enemy already overlapping their contact shape. That enemy cannot take damage
or be dismembered by this swing, even after the weapon separates and returns;
other enemies remain eligible. Exclusions clear for the next swing. Crafted
weapons also ignore world collision surfaces intersecting their starting shape,
allowing the cut to continue out of a wall. Later obstacles still stop the cut,
and wall occlusion still prevents damage through walls.


**9**, then **left click** to confirm, equips the [Axe melee skill](../storage/weapons/README.md#legacy-axe). Its edge faces
forward at rest and turns into the chosen cut during windup. It uses the
same hold-and-drag directions, threshold, timing and recovery as the Laser Sword. Its
short cutting edge sits **5 cm ahead** of the solid axe head in the swing
direction and alone checks for dismemberment. The solid head and handle stop
the swing at their first zombie contact, preventing further hits through the
body; the weapon holds there until recovery returns it to guard. Body contact
applies ordinary damage once, and cannot sever a joint by itself. Switching or
cancelling clears the swing; a fresh drag after recovery starts another chop.
Multiplayer resolves contacts on the server and publishes the stopped pose for
both the wielder and other players.

Switching shows a progress bar without a draw/put-away animation. Its duration is
old weapon `draw_time_seconds` + combined storage access + new weapon
`draw_time_seconds`. Draw time also serves as put-away time; Object handling and Punch cost
zero for its own draw and storage. Both storage footprints exclude each other
when scoring occupancy. Charge each distinct compartment's base once, plus
obstruction minus support for the old weapon's backpack destination and the new
weapon's backpack source. Floor the combined storage cost at zero.
The delay is sampled on confirmation and advances with
simulation time. Combat, reload and discard/pickup wait until completion, and
confirmation/held clicks do not fire on completion. Scope resets immediately when
a weapon switch is confirmed, before the delay begins.
Storage locations remain reserved while a weapon is equipped. Multiplayer
calculates and publishes the delay on the server using each player's current
authoritative storage layout.

With **Punch** equipped, left click throws a straight punch with the next
hand. Hold the right button to steady the camera and drag right for a left
hook, left for a right hook or up for an uppercut with the next hand. The
first 12 pixels of net travel select the gesture. A downward gesture cancels
it, as does releasing before the threshold. Each press allows one attempt.
An accepted punch starts a 0.5 s cooldown and selects the opposite hand for
the next straight or uppercut. A hook requires its specific hand to be ready.
A rejected attempt consumes the press without restarting the cooldown.

Hold **B** while standing or crouching on the ground to guard. Once both
arms finish recovering, the guard takes 0.1 s to become effective. It covers
60° to either side of the player's facing direction. A successful block
reduces incoming zombie or dog melee damage by 70%. Side and rear attacks
outside that arc still deal full damage. Release B and start a fresh click
or drag to attack. The raised arms are a visual pose. The game checks the
incoming direction and guard timing when it applies damage. On success it uses
the forearm nearest the contact before recoil to locate the remaining injury.

Physical melee and blocks draw on the same stamina pool as running. One unit is
the default full capacity. A straight costs 0.032 units, a hook 0.045, an
uppercut 0.055 and a successful block 0.040 to 0.080 depending on the
forearm. Each cost adds twice its value to recent exertion load.
Holding guard is free. A block without enough stamina lets the full hit through.

Punches, kicks and [gripped item attacks](CRAFTED_SWINGS.md#attack-effort-and-fatigue)
spend stamina on windup even on a miss. Swing effort depends on mass and
grip. Thrust effort depends on mass. You can keep fighting with an empty
pool. Then 40% of the unpaid cost becomes strain. A straight at empty adds
1.28 percentage points of strain and a default kick adds 3.2 points.
[Exhaustion and strain](PLAYER_ATTRIBUTES.md#combat-fatigue) reduce power
and accuracy. At empty stamina and full strain a punch can veer up to 10°
sideways and 5° vertically and has a 3% chance to bruise the striking wrist.
An existing bruise on that wrist prevents another until it heals.

### Arm injuries

The [arm rules](../src/player_injury_arms.hpp) use the higher of each
wound's current weakness and its felt pain after subtracting one fifth of pain
tolerance. Each side is independent. A score of zero gives normal function.

| Location | Effect at a score of 1 | How wounds combine |
| --- | --- | --- |
| Hand or wrist | 50% less punch impulse and target speed, 40% less grip strength | Use the largest penalty |
| Forearm | Blocking costs 0.080 stamina | Add penalties on that forearm up to 1 |
| Elbow, upper arm or shoulder | Twice the time to retract the arm | Use the largest penalty |

Effects scale linearly. At zero pain tolerance, blocking a 10% hit leaves
a forearm wound with a score of 0.09. A second block on that side costs
0.0436 stamina before healing. The other forearm still costs 0.040.
Holding **B** can raise the guard while either forearm is affordable.
If the nearer forearm costs too much, the attack lands at its original
location for full damage and spends no stamina.

The game samples the punching arm when it accepts the strike. Healing
affects the next punch. The shared 0.5 s cooldown stays the same, so the
other hand can strike while the injured arm is still returning.

### Injury animations

The [animation layer](../src/player_injury_animation.cpp) uses the current
injury scores, so the limp and arm poses ease back to normal during healing.
It adds no movement or stamina penalty and leaves the camera, collision
shapes, hit locations and damage rules unchanged.

- A player on foot shifts weight toward the healthier leg and dips when
  the injured leg takes weight. At a walk the healthier foot stays down
  longer. Equal injuries produce a dip on both steps without a sideways
  bias. The limp eases through crouching and releases for crawling and
  airborne movement. Stair steps keep their usual timing.
- Each arm uses the largest of its hand, forearm and upper-arm scores.
  The shoulder hangs lower and the arm swings less when free. With
  **Punch** equipped the injured fist rests lower and lags during the
  guard raise. Both arms reach their usual blocking position on time.
  Extended punches, grips, climbing and ground support keep their targets.
- If a frontal hit costs more than the nearer raised forearm can pay, or
  both arms become unaffordable while holding a raised guard, the hands
  swing apart and settle over 0.38 seconds. A new accepted strike or
  block takes priority. The reaction adds no stun or cooldown.

The first-person view shows the fists. Other players see the full gait
with the [player rig](../tasks/player-locomotion.md#try-the-rig-in-multiplayer).
The fallback box shows the weight shift and dip using its upper body.

### Front kick

Press **7** and **left-click** to equip Kick. Face a nearby zombie while
standing on the ground and **left-click again** to kick. The direction locks
when the kick starts. Aim between the following angles to blend the motions.

| Aim from eye level | Motion |
| --- | --- |
| Up, level or up to 5° down | Raise the knee high, snap the ball of the foot toward the head and immediately fold the shin back. |
| 25–40° down | Push forward at waist or stomach height with the full sole. |
| 75° down or steeper | Lift the knee and drive the sole almost straight down just in front of you. |

Each press starts one attempt. Contact resolves at 0.25 seconds. Losing your
footing, crouching or changing equipment during windup cancels the hit. The
leg returns by 0.65 seconds. You can start another kick after one second.

Only the striking part of the boot's path can hit. A low obstacle can sit
below a snap, and a raised tread can catch a stomp early. The first clear
contact counts, with a 1.35 m limit on the distance to a standing zombie.
Actual reach depends on the motion. A downward kick can injure a fallen
survivor. On a corpse it only moves the struck limb.

With default attributes and rested, healthy legs, a kick costs 0.080 stamina even on
a miss. A torso hit removes 14% of full health, a head hit 28% and a limb hit
7%. The waist kick pushes a zombie back 1.25 m on open ground over 0.25
seconds. Terrain, obstacles and other zombies limit its travel. The shove
fades to zero at a full snap or stomp. A knockdown replaces both the
stagger and the scripted shove.

The player kicks with the healthier leg. [Leg strength and injuries](PLAYER_ATTRIBUTES.md#front-kicks)
affect the strike and the effort of balancing on the other foot.

### Living zombie knockdowns

Health and balance are independent. Punches, kicks, melee weapons with mass
data, moving props, doors and car contacts share the same impact test.
Lethal damage and severing still take priority. The viewer and server both
resolve this in simulation time, even without observers.

Each impact contributes a world-space impulse and its moment about the feet.
The balance score takes the larger of horizontal impulse divided by **100 N·s**
and the horizontal component of angular impulse divided by **60 N·m·s**.
Punches, kicks and physical gripped items break balance at a score of 0.65.
World impacts and native weapons use 1. A 30 N·s horizontal punch at 1.5 m
topples the zombie. The same impulse at knee level leaves the zombie
standing. Closely timed blows add as vectors
with a 0.15 s exponential decay time. Opposing impulses can cancel. A sustained
bumper contact is a single estimate of momentum transfer each step, so the
same push cannot accumulate at the simulation rate. The numbers are gameplay
tuning, independent of health damage.

On knockdown all body parts become dynamic. The joint springs retain
80% of their fall torque limits up to a score of 1. Resistance decreases
linearly to zero at a score of 2 and fades out over the first 0.35 s. The feet are free.
Physics drives the fall and slide. The same body stays vulnerable and indexed
around the pelvis while AI movement and attacks pause.

After at least three seconds down and 0.2 s of quiet pelvis and torso motion,
the zombie first tries to stand directly under its pelvis. A fallen body can
fit closer to a door or wall than an upright one. In that case the zombie
can shift up to **30 cm** away from the obstruction as it rises. The new
spot needs walkable ground within one step of the original floor and room
for the full standing body. If the scene, a player or another standing or
rising zombie blocks it, the zombie waits and retries.

The solved pose blends to an idle sample over 1.5 s, keeping the previous
heading. The lower body follows the targets and the upper body uses limited
spring torques. After a half-second hold, the zombie returns to AI movement
with its injuries intact. The destination stays fixed throughout the rise.
A hard hit or a new obstruction can interrupt it. Death releases the same
rig and cancels its recovery.

This is an interpolated get-up without a dedicated clip. Feet can slide and
the mesh can intersect the floor, especially on slopes. The floor constraint
protects the supported leg colliders, which have no separate foot bodies.

### Punch physics

The camera ray chooses the nearest surface within the estimated maximum
fist-center reach (about 0.745 m at the reference standing size). A miss or
distant background uses the endpoint at that reach on the same camera ray.
At level aim this point is at eye height; looking up or down moves it with
the crosshair. The estimate scales with anatomy and guides aim; actual reach
depends on joints and torso motion. The ray itself causes no damage.
At default muscle mass with a healthy hand, a straight punch starts with a
12 N·s impulse and targets 8.8 m/s. The
[upper-body speed multiplier](PLAYER_ATTRIBUTES.md#explosive-movements)
scales both values when the punch starts.
A velocity-based force at the fist sustains the target speed
along the original world-space aim line, carrying only player walking
translation. It corrects lateral/downward drift and excludes chest rotational
velocity so torso follow-through does not redirect the punch. The selected
surface or fallback endpoint remains the saved world-space aim point. The fist
pulls the upper arm forward around the shoulder. This force
is capped at 480 N at reference size and default strength. The force cap scales
with the square of the speed multiplier. Tracking starts on the first physics
step to prevent an initial downward swing and stops when the strike ends.
The arm joints remain spring-free.

Standalone movement, input acceptance, zombie movement and rigid-body physics
advance together at 60 Hz. A punch uses the solved eye/fist pair at the start
of its step, then player movement carries the rig through that solve. Frames
with no simulation step retain clicks; catch-up frames process every step
without repeating a consumed click. Camera position and body rendering share
the same interpolation between solved steps, while mouse aim stays immediate.
Nearby zombie contact surfaces are refreshed before aiming, and multiplayer
advances living zombies before contacts so snapshots retain the solved roots.

Punches deal blunt damage from the net gameplay impulse `J` for each
player during a physics step. Multiple contact points combine before the
game calculates `J² / (2 × 10 kg)` joules. The December solver reports the
settled impulse once per substep. The punch response uses a factor of two
to approximate the earlier sum of both solver passes. A fixed animation
surface cannot yield, so it receives half this response. A dynamic limb
counts the full response for damage and stagger, with no second push.
Damage from different players adds even if their pushes cancel.
The contact group has no single body region, so punches use base damage.

Below the knockdown threshold, a physical melee hit of at least 2.5 N·s
interrupts an attack and pauses movement. Stagger lasts 0.19 s plus 0.03 s
per N·s, limited to 0.25–0.70 s. Another hit can extend the pause. Horizontal
impulse above 15 N·s adds 0.055 m of push per extra N·s up to 0.75 m when
the attack has no dedicated shove. On recovery the zombie checks sight
and range again and can pursue or attack the striker.

When the punching arm hits the zombie's bone-local triangles, the game transfers
the estimated impulse to the nearest body part. During a physical swipe the
dynamic body already received the solver impulse. The same rig switches from the
moving attack to damped springs targeting the captured joint rotations.
Arm springs use approximately 6.71 Hz (five times the stiffness of the original
3 Hz springs). Neck springs use approximately 3.35 Hz, one quarter of the arm
spring stiffness. Both hip and knee joints use approximately 33.54 Hz, giving
them another 25 times the arm stiffness. The pelvis-to-torso spine spring uses
approximately 16.77 Hz, one quarter of its previous stiffness. These support
the upper body against gravity while arms remain flexible on impact. All use a damping ratio
of 0.8. Held rigs disable the loose corpse joint brakes, whose static friction
would otherwise prevent the springs from reaching the captured pose. Both feet are anchored at their captured positions so the zombie stays
planted while its upper body reacts. The current rig has no separate foot
bodies, so the lower-leg frames become fixed kinematic bodies.
Living and spring-held zombies use rigid collision meshes partitioned by bone.
Each original triangle belongs to the bone with the largest sum of its three
vertices' skin weights (all eight influences are considered); ties choose the
lowest bone index. All its vertices then follow that bone rigidly. Triangles
without weights follow the instance root. Nonempty pieces are built once in
bone-local bind coordinates, retain both collision sides, and are shared by all
instances of that asset. The cache survives unequipping, leaving melee range,
and the transition into a spring ragdoll. Animation and physics only move the
kinematic bone bodies; they never skin vertices, refit BVHs, or replace meshes.
Scale is captured from the reference pose; animated scale/shear is ignored.
Joint regions can develop gaps, overlap, or differ from the rendered skin, which
keeps its original animation. No deforming seam strips are generated.

Further punches during a stagger transfer solved impulses into the existing rig without
resetting its spring targets. Internal capsules handle world/prop physics and
exclude player contacts, avoiding duplicate capsule and bone-mesh impacts.
This Box3D version does not support mesh-to-mesh contact, so world physics still
uses the internal bodies. For non-skinned animated assets, a changed pose
rebuilds the mesh data on the existing body and shape. This keeps edge angles
and vertex adjacency consistent with the new vertices.
Firearm hits retain their ordinary loose ragdolls.
Contact from an arm held in guard never staggers a zombie, including while the
other arm is punching. A collision, full elbow extension, or the strike safety
timeout immediately ends the strike. In every case the arm holds zero relative
joint velocities for 0.1 s before beginning a gradual return to guard.
Shoulder, elbow and wrist motors normally retract the arm over three times
its outbound duration, then lock it in its base guard pose. Returning arms
cannot damage zombies. A hand becomes ready on reaching guard. If contact
blocks exact alignment, it can punch again after its injury-adjusted
return duration plus 0.25 s of settling. The return
motors keep working until guard is reached or another accepted punch starts
from the current physical pose. A straight punch at default speed has at most
nine fixed steps (0.15 s) to make contact. The time limit varies inversely
with speed to preserve reach, giving 18 steps at half speed. Hooks and uppercuts
steer the physical fist along a curved path toward the same aim point and
get one extra step. All styles use the same contact, pause and recovery rules.
Retraction motors are capped at
48 rad/s, with increased torque to support the faster return.

The fists rig consists of nine solid boxes: hip, lower torso, chest, and two
upper arms, forearms, and fists. Dimensions scale from the configured standing
eye height (1.70 m corresponds to an approximate 1.80 m male); crouching moves
the anchor without shrinking the anatomy. Parts share a negative collision
group, allowing overlap. Rigid joint locks hold each idle arm in a symmetric
guard with upper arms pointing vertically down from the shoulders. Fist centers
sit 8 cm forward of each shoulder, 1 cm inward, and about 1.7 cm below shoulder
height at reference size, preserving the 31 cm upper arm and 28 cm forearm
lengths. A punch releases just that arm into its
constrained shoulder, elbow and wrist joints; player arms use no springs.
The [built-in player rig](../tasks/player-locomotion.md#try-the-rig-in-multiplayer)
skins both arms and fits closed fists to the existing wrists. The
first-person view raises the guard into the frame and fades this offset out
as the fist extends. Collision always uses the physical pose.
Moving arms draw four faint poses over the previous 32 ms. These trails
fade as motion stops and respect scene depth without writing depth.
Unequipping or teleporting clears the trail history.
The pelvis-to-lower-torso and lower-to-upper-torso joints use velocity motors
without springs. During the outward strike their turn and lean follow the active
fist's measured extension and aim. A straight punch targets 35° of combined spine
turn relative to the pelvis (14° lower, 21° upper), with faster, stronger motor
tracking to advance the punching shoulder during extension. Extension is measured
from the original strike origin, carrying walking translation; the target reaches
its full turn at two thirds of arm travel. Collision, full elbow extension, or the
safety timeout captures the actual torso orientation and ends its forward drive.
During the 0.1 s pause the motors brake and hold this orientation, compensating
for pelvis motion; small physical braking travel remains possible. Retraction
unwinds the captured relative spine pose toward neutral with the returning arm.
A new strike takes priority over an opposite arm still returning.
During a stop pause, a paused arm likewise takes priority over an older return.
Both joints retain their anatomical limits and use bounded motor torque.
The hip remains dynamic and connected to the walking-controller anchor through
its spherical joint. The [yaw-only extension](../patches/README.md#player-hip-rotation)
prevents integrated pelvis rotation around the world X and Z axes, blocking
forward/backward and sideways bending at the base.
Rotation around vertical Y retains the existing 8.49 Hz spring and 0.8 damping
ratio. The spine motors still control punch-driven turn and lean above the
pelvis. Camera aim remains mouse-controlled.
An upward support force compensates each player's body part's weight, approximating
muscular support while leaving contacts and punch impulses fully physical.
At the reference size, masses in kilograms are 11 hip, 9 lower torso, 17 chest,
2.2 per upper arm, 1.5 per forearm and 0.6 per fist (45.6 kg total). Zombie
ragdolls retain their existing anatomical mass distribution (72.6 kg total).
The body uses `PlayerBodyRenderer`, separate from firearm recoil and muzzle lighting,
and is drawn against scene depth and is disabled when fists are unequipped,
while handling objects, during traversal or while seated. Nearby zombie contact meshes use the
published animation pose and the living spatial index, independently of culling.
Multiplayer runs the rig and all contacts on the server. Clients send fist
selection, button states and drag motion. They preview their own punch at
the predicted eye, blend into the server's reply and interpolate remote bodies.
Nearby zombie collision surfaces
are shared across every player; simultaneous hits are collected before handing
the zombie to its planted ragdoll. Repeated hits and late joins use the existing
versioned corpse-pose replication. Fists cannot be discarded and never create
firearm recoil, muzzle flashes, or hitscan bullets. Melee targets zombies;
player-versus-player damage is not part of this prototype.

For a headless CPU comparison of contact preparation and the full physics step,
including repeated punches, build and run the optional benchmark:

```bash
cmake --build build --target benchmark_melee_collision -j4
./build/benchmark_melee_collision assets/zombies/models/ZombieMale_A.glb 1 240
./build/benchmark_melee_collision assets/zombies/models/ZombieMale_A.glb 8 240
```

The CSV reports one-time construction separately, then living, moving-ragdoll,
settled-ragdoll, and fists-disabled phases. Times exclude asset loading and GPU
rendering. Moving rigs receive periodic torso impulses and alternating punches.
The settled phase follows 15 seconds without further impulses. Check
`awake_ragdolls` at the end of each phase before comparing idle costs.
Some rigs still move after the fixed wait. The full-step
column includes player motors, contact preparation/solving, hit handoff, and
ragdoll palette synchronization. Cached bone-mesh counts should stay constant.

Historical measurements on melee branch `ab1e348`, before its port to the newer
damage and vehicle systems, compared against the refit implementation at
`c89264d`. A headless Release build gave these median mean CPU times across three
runs of 240 steps per phase
(`ZombieMale_A`, identical scripted inputs, alternating implementation order):

| Nearby zombies / phase | Refit meshes | Rigid bone meshes |
| --- | ---: | ---: |
| 1 moving ragdoll with repeated punches | 0.446 ms | 0.140 ms |
| 8 moving ragdolls with repeated punches | 2.891 ms | 0.301 ms |
| 8 settled ragdolls | 0.077 ms | 0.084 ms |

The moving-ragdoll collider preparation alone fell from 0.326 to 0.007 ms for
one zombie, and from 2.632 to 0.039 ms for eight. All ten original models were
also compared with one zombie; moving-ragdoll full-step improvements ranged
from 2.95 to 3.98 times. Settled rigs gain little because the previous path
already cached their poses; the extra rigid bodies add a small steady overhead.
These measurements exclude graphics and do not predict whole-game FPS.
Both implementations hit the old 256-triangle query limit in those measurements.
The padded search around a fist can cover a whole two-sided bone mesh,
up to 1,460 triangles in the ten original models. The [December solver](../patches/README.md)
starts with space for 512 triangle indices and grows the list as needed.
After finding candidate triangles, it keeps up to eight contact manifolds
per pair. Benchmark physics diagnostics still go to stderr.

The starter firearm shortcuts are **2–5**; preview then left click to equip the pistol, submachine gun, shotgun, or sniper. The pistol,
sniper, and shotgun fire once per click; the SMG repeats while left mouse is
held. Every shot respects its configured cooldown and consumes magazine ammo,
including misses and shots in scenes without zombies. Empty weapons stop firing.
The shotgun casts eight rays (one centered and seven around a 4° cone) while
consuming one shell. Firearms use the existing zombie hit/ragdoll behavior.
The sniper alone enables the existing right-click scope cycle. Equipping a
weapon resets zoom. Normal view displays [low-poly firearm models](../assets/weapons/README.md):
a 1911 pistol, UMP SMG, a scoped and extended M14 sniper, and a stock pump shotgun.
The models are hidden in scope and while Object handling is selected. Each firearm kicks upward
and rearward after a successful shot and recovers to its ready pose: a sharp
pistol flip, small fast SMG pulses, a heavy shotgun kick, and slower sniper
recovery. Automatic fire adds a bounded amount of residual recoil. The shotgun's
separate fore-end pulls back and returns between 0.12 and 0.66 seconds after
each shell. Empty clicks and grenade throws do not trigger firearm motion.
Models keep their existing vertices and one draw per held weapon; part motion
uses a pump mask and a translation in the vertex shader. Reload uses the configured weapon and storage access timer.

**Hold right mouse on foot** to raise the pistol, SMG or shotgun. Release to
return to hip fire. The sight tightens throughout the raise, so a quick shot
gets only the improvement visible at that instant. Aiming limits movement to
65% of normal walking speed in the current stance. Sprinting or reloading
lowers the gun. After a reload, release and press again to aim.

The crosshair moves with the raised weapon and hands while the camera stays
under mouse control. Its center shows where the shot is aimed. The four arms
open by the projected radius containing roughly 95% of random shot centers,
plus a small gap for visibility. Shots can land outside that indication.
All eight shotgun pellets share one sampled center and retain their separate
4° cone. The crosshair describes the center of that pattern.

The table gives per-axis angular standard deviations in degrees. Hip fire
uses independent normal horizontal and vertical errors. The last column
combines visible sway and the remaining random error for a rested, uninjured
player standing still with the weapon fully raised.

| Firearm | Hip, still | Hip, walking at 3 m/s | Hip, running at 6 m/s | Raise from ready | Aimed, still |
| --- | ---: | ---: | ---: | ---: | ---: |
| Pistol | 0.55° | 1.10° | 2.20° | 0.25 s | 0.18° |
| Submachine gun | 0.88° | 1.76° | 3.52° | 0.32 s | 0.14° |
| Shotgun | 0.66° | 1.32° | 2.64° | 0.38 s | 0.16° |
| Sniper | 1.10° | 2.20° | 4.40° | Scope cycle | See below |

Stationary crouch and prone retain 85% and 75% of standing hip-fire error.
Moving in either stance interpolates up to the standing-still value at full
crouch or crawl speed. Standing movement interpolates between the three speed
entries. Speed uses actual horizontal travel and stance follows physical posture
through transitions.

With sights raised, stationary crouch and prone retain 70% and 40% of total
standing error. Movement, stamina below 25% and injured arms or hands increase
sway and spread. After a sprint, breathing settles over a few seconds. Sway
uses part of the resting error budget so players can learn to compensate for it.
The crosshair gap reflects only the remaining random component.

Scoped sniper views have breathing sway and a short upward firing kick,
scaled with zoom for comparable screen motion at both magnifications. The former
breathing amplitude (roughly 20 pixels from center at 720p) is the **1×** baseline
for stationary crouch and standing. Stationary prone has **zero** breathing sway;
crawling scales linearly up to **1×** at 0.75 m/s. Standing movement scales linearly
from **1×** at rest to **2×** at 3 m/s, then **4×** at 6 m/s. Crouching retains
**1×**. Continuous physical posture blends the adjacent stance amplitudes
linearly, including partial or reversed transitions. Movement uses actual
horizontal travel, so acceleration and braking change sway gradually and pushing
against a stationary obstacle does not count as travel. Only breathing amplitude
changes; its frequency and firing recoil retain their existing behavior.
The scope reticle stays centered. Camera and shot direction share the
temporary scope offset with zero random spread. The mouse orientation is
preserved. The muzzle light follows the animated barrel. See
`src/weapon_motion.cpp` for recoil and scope sway, `src/weapon_aim.cpp` for
held aim, and the [multiplayer notes](../multiplayer/README.md) for replication.
Confirmed melee contact with a zombie gives a subtle 140 ms camera jolt.
A fist hitting an obstacle or a successful guard gives a separate 180 ms
backward movement with a brief wrist recoil. Misses make a quiet air sound
and leave the camera steady. An unguarded zombie strike or dog bite produces a larger 850 ms sway,
peaking after 140 ms and following the strike's world-space travel direction.
The view translates and tilts briefly, then returns exactly to the input camera;
overlapping impacts have bounded amplitude. These presentation effects do not
change damage, swing timing or movement input. Multiplayer uses monotonic
server-confirmed contact counters and the latest incoming hit direction, so
repeated snapshots and joining do not replay old feedback. Implementation lives
in `src/combat_camera_feedback.hpp/.cpp`.
Eye-relative positioning uses the configured standing body dimensions: a
two-handed pistol hold and shoulder-seated stocks, with estimated shoulder
width and arm reach. Crouching and prone preserve these upper-body proportions.
The window title and console report the equipped weapon, magazine, and reserve.

**6**, then left click, equips an HE grenade; **left click** throws one. Holding
the button throws only once. **Right click** (up to 0.2 seconds) drops one with
no launch impulse. Holding right longer charges throw power in proportion to
the time held: release to throw, or hold for two seconds to throw automatically
at the same power as left click. Continuing to hold cannot throw another grenade;
release before charging again. Switching actions, opening a menu, or losing
focus cancels the charge. The fuse starts only when the grenade leaves the hand.
The starting inventory has two individual HE grenades in the vest and four
on the belt. Each throw consumes the selected grenade. Its shortcut follows
the most accessible remaining grenade. The held model returns once both
retrieval (handling plus storage access) and cooldown finish. After the last
throw the player returns to Object handling. Multiplayer follows the
server-confirmed selection and readiness.
The original mesh is a medium grey octagonal column with red stripes near both
ends, shared between the held and thrown model. Grenades use the same Box3D
world, streamed town colliders, and live doors/boxes/ragdolls as interior props.
Tree rebounds instead query the existing trunk BVH after physics, using a
conservative 9 cm grenade sphere and mathematical velocity reflection. No tree
bodies are added to Box3D. Trunk sides preserve vertical and tangent velocity;
rounded ends use a 3D normal. These are overlap checks, so fast throws can pass
through thin trunks, especially at low frame rates. Tree hits preserve the
grenade's spin and do not apply tangent friction. Foliage remains rendering geometry.
Their 450 g bodies have octagonal convex colliders and continuous collision
detection. Throws inherit walking velocity and add a small upward arc.

The 3-second fuse starts on the throw. Detonation removes the body, kills exposed
zombies within 8 m into ragdolls, activates exposed parked cars, pushes exposed
dynamic objects outward, emits AI noise, and plays a synthesized explosion sound
in single player. The impulse acts at the nearest exposed surface of a car
or prop, so an off-center blast can spin it. Solid scene geometry, closed
doors, and props can shield targets. Explosions currently affect zombies,
cars and props. Players take no blast damage. A warm explosion point light uses the same pulse code as gun
muzzles, with a 12 m range and 180 ms quadratic fade. Up to eight
explosion lights can coexist with the gun muzzle light, including with **F** off.
Nearby forest shrubs, mapped crops, hedges, reeds and scrub bend outward
and settle with a short rebound within 0.9 seconds. The visual response
fades over 12 m. Forest shrub shadows follow the bend. Zombie sight and
movement noise use the plants' resting positions throughout.
Multiplayer throws, collisions, fuses and blasts run on the server; clients
interpolate the replicated bodies and fade explosion events by their age.

[he_grenade.gameplay.toml](../storage/weapons/he_grenade.gameplay.toml) uses `kind = "he_grenade"` and adds
`fuse_seconds` (0–30, exclusive of zero), `blast_radius` (0–50 m), and
`throw_speed` (0–30 m/s). All three must be finite and positive. Grenade inventory
counts are whole grenades; `muzzle_position` is unused for throws.

The three starter Molotovs have no default shortcut. Assign one in Inventory
to equip the green bottle with a cloth wick. Molotovs share the HE grenade's
throw, drop, charge, retrieval and cooldown rules. Each bottle occupies 1×2
cells in the backpack. Throwing removes the selected
bottle and its remaining fuel. The next fueled bottle keeps its own ID and
fill level. Pouring a bottle empty leaves it in storage until you discard it.
The thrown bottle breaks on its first physical contact, including animated
zombie surfaces and trunk overlaps. Bottle-volume sweeps catch fast throws and glancing
zombie hits; the impact's flames can attach to the hit zombie's bones.
It creates no HE blast or explosion light. Uncollided bottles expire after 30
seconds as a bounded cleanup policy.

At impact each client casts exactly ten seeded random rays, uniformly distributed
inside a **60° full cone** around the incoming flight direction. Rays start 2 cm
behind the impact surface and have a **2 m** maximum length. Each nearest surface
hit receives a procedural, emissive flame for **10 seconds**, fading during the
last second. Misses create no fire. Static town/floor geometry and trunks use
existing spatial indexes; nearby actor capsules, current door panels and local
physics bodies provide moving targets. Fire follows hit props, doors, zombie
bones and dog roots; removing an attached target removes its fire. There is no
fire damage or propagation. Fixed storage holds 256 patches, replacing oldest
slots under saturation, and one depth-tested instanced pass draws the flames
without depth writes, physics bodies or external textures.

Multiplayer protocol 58 sends only bottle kinds/poses and bounded impact history
(ID, position, incoming direction and age). Clients resolve all ten splash hits
locally, deduplicate history, and continue animation/fading on local time during
server stalls. Ten seconds of impact history allows late joins to reconstruct
remaining fire; hit positions can differ when client target poses differ.
[Molotov gameplay](../storage/weapons/molotov.gameplay.toml) uses `kind = "molotov"`
and a positive `throw_speed` up to 30 m/s.

The optional [grenade tree CPU benchmark](../tests/benchmark_grenade_trees.cpp)
runs without a display, using 40,401 synthetic trunks (4 m spacing, 25 cm radius,
12 m height), flat ground, 14 m/s throws and a 60 Hz simulation. It measures scene
preparation, shared physics and grenade updates; rendering and initial terrain/BVH
construction are excluded. Full throws visit new regions in twelve measured
waves after two warmup waves. Repeated impacts reset position, orientation and
velocity outside the timer, then measure two simulation steps per approach.
One- and sixteen-grenade batches have matching open-ground controls, followed
by idle measurements after the full throws. Build and run explicitly:

```bash
cmake --build build --target benchmark_grenade_trees -j4
./build/benchmark_grenade_trees
```

Comparison on 2026-10-19 used the previous Box3D-trunk implementation at
`1fecfd4`, saved before replacement, and this overlap implementation. GCC 14.2,
Release (`-O3 -DNDEBUG`), Ryzen 5 7535HS, one CPU core; seven paired runs with
alternating version order. Values below are medians of each run's mean elapsed
time per simulation tick, including all three measured stages:

| Forest workload | Box3D trunks | Sphere overlaps | Time reduction |
| --- | ---: | ---: | ---: |
| Repeated impacts, 1 grenade | 74.506 µs | 70.455 µs | 5.4% |
| Repeated impacts, 16 grenades | 175.971 µs | 119.605 µs | 32.0% |
| Full throws, 1 grenade | 64.887 µs | 51.906 µs | 20.0% |
| Full throws, 16 grenades | 127.820 µs | 96.027 µs | 24.9% |
| Idle after sixteen-grenade waves | 15.846 µs | 15.874 µs | Unchanged |

Open-ground controls differed by less than 0.5% in their median means. Full-throw
results include changed bounce trajectories, ground contacts and sleep; repeated
impacts give the closer comparison of collision handling. The old version retained
42/672 tree bodies after the one-/sixteen-grenade tours; the new version retains
zero. Idle timings show that those static bodies were not a significant cost in
this fixture. These are small absolute CPU savings, not an end-to-end forest FPS
measurement or a promise of a similar percentage gain in rendered frame rate.

Each [weapon TOML](../storage/weapons/) defines `name`, `ammo_type`,
`shot_interval_seconds`, `draw_time_seconds`, `reload_time_seconds`, `automatic`, `has_scope`, `pellets`, `spread_degrees`
(cone half-angle), `magazine_capacity`, `ammo_per_shot`, and `muzzle_position`.
Firearms also require `caliber = "low"` or `"high"`. The pistol and SMG use low,
the sniper uses high, and the shotgun uses low per pellet (0.1 torso / 0.2 head /
0.05 limb damage).
The optional `hip_fire_inaccuracy_degrees` array supplies the standing, walking
and running normal standard deviations described above. Omitted values default
to zero. The optional positive `aimed_inaccuracy_degrees` sets the standing
total while aiming the pistol, SMG or shotgun.
The muzzle is a required three-number array in the prepared model's local meters:
X right, Y up, forward -Z. Its position is the center of the barrel's front cap,
before applying the eye-relative weapon pose and camera-to-world transform.
Counts use rounds
or shells, rather than pellets. `pellets` supports 1–64; `ammo_per_shot` must be
positive and fit the magazine; cooldown must be positive and spread in [0°, 90°).
The viewer uses [toml++](https://github.com/marzer/tomlplusplus), pinned to 3.4.0
through CMake's dependency cache. Invalid or missing required values fail startup
with a configuration error.

Each successful firearm shot briefly activates a warm point light at that muzzle. It
illuminates nearby scene and weapon surfaces in daylight and at night, has an
8 m range with distance falloff, and fades quadratically to zero over 75 ms.
Automatic fire restarts the pulse per shot; shotguns pulse once per shell and
empty clicks produce no flash. Scope mode hides the mesh but keeps the muzzle
light. The multiplayer client pulses on server-confirmed local shots. This
short-lived point light does not render additional shadow maps.

[Inventory item definitions](../storage/weapons/README.md) provide each weapon's inventory
label, tags and cell footprint. Each schema 3 descriptor includes a top-level
`tags` array and links to the matching `<id>.gameplay.toml` through `weapon`.
Item dimensions determine the rendered footprint and validate configured placements.

[inventory.toml](../inventory.toml) chooses the initially `equipped` weapon.
Its `[weapons]` table lists owned weapon IDs and their starting loaded rounds;
omit a weapon to remove ownership. `[ammo.<stack-id>]` entries name an ammo
`item` from `storage/ammo/` and its `quantity`, with a separate placement for
each stack. Empty stacks stay in their cells and can be moved or refilled.
**R** starts a reload lasting the weapon's `reload_time_seconds` plus the
selected ammo stack's access time, including backpack obstruction and support.
The fastest stack wins; equal times prefer the smallest quantity sufficient
to fill the magazine, otherwise the largest quantity. One stack supplies each
reload, with partial loading when necessary. Ammo transfers when the timer
finishes; the HUD shows progress. Firing, switching, and reloading preserve each
weapon's own cooldown. Reloading and equipping require a fresh trigger press;
cursor release, focus loss, and camera/control-mode changes also clear held fire.
At most one shot fires per rendered frame; stalls do not produce catch-up bursts.
Semi-auto clicks during cooldown are discarded. Configuration and inventory are
read once at startup; gameplay changes live in memory and restart from the file.

### Tent canopy and support stakes

The starter backpack contains a **3 × 3 m tent canopy** and **two wooden
support stakes**, alongside the equippable stake on shortcut **8**. In Object
handling (**Alt** or **0**), release the cursor with **Tab**, open the equipment
drawer, and drag either shelter item out. Hold left to move the item and use
right-drag to rotate the gripped part. Release left to leave it in the world.

Plant the two stakes point-down, roughly **1.5 m apart**, by aiming down and
throwing them with **F**. The support stakes use the same point-first
flight and ground embedding as the equippable stake. Take the canopy from the
equipment drawer, raise it over the stake ends, and release it. Its panels bend
at their shared edges and drape over the supports; contact and friction carry
the fabric. You can grab any panel to adjust it. **G** retrieves the whole canopy
or either support stake into compatible storage.

The canopy consists of **36 rigid 0.5 × 0.5 m panels**, joined by **60 spring
hinges** along shared sides. Corners and diagonal neighbours have no joints.
Its 2.88 kg sheet uses thin visible fabric with continuous collision plates.
Sheet self-collision is disabled to keep the closed hinge grid stable.
Multiplayer simulates the sheet on the server and replicates all 36 panel poses.

### Building bullet holes

Firearms leave small chipped marks on building walls, roofs and solid interior
surfaces. Each shotgun pellet can leave its own mark. Glass still shatters,
and a pellet can reach a wall through an open or broken pane. Closed doors,
window frames, trees and movable props block shots without taking marks.

These cosmetic decals share the spray-paint renderer's lighting and clipping
and leave collision intact. Marks have no time limit. The viewer keeps the
newest 1,024 impacts in the current world, replacing the oldest when full.
Moving beyond the normal 60 m drawing range hides marks without deleting them.
A scope extends that range. See [multiplayer delivery](../multiplayer/README.md#building-bullet-holes)
for the limits on rejoining and viewing older marks.

### Spray paint

Look beside the starting bottle and gasoline can for red, yellow, blue, white
and black spray paint. Aim at a can and press **H** to pick it up and equip it.
It needs one free storage cell. **G** stores it for later. To switch back to a
stored can, select its shortcut and confirm with left click. If the bar was
full at pickup, assign it in Inventory first. **F** drops the equipped can
with its remaining paint.

Aim at the ground, a wall or a floor within **2 m**. Hold **left mouse** and
move the crosshair to draw freehand. Release to end the stroke. Move closer for
a narrower line. Hold still or make another pass to build up color. Windows,
doors, ceilings, roofs, props, vehicles and characters never take paint.

The HUD shows the amount left. A full **400 mL** can lasts about **45 seconds**
of spraying, including time spent aiming into the air. Nearby zombies can hear
the hiss. Marks stay in the current world until it resets or the session ends.
In multiplayer, the five starter cans appear in free play. In the campaign's
[Escape the houses](CAMPAIGN.md#1-escape-the-houses) mission, the first three
players find white, beige and red cans respectively in their starting rooms.

### Discarding and picking up weapons

The starter loadout includes a **1.5 m wooden stake**, with a rectangular
6 × 4 cm shaft and a 30 cm rectangular-frustum point. Select **8**, confirm with
left click, then press **F** to throw it. It follows its velocity point-first
throughout flight. Its point embeds in ground/floors or in a zombie's struck
bone; zombie attachments follow animation, movement and ragdoll handoff.
A zombie impact applies high-calibre-equivalent damage once. Walls occlude
hits behind them and side impacts retain ordinary prop collision.

Use Object handling (**Alt** or **0**) and left-drag to pull it free, then use
**F** to throw it again. Aim at an embedded stake and press **G** to store it
or **H** to retrieve and equip it. Normal reach, line-of-sight, ownership and
storage-space checks apply. The stake uses a 1×6 inventory footprint, starts
in the backpack, and needs no ammunition. To restore the Laser Sword shortcut,
reassign a slot to `skill:sword` in `inventory.toml`. Multiplayer simulates
flight and attachment on the server and sends the resulting ground-item
poses to clients.

Outside Object handling, **F** discards the equipped weapon with a 12.5 m/s
forward launch, a small upward velocity, and a 14 rad/s spin about world Y.
Actual player travel adds to the launch. The dropped item renders its weapon
model and uses a box collider fitted to the model bounds, with continuous
collision detection and the same streamed terrain/building physics as crates.
Strong linear and angular damping brakes grounded weapons. Holding a weapon
disables this braking and skips its support-contact checks. Airborne weapons
use their normal damping, so released weapons fall normally; braking resumes
on ground contact. Pickup targets items within 2 m along the camera ray.
Doors and other physics props can also stop it. A blocked spawn leaves the
weapon in the inventory. Discarding an HE grenade creates an unprimed
equippable object.

Ground item meshes, including transparent liquid containers and their contents,
use the scene's sunlight, ambient light, flashlights, vehicle headlights and
local effect lights. They also receive scene shadows and fog in racing mode.

Dropped items retain their hotbar assignments, marked **GROUND** in the menus.
Confirming a dropped weapon or gripped item shortcut retrieves that specific item
when it is visible and within normal Object handling reach (1.5 m horizontally,
2 m vertically), with free storage space. Reach is checked when the switch
starts: the weapon is acquired then, and its timed draw finishes even if you
walk away. Clearing a shortcut leaves the ground item intact.

**G** picks up the held equippable item or the item under the camera ray.
Automatic pickups use the fastest compatible location across body storage,
backpack pockets and the main grid. They consider both orientations, including
the effect of other items on backpack access. To choose the exact cells yourself,
use the Inventory ground grid. **G** keeps your current weapon selected except
when picking up a melee item with a saved grip. **G** and **H** both equip
gripped items if you can lift them and they fit in storage. Otherwise the item
stays where it is, including in an existing freehand grip. A full hotbar still
allows pickup. You can assign the stored item to a key later in Inventory.

**H** also equips spray cans and swaps firearms and throwables. A successful
swap drops the previously selected firearm or throwable into the world,
including one lowered during temporary Alt handling. Scenery blocks
targeted pickups.
Transfers preserve quantities, loaded rounds and shot cooldowns. A failed
transfer keeps the current weapon and target item. You can carry and assign
several copies of a weapon, including another player's dropped pistol.
Each shortcut draws the exact copy you assigned.
These controls work in standalone and multiplayer while the gameplay mouse is
captured or the equipment cursor is active. Both also support transfers through
the Inventory ground grid. The flashlight toggle is **L**.

## First-person walking

Each playable map has four invisible walls just inside its rectangular terrain
boundary. You can move along the walls and jump against them. They also stop
animals, zombies, vehicles, loose items, grenades and ragdolls. Free-flight
cameras can still inspect the scene from outside. Ledges, holes and roofs
inside the map keep their usual collision behavior.

The viewer, server and predicting client call `CollisionWorld::encloseMap()`
on the full level before spawning. The walls follow the transformed terrain
axes, with a 5 cm inset for physics contact tolerance (at most 1% of each
dimension). Roads, trees and buildings beyond the ground do not enlarge the
play area. For imported levels the fallback is a named ground mesh, then the
static collision bounds. Four permanent physics boxes overlap at the corners
and stay active when nearby terrain sections unload. No map rebuild is needed.

The separate [third-person player locomotion demo](../tasks/player-locomotion.md#run-the-prototype)
uses this controller with a grid, stairs, ramps and a wall. It runs without a
town map and leaves the normal viewer and multiplayer client unchanged.

Launch the generated town, then press **F9**, or start directly in walking mode:

```bash
./build/godollo_viewer output/godollo.glb --fps
./build/godollo_viewer output/godollo.glb --spawn 0 0
./build/godollo_viewer output/godollo.glb --fps --collision-debug
```

`--spawn X Z` requests a location in the loaded scene's local meter coordinates;
Y is found from the terrain. `--fps` and `--spawn` search for clear, walkable
terrain under or near the requested position. **F9** preserves the free-fly eye
position when the player capsule fits and a scene surface exists beneath it,
then gravity drops the player onto that surface, including building roofs.
Clear interiors can also retain the camera position. If the capsule overlaps a
wall, roof, trunk, or live door, or there is no surface below it, F9 uses the
safe ground search instead. The viewer logs mode changes. **F8** releases the
camera from the controller at its current eye position; gravity applies only
in walking mode.

Living zombies and players block and slide around one another. Zombie movement
uses the current player capsule or prone head/torso box; player movement uses
the indexed 0.30 m-radius living zombie bodies. Vertical span checks keep
separate storeys independent, and body contacts resolve sideways rather than
lifting a character onto another's rounded capsule cap. Stance changes and
step attempts use the same boundaries. Standalone walking, server movement,
and client prediction share these contacts. Dead ragdolls leave the living-body
index; corpse physics and anatomical damage queries remain separate.

The player is a vertical capsule, 1.80 m tall and 0.30 m in radius. The camera
sits 1.70 m above its feet. W/S/A/D movement uses yaw, independently of look
pitch, so looking up or down cannot make the player fly. Diagonal input is
normalized. At default attributes with no equipment load, walking speed is 3 m/s
in every direction. Shift targets 6 m/s
forward, 4.5 m/s backward, and 5.25 m/s sideways. Running diagonals average the
two directions: 5.625 m/s forward/sideways and 4.875 m/s backward/sideways.
All directions and stances share a **9.6 m/s²** acceleration limit: accelerating
from forward walking to forward running takes **0.3125 s**. Braking uses **19.2 m/s²**,
including releasing movement keys, choosing a slower stance, or reversing.
Starts and turns also approach the requested velocity gradually. Multiplayer
checkpoints retain this velocity for prediction and replay.
Acceleration and braking are chosen independently on the current forward/backward
and sideways axes. Each reversing axis brakes to zero before accelerating in the
opposite direction. The axes share a normalized effort budget, so diagonal starts
and stops keep the same overall limits as straight movement. When one axis brakes
while the other accelerates at full strength, their rates are **19.2/√2** and
**9.6/√2 m/s²**. An axis close to its target consumes less effort. Existing momentum
stays in world space when the camera turns.

Leg injuries limit target speed and acceleration through
[`player_injury_movement.hpp`](../src/player_injury_movement.hpp). Each relevant
set uses its **largest pain score** and **largest weakness score** independently.
Multiple injuries do not add together. Adjusted pain is
`max(0, pain - painRelief - painTolerance / 5)`. Speed penalties are adjusted pain divided by
**4** and weakness divided by **4**. Acceleration penalties use **2** instead.
The largest of pain, weakness and the existing stamina penalty wins; penalties
do not multiply. Injury speed penalties apply to walking, running, crouching and
crawling, while stamina's speed penalty continues to affect standing running.

Both legs' foot, ankle, lower leg, knee, upper leg and hip injuries affect all
horizontal target speeds and forward/backward acceleration. Leftward acceleration
uses only the right leg, and rightward acceleration uses only the left leg.
Other body parts do not affect these movement limits. Lateral direction follows
the requested velocity change in the current camera's yaw frame, including
braking and reversal. Braking keeps twice the resulting acceleration rate, and
the axes continue to share the normalized effort budget. Teleporting, changing
camera modes and entering/exiting cars retain injury movement modifiers.
The [visible limp](#injury-animations) follows these leg scores.

Carried equippable items apply [equipment weight penalties](PLAYER_ATTRIBUTES.md#equipment-weight):
each kilogram reduces walking/running maximum speeds, horizontal acceleration
and deceleration by **0.5%**, and jump height by **0.25%**, relative to base values.
Lower-body muscle mass scales these penalties linearly through **2× at 0.5**,
**1× at 1.0**, and **0.5× at 2.0**. Current stacks and liquid contents count;
dropping or acquiring items updates the penalty. Crouched/prone maximum speeds
retain their existing caps. The movement and jump values below describe an
unladen player before these penalties.

Gravity is 9.81 m/s² and an ordinary grounded jump launches at 3.8 m/s, producing an apex
roughly 0.74 m above standing height on flat ground. Holding Space does not
repeat jumps, and presses in the air do not add another jump.

Jump timing allows a press up to 120 ms after leaving an edge or 150 ms
before touching down. Hold **W** to step over curbs and onto boxes up to
45 cm high. Moving backward or crouching keeps the usual 30 cm step.
The player ducks under low beams and turns sideways through narrow gaps
automatically. Running into a swinging door pushes it in the direction of
travel if the hinges allow it.

Run straight at a low barrier with **Shift + W** to
[vault automatically](../tasks/player-locomotion.md#low-vaults). The player
needs a metre of uninterrupted running above walking speed. Release Shift
before coming within 85 cm to stop against cover.

While standing, hold **W** and tap **Space** within 1.2 m to cross a
barrier, climb onto a stable surface or squeeze through an open or broken
window. Approach within 25° of straight on. At an inside fence corner,
you can also aim between the two spans. The player turns to cross one
span if it supports both palms. When jumping from farther away, keep
moving forward to catch a fence or low barrier that would block the jump.
There’s no need to press Space again. The controller checks clearance
along the whole route before committing. Barriers and platforms also
require a stable landing. You can look around during the move. Weapons
lower while your hands are busy.

To climb through the middle of a double window from either side, **clear
both halves**. You can open both fully, break both panes, or open one half
and break the other. If you open only one half, face the middle of that
half. Breaking just one pane of a standard pair leaves too little room to
climb through. The player can shift up to 12 cm sideways to find a clear
route. A wall blocking the exit prevents the climb. You can climb out over
steep or uneven ground and through upper-storey windows. If there's no
stable landing within reach, you drop from the sill and can take
[fall damage](#injury-types-and-recovery).
If something blocks the way mid-climb, wait for it to clear or hold **S**
to back out, regardless of which way you're looking.

| Obstacle | Movement at default strength with light equipment |
| --- | --- |
| Low barrier up to 1 m | Hurdle, one-hand vault or two-hand vault |
| Narrow wall or fence above 1 m | Straddle up to 1.55 m, or climb chain link up to 2 m |
| Deep platform, stable stack of boxes or parked bonnet | [Climb onto the top](../tasks/player-locomotion.md#platform-climbs) up to 1.55 m |
| Higher platform up to 2.25 m | **Shift + W + Space** to catch and hang |

Steer toward a ledge during a jump or early fall to catch it in flight.
While hanging, use **A / D** to move along the lip. Release **Space** and
tap it again to pull up. Press **S + Space** to jump away or **S** or
**Ctrl** to drop. A blocked pull-up leaves the player hanging until the
way clears, they let go or their stamina runs out.

At default muscle mass, stamina starts full and uses a normalized **0–1** value.
[Muscle mass](PLAYER_ATTRIBUTES.md) changes capacity, jump height, movement speed,
acceleration and braking; values of `1.0` preserve the baseline behavior below.
Above **25%** all of the
configured speeds and acceleration limits above are unchanged. In the final 25%,
running speed scales linearly down to **84%** of its configured directional target,
while acceleration and braking in every stance scale down to **42.5%** of their
existing limits. The 2× braking relationship stays intact. Walking, crouching,
prone target speeds and jump velocity retain their original values. Exhaustion
never disables running or jumping.

Recent movement load decays exponentially with a **2 s** time constant. Direction
changes charge by the change of world-space input direction, weighted by current
horizontal speed relative to configured forward running speed: a full-speed
reversal adds **0.55**, while turns at low speed cost less. The charge is limited
by the change from the current velocity direction; holding an unchanged input
does not repeatedly charge the same outstanding turn. Successful jumps add **0.40**
and actual landings add **0.15**, once per event. There is no separate acceleration
or key-count threshold charge.

Running with movement input drains stamina at `runningDrain * (1 + 0.5 * load)`.
The tunable prototype base rate is **0.04/s**. Once stamina reaches zero, only the
remaining exhausted portion of the step adds strain, at
`strainRate * (1 + 0.5 * load)`. The prototype base strain rate is **1/300 units/s**;
strain accumulates independently of weariness. While stamina is above zero,
strain continuously recovers at **75 percentage points per in-game day**,
including during running, walking, rest and car travel. Sleeping doubles this
to **150 points per game day**. Recovery follows the configured day/night cycle,
stops at zero strain, and pauses with a frozen calendar. At zero stamina,
recovery resumes as soon as stamina starts regenerating.
Between **0% and 100% strain**, maximum stamina scales linearly from **100% to
80%** of the muscle-mass capacity, and stamina regeneration scales linearly from
**100% to 50%** of its base rate. Both penalties stop increasing at 100% strain, although strain can keep
accumulating. For example, **50% strain** allows **90% maximum stamina** and
**75% regeneration**. These multipliers apply to every recovery stance and car
seats; the existing low-stamina movement penalties still use absolute stamina.

At zero strain, when not running, walking or standing restores empty stamina in
**120 s**.
Crouching on the ground and sitting in a car use **2×** recovery (**60 s**);
lying prone on the ground uses **4×** (**30 s**). Posture transitions use the active
movement stance. Airborne recovery uses the walking rate.
If strain is held at 100%, reaching the reduced 80% capacity from empty takes
**192 s** walking/standing, **96 s** crouching/seated, or **48 s** prone. During
normal recovery, the falling strain gradually raises capacity and regeneration.
Base stamina and regeneration live in [player attributes](PLAYER_ATTRIBUTES.md).
The posture multipliers, load coefficients, drain and strain rates live in
`FPSConfig::exertion` ([player_exertion.hpp](../src/player_exertion.hpp));
the faster recovery multipliers are prototype tuning values. Teleports,
entering/exiting cars and changing camera mode preserve exertion, muscle mass and
equipment weight. Free-fly pauses exertion. Multiplayer
protocol **82** includes attributes, stamina, strain, recent load, direction history,
equipment mass and derived injury speed/acceleration multipliers in reconciled movement state;
seated recovery also runs during client prediction and replay.

Holding either Ctrl key crouches to a 1.10 m capsule with a 1.00 m eye height
and 1.5 m/s movement speed. Standing and crouching transition over **0.25 s**;
crouching and prone transition over another **0.50 s**, so standing to fully
prone takes **0.75 s**. Getting up uses the same durations. Camera and collision
height change together at the fixed simulation rate. Reversing a request
continues from the current pose. The slower movement speed is targeted throughout
the transition using the shared acceleration/braking limits. Intermediate
collision shapes pause when clearance runs out, retrying as space becomes available.

Fully prone uses a separate head-and-torso box,
**0.45 m high, 0.60 m wide and 1.00 m long**, with a **0.35 m eye height** and
0.75 m/s movement. The box extends 0.20 m ahead of the camera's horizontal
anchor and 0.80 m behind it; legs remain outside this movement approximation.
Its collision orientation follows look yaw as clearance allows. Swept turn
checks keep its corners out of walls, while looking remains free when a turn
is blocked. Changes into prone check the full box, including the torso behind
the camera; getting up checks the upright capsule. F10 displays the active
box or capsule. The torso footprint grows as the player lowers from crouch
into prone and shrinks while getting up. Multiplayer prediction and snapshots
retain the continuous posture and box orientation; remote presentation
interpolates the same posture for body, eye, flashlight and weapon heights.
Authored zombie hand swipes and bird impacts also test the prone box.
Prone persists after releasing its key and takes
priority over Ctrl. Shift does not accelerate crouching or crawling. Space
requests getting up from prone; another press can jump. The prone key uses the
physical US C position, independent of the printed letter; the
existing console help uses GLFW's layout-specific key name. Rebinding is not
implemented.

Grounded stance changes keep the horizontal anchor planted and lower or raise
the camera. Prone support follows the highest supporting point under its
footprint, allowing a small height adjustment on slopes.
Airborne Ctrl gradually lifts the collision feet by up to 0.70 m, preserving the head's
ballistic path, vertical velocity, and takeoff movement speed. It can clear a
taller obstacle without increasing jump height. Releasing Ctrl extends the legs
only if the larger capsule fits; otherwise it retains the tuck. Grounded
standing is also blocked by low ceilings and resumes when there is space.
The prone movement shape approximates the head and torso. Collision, debug
geometry and zombie head/body/leg perception targets use the current
intermediate dimensions throughout the transition.

Collision data is built from the existing loaded GLB, with scene-node transforms
applied in the same Y-up coordinates used for rendering. The loader preserves
node/mesh names, identifying the generator's terrain, buildings, and roads.
A static triangle BVH limits collision queries to nearby geometry. Exact
capsule-to-triangle contacts follow building footprints, including concave
outlines, rather than replacing buildings with broad rectangular obstacles.
Named buildings also have an interior query for safe spawning. Roads and
other triangle geometry can provide support; a separate collision file is not
required. New maps render an alternative wall mesh with real door/window
openings and flush brown doors and blue glass with 60% transparency. Within
120 m by default, the original opaque walls are replaced by the detailed walls
and panels together. Both scope views extend this range and retain frustum
culling. Walking collision cuts the doorways out of the original wall triangles
and queries the door panels at their current Box3D poses. Closed intact glass
uses the solid wall. An open or broken leaf cuts its own opening. When both
halves are open or broken, they share one continuous wall cut. The remaining
rails and any intact glass move with their hinges. Player movement,
melee and rigid bodies share the cut wall triangles. Moving an already open
sash leaves the cut unchanged. Beyond the building's current detail range the
solid wall returns. Shots cannot break distant glass there. Returning restores
the previous state. Building shadows continue to use the original closed shell.

Standing zombies cannot walk through the standard 1.2 m windows. Movement
and passing-space checks use the wall with its doorways already cut, skipping
flush window frames. They still test panels and rails swung into rooms.
If any open or broken window is tall enough for the body, these queries fall
back to detailed collision. Sight, shots and hand attacks still use the real
openings in either case.

Family houses receive streamed runtime floorplans; other buildings retain their
empty shells. Eligible footprints can have approximately perpendicular/parallel
walls, including modest recesses and extensions. Walls may deviate by up to
5 degrees from the house axes,
and the actual outline must fill at least 75% of its bounding rectangle; existing
area, side-length and aspect limits still apply. Floors and partitions follow the
actual boundary, with safe stairs and doorway approaches.
The standalone `godollo_viewer` enables the same deterministic
room and staircase generator as multiplayer, with no extra option or map
regeneration. Walk near an eligible house (F9 enters walking mode), select
**Object handling** in slot **0**, then grab and pull an exterior door open.
The house loads when you come within 20 metres of an open door, an open
or broken window, or a crawl gap. Crawling under a closed raised entrance
takes you beneath the house floor. The generator chooses the entry areas,
1–3 living rooms, optional side rooms preferably about 2 metres wide, and any
staircases with floor openings. The [visible steps](FLOORPLANS.md#stair-treads)
share a continuous collision ramp for smooth camera movement. The interior
is evicted beyond 30 metres and regenerated
identically on return. Partitions leave at least 20 cm around windows; entry
depths adjust either side of the preferred 2 metres to fit. See [runtime floorplans](FLOORPLANS.md) for the footprint
heuristic, room-size limits, storeys, collision, and multiplayer lifecycle.
On first load, 20% of eligible houses are selected for interior zombie encounters:
usually 1–3 wall/corner ambushers, preferably hidden behind opened doors, rarely
a complete group of 3–6 in a living room. A shared reserve of 10,000 extra hidden
actor slots is allocated when zombies are enabled and the map has doors. Survivors
inside an evicted house sleep until reentry; escaped zombies keep moving outdoors,
and kills never respawn. See [interior encounters](FLOORPLANS.md#interior-zombie-encounters)
for allocation, exhaustion and measured memory costs.
Upper floors form a stair area with independently rolled side walls, then
subdivide each living side independently into rooms with shared stair access
or the ground-floor split rule. Each further flight avoids the incoming opening
and landing; the uppermost floor has no upward ramp.
See [building generation](../README.md) for facade configuration and regeneration.

Exported door triangles must share a vertex index wherever their positions
coincide within a mesh. The generator verifies this after GLB export. The
loader uses the indices to separate doors and find each panel's lower edge.

Generated brown door panels have runtime Box3D bodies and vertical revolute
joints, sharing the simulation with zombie ragdolls. Their limits allow a
**0–110° outward swing**, selected from each facade's outward normal, plus
configurable inward flex against a spring-backed closed stop. A thin
4 cm box supplies contact geometry for the flat rendered panel; the collider
starts 10 cm above the highest lower boundary to clear the 8 cm foundation
and leave 2 cm above ground.
A static anchor holds the hinge. Panels weigh 25 kg and have angular damping.
When a hit pushes a closed panel inward, an angular spring set to 10 Hz with a 1.4
damping ratio resists stretching and releases on rebound. It acts only
on the reverse side of the closed position, so normally opened doors have no
automatic closer. Interior hinges use the mirrored stop for their inward swing.
Interaction controls apply forces to the point selected when a grab begins.

In [`doors.toml`](../doors.toml), `max_closed_flex_m = 0.02` sets the initial
elastic travel at the free edge to **2 cm**. Actual stretching beyond this
allowance can permanently lengthen the restraint, adding slack. Tensile hinge
load drives creep at up to **0.9 mm/s**, with a smooth load-dependent rate;
**5% of newly reached overstretch** also remains permanent after loading.
Unloading and rebound do not themselves add this loading contribution. Weak
loads within the elastic allowance and props preventing that movement cause no
damage. During a zombie strike's brief follow-through, measured free-edge
tension above **400 N** adds **0.065 mm per N·s** of excess load, capped at
1,500 N of excess and limited by actual overstretch. A rigid support can
therefore protect the restraint even against repeated blows.

At `break_flex_m = 0.05` (**5 cm of permanent allowance**, including the initial
elastic travel), the spring and closed-side stop release. A momentary 5 cm
deflection alone no longer releases it. The physical stop is a solver constraint,
so strong kinematic contacts can temporarily deflect farther than its nominal
limit. The attached hinge then allows a **±110° swing**; the panel stays rigid
and the hinge anchor stays fixed. The layer keeps a panel awake while its
material is creeping and restores normal sleeping when that flow stops.

Calibration uses 60 Hz fixed physics with four substeps. Allow roughly
**30–45 seconds** for a lone prepared attacker to get through an unblocked
exterior door. A packed crowd can cut that to **10–20 seconds**. A separate
constant **180 N** push near the free edge takes about **41 seconds** to
release the restraint. A barricade can keep blocking the swing long after
the restraint breaks. Entry depends on leverage, floor friction, room to
move the prop and how the attackers line up.

Set `break_flex_m = 0` to disable yielding and breaking; `max_closed_flex_m` then
sets the fixed reverse travel limit with the original 5 Hz return spring.
With both distances zero, the closed stop is rigid. Values must be finite and
nonnegative; enabled breaking must exceed the initial elastic allowance.
Each panel's width determines its angle; reverse travel before release is capped
at 90° when the distance exceeds the panel width.
Restart the viewer/server after editing. Packaged games load the file beside
the executable, and multiplayer clients must have the same file as their server.

`prepareDoorPanels(model)` separates batched door meshes at load time without
changing the GLB or requiring regeneration. It preserves the original node
transforms, materials and building LoD groups. An immutable visibility BVH
includes the panel's full horizontal sweep, so normal and scoped frustum
culling remain conservative when the panel moves. Far LoD walls still
approximate the building as closed.

`DoorLayer` owns the bodies in a shared `PhysicsWorld`. `activateNear(position,
radius)` uses a grid to instantiate local hinges (32 m by default); the app
calls it around the camera and ragdolls, including a 3 m radius around active
attacks. Other physics actors must call it around their positions before
stepping, with a radius covering their next movement. Activated exterior
doors retain their pose and can sleep as the camera leaves.
Streamed interior doors are removed with their floorplan. Their movement resets
on regeneration, but permanent stretch and release state survive for the session.
`applyForce(door, force, worldPoint)` and
`applyImpulse(door, impulse, worldPoint)` activate a chosen door directly.
Vectors use world coordinates, meters, newtons and newton-seconds. Reapply a
sustained force each physics step. Physics objects created in `PhysicsWorld::id()`
can push doors through ordinary contacts, with no door-specific hit handler.
The layer prepares springs before every shared fixed physics step and measures
strain immediately after solving; sleeping doors are skipped. Replicas receive
authoritative stretch and release state, including before local geometry streams in.

`DoorLayer::raycast` uses the spatial grid and current oriented panel boxes;
picking is read-only. It returns a stable door index and a body-local hit point.
`pointState` follows that point's world position and velocity as the hinge
rotates. `DoorInteraction` owns the door grab state independently
of GLFW. Its horizontal spring has stiffness 220 N/m, damping 35 N*s/m, and a
180 N force limit. Mouse travel moves the target by 4 mm/pixel, clamped to
1.5 m on each axis. The target also follows player displacement. Each update
integrates the force as a dt-scaled impulse, so input survives render frames
with zero or multiple fixed physics steps. The app updates this after walking;
the next shared physics step advances the panel.

`CollisionWorld(model, trunks, &doors)` borrows the door layer, which must outlive
the collision world. At construction it clips just the door rectangles from
matching v2 low-detail walls; the generated map stays unchanged. This avoids
importing the much larger window-cut facade meshes. Jambs and lintels remain
physical surfaces. The existing terrain continues underneath the empty building
shell and supplies indoor ground support; spawning still avoids interiors.
The loader requires version 2 for `building_detail` and `osm_building`
metadata. Regenerate maps that contain version 1 of either block.

Walking clearance uses Box3D's capsule-versus-box contact manifold and the
panel's live body position, rotation and thickness. A partly open panel blocks
only the space it occupies; a gap is usable when the capsule actually fits.
There is no open/closed flag or opening-angle threshold. Collision queries are
read-only and do not push or activate doors. Inactive panels use the same closed
box until physics activation. Spatial queries use conservative hinge-sweep
bounds, independently of camera visibility or scope LoD. Sight queries and the
collision overlay follow moving door geometry too.

Advance `PhysicsWorld::step(dt)` once per app frame, then call
`ZombieLayer::synchronizePhysics()` before updating walking, and
`Renderer::updateDoors(doors)` before drawing. Walking and rendering thus use
the same physics poses. `ZombieLayer::attachPhysics(world)` must run before the first ragdoll;
its standalone `update(dt)` continues to advance its own simulation for tests
and independent callers. Ragdoll and door owners destroy their bodies before
releasing the shared world. The rigid-body world contains doors, dynamic interior
boxes and the existing ragdoll ground boxes. Ragdoll fallback floors do not
collide with interior props. `PhysicsScene` lazily imports the BVH-selected town
triangles around props into Box3D, retaining actual terrain heights and clipped
doorways. It uploads each triangle once, with both collision sides, and expands
coverage as props travel. These imported mesh contacts apply to props;
doors retain their authored hinge limits without catching their finite collider
thickness on a flush wall jamb. Props still collide with live door bodies.
Mesh data stays alive through shape destruction.
Call `PhysicsScene::prepare(boxes)` before the shared physics step and
`Renderer::updateBoxes(boxes)` before drawing. Rendering shares one cube mesh
and uses an instanced draw per pass, with a BVH over current transformed bounds.
Sleeping bodies retain their cached render data until motion or spawning changes
the layer revision. Walking continues to query `CollisionWorld`, which borrows
the box layer through `setBoxes()`.

The controller uses fixed 120 Hz simulation and further divides large capsule
displacements. Iterative contact corrections stop motion into walls while
preserving movement along them. Ground normals guide walking on slopes up to
45°; steeper uphill contacts block climbing. A short ground snap keeps downhill
walking in contact with terrain. Leaving a larger drop enables falling, and
landing cancels downward velocity. The shared capsule step check climbs sharp
edges up to `FPSConfig::stepHeight` (0.30 m by default), or
`FPSConfig::highStepHeight` (0.45 m) while moving upright and forward.
It requires walkable support and body clearance. It is enabled only during grounded horizontal
movement, without granting an airborne step or a jump. A 0.30 m support snap
keeps the player on descending terrain and small drops.

If collision resolution fails and the previous position also overlaps
geometry, the controller first looks for support directly under the player,
including a newly loaded floor cutting through the body. It then tries nearby
ground with a clear path. As a last resort it can move the player through
an obstruction to a clear, supported position within 2 m. The whole body
must fit in its current stance. If no spot fits, the controller retries
on the next failed movement step. Standing still, pressing against a wall
or being surrounded by zombies alone won't trigger recovery.

The step limit is measured above the supporting slope at the ledge, so a
30 cm road lip remains traversable when the feet are still downhill from it.
The player attempts this step before edge collision correction can lift the
capsule off the ground. Both player and zombie checks retain ceiling, wall,
whole-body clearance and crowd constraints.

New roads default to 0.001 m above fitted terrain triangles. Legacy meshes can
retain terrain-ridge clearance corrections, so their configured offset is not
an exact bound on every rendered road-to-ground gap. Older maps generated with
a 0.25 m offset can have edges over 0.30 m. To lower only their roads without
regenerating the town, set `roads.offset_m` in `config.json`, then run:

```bash
.venv/bin/python tools/update_road_offset.py --from-offset .25 \
  --companion output/trees.instances.json \
  --companion output/poles.instances.json \
  --companion output/guardrails.glb --companion forest_patches.json
```

Supply the actual source offset and only companions present for that map.
The updater translates road leaf nodes in world Y, preserving all mesh buffers,
road footprints, terrain and buildings. It does not add terrain fitting or
remove legacy ridge corrections. It validates the candidate GLB and
unchanged terrain before publication, saves originals under
`output/road-offset-backups/`, and refreshes only companion fingerprints matching
the original map. Placements and companion geometry stay intact. A stale
companion fingerprint is rejected. New generations record the road offset so
accidentally repeating a patch with the old source offset is rejected too.

Important dimensions, speeds, gravity, jump strength, slope limit, contact skin,
ground snap, and simulation timestep live together in `FPSConfig` in
`src/fps_controller.hpp`. Change these defaults and rebuild to tune the controller.
Configured heights and eye height describe standing; `bodyHeight()` and
`eyeHeight()` return current dimensions. Reduced heights are clamped to fit the
capsule diameter and the configured eye inset for custom controller profiles.
The default contact skin is 0.002 m. On slopes the rounded capsule's bottom sits
slightly above the terrain height at its center, so eye height measured vertically
from that point can be slightly greater than 1.70 m.

**F10** overlays the player shape (green when grounded, red while airborne), nearby
collision geometry (amber), and ground contact normal (cyan). The window title
also reports whether the player is grounded.
Lines remain visible through rendered geometry. Switching back to free-fly with
the overlay enabled is useful for viewing the player shape from outside.
`shaders/debug.vert` and `shaders/debug.frag` provide the simple line shader.

Collision is static: animated or moving geometry does not update the BVH.
For arbitrary unnamed glTF geometry, closed surfaces within one draw can be
recognized as solid interiors for spawning. A solid split across unrelated
draws may only receive surface collision; named generated buildings are grouped
across their wall and roof draws.
The controller handles walking and [swimming](#wading-swimming-and-diving)
without a navigation system. Terrain gaps in the source geometry
remain gaps, and walking beyond the generated terrain causes falling. The
interactive viewer clamps frame time to 0.1 seconds after stalls; the standalone
controller also caps accumulated catch-up time at one second.

## Geometry, materials, and shaders

The loader reads binary `.glb` and JSON `.gltf` files, including their buffer and
image resources. It supports multiple meshes and primitives, scene-node
transforms, indexed and non-indexed triangles, triangle strips/fans, vertex
positions, normals, `TEXCOORD_0`, vertex colors, and sparse/interleaved accessors.
Missing normals are generated from the triangle geometry. Materials use base
color factors and PNG/JPEG base color textures where available; geometry without
a material has a shaded fallback color. Texture wrap/filter settings,
double-sided materials, alpha masks/blending, `KHR_materials_unlit`, and
`KHR_mesh_quantization` are supported. Missing or unsupported images produce a
warning and a color fallback.

`shaders/basic.vert` applies the model, view, and projection matrices.
`shaders/basic.frag` provides directional Lambert lighting, sky/ground ambient
illumination, and nearby sun shadows. These GLSL 330 files are read at startup,
so edit them and restart the viewer to experiment.
Use `--shader-dir /path/to/shaders` to load an alternate shader pair.
Shader errors print the source filename and compiler output. Model errors
include the input path. Debug builds print OpenGL debug messages when the
driver exposes the debug extension.

The main scene loader displays static geometry; idle skeletal animation is
provided by the separate zombie layer described above. The viewer does not
provide morph targets or full PBR lighting.
Normal/metallic/roughness maps and texture coordinate sets beyond
`TEXCOORD_0` are not rendered. Transparent primitives are sorted as whole
objects, so intersecting transparent surfaces can show sorting artifacts.
Non-triangle primitives are skipped with a warning. Unsupported required glTF
extensions (including Draco/meshopt compression and KTX2 textures) are reported
as errors. Large
scenes are loaded into memory as a whole; there is no streaming or level of
detail system. Very large absolute coordinates remain subject to floating
point precision limits.

## Lighting and shadows

Generated chain-link and railing fence masks retain their glTF alpha cutoff
up close. As the texture footprint grows, the viewer smoothly lowers the cutoff
to 0.2 for wire or 0.3 for railing, keeping thin features visible through mip
filtering. Denser patterns raise the floor above their averaged opacity so
relaxed filtering does not turn distant fences into solid sheets. Fence textures
also use up to 4× anisotropic filtering when available for views along the fence. The tuning
applies in both color and shadow passes, to existing maps without regeneration;
other material masks keep their original cutoff.

Run `./build/godollo_viewer output/godollo.glb --no-fences` to disable generated
fence panels and posts, their shadows, and their walking/perception collisions.
This runtime option works with existing maps and can be combined with other
comparison flags. Fences are enabled by default.

Lighting is tuned for FPS walking: one warm directional sun plus cool sky and
muted ground ambient light. Ambient illumination remains in shadow. Linear RGB
lighting is applied before the existing sRGB output encoding. The sun direction,
color/intensity, and ambient colors are set by `SunLighting` in
`src/sun_lighting.hpp` and can be changed through `Renderer::setLighting` for
fixed lighting. The application's day/night cycle supplies these settings through
`Renderer::setDayNightLighting`.

With the sky enabled, the OpenGL renderer adjusts the direct and ambient
light once per frame. Low sunlight warms exposed surfaces and deepens the
blue in the shade. Wall finishes pick up a warmer tint that fades to a
subtler one from 25 to 100 metres. An exponential curve compresses the
brightest channel above 0.67 in linear RGB. All three channels scale
together to preserve the hue.
Chain link, metal fences, bridge railings and guardrails use a cooler, darker
metal color, particularly at night. Their transparency and shadow masks
stay unchanged. Lit zombies and dogs pick up a little extra sky light along
their silhouettes. The renderer applies these effects during normal material
shading, before fog and eyesight adjustments, at every cosmetic detail level.
The [outdoor lighting measurements](benchmarks/outdoor-light-2026-12-27.md)
cover daylight and dusk with ambient occlusion off and on.
The [canopy and atmosphere measurements](benchmarks/canopy-light-2026-12-27.md)
compare the revised palette and separate the cost of tree shading.

### Day/night cycle

The viewer starts at noon and advances through a full day in 1200 simulation
seconds (20 minutes). The window title shows the game clock. Choose the starting
hour with `--time-of-day H` in `[0, 24)` and the duration of a full day with
`--day-length S` (at least one second). Use zero to freeze the selected hour:

```bash
./build/godollo_viewer output/godollo.glb --fps --time-of-day 17 --day-length 600
./build/godollo_viewer output/godollo.glb --fps --time-of-day 17.7 --day-length 0
./build/godollo_viewer output/godollo.glb --fps --time-of-day 0 --day-length 0
```

The stylized sun rises in the east at 06:00, passes to the south at noon, and
sets in the west at 18:00. It is an artistic cycle, not a date/location-based
solar calculation. Sun color, sky and ground ambient light, unlit tree colors,
sky/fog color, beam exposure, and rain lighting blend smoothly.
The cycle uses the same clamped simulation time as physics and remains independent
of `--animation-time`; freeze the day separately for repeatable captures.

Shadows follow the moving sun using the existing local depth map and caster
pass each frame. Direct sunlight fades smoothly from full strength at 12 degrees
to zero at 4 degrees above the horizon; twilight ambient light remains. This
reduces visible artifacts from long shadows without expanding the fixed caster
volume. Very tall or distant casters can still exceed that volume. At zero
sunlight the renderer skips the pass and disables shadow sampling. Both resume
when the sun rises or a cloud moves away. The cycle reuses the same shadow map.
The simulation clock and midnight scheduling are in `src/day_night_clock.hpp/.cpp`;
the solar cycle is in `src/day_night.hpp/.cpp`. The same session clock
wakes [upstairs interior zombies](FLOORPLANS.md#interior-zombie-encounters) at midnight.

### Moonlight and dark adaptation

The viewer and multiplayer client use the visible moon phase to light the
landscape. As twilight fades, a clear full moon adds cool ambient light to
surfaces, foliage and the distant haze. The new moon leaves the base night
palette intact. Clouds crossing the moon reduce its contribution. Full overcast
retains 10% of the clear-sky moonlight before mist. Dense canopy can block up
to 88% of the remaining moonlight on foliage and lit surfaces. Base night light,
dark adaptation and local lights stay independent of canopy cover. The moon
casts no directional light or shadows.

Each local player gradually sees more in the dark. With the flashlight off,
the eyes recover about 95% of the available sensitivity in 25 seconds. A
flashlight or a burning torch in hand reduces sensitivity over about two
seconds. Lightning and nearby grenade flashes can briefly reduce it further.
Daylight resets adaptation. The effect leaves the HUD and light sources alone.

`src/night_lighting.hpp/.cpp` adjusts the existing ambient colors once per view.
It uses the clock, weather and local light state without sampling the screen.
Freezing the world clock keeps the moon fixed while the eyes still adapt.
For repeatable captures use `--fixed-step` and the same frame count.

### Sky

In the viewer and multiplayer client, white cloud highlights stand out against
a deeper blue sky at midday. Low sunlight warms the horizon and lights the cloud
edges peach and amber. At sunset this light lingers above the cool ground haze,
then fades to indigo as the sun drops below the horizon. At night, unlit tree
crowns darken enough to stand out against the haze.

The sun follows the light direction. The moon follows the opposite path.
It wanes from full to new and waxes back to full over eight game nights.
The phase advances at noon, keeping the same shape and glow across midnight.
Fixed night keeps a full moon. Stars fade in as the sun drops below the
horizon. In the viewer, `--no-sky` restores the flat fog background and
disables the sky-dependent palette and haze adjustments. The clock and
directional light still run.

The clear sky gradient already includes fair-weather scattering. Each disc
uses the same fog attenuation as its glow, keeping a low sun bright in clear
air. At night or in dense mist the full optical depth applies. Clouds and
stars also fade along each sightline. Looking toward the horizon sends the
view through more mist than looking straight up.
Use `--no-ground-fog --no-haze` for the same cloud cover without attenuation.

During a sunshower, look opposite the low sun for a rainbow. The arc
softens in the horizon haze and disappears as the rain stops or the sky
becomes fully overcast. Buildings, trees and terrain hide it. The sky pass
adds one narrow triangle strip only while rain and sunlight overlap and
the bow can rise above the horizon.

To see the first storm clearing, face east from an open spot in this
frozen late-afternoon view. The constant `--rain` override keeps the sky
fully overcast, so leave it off.

```bash
./build/godollo_viewer output/godollo.glb --fps --time-of-day 17 --day-length 0 --animation-time 158
```

The renderer interpolates the gradient and glow across a 96 × 54 grid. It
draws the sun or moon on a small quad and batches the stars into one point
draw on clear nights. Rotation and zoom affect the sky, but walking does not
move it relative to the horizon. All sky draws test for untouched depth and
leave it unchanged. The optional [distant cache](DISTANT_SCENE_CACHE.md)
composites its opaque silhouettes over the live sky before glass and rain.

The forecast brings in two cloud layers. Use `--clouds` to keep them visible.
The lower banks and higher wisps drift at different speeds, take on warm
colors at dawn and dusk, and can hide the sun, moon and stars. Rain brings
a denser gray sky that brightens with lightning. The viewer's `--no-sky`
also disables clouds. To freeze the cloud pattern for a comparison, use
`--animation-time` with the same value in each run.

```bash
./build/godollo_viewer output/godollo.glb --clouds --time-of-day 17.35 --animation-time 0
./build/godollo_viewer output/godollo.glb --clouds --rain --night --animation-time 8
```

With `--no-weather` and no explicit `--clouds`, the renderer skips the cloud
program and seamless 512 × 512 texture. Both layers share one extra draw
in the sky pass when visible. Cost grows with the number of exposed sky pixels.

The lighting code samples the same drifting layers at 13 points across the
sun or moon disc, even when it is off screen. This needs no GPU readback.
Partial cover reduces direct sunlight and shadow contrast across the scene.
An opaque bank or full overcast removes direct sunlight, leaving diffuse
light and [canopy shade](FORESTS.md). The cloud factor is shared across the
map, so a passing cloud changes the whole scene together.

### Local sun shadows

One depth map follows the camera, with a default size of 3072 × 3072.
Choose 1024, 2048 or 3072 in **Graphics → Sun shadow resolution**.
The viewer also accepts `--sun-shadow-resolution N` to override the saved size
with 256–8192 pixels per side, subject to the GPU texture-size limit.
Flashlight shadows keep their separate 1024 × 1024 target. Sun shadows fade smoothly between
90 and 120 meters from the eyes; ordinary shading continues beyond that range.
Coverage is independent of view direction and zoom. The light-space origin is
snapped to texels to reduce swimming during movement; four filtered depth
comparisons soften edges, with slope-aware bias to reduce self-shadow artifacts.
The texel-snapping grid and depth-comparison footprint follow the selected map
resolution. Halving each dimension reduces map pixels/storage to one quarter;
caster geometry and world-space coverage stay the same. Boundary caster
selection can shift slightly because the light-space snapping grid changes.
This is a local shadow map, with no cascades for distant overview cameras.

OpenGL and the experimental Vulkan viewer bound possible receivers by the
view cone out to 120 m. A rectangle bounds the spatial query and scissor.
With at least 128 selected tree or shrub instances and a map of at least
2048², a 16-sided polygon also limits depth writes inside that rectangle.
The map starts at near depth outside the polygon so the GPU can reject
foliage there before testing texture alpha. Three texels of margin protect
the filter taps. GPU-only tree selection uses the rectangle without a count
readback. `--no-sun-receiver-culling` restores the full light volume.

In OpenGL, opaque terrain uses a depth-only shader for sun shadows whenever
the old forest distance cutoff is inactive. It draws the original triangles
with the same slope bias. Restricted views retain per-fragment range clipping.
See [measurements and alternative methods](benchmarks/sun-shadow-3072-2026-12-27.md).

Opaque and alpha-masked town geometry, zombies, and tree cards cast shadows.
The town BVH queries the light volume separately from camera visibility, including upstream
casters outside the view. Zombie casters are filtered by conservative animated
or live-skin bounds and remain instanced by asset/primitive. Both passes share
the same baked animation and live walking/ragdoll skinning. Transparent blended
surfaces do not cast shadows. Tree casters use the existing tree spatial index
to query the light volume independently of camera visibility, then batch
instances by asset and card. Their opaque texels write shadow depth and their
transparent texels are discarded. Instance matrices and asset-node transforms
compose identically in both passes, including reflection and shear. The color
pass uploads its own instance population and retains its visibility statistics.
Tree impostors stay unlit and do not receive sun shadow maps. Their separate
static canopy-cover shading uses no shadow map and leaves flashlight illumination
unchanged. Other unlit materials bypass sun/ambient shading. All visible
materials receive haze and ground fog.
The crossed photo cards produce approximate canopy shadows, rather than the
silhouette of a full 3D tree. No extra shadow map or separate pass is added.

Compare the same FPS view with shadows disabled:

```bash
./build/godollo_viewer output/godollo.glb --fps --no-shadows
./build/godollo_viewer output/godollo.glb --fps --no-tree-shadows
```

Asynchronous GPU timing includes the shadow and color passes and excludes
presentation and VSync. `--no-town-culling` changes color-pass culling only.
Each shadow pass still selects [town chunks](#town-visibility) within its light volume.

## Night mode and flashlight

### Fixed night mode

Enable fixed night mode explicitly at launch:

```bash
./build/godollo_viewer output/godollo.glb --fps --night
```

Without `--night`, the viewer follows the day/night cycle. `--night` fixes
the time at midnight under a full moon and cannot be combined with
`--time-of-day` or `--day-length`. It disables sunlight and its shadow pass.
[Moonlight and dark adaptation](#moonlight-and-dark-adaptation) still respond
to weather and local light. Fog density, height and start distances keep
their current settings. `--no-haze` and `--no-ground-fog` still work.

### Flashlights and headlights throughout the day

Both lights work outdoors and inside buildings at any hour. A beam is
easier to see on a shaded wall than in direct sun. The same exposure
applies everywhere, blending from one eighth of nighttime strength in
full daylight to full strength at night.

A warm flashlight is held 25 cm right, 15 cm below, and 10 cm ahead of the
camera eyes. It follows mouse look and walking and aims at the reticle's
ten-meter target. The small offset makes cast shadows visible beside objects.
Its bright core extends 12 degrees from the viewing axis, fading to zero at
22 degrees. Brightness decreases with distance and fades out completely at
40 meters. It illuminates terrain, buildings, zombies, and visible tree texels.
Tree cards retain their alpha masks and bypass normal-based shading, but receive
night dimming and the flashlight's cone/distance attenuation.

Press **L** to toggle the flashlight in either control mode. It starts enabled
and keeps its setting through the day/night cycle. Turning it off removes the
beam, its optional shadows and its illumination of rain and dust. Weapon muzzle
flashes and the night palette are independent.
**End** frames the whole scene and **Tab** toggles mouse capture.

Flashlight shadows are disabled by default. Enable them with
`--flashlight-shadows`, for example:

```bash
./build/godollo_viewer output/godollo.glb --fps --night --flashlight-shadows
```

They use one 1024×1024 perspective depth map, with a 5 cm near
plane and 25 m coverage. Shadows fade out between 20 and 25 m; illumination
still reaches 40 m. The renderer allocates the map on first use and draws it
at any hour while the local beam and its shadows are enabled. Its cone is
independent of scope zoom. Town, tree, forest, and zombie casters are culled against this light volume
independently of the camera, so offscreen objects can still cast onto visible
surfaces. Nearby building details and moving doors cast their actual silhouettes.
Alpha-mask holes remain open. Blended glass does not cast. Tree/photo-card
shadows are approximate.

The flashlight has its own [continuous frustum cache](benchmarks/frustum-reuse-2026-12-21.md)
for the town's static bounds. Each branch has a safe motion limit. Turning
or moving past that limit triggers a fresh test. The renderer still selects
building details at the current light position, draws doors at their current
angles and checks moving actors separately.

In furnished interiors the forward renderer estimates how much of the
screen nearby items cover, counting overlapping faces. With active lighting
and at least one screen of estimated coverage, it draws the solid item parts
into camera depth first so hidden surfaces can skip lighting. Both draws
use the same current transforms and instance buffers. This also works with
shadows disabled.

The color pass applies four filtered depth comparisons only to surfaces inside
the beam and shadow range. This shadows the flashlight contribution, including
on unlit tree cards, while preserving ambient and sunlight. Zombies use the
original mesh inside 12 m and the first mesh LoD beyond that, preserving the
camera's animation pose where visible. Camera, sun, and flashlight share one
persistent ragdoll palette cache; settled palettes do not upload again.

Use `--no-flashlight-shadows` for a direct cost comparison. `--no-shadows`
disables sunlight and flashlight shadows. `--no-tree-shadows` and `--no-zombie-shadows`
disable their respective casters for both lights. The asynchronous GPU timer
includes this extra pass. Its cost depends on nearby geometry and caster density.
Terrain and road chunks are culled against the cone.
Rain streaks follow the same offset light but do not sample the shadow map.
The viewer and multiplayer client show sparse dust in the local flashlight
beam. The GPU drifts 3,072 candidate motes in a 10 m cube and fades them
out by 5 m. The cone follows the offset light and the scene depth buffer
hides motes behind opaque surfaces. This works independently of rain.
Switching the beam off or driving skips the effect entirely.
Use `--no-flashlight-dust` in the viewer to disable it. The renderer creates
the shader on first use and does no per-particle simulation on the CPU.
Night colors, cone angles, ranges, and shadow resolution are configured in
`src/night_lighting.hpp`; the held-light pose is in `src/flashlight.cpp`.

## Changing weather

Changing weather is on by default in the viewer and multiplayer client
outside the enclosed arena. Use `--no-weather` to disable the forecast.
`--weather` explicitly enables it. The opening front starts clear, builds
wind and clouds, turns into a thunderstorm, then leaves low mist. Later
fronts vary in length and can bring light showers, storms, a dry breeze,
overcast skies or still mist. Add `--no-lightning` to suppress flashes, bolts and thunder.

```bash
./build/godollo_viewer output/godollo.glb --fps
./build/godollo_viewer output/godollo.glb --fps --no-lightning --animation-time 115
./build/godollo_viewer output/godollo.glb --fps --no-weather
```

The forecast uses four-minute intervals of elapsed simulation time, independent
of day length and starting hour. Sleep advances the forecast. In the viewer,
`--animation-time` freezes it alongside the other effects. Try 0, 60, 115,
180 and 230 seconds to compare clear sky, gathering clouds, heavy rain, mist
and clearing. The clock still controls daylight.

As wind rises, trees bend and loose leaves and paper tumble. Heavy cloud
dims sunlight. Rain changes the number of drops and splashes, the sheen
of wet roads, puddles, tire spray and [rain volume](AUDIO.md#indoor-rain).
The fog keeps the map's original height. These effects have no gameplay or
network state. Clients sample the same forecast at the same session time.

Use `--rain`, `--clouds`, `--tree-wind`, `--wind-debris` or `--fog-patches`
to keep individual effects on. These overrides also work with `--no-weather`.
Existing opt-outs such as `--no-puddles` and `--no-tire-spray` still apply.
The renderer prepares the optional shaders and textures at load time. When
rain stops, it skips rain particles and releases the rain audio stream.
Wet road shading continues as the roads dry. Puddles can still refresh the
roof map when the camera moves. Once dry, roads use their original shaders
and rain surface queries stop.

## Rain

Rain comes and goes with the forecast. Use `--rain` for constant rain.
Add `--no-weather` to disable the rest of the forecast.

```bash
./build/godollo_viewer output/godollo.glb --fps --rain
./build/godollo_viewer output/godollo.glb --fps --night --rain
```

Rain mutes the sky and hides the sun, moon and stars. Occasional lightning
brightens the sky, fog, ambient light and unlit scenery together. Use
`--rain --no-lightning` for constant rain without lightning or thunder.
The ambient flash also reaches interiors. [Thunder](AUDIO.md#thunder) follows
each strike after 1–6 seconds. Nearby strikes crack sharply and distant ones
rumble more quietly. Buildings muffle the sound.

Each strike picks a bearing near the camera's initial heading and draws a
jagged white channel with a blue halo and tapering forks. A dimmer return
stroke retraces the same path 200 ms later, even if the camera turns.
The bolt fades into the haze and ground fog. Terrain, buildings and trees
hide it wherever they cover the sky. There is no physical impact point.

Rain owns the bolt shader and buffer. The viewer generates and uploads the
path once per strike and issues one instanced draw per visible stroke frame.
There is no bolt draw between strokes, no extra shadow map and no lightning
timer or geometry generation in dry weather.

Each flash rises over 80 ms and fades over 520 ms. The first peaks at eight
seconds, with subsequent peaks spaced irregularly around 18 seconds apart.
For repeatable comparisons use `--night --rain --animation-time 8` for the
peak or `--animation-time 8.2` for the return stroke. Add `--no-lightning`
for the same raindrops without the flash, bolt or thunder.

One instanced draw renders 3,000 soft translucent streaks, each made of two
triangles. A static seed buffer is uploaded once; the vertex shader makes them
fall at roughly 10 m/s with light wind. They recycle through a 36 × 16 × 36 meter
volume around the camera, staying fixed in world space between recycling events.
The volume edges and closest drops fade out. Streaks face the camera and shorten
when looking along their falling direction.

Rain draws after the scene with depth testing, additive blending, and no depth
writes. Buildings and opaque tree texels hide rain behind them; alpha-mask holes
remain open. Rain does not cast shadows or collide with surfaces.
`--animation-time` freezes rain as well as character animation for repeatable captures.

Car headlights and handheld flashlights brighten falling
streaks, roof drips, ground splashes and tire spray. The beams follow the same positions,
directions and falloff as the scene lights. The local flashlight switches
off in a vehicle. Rain lighting uses up to two cars' headlight beams, giving
the occupied car priority, and up to two other players' flashlights in
[multiplayer](../multiplayer/README.md). The player's own flashlight has
a separate slot. Nearby sources are selected by distance to the camera and
fade out from 24 to 30 m. This cutoff only affects rain.

All three particle draws share one light list. Rain lighting adds no draw
calls or shadow maps. A visible drop can still appear lit when a wall
blocks the beam. Dry frames skip rain lighting. With no active beams, the
renderer skips light selection and uploads only a zero beam count.

Rain remains visible through windows and open doors. The vertex shader skips
streaks below nearby roofs and other fixed building exteriors, including balcony
slabs. The shelter pass uses the actual meshes, so open courtyards still get
rain. It works with shadows and roof batching switched off. Trees, vehicles
and moving objects do not provide overhead shelter. The [rain sound](AUDIO.md#indoor-rain)
becomes quieter and muffled when the camera enters a building.

Rain darkens asphalt and adds a sheen that picks up the horizon color at
shallow angles, including during lightning. The viewer uses the existing
road draw with a wet shader for `roads_asphalt` and `roads_procedural_asphalt`.
The basic sheen applies to all asphalt, including under cover. Other materials
keep their usual shading. Use `--no-wet-asphalt` to disable wet roads and puddles.

On exposed, nearly level asphalt, irregular puddles reflect the sky color.
Expanding rings appear at staggered intervals and fade as they spread.
When rain stops, the rings stop and the puddles shrink in place while the
sheen fades. Drying takes about 47 seconds of simulation time after the
opening storm and varies with the length of later showers. Puddles fade
from 12 to 18 m and use the existing road draw and roof map. They approximate
sky reflections without a scene reflection pass or water simulation.
Use `--no-puddles` to keep just the underlying wet sheen.

Tires throw mist and droplets opposite the direction of travel, including
in reverse. Spray starts above 2 m/s, reaches full strength at 15 m/s and
fades from 12 to 16 m from the camera. One instanced draw covers up to four
nearby moving cars from the visible list, with 48 particles per wheel.
The ground and roof map suppresses spray from airborne or sheltered tires.
The short trail follows current velocity, so it straightens immediately when
a car turns. Use `--no-tire-spray` to switch it off independently.

Up to 512 small splashes animate on exposed terrain and roads within 10 m.
They sample ground heights independently of the visible streaks. Each splash
stays at a fixed world point for its short lifetime. Roofs suppress splashes
beneath them. The viewer reuses the streak seed buffer and submits the
splashes as one additional draw. Use `--no-rain-splashes` to disable them.

During rain, water drips from nearby roof edges. One instanced draw samples
the existing height map for drops of at least 1.5 m, then places falling
streaks just outside the edge. Runoff fades from 8 to 11 m and stops with
the rain. The renderer skips this draw when the map has no building candidates.
Use `--no-roof-runoff` to disable it independently.

The first rainy or puddled frame draws the highest exterior surface and ground into
separate 16-bit channels of a 256 × 256 texture covering 48 × 48 m (256 KiB).
With splashes, tire spray and runoff off, the renderer skips ground draws and
stores only shelter heights (128 KiB). Both channels share one spatial query
and refresh when the eye moves over 5 m from the map center on any axis. Large
terrain and road meshes use their existing chunk indexes. Four neighboring
samples give roof edges a safety margin of about one texel (19 cm).
With `--no-weather` and no explicit `--rain`, the renderer skips wet shader
compilation, height map allocation, surface queries and rain draws.

See `src/rain_renderer.hpp` for particle counts, `shaders/rain.vert` for
streak motion, `shaders/roof_runoff.vert` for eaves, `shaders/rain_splash.vert` for ground impacts,
`shaders/tire_spray.vert` for wheel spray and `shaders/basic.frag` for puddles.

## Atmospheric haze

Distance haze starts 30 meters from the camera. Its clear-weather density is
0.0008 per meter. Rain and mist increase that density. The renderer first
combines the optical depth of the distance haze and ground mist. In daylight
it reduces their effect close to the camera and gradually brightens the air
between 55 and 220 meters. Clear daylight retains some distant surface
color even at high optical depth. At dusk, the air turns bluer and scatters
more light. Overcast weather, mist and full night gradually restore the
local fog color and opacity.
Submerged cameras keep their separate water absorption profile.

For sky rays, the renderer approximates distance
haze with a 60 m vertical column and caps the slanted path at 1 km. This
keeps the overhead sky visible even though the sky has no finite distance.
The existing sky shaders combine that haze with the ground fog between the
camera and the top of the layer, with no extra draw or texture lookup.

Haze runs in the existing color shader after material lighting and before sRGB
encoding. It preserves alpha masks, blended-material alpha, and depth writes;
the shadow pass bypasses it. There are no extra textures or render passes, and
the reticle and collision overlay remain clear. Haze does not change draw
distance or visibility culling. Distance haze is uniform and independent of
the height-dependent ground fog below; neither uses volumetric lighting or
light shafts.

`src/atmosphere.hpp` defines the linear RGB color, clear foreground distance,
and density; `Renderer::setAtmosphere` can customize them. Compare the same view
with haze disabled (the daylight sky color remains):

```bash
./build/godollo_viewer output/godollo.glb --fps --no-haze
```

## Analytical ground fog

A ground mist layer is also enabled by default. Its base is anchored
once to the player's feet at the first entry into walking mode. The anchor uses
the runtime Y-up meter frame and does not follow later movement, hills, or jumps.
Before entering walking mode, the base is world Y=0, the map's recorded datum.

With `--no-weather`, density is 0.048 per meter at and below the base.
The forecast scales that density to 16% in clear weather and raises it
during rain and mist. Density decreases linearly to zero over 18 meters
of height. Mist starts at the eyes by default. A positive
`GroundFog::startDistance` in `src/atmosphere.hpp` adds a clear foreground in meters.
The color shader integrates this profile along the eye-to-surface ray beyond
that clear foreground. It handles horizontal rays without division by a tiny
height difference and includes mist crossed while looking into or out of the
layer, even if the visible surface itself is above it.

The integrated optical depth adds to distance haze, sharing its color and one
final transmission calculation in linear RGB. There is no ray marching, extra
texture, render pass, or lighting/shadow interaction. Terrain, buildings, tree
cards, and animated zombies receive mist while retaining their material alpha
and depth behavior. Opaque geometry naturally limits the ray to its visible
surface. The reticle, debug overlay, and shadow map remain unaffected.

This is one horizontal layer, so it pools in lower terrain and clears over
higher terrain rather than following every hill. It has no wisps, local fog
banks, indoor exclusion, or weather simulation. `GroundFog` in
`src/atmosphere.hpp` defines its base height, layer height, density, and clear
distance; `Renderer::setAtmosphere` can customize them.

Disable just the mist, or both atmospheric effects, for comparisons:

```bash
./build/godollo_viewer output/godollo.glb --fps --no-ground-fog
./build/godollo_viewer output/godollo.glb --fps --no-ground-fog --no-haze
```

## Wind-blown leaves and debris

Use `--wind-debris` in the viewer or multiplayer client to send dry leaves and
scraps of paper tumbling across nearby roads and terrain. They follow the
same gusts as the trees. The forecast raises debris in windy spells and
reduces it as rain builds. The explicit switch keeps debris on independently
of `--tree-wind` and rain.

```bash
./build/godollo_viewer output/godollo.glb --fps --tree-wind --wind-debris
```

A rolling 11 × 11 grid caches short paths in 4.5 m cells. Only newly entered
cells need ground queries. Each path samples five points and skips missing
ground, steep slopes and building interiors. Pieces can still clip small
obstacles or uneven ground between samples. They have no gameplay physics.

One instanced draw animates the pieces and their soft contact shadows.
They fade from 11 to 18 m. Use `--animation-time` to freeze the motion.
When disabled, the renderer loads no debris shaders, allocates no debris
buffers or grid, and skips placement, animation and drawing.

## Localized fog patches

Use `--fog-patches` in the viewer or multiplayer client for wisps that drift
near the ground. The forecast brings them in during misty spells. The switch
keeps them on independently of haze, rain and the analytical fog layer. To see the wisps clearly in dense fog,
try disabling the analytical layer for comparison.

```bash
./build/godollo_viewer output/godollo.glb --fps --tree-wind --fog-patches --no-ground-fog
```

A rolling 9 × 9 grid samples the terrain and roads in 18 m cells. Crossing
a cell boundary refreshes only newly entered cells. Patch centers avoid
buildings. Each wisp is a translucent, depth-tested card with soft edges
that can extend through openings and intersect slopes. The effect fades
near the camera, beyond 48 m (fully gone at 72 m), and from high above.
One instanced draw animates the whole group. When disabled, the renderer
allocates no patch resources and skips terrain queries, updates and draws.

## Verification and diagnostics

See [standard benchmarks](BENCHMARKS.md) for tracked source, reproducible commands,
timing reports and the required 100,000-zombie open-area rendering case.

The window title updates about once per second with
`FPS | GPU <average> ms | CPU render <average> ms | CPU sim <average> ms`.
FPS uses the actual frame
interval, including any VSync wait. GPU time uses asynchronous
`GL_TIME_ELAPSED` queries for the scene, enabled collision overlay, scene upscaling,
and GUI; CPU render time measures time spent submitting those draws, including driver
overhead and stalls. Both render timings exclude events, physics updates,
scene-target resize, the final presentation blit, and the buffer swap/VSync wait.
`CPU sim` measures the simulation portion before renderer preparation; it includes
zombie AI, player/camera updates, door activation and physics. Add `--profile` to
print those timings plus zombie behavior and preparation times. Preparation
includes renderer instance/bounds updates, resize and collision-overlay assembly;
it is outside both the simulation and render measurements. A low CPU render time
alone therefore does not establish that the whole frame is inexpensive. Flying
through a large crowd can accumulate active pursuers whose simulation continues
even after camera distance culling hides them or the camera returns to FPS mode.
GPU results can lag and show `pending` or `unavailable` as appropriate. Compare
CPU and GPU timings separately: their work overlaps, so the times cannot be
added. Timing appears automatically in the title without additional console
output or command-line options.

Run the viewer checks:

```bash
ctest --test-dir build --output-on-failure
```

The CPU-only [frustum visibility benchmark](VISIBILITY_BENCHMARK.md) compares
fixed plane order with temporal plane hints across synthetic scenes and a loaded
map. It also covers the horizontal range limit used inside old forests.

`viewer_melee` checks guard symmetry and locking, anatomy scaling, physical punch
extension, shoulder follow-through and fist drop, hip rotation,
forward/sideways bend resistance with compliant twist,
recovery on extension/contact, self-contact suppression,
wall blocking, and contact against the published animated mesh. It also checks
three-times-slower continuous recovery and that idle/returning arms cannot
stagger a zombie, including while the opposite arm punches.
`viewer_melee_timing` replays both hands while stationary, running forward or
backward, and strafing across 30/60/120/144 Hz and irregular render intervals.
It checks matching physical poses and contact steps, clicks between solves,
and camera/body interpolation through equipment changes and teleports.
`viewer_zombie_bone_collision` checks weighted triangle ownership, two-sided
contacts, scale/reflection, animated and ragdoll bone placement, immutable shared
meshes, repeat punch impacts, and cleanup/reuse after unequipping or removal.
`viewer_zombie_ragdoll` also checks recovery toward a captured bent pose,
torso lean and recovery after impact, planted feet under gravity and impacts,
and anchor translation and cleanup.
`viewer_zombie_knockdown` checks balance, prop contacts, recovery beside a
wall, blocked and interrupted rises, injury retention and pursuit. Pass one
or more zombie GLBs to `./build/test_zombie_knockdown` to exercise the
authored skeletons.
`viewer_vehicle_zombie_collision` checks slow pushes, nonlethal impacts, the 5 m/s transition,
normal-driving knockdowns, swept and scaled/rotated contacts, shielding by walls,
spatial publication, parked fleets, and normal scenario movement without native
living-zombie bodies.
`viewer_weapon_overlay` captures the guard, punch, recovery, and whole box body and checks
scene-depth occlusion alongside the firearm silhouettes and GL state restoration.

`viewer_day_night` checks clock wrapping/freezing, east-to-west sun movement,
day/night endpoints, horizon light fading, continuity across the full day and
the lightning pulse. `viewer_sky_renderer` checks the gradient, sun and moon
positions, all eight moon phases, stable stars, cloud drift and occlusion, rainbow placement and
color order, depth preservation, bolt appearance and placement, idle draw
counts and the flat fallback.
`viewer_sun_lighting` checks local receiver coverage, upstream caster coverage,
and texel stability without a GPU. `viewer_shadow_renderer` checks offscreen
casters, tree alpha-mask holes and mirrored/sheared node composition, separate
tree shadow/color populations and statistics, ambient illumination, unlit
materials, distance fading, animation/live-skin shadow poses, target resizing, and GL state on an
accessible OpenGL display; it skips when no display/context is available.

`viewer_atmosphere_renderer` checks clear foregrounds, increasing haze and sky
convergence across scene/tree/zombie draws, alpha-mask holes, blended alpha,
linear color blending, the disable options, and empty-sky screenshot detection.
Ground fog checks cover layer crossings, horizontal rays, translated world
heights, clear air above the layer, and comparison with independent numerical
ray integration. Night checks cover scene/tree/zombie dimming, dark fog,
flashlight cone edges, camera tracking, range cutoff, and daylight restoration.
`viewer_flashlight` checks the held-light pose, zoom independence, and bounded
cone without a GPU. `viewer_shadow_renderer` also checks flashlight shadows
from opaque/alpha-mask geometry, moving doors, trees, and live ragdolls,
including palette sharing during twilight, fade/cutoff, and restored GL state.
It compares an unobstructed wall several kilometres from the map origin with
flashlight shadows on and off, and checks daylight shadows and remote beams
at noon. `viewer_vehicle_renderer`
compares a shaded wall at noon with both lights off, the flashlight on and
headlights on, including a check with the surface buffer enabled. It
also checks empty cars, continuous coverage ahead of the bumper,
overlapping beams, both adaptive and fixed headlight ranges, the 2 m brake and
reverse light limit, switching cars and disabling vehicle lighting.
For synthetic flashlight captures, run
`./build/test_shadow_renderer build/flashlight-check`; it writes `.on.ppm` and
`.off.ppm` comparisons.
Rendering tests skip without an accessible OpenGL display/context.
Geometry/palette and shadow regressions disable atmospheric effects to isolate
their expected colors.

`viewer_fence_renderer` compares wire and railing visibility at 20 and 30 metres,
including oblique views, with fog disabled. It checks the magnified mask, gate
gaps, depth writes, and sparse distant coverage, and skips without a display.

Town camera draws, including glass and moving door panels, use variants
of `basic.vert`/`basic.frag` compiled during renderer construction with
`TOWN_GEOMETRY=1` and `ZOMBIE_WOUNDS=0`. They omit animation, skinning, wounds,
instancing, billboards and canopy varyings. Materials, lighting, fog, forest-range
clipping and depth conventions remain shared. Each program owns its uniform
locations and values. Switching programs invalidates the material cache. Vegetation,
animated actors, props and shadow casters retain their existing programs.
The distant scenery cache uses the town and eligible terrain variants for
its capture and restores the full variant before vegetation. The live pass
can also use a [daylight building shader](DISTANT_SCENE_CACHE.md#live-terrain-and-buildings).
The [master integration report](benchmarks/town-batch-master-port-2026-11-02.txt)
compares the combined changes with the cache both enabled and disabled.
`viewer_building_renderer` also checks glass-only scenes while changing lighting
and depth targets, alongside door movement, textures and opaque/glass ordering.

`viewer_rain_renderer` checks animated streaks, repeatable frozen time,
headlight and flashlight illumination, nearby light limits, opaque depth
occlusion, shelter under offscreen roofs, rain above and beside a roof,
cache reuse, dry-frame geometry submissions, roof runoff, drying asphalt,
shrinking puddles, splash shelter and animation, flashlight dust and GL state
restoration. It requires an accessible OpenGL display/context and
skips when one is unavailable.

The `viewer_zombie_renderer` regression checks mixed idle/walk/run clips, clip
wrap interpolation, camera culling and reentry, frustum-crossing animated bounds,
shared group culling, cell crossings, unchanged-group reuse, and pose/removal updates,
retained and deferred ragdoll palettes, offscreen shadow casters, GPU storage
growth, dirty-range coalescing, slot reuse, and characters with multiple
primitives through the actual shader. It requires
an accessible OpenGL display and reports a skip when none is available. The
remaining checks run without a display.

`viewer_zombie_animation_buffer` checks half encodings, source preservation,
fallback and conservative rounded bounds without a GPU. The rendering regression
also checks rounded camera/sun bounds, FP32 fallback and full-precision live palettes.
Animation-only cache updates are tested through camera-only reentry and layer
replacement. `viewer_animated_model` checks shared timing against literal frame-bit
goldens, including a shared base that rounds to the frame count before phase wrapping.

`viewer_zombie_crowd` checks swept contacts, sliding, opposing movers, separate
floors, inactive blockers, ragdoll release, grid updates, cached empty cells,
bucket lifetimes across rehash, copy and movement,
stable movement priority, and conservative overload handling. Two replays of a
straight pursuit queue verify lateral spreading toward several attack positions,
unchanged speed, repeatability and continuous body clearance; steering also checks
floor filtering, removal, bounded work and no added visibility rays. Two replays of a
converging 10,000-body crowd check identical positions, bounded neighbor work,
and final torso separation using an independent sweep-and-prune check. Reported
elapsed time is diagnostic, with no machine-dependent timing assertion.

`viewer_zombie_doorway` starts six pursuers two abreast outside a fully open
door and checks passage through both swing directions and rotated apertures,
deterministic pool-order replays, speed/body/wall clearance, unchanged target
memory, and zero extra sight rays. It also covers reservation expiry/removal,
stalled winners, closing panels, separate floors, narrow openings, original-goal
arrival, grid-cell relocation and independent copied reservations.

`viewer_zombie_movement` covers thin walls from both sides, sliding/corners,
transformed scene nodes, mapped pole geometry, fence entrances/toggles, low
guardrails, trunks, closed/open/rotated doors, read-only box collision, blocked
behavior and animation, and asset normalization. A 1,000-zombie wall convergence
fixture verifies deterministic replays, bounded crowd checks across substeps,
and separation after combining world and crowd constraints, without a GPU.

`viewer_zombie_motion` records positions, facing, selected clip and interpolated
animation frames in deterministic crowded convergence, wall and moving-door
fixtures. It checks retained tiny backward slides, bounded turning, absence of
rapid clip switching, and continuous pursuit of a moving target. Separate
30/60/144 Hz checks cover held gait poses, sustained blockage, resumed movement
and deliberate reverse turns. To save CSV traces using an actual animation asset:
`./build/test_zombie_motion build/zombie-motion-trace assets/zombies/models/ZombieMale_A.glb`.
Omitting both arguments uses synthetic clip timing and writes no files.

`viewer_zombie_door_collision` covers six zombies following through doors that
open toward/away from the crowd, closing/reopening under force, idle obstruction,
and passage/opening after the obstruction clears. It checks zero body/panel
overlap, identical position/angle replays, 10/30/60/144 Hz opening attempts at the
player interaction's maximum force, corpse proxy removal, floor separation and
door-local selection with 10,000 remote
zombies. A resting box stays outside the proxy collision filter. Optional CSV position,
orientation, animation frame, door angle and overlap logs:
`./build/test_zombie_door_collision build/zombie-door-trace`.

`viewer_zombie_door_attack` checks approach and retreat, spacing between
alternating swings, glancing contacts, player shielding, a lone walker
without attacks, interrupted pressure chains and entry after release. Run
`./build/test_zombie_door_attack assets/zombies/models` to also check each
prepared model's skinned vertices against the moving panel during every swing
until the restraint releases.

`viewer_zombie_attack` covers each independently exposed body point, solid cover,
3D range/FOV, dead attackers, pre/post-movement attack transitions, stale sight
and attack caches, and a physical door opening/closing/reopening. It verifies
immediate uncached hit rejection, 10 Hz cadence at 30/60/144 FPS, deterministic
ID staggering, no catch-up bursts, and fresh checks when entering range.

`viewer_zombie_lunge` covers swept player contact, collision-limited strikes and
returns, misses, one-hit cycles, and relative-velocity damage scaling.
`viewer_player_vitals` checks fractional health, independent players, zero
clamping and invalid damage. `multiplayer_zombie_attacks` checks server-owned
damage and health snapshots.
`viewer_player_health` checks localized injury storage, independent ownership,
combined modifiers and normalized score validation.
`viewer_player_injury_movement` checks all body-part filters, independent maximum
scores, pain tolerance, the strongest-penalty rule, opposite-leg lateral force,
mixed-axis effort and retention across movement restores and camera changes.
`viewer_player_injury_arms` checks arm locations, healing, punch impulses,
physical impacts, recovery and guard costs. `viewer_object_interaction`
checks lifting and turning with injured hands. `multiplayer_melee` compares
local prediction with server readiness and motion through healing.
`multiplayer_core` covers injury multiplier snapshots and predicted movement replay.

`viewer_character_step` runs both controllers against raised road sheets,
downward-facing building caps and solid curbs at 2, 8.7, 25, 30, 31 and 45 cm.
It verifies ascent/descent, standing stability, running at multiple frame rates,
headroom, thin walls behind steps, placement-query compatibility and crowded
foundation traversal. An optional read-only actual-map check takes a path and
world X/Z: `./build/test_character_step output/godollo.glb X Z`.

`viewer_zombie_visibility` compares grouped camera/shadow masks and stable IDs
against a full individual-frustum scan. It covers inside/outside/boundary groups,
negative cell coordinates, geometry crossing cell borders, movement, removal,
group-slot reuse before a query, pose expansion/shrinkage, randomized views,
ordering thresholds, light-only hits in partial SIMD packets and a
10,000-instance fixture. It runs without a GPU and checks that small views
avoid population-wide individual tests and unchanged groups do not refit.

`viewer_zombie_shooting` compares prepared head regions and indexed target
selection against the original full-mesh/full-population path. It covers
head-only hits, descendant/blended weights, clip interpolation and wrap,
transformed rigs, fallback head regions, equal-hit ordering, removal/rebuild,
long rays, and a synthetic 10,000-zombie crowd. It runs without a GPU and reports
candidate/pose/vertex counts; its elapsed-time output is diagnostic rather than
a timing assertion.

To inspect all installed character rigs in idle (front row), walk (middle), and
run (back), and verify their sampled skeletons match the displayed baked vertices:

```bash
./build/test_zombie_renderer --assets assets/zombies/models build/zombie-clips.ppm
```

When `output/godollo.glb` exists at configure time, CTest also runs the full-town
FPS integration test. It validates spawning, a real building wall and diagonal
slide, recovery from a requested spawn inside a building, and 4,800 controller
updates across three routes. Every update checks terrain penetration and
building exclusion. The test prints triangle/building/BVH counts, collision
build time, and average controller time per update. Run it directly with:

```bash
./build/test_fps_integration output/godollo.glb
```

The optimized CPU integration run in this workspace built 194,899 collision
triangles (104,331 terrain/road and 90,568 building triangles), representing
2,125 buildings in 65,535 BVH nodes, in about 121 ms. The three town routes
averaged 0.0052 ms per controller update at an average simulation rate of 120 Hz;
this timing includes collision queries and excludes rendering and test assertions.
Both the town and transformed sample-GLB integration checks passed. These are
local measurements, not a guaranteed frame rate on other machines.

The FPS extension was also built and tested through all seven CTest suites.
A native GPU run on AMD Radeon 660M / OpenGL 4.6 Core verified camera-mode switching (now F8/F9),
the 1.70 m eye offset, Space jump and landing, and the existing free-fly input
callbacks. The walking capture is saved as `build/godollo-fps.png`. A separate
three-frame GPU run at `--spawn 10 10 --collision-debug` verified rendering of
the collider overlay; its capture is `build/godollo-fps-debug.png`.

For a finite render run that also exercises the input callbacks:

```bash
./build/godollo_viewer --frames 3 --self-test-input --screenshot build/test.ppm
```

`viewer_player_stance` tests planted-foot crouching, toggled prone, low-ceiling
clearance and recovery, airborne camera-path preservation, delayed leg extension,
and zombie perception behind cover. A synthetic 1.15 m platform blocks a normal
jump but permits a tucked jump at 30, 60, and 144 render updates per second.

Exercise walking mode, mode switches, jump input, Ctrl crouch, prone key events,
and the collision overlay with
the actual GLFW callbacks:

```bash
./build/godollo_viewer output/godollo.glb --self-test-fps \
  --collision-debug --screenshot build/godollo-fps.ppm
```

Capture with a hidden window while keeping the normal graphics driver:

```bash
./build/godollo_viewer --hidden --frames 3 \
  --screenshot build/test.ppm
```

Hidden capture still requires an accessible desktop display. If the environment
has no X11/Wayland display, compile the application and run the CPU tests, then
perform graphical validation on a desktop.
`--allow-software` permits a software OpenGL implementation only for explicit
diagnostic use. It does not establish hardware acceleration. Normal desktop
launches reject recognized software renderers; check the printed GPU name to
confirm the active driver.

The original viewer verification in this workspace covered CMake configure and
build; the camera and loader CTest suites;
native rendering on **AMD Radeon 660M**, Mesa OpenGL **4.6 Core**, GLSL **4.60**;
the generated test asset (7 instances / 38 drawn triangles) and full Gödöllő
scene (4,255 instances / 194,899 triangles / one embedded image). Both captures
contained rendered geometry, and the registered WASDQE, mouse, cursor capture,
resize, and Escape callbacks passed the input check. Screenshots are in
`build/test-native.png` and `build/godollo-native.png` for this verification run.

## Project layout

```text
CMakeLists.txt              Viewer and unit-test build configuration
src/main.cpp               Window, input callbacks, render loop, CLI
storage/weapons/*.gameplay.toml  Five weapon gameplay configurations
storage/weapons/*.inventory.toml Inventory names, tags and cell footprints
inventory.toml             Starting weapons, loaded rounds, and ammo reserves
src/weapons.{hpp,cpp}       TOML loading, trigger/cooldown state, ammo, and pellet rays
src/weapon_overlay.{hpp,cpp} Batched camera-local firearm meshes
src/weapon_accuracy.{hpp,cpp} Normal shot offsets and projected crosshair spread
src/weapon_aim.{hpp,cpp}      Held aim, sight stability and shot alignment
src/weapon_view_pose.{hpp,cpp} Eye-relative hand and shoulder weapon placement
assets/weapons/models.json  CC0 Durango mesh source and modified M14 sniper
tools/build_weapon_assets.py Offline GLB builder for firearms and the HE grenade
tools/prepare_weapon_models.py Blender extraction and sniper modification
src/renderer.{hpp,cpp}      OpenGL resources, shaders, drawing
src/renderer_shadows.cpp   Sun caster pass and lighting uniforms
src/tree_canopy.{hpp,cpp}  Neighbor shading, canopy cover and crown height map
src/tree_renderer.cpp      Shared impostor upload and instanced rendering
src/forest_layer.{hpp,cpp}  Runtime forest config loading and layer assembly
src/forest_geometry.{hpp,cpp} Polygon walls/canopies with concavities and holes
src/forest_placement.{hpp,cpp} Repeatable per-patch tree candidates
src/forest_renderer.cpp    Forest visibility and distance/scope detail choice
src/forest_tree_visibility.{hpp,cpp} Patch-first individual-tree visibility
src/forest_volume_batch.{hpp,cpp} Static volume geometry grouped by material
src/file_fingerprint.{hpp,cpp} Shared SHA-256 provenance checks
src/sun_lighting.{hpp,cpp} Lighting settings and stable local shadow coverage
src/day_night_clock.{hpp,cpp} Simulation clock hours and absolute midnight scheduling
src/day_night.{hpp,cpp}    Smooth day/night lighting evaluation
src/atmosphere.hpp         Distance haze, ground fog, and matching sky color
src/night_lighting.{hpp,cpp} Moonlight, dark adaptation and camera flashlight settings
src/sky_renderer.{hpp,cpp}  Horizon gradient, sun, moon, stars and rainbows
src/cloud_field.{hpp,cpp}   Shared cloud tile, drift and disc transmission
src/cloud_renderer.{hpp,cpp}  Optional drifting clouds and storm cover
src/streetlight_renderer.{hpp,cpp}  Optional night lamp halos and ground pools
src/lightning_renderer.{hpp,cpp}  Procedural lightning channels, forks and glow
src/rain_renderer.{hpp,cpp} Instanced rain and splashes, cached roof and ground heights
src/weather.{hpp,cpp}       Time-based forecast, sunlight and fog changes
src/renderer_weather.cpp    Weather passes, wet asphalt and nearby rain surfaces
src/flashlight_dust.{hpp,cpp} Local flashlight dust
src/shader_program.{hpp,cpp} Shared scene/rain shader compilation and linking
src/shadow_map.{hpp,cpp}  Depth-only shadow framebuffer and texture ownership
src/flashlight.{hpp,cpp}   Held-light pose and short-range perspective shadow volume
src/animated_model.{hpp,cpp} Idle glTF animation sampling and bind-pose skin data
src/zombie_layer.{hpp,cpp}  Shared character loading, crowd assembly, and shooting
src/zombie_hit.{hpp,cpp}    Conservative shot bounds and fallback head regions
src/zombie_hit_capsules.{hpp,cpp} Prepared bone-capsule loading and affine ray tests
src/zombie_damage.{hpp,cpp} Sparse injury records and health reduction; no geometry or physics
src/zombie_dismemberment.{hpp,cpp} Joint-hit definitions, prepared mesh loading and affine joint tests
src/zombie_shooting.cpp    Prepared hit geometry, spatial bounds, and shot selection
src/zombie_behavior.{hpp,cpp} Dense behavior pool, perception and state transitions
src/zombie_house_investigation.{hpp,cpp} Sparse room routes and graph-following investigation
src/zombie_interior_behavior.cpp Interior spawn entries, pending policies and streamed sleep/wake
src/zombie_attack.{hpp,cpp} Fresh hit validation and relative-velocity damage
src/zombie_lunge.{hpp,cpp} Timed collision-limited attack movement and hit events
src/player_vitals.hpp      Player-owned health and reserved weariness
src/player_exertion.hpp    Stamina, independent strain, recent load and recovery tuning
src/zombie_perception.{hpp,cpp} Simulation-thread sight scheduling and ray classification
src/zombie_spatial_index.{hpp,cpp} Stable-ID spatial grid for activation, hearing, and shooting
src/zombie_door_collision.{hpp,cpp} Nearby living capsules and contact-confirmed door strikes
src/zombie_door_pressure.{hpp,cpp} Local pressure from connected, blocked followers
src/noise.{hpp,cpp}        Noise events, source levels, and distance attenuation
src/player_noise.{hpp,cpp} Fixed-step footsteps and landing noise emission
src/simulation_clock.hpp   Global simulation-thread in-game clock
src/zombie_chase.{hpp,cpp}  Terrain-following locomotion and clip clocks
src/zombie_fence_search.{hpp,cpp}  Local fence following, gap crossings and disengagement
src/zombie_crowd.{hpp,cpp}  Deterministic swept body constraints and fine crowd grid
src/zombie_crowd_steering.cpp Local pursuit spacing and stable passing direction
src/doorway_guidance.{hpp,cpp} Local aperture guidance; separate per-population passage queues
src/zombie_doorway.hpp     Humanoid doorway dimensions, owned by each zombie crowd
src/doorway.hpp             Shared aperture geometry and current opening hints
src/zombie_movement.{hpp,cpp} Scene/crowd-constrained capsule motion and terrain support
src/zombie_animation.{hpp,cpp} Authored clip selection and on-demand displayed poses
src/zombie_lod.{hpp,cpp}    Camera detail, distance cutoff and shadow detail policy
src/zombie_lod_assets.cpp   Local LOD manifest, fingerprint and rig validation
src/zombie_lod.py          Rig-preserving offline mesh preparation
src/zombie_placement.{hpp,cpp} Ground queries and deterministic safe placement
src/zombie_park.{hpp,cpp}  Palace garden outline in the published map's frame
src/physics_world.{hpp,cpp} Shared Box3D world and fixed simulation stepping
src/physics_scene.{hpp,cpp} Lazy static triangle collision around moving props
src/box_layer.{hpp,cpp} Dynamic prop bodies, capsule contacts, support and pushes
src/interior_objects.{hpp,cpp} Once-per-building random interior placement
src/box_renderer.cpp       Shared cube instances and current-pose visibility
src/door_geometry.{hpp,cpp} Runtime extraction of independent door panels
src/door_layer.{hpp,cpp} Local hinge activation, force API and door poses
src/door_interaction.{hpp,cpp} Mouse/player door grabs
src/player_interaction.{hpp,cpp} Nearest door/box picking and shared input routing
src/object_interaction.{hpp,cpp} Persistent prop grip and bounded manipulation forces
src/door_collision.{hpp,cpp} Doorway clipping and live Box3D capsule contacts
src/zombie_ragdoll.{hpp,cpp} Box3D ragdoll simulation and simplified ground planes
src/zombie_ragdoll_pose.{hpp,cpp} Animated-pose handoff and physics-to-skin mapping
src/zombie_palette_cache.{hpp,cpp} Persistent GPU palettes and coalesced dirty uploads
src/zombie_visibility.{hpp,cpp} Dynamic group bounds and camera/shadow culling
src/zombie_render_updates.{hpp,cpp} Deduplicated instance changes and render publication cursors
src/zombie_animation_buffer.{hpp,cpp} Half-precision baked GPU samples and conservative bounds
src/zombie_renderer.cpp    Shared animation buffers, skinning data, and GPU instancing
src/camera.{hpp,cpp}        Perspective free-fly camera
src/camera_rig.{hpp,cpp}    Runtime camera mode switching
src/audio.{hpp,cpp}         OpenAL playback, listener, voice limits and streaming
src/audio_wave.{hpp,cpp}    PCM16 WAV parsing and incremental decoding
src/scene_audio.{hpp,cpp}   Camera/gameplay playback routing and zombie selection
src/zombie_audio.{hpp,cpp}  Deterministic reaction, moan and footstep scheduling
src/door_audio.{hpp,cpp}    Physics-pose slam detection without changing hinges
src/fps_controller.{hpp,cpp} Fixed-step walking, gravity, jump and contact response
src/player_movement.cpp    Directional speed targets, acceleration and braking
src/player_stance.cpp      Player stance dimensions, clearance and airborne leg tuck
src/collision_world.{hpp,cpp} World-space triangle BVH and capsule/ground queries
src/character_step.{hpp,cpp} Shared bounded capsule step-up and landing checks
src/collision_debug.{hpp,cpp} Optional OpenGL collision line overlay
src/model.{hpp,cpp}         glTF loading and scene data
shaders/basic.{vert,frag}   GLSL 330 sun/ambient lighting and shadow passes
shaders/debug.{vert,frag}   GLSL 330 collision lines
tools/create_test_asset.py Reproducible test-model generator
tools/create_audio_assets.py Synthesized effects, ambience and car radio in build/audio/
tools/prepare_audio_assets.py Hash-checked recorded sound preparation
assets/audio/              Curated sound effects, credits and source manifest
assets/test.glb            Generated test model, ignored by Git
tests/test_camera.cpp      Camera checks
tests/test_camera_rig.cpp  Free-fly/walking mode switching and look-pitch checks
tests/test_player_stance.cpp Crouch/prone clearance, airborne tuck and perception checks
tests/test_model.cpp       Loader checks
tests/test_collision.cpp   Synthetic collision checks
tests/test_fps.cpp         Synthetic walking-controller checks
tests/test_fps_integration.cpp Full generated town collision/walking checks
build/                    Generated files, dependencies, and executable
```

The existing Python source, tests, `data/`, and `output/` continue to serve the
scene generator. Generated GLB assets and build output remain ignored by Git.

Dependency license notices remain in the downloaded source trees: GLFW's
`LICENSE.md` (zlib/libpng), GLM's `copying.txt` (MIT or Happy Bunny), and
tinygltf's `LICENSE` (MIT). tinygltf bundles nlohmann/json (MIT) and stb_image
(MIT or public domain), with their notices in the corresponding headers.
Preserve the applicable notices when redistributing dependency code or binaries.

### Terrain-fitted surfaces and reversed depth

Newly generated roads, paths and railway beds are clipped to the terrain
triangles and use 1 mm of vertical clearance. Exported
float32 terrain coordinates are authoritative. New surface meshes carry a
`terrain_conforming` marker; the loader excludes these overlays from walking,
ray and rigid-body collision. Older unmarked surfaces keep their collision.

The camera color pass uses 32-bit floating-point reversed depth when OpenGL 4.5
or `ARB_clip_control` is available. Near depth is one, far depth is zero, and
comparison is `GL_GREATER` with a zero clear value. Projection coefficients are
built directly rather than subtracting conventional float coefficients. CPU
visibility and sun/flashlight shadow maps retain conventional matrices. Rain,
blood, birds, physical player bodies and world weapons follow the camera pass;
clip/depth state is restored before menus and standalone overlays. Systems
without clip control use conventional 32-bit float depth, with less protection
against distant overlay z-fighting.

The distant scenery cache follows the same depth convention during capture.
Its background rectangle writes no scene depth. The optional atlas reconstructs
approximate depth per pixel so overlapping groups and live geometry can occlude
each other. See [cache behavior](DISTANT_SCENE_CACHE.md).
