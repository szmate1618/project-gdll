# Mission briefings and Máriabesnyő

Single Player, Host Game and Join Game load their scene and connect before
opening the mission briefing. The roster shows connected survivors and readiness.
Use **Ready** (or **R**). The session leader starts after everyone is ready;
**Enter** starts when no button has keyboard focus. **Tab** moves between buttons.
Voice chat (**V**) remains available while waiting. **Leave session** returns to
the main menu. The first connected player leads; leadership transfers to the
next connected player if the leader leaves.

Late arrivals also enter briefing and choose **Join mission** to deploy into the
running attempt. Players still in briefing do not move, receive damage, or become
AI targets. Physics, AI and vitals stop when the entire session is in briefing.
The network clock keeps running.

## Campaign time

A new run starts on Day 1 at the configured hour. With the default settings
the clock starts at noon and a day lasts 20 minutes in the field. After 31
minutes the sleep panel shows Day 3 at 01:12. Saving then and reopening the
run resumes at that time, however long the server was closed.

The campaign clock advances only while the field simulation runs. It pauses
when everyone is in briefing or deciding what to do after victory. If a
teammate is still playing, time continues for the whole group.

The host saves elapsed simulation ticks with each checkpoint. The calendar,
sun, moon, guard sight range and changing weather use that time. Clients
receive it with every snapshot, including after a late join or reconnect.
Sleep advances the same clock at 30× speed. Fixed time keeps the configured
hour and disables sleep.

Retry and the next mission continue the calendar. **Reset mission** restores
the time of the original deployment. Closing an already paused briefing
leaves the last checkpoint intact.
Network ticks, physics, animations and temporary action deadlines stay on
the current server's clock throughout a reset.

## Operators and drivers

Open **Stand down / switch** in a campaign briefing. Each player can select
any available character from their own library before deploying. Race briefings
offer the same pool under **Switch driver**. An operator who stands down keeps
their equipment and injuries. Selecting them again resumes that condition.
Changing their appearance or name preserves their identity.

**Generate** drafts a name, face, colours and clothing using the installed
character assets. **Reroll** replaces the draft. **Customize** opens the
character editor without leaving the session. **Use & ready** saves a draft,
selects the character and readies the player. There is no recruitment cost,
cooldown or quota. Random generation uses the standard starting stats.

## Campaign decisions

- **Escape → Retreat to briefing** withdraws only you. **Rejoin mission**
  returns you to your position while teammates are deployed. If someone
  is standing there, you return on nearby clear ground. Retreat releases
  your seat for teammates who stay in the field.
- **Save & Exit for Everyone** is available to the campaign host in the Escape
  menu and in briefing while the team is in the field. Confirmation warns that
  all players will be disconnected. The server saves before ending the session.
  If saving fails, the team stays connected in briefing. Choose **Retry saving**,
  then **Exit for Everyone**. Closing a session after victory preserves the win.
- **Resume mission** continues an unfinished mission after the host saves and
  exits, the server shuts down normally or the last deployed player disconnects.
  A temporary connection loss still allows the usual reconnect window.
  Survivors return to their own saved positions, including vehicle seats.
  If a seat is occupied or a position is blocked, the server looks for
  clear ground up to 4 m away on the same level before using a mission
  start. The same rule applies when rejoining. New arrivals get an
  unused start when possible. The server avoids saved return points
  if another clear start is available.
- **Retry mission** follows a death before victory or the last deployed player
  choosing **Retreat to briefing**. The team readies up and deploys together
  at the mission starts. As with Resume, the world keeps loot, spent ammunition,
  cleared enemies, vehicles and objective progress. Operators keep their wounds
  and equipment. Fallen operators stay dead.
- **Reset mission** is available to the player hosting the campaign while
  the mission is on hold. It sits above the roster, away from **Retry**.
  The confirmation opens on **Cancel**. Hold the reset control for two seconds
  to restore the world and operator records from the start of this mission.
  Releasing early or losing focus cancels the hold. Earlier wins remain saved.
  Everyone chooses when to ready up again.
- **Death** opens an **Operator lost** screen before briefing. It shows the
  most serious recorded injury, where the gear went and how to continue.
  Death before victory puts the mission on hold. The fallen operator stays
  out of this run and remains in the local library. Their body becomes a
  ragdoll wearing their saved outfit, prints and dyes. The server captures
  the pose before releasing the operator's seat, grip or active fall. The
  ragdoll then moves freely. In the kei truck the seats and cab support
  the body even when the engine is off. Gear drops into free space in
  the cab, with overflow on the open bed. The ground inventory grid
  includes items within 2 m of your feet, even through a closed door.
  The X-eyed expression uses their face colors and also marks the operator
  in the roster. The original character save stays intact. Equipment,
  including the item in hand, stays at the scene for recovery. Choose
  another operator or generate one for the retry.
- **Victory** is saved for the whole team when the objective completes.
  **Accept victory** sends only you to briefing. **Keep playing** or **Escape**
  resumes the same live mission. The HUD points back to **Escape** to accept
  later. Loot, wounds and deaths still count. A death after victory ends only
  that player's deployment and leaves the win intact.
- **Recall to briefing** appears for the host alongside the count and names
  still in the field. Confirm to give them 60 seconds to wrap up, or cancel
  during the countdown. They may accept early. Players in briefing can prepare
  for the next mission or return to the field before recall begins. Launch
  requires everyone back and ready. Recall preserves readiness and never
  launches the next mission automatically.

The embedded host retains reset, recall and session exit authority even if another player
leads the briefing. Outside campaigns, **Abandon mission** still requires a
confirmation and returns the team to briefing. Scripted and headless clients
retain unattended startup.

## Campaign runs

Choose **Campaign → Máriabesnyő** in Single Player or Host Game. The campaign
describes the missions; each named run stores one group's progress through them.
The visible run list shows the name, completed missions, next mission and last
played time. Select a run and choose **Continue run**, or choose **New run**, give
it a name such as “Friday friends”, and choose **Start new run**. Several runs can
use the same campaign and even the same name; each has a distinct ID and
independent progress. The main-menu **Continue** shortcut identifies the latest
unfinished, active run and uses its most recent Single Player or Host Game mode.
It opens setup for review before launch. Setup refreshes progress when reopened.

Rename changes only the selected run's display name. Archive removes a run from
the active list while keeping its progress; show archived runs to restore one.
Deleting a run permanently removes only its save and requires confirmation with
the run name. Completed runs remain available for management but cannot launch;
start a new run to play again. Starting a new run preserves every existing run.

Only the host writes `userdata/campaigns/mariabesnyo/<run-id>.run` beside the
game executable. Run format 4 stores a bounded JSON header followed by two
binary records, the current checkpoint and the rollback point for a held
mission. The host replaces the whole file atomically. The menu reads only
headers and checks the declared record lengths against each file size.
It reports skipped saves and leaves old JSON runs and broken files in place.

The header identifies the campaign and run. It records the display name,
completed missions, archive state, last played time and most recent launch
mode. Last played uses Unix milliseconds and updates on launch and mission
completion. A new run has no played time until launched. The server uses
stable library and character IDs to keep operator records separate across
players and runs. Clients never receive save paths.

Only checkpoint version 12 is supported. Equipped items are saved once in
the operator's inventory, with their IDs and shortcuts. Earlier runs are
skipped with their files left intact. A saved world must match the current
scene fingerprint, including protocol, map, resources and campaign definition.
Start a new run after changing these inputs. Checkpoints retain operator health
and equipment, living enemies, fallen operators, issued kits, doors, windows,
furniture, ground items and vehicles. A loose nail remembers its original
stack across saves and room unloading. Wound damage keeps simulation
precision so a reload preserves the boundary between life and death.
A pause saves positions and each seated survivor's vehicle, seat and driving
state. A retry clears the positions. The host saves on withdrawal, mission
completion and orderly shutdown. A failed save offers **Retry saving**.

Carried weapons, spare copies and guns on the ground keep their magazines and
only the remaining time until the next shot. The host writes firing deadlines
on the clock of a fresh session, which starts at zero. Resetting a mission
applies that same delay to the current clock. A saved deadline more than one
shot interval ahead is stale, so the weapon is ready immediately.

Checkpoints preserve broken and stretched door restraints even when the
building is unloaded. Interior doors return closed when the building reloads.

Furniture, dropped items, boxes and fallen operators in unloaded buildings
stay in the checkpoint without running physics. Their bodies return after
the building's floors load. Saving again before visiting preserves the
original positions and IDs. A box removed from play stays removed, and
looted rooms stay looted. Resuming inside a building loads its floors and
contents before placing the returning operator.

Settled zombie corpses can unload and return with the building during live
play. Checkpoints omit dead zombies, so reopening a campaign leaves those
enemies dead and removes their corpses.

Broken windows keep their hinge angles and impact details. When you reopen
a campaign or reset a mission, glass fragments are already settled on nearby
surfaces. Fresh breaks still animate for players in the live session.

The run header records the highest saved item serial in `last_item_id`.
All new items share that sequence, including kits, supplies, furniture and
crafted items. The run ID separates the crafting directories of different
worlds. On reopening a run, the host also checks the item numbers in
`userdata/crafted_items/<run-id>/`. The next [item ID](INVENTORY.md#item-identity-and-replication)
exceeds both the saved counter and any craft published since the last checkpoint.
Each item keeps its prototype, so several hunting knives can share a model
and still have separate shortcuts. Picking up, dropping or restoring an item
preserves its ID. Resetting the mission restores the original items and leaves
the counter at its highest value. New replacements get fresh IDs.

The host saves a copy of each fallen operator's appearance with their body.
Switching, editing or retiring a character leaves earlier bodies unchanged.

## The three missions

**F4** marks **Extraction** beside the western rail bridge. In the next
two missions, return to **Field HQ** on the north bank of Besnyői-patak.
The dashed green line shows a suggested driving route. Zoom in for labels.
Every deployed survivor must return alive at the same time, within 15 m
horizontally and less than 5 m vertically of the centre.
After a connection interruption the server reserves that survivor for
[30 seconds](../multiplayer/README.md#reconnecting-during-play). They remain
vulnerable and count toward extraction until they leave or the reservation
expires. Mission marks are protected from deletion.

### 1. Escape the houses

Each run draws eight starting houses from 50 in the southern village.
The houses are at most 180 m apart. If no unused house is clear,
late arrivals can start in a previously visited house.

Each new operator starts with a **hunting knife in hand** on shortcut **1**. An axe lies
on the floor in your starting room. Aim at it and press **H** to equip it.
Your knife stays in your inventory. Press **1** and left-click to draw it again.
Four infected occupy other rooms, at least 4 m from your starting position.

The first three players to deploy also find a full [spray can](VIEWER.md#spray-paint)
beside the axe. The first gets white, the second beige and the third red.
Solo players get white. Press **G** to store the can or **H** to equip it.

Search the neighbouring houses. Each new starting house adds two loaded
pistols in two different homes. One of those homes also holds a loaded shotgun.
Anyone can take them. Replacing an operator gives the newcomer a knife
and leaves the nearby houses as the team last saw them.

Listen before stepping outside. A column moves down the lane towards the
farm, leaving the street clearer behind it. Head north to the railway.
Follow the channel west on the village side of the tracks and meet
just south of the bridge. Reaching the circle together is enough.

Past the fenced yards, the shortcut to the bridge cuts through a group on
the first dirt track. Skirt them along the western edge of the field and
watch for the patrol to move east before crossing the next fork. For a
longer detour, follow the tree line east of the fenced plot, then turn
west behind the railway houses. The walls screen you from the crowd by
the channel, but the gaps expose you again.

Survivors keep **Punch** on **0** and **Kick** on **7**. Guns, gripped
melee weapons, spray cans and the first HE grenade take the first free shortcut when picked up.
Each HE grenade is a separate item. Its shortcut follows the next grenade after
a throw. Throwing the last one clears that shortcut and returns you to fists.
If the bar is full, the weapon stays in inventory until you assign a key.
Drag it to a slot in Inventory to change the key. In gameplay, press its
number and left-click to equip it. After the draw finishes, click again to
fire or throw, or left-drag to swing the knife and right-click to thrust.

### 2. Supply run

Two agents went missing on the wooded ridge. You start about 32 m west
of their kei truck. A small group of infected guards it. **Bring the truck
and every survivor back to field HQ.** The truck has two seats, so larger
parties can send runners ahead. All supplies are optional. Bring what
you want to use at the Basilica.

The marked 1.37 km drive follows the trail down the ridge, skirts the
steep bank and joins Fogadalom utca. Turn west on Szabadság út, pass the
Basilica and turn south towards the stream. Watch for patrols on the trail
and infected crossing the main road.

| F4 location | Crates | Where to stop | Contents |
| --- | ---: | --- | --- |
| Supply cache | 3 | North shoulder beside the truck | Two loaded SMGs, four loaded pistols, 240 SMG rounds, 120 pistol rounds, six HE grenades and two knives |
| Trail fork | 2 | Just off the track | 12 shotgun shells, 60 pistol rounds, six bandages and four painkillers |
| Bend | 2 | Beside the road around the steep bank | 60 SMG rounds, 12 shotgun shells, four advanced bandages and two splints |
| Fenced yard | 2 | Park at the turn on Fogadalom utca and walk uphill through the southeast gate | Two loaded SMGs, five HE grenades and six advanced bandages |

The four supply markers stay at the original locations even if the crates
move or are emptied. The truck marker follows the vehicle. Hold **Alt** and
grab near the middle of a loose lid with the left mouse button. Sweep up
and sideways, then release to drop it clear of the rim.
Aim at an item and press **G** to stow it or
use the **F1** ground grid. Supplies from different stops stack under the
usual inventory rules. The HUD shows whether the truck is back at field HQ
and how many survivors are home.

### 3. Clear the Basilica

Take the fresh SMG, 60 spare rounds and knife at field HQ. Use the recovered
truck or walk. Head north to the main road, then east to the Basilica.
The patrol heads toward the return road as soon as the mission starts.
You can avoid the patrol and leave the truck behind.

The front street stair leads to the lower church. The rear entrance takes
you through the monastery to the upper church. Descend either side stair
near the organ loft to reach the lower church from there. Only the original
garrison counts, including infected that chase someone outside. With three
or fewer left and no new kill for 20 seconds, F4 marks approximate search
areas. These refresh every 20 seconds and clear on a kill. Bring everyone
home to finish the campaign.

## Authoring and runtime

The [campaign definition](../scenarios/campaign/mariabesnyo/scenario.toml)
uses `godollo.campaign` version 9. Launch it through the Campaign menu.
Standalone `--scenario` files require version 9. The
campaign requires the installed `mariabesnyo/mariabesnyo.glb` level or its
prepared equivalent and matching `.navmesh` beside it. In development these
live under `output/mariabesnyo/`. Use the [level builder](../maps/mariabesnyo/README.md)
to regenerate the map and its companions. Both clients and hosts fingerprint
the LF campaign file and the bytes of each referenced density PNG across all
three missions. Install matching application and [asset packages](../multiplayer/README.md#portable-asset-pack).

The definition orders three compiled mission IDs, `escape`, `supply` and
`basilica`. Coordinates are runtime metres, X east and Z south.

Colonel Barta gives the orders in each mission's `briefing`. The victory screen
shows the `debriefing` above the choices. When an operator dies before victory,
the whole team sees the `failure_debriefing` above the original orders on the
retry screen. A voluntary retreat or a death after victory skips that advice.
Use one line of plain text per field, up to 480 UTF-8 bytes for the briefing
and 240 for each optional debriefing.

| Site | X, Z (m) | Placement |
| --- | --- | --- |
| Starting houses | −490 to −250, 900 to 1300 | Southern village, with pairwise spacing checked at each player's feet |
| Escape extraction | −480, 438 | South of the railway bridge, 20 m inside the western boundary |
| Supply run start | −487, −471 | Ridge track west of the agents' truck |
| Agents' truck | −455, −471.5 | East-facing on the ridge track, 45 m inside the western boundary |
| Field HQ | −478, 278 | North bank of Besnyői-patak at the end of the return drive |
| Basilica approach | −314.7, 95.7 | Main road south of the front door, serving the original Basilica building |

The campaign requires `mission.houses.pool_size` eligible houses inside the
bounds. The server checks supported rooms, clear capsules and street access,
including side ramps to raised landings. Two of the mapped houses use
low-rise interiors. The server checks floor support and clearance along
the full axe and beside it for the can. It shuffles the pool and reserves
eight clustered homes. With `neighbor_weapons` enabled, a separate random
draw picks two of the nearest four available homes for each slot. Slots
can swap homes to shorten the longer walk. The closer home gets the shotgun.
The server pins all 24 interiors during the escape. Each starting house
gets its ground equipment and infected once per mission. Each operator
receives a knife on their first deployment in the escape. Returning to a
saved position never activates a house or replaces a dropped knife.

When a player first approaches a house, [furniture and fallback crates](FURNITURE.md)
leave a standing player's width clear from the starting point to the gear.
This also protects a late arrival if a teammate visits their house first.

`mission.houses.equipped_item` is the hunting knife and
`house_item` is the Reference Axe. The `spray_cans` array lists one paint
prototype per starting house in deployment order, up to eight. Houses past
the end of the list get no can.

`location.extraction` and `location.ridge` are independent of
`location.checkpoint` (field HQ). The `nine_crates` layout takes three
`[[mission.truck.stops]]` tables in driving order, each with a label and
two X/Z crate positions 3–12 m apart. F4 marks their midpoint. The supply
run accepts any amount of cargo, including an empty truck.

`mission.sanctuary.reverse_until` names a point on `route.home`. The Basilica
route follows the return drive in reverse from HQ through that point.
The authority resolves height and checks the driving corridor with a padded
truck box and four wheel support samples every 25 cm.

The Basilica has stacked door pairs on a hillside. The two street doors open at different
heights and the upper pair lead to balconies. The server checks each street
approach at its own threshold and places the garrison on the lower church
level using reachable rooms, fixture clearance and physical support.
Placement uses the floorplan navigation graph. The mission requires enough
reachable positions for the configured garrison cap.

Each `[mission.zombies.NAME]` table uses the [standalone group settings](ZOMBIE_NAVIGATION_RUNTIME.md#independent-zombie-groups),
including [ordered destinations and patrols](ZOMBIE_NAVIGATION_RUNTIME.md#ordered-destinations-and-patrols-version-9).
Set `extra_per_survivor` and `cap` together for a scaling group. Omit both for a fixed group.
The server freezes counts at deployment. Late joiners receive their own
equipment without respawning groups.

### Carrying the world forward

This campaign keeps all mission scenarios in one file. Place the optional
boolean `rebuild_world` directly under the incoming `[[mission]]` header before
any child tables. It defaults to `false`. Omit all `[mission.zombies.NAME]`
groups to add no outdoor population. The mission's scripted objectives and
placements still apply.

```toml
[[mission]]
id = "supply"
rebuild_world = true
# Other mission fields follow here.
```

With the default, each new encounter adds to the surviving world, including
changes made after victory. With `true`, the incoming scenario generates a
clean world. Both modes carry the operator roster and earlier wins forward.
Retry and Resume keep the existing world, so neither applies this directive twice.

`defaults.actor_slots` reserves up to 100,000 actors. Budget for the sum of
group caps and reserved house or garrison slots across consecutive additive
missions. A clean rebuild starts a new allocation from slot zero. Unused slots
stay inactive.

### Density maps

Campaign groups accept the same [grayscale PNG weights](ZOMBIE_NAVIGATION_RUNTIME.md#density-maps-and-nearby-placement)
as standalone scenarios. Give each group a spawn rectangle, a spawn image
or both. Travel groups also need a destination rectangle, a destination
image, or an ordered list of rectangles. A single goal can combine a rectangle
and an image. An ordered list cannot use `destination_density`.

Each stray starts in the woods and heads toward a randomly chosen yard.

```toml
[mission.zombies.strays]
count = 20
movement = "travel"
spawn = [-500, -2000, 500, 2000]
spawn_density = "density/woodland.png"
destination = [-500, -2000, 500, 2000]
destination_density = "density/yards.png"
placement_search_radius = 3
```

Paths are relative to the campaign TOML. Each image fills its rectangle,
or the full model bounds when the rectangle is omitted. Black excludes
placement, brighter pixels are more likely. The group count sets the number
of actors. The server checks the 25 m checkpoint clearance during spawn
sampling and nearby adjustment. It also keeps stationary outdoor groups
25 m from the reserved house starts, the ridge start and field HQ during
the escape, and from the ridge start during the supply run. Walkers can
pass the houses and enter the checkpoint later.

### Outdoor population

The first mission starts with **5,012 zombies solo**. All teams share
5,008 outdoor zombies. Four more appear in each occupied starting house,
up to 5,040 total for eight survivors.

Of the 3,501 stationary outdoor zombies, 3,200 gather in ten pockets.
Their relative weights favour the motorway queue and forecourt. Smaller
groups collect at junctions, the railway houses and farm entrances.
The numbers at each location vary between runs. This leaves long stretches
between crowds where a few hidden stragglers can still hear a player.

Of the 1,507 walkers, 800 patrol the divided road between the lakes and
280 follow the railway through the valley in both directions. Another 144
circle a block of large buildings. A one-way column of 256 leaves the
southern village and crosses the wheat fields to the farm. Seven patrol
the field north of the village. The remaining 20 choose their own endpoints.

The two field groups use rectangles. Five wait near the southern track
at (−430, 760). The seven walkers follow the northern track between
(−485, 602) and (−398, 557). At the eastern end they are more than 50 m
from the fork, too far to spot someone crossing there for the first time.
Both groups use ordinary sight and hearing, so a chase can change which
crossing is clear.

All images are north up with west on the left. The four full-level maps
are 500 × 2,000 pixels at 2 m per pixel. The three local images fit
their spawn rectangles at 1 m per pixel. They use the
[published level](../maps/mariabesnyo/README.md) and its navigation,
vegetation and water layers. They contain no mission markers or timings.
Recheck them when roads, forests or banks change.

| Weight map | Places with high weights | Use |
| --- | --- | --- |
| [Gatherings](../scenarios/campaign/mariabesnyo/density/gatherings.png) | Ten clusters around roads, crossings and buildings | 3,200 stationary zombies |
| [Yards](../scenarios/campaign/mariabesnyo/density/yards.png) | Open ground near clusters of buildings, road edges and parking | 160 residents and 20 walkers' destinations |
| [Woodland](../scenarios/campaign/mariabesnyo/density/woodland.png) | Patches inside the trees near trails, water and rail lines | 112 lurkers and 20 walkers' starts |
| [Lakebed](../scenarios/campaign/mariabesnyo/density/lakebed.png) | Submerged ground just inside the deep margins of both northern lakes | 24 idle zombies with normal underwater perception |
| [Carriageway](../scenarios/campaign/mariabesnyo/density/carriageway.png) | Both lanes and shoulders between the lakes | Northern patrol starts |
| [Rail](../scenarios/campaign/mariabesnyo/density/rail.png) | The curve of the tracks on the wooded hillside | Railway patrol starts |
| [Lane](../scenarios/campaign/mariabesnyo/density/lane.png) | The street between the southern houses | Farm column starts |

All outdoor groups start with the mission. Groups set to `idle` have no
route. Groups set to `travel` immediately follow the standard scenario
routes, including during sleep. The campaign derives a base seed from the run
and mission IDs. The shared generator combines it with each group name.
The server picks a reachable point for each
traveler at every stop, leaving at least one body width
between endpoints. Ordinary perception can interrupt travel.

| Encounter | Solo | Extra per survivor | Cap |
| --- | ---: | ---: | ---: |
| Divided road, rail, block and farm lane | 800 + 280 + 144 + 256 | 0 | 1,480 |
| Stationary crowds | 3,200 | 0 | 3,200 |
| Residents, woodland, lakebed and strays | 160 + 112 + 24 + 20 | 0 | 316 |
| Field group and fork patrol | 5 + 7 | 0 | 12 |
| Main road crossing | 9 | 2 | 19 |
| Western fence patrol | 4 | 1 | 9 |
| Forest trail patrol | 6 | 2 | 16 |
| Truck lookouts | 4 | 1 | 8 |
| Basilica garrison | 32 | 12 | 80 |
| Road patrol | 12 | 4 | 32 |

The loader lives in `multiplayer/campaign_config.*` and shares outdoor group
parsing with `src/zombie_scenario_config.cpp`. Saves live in `multiplayer/campaign.*`.
Under `multiplayer/server/`, `campaign_placement.cpp` resolves the level,
`campaign_encounters.cpp` manages routes and objectives, and `campaign_session.cpp`
handles kits and guidance. `campaign_supplies.cpp` reads
the bounds of the [crate and lid items](../storage/items/README.md#crates-lids-and-pallets)
to place the boxes, drop supplies above their rims and position the loose
lids. A run-specific seed varies the positions and orientations.
Only a fresh deployment places supplies. On resume the shared ground inventory
restores every item by ID and pose, including crates, lids and loose cargo.
Removed objects stay absent. The map uses the configured stops for supply
markers even if the crates move.
`world_mission.cpp` owns the briefing lifecycle. `world_campaign.cpp` handles deployment records, transfers
and saves. `operator_bodies.cpp` manages fallen operators in the physics world. Mission revisions reject stale controls. Attempt changes
clear interpolation history while retaining acknowledged asset metadata and
monotonic actor revisions. Visibility starts from the new spawn camera. A restored truck uses its saved position and damage.

## Recording zombie encounters

For development and playtesting, launch the usual client from the repository
root with a local output directory. Choose **Single Player** or **Host Game**
and play a campaign. Exit the session to finish writing the file.

```bash
GD_CAMPAIGN_TRACE_DIR="$PWD/build/campaign-traces" ./build/multiplayer/godollo_client
.venv/bin/python tools/summarize_campaign_trace.py build/campaign-traces
```

Only the host records, including the embedded server in Single Player. A
dedicated server can use the same environment variable. Leaving it unset or
empty disables recording. The recorder writes a fresh
`campaign-<timestamp>-<suffix>/events.csv.zst` for each session. It records
numeric player IDs and positions for all participants. It leaves out names,
library and operator IDs, and save data. Files stay local, separate from crash
reports. The inspection script runs from the checkout.

The report selects the latest session. Give it a specific session directory or
compressed CSV to revisit a run. Use the zombie number and attempt from a chase in the
report to inspect its timeline, for example

```bash
.venv/bin/python tools/summarize_campaign_trace.py build/campaign-traces --attempt 1 --zombie 42
```

- Times are server ticks and simulation seconds since session start, including
  briefing time. `hour` follows the saved campaign calendar. Coordinates are metres, X east,
  Y up, Z south. Compare the player's feet (`px,py,pz`) with the remembered
  goal (`target_x,target_y,target_z`) and `target_age_s`. An increasing age
  during pursuit can explain a zombie running after a player behind cover.
- `chase` is the observation that triggered a chase. `sight` is another
  scheduled check of the selected player. `reason` distinguishes a range,
  field-of-view or water rejection from an actual ray test. Ray columns
  report the first rejecting test in query order. `geometry` includes static
  buildings and ground, `interior` covers streamed interiors and `vehicle`
  marks opaque bodywork or a moving panel. Car glass lets sight through.
  Empty rays were skipped.
- In version 2 recordings, `observed` is the raw result across head, chest,
  pelvis and, when needed within 30 m, both shoulders and knees. `awareness`
  is the zombie's [suspicion from 0 to 100](VIEWER.md#zombie-vision-and-pursuit).
  `sight` indicates which observations
  updated the remembered goal. For example, a distant head above cover can
  produce `observed=partial` with `sight=none` while the goal keeps aging.
  The report counts accepted observations for reacquisition. It also reads
  version 1 recordings with the original controller ray columns.
- A `state` or `position` row carries cached sight. `removed` ends a behavior
  entry, which can expire while alive.
- `heard`, `follow` and `radio` mark sound reactions. For discrete sounds,
  `nx,ny,nz` locate the source, `source_db` is the level at one metre and
  `heard_db` is the level at the zombie. The summary groups reactions to the
  same sound kind at the same tick and position. Look for a turn or
  investigation followed by visual recognition.
- `in_view` estimates whether the torso fell inside the last reported camera
  view. `view_limit_m` includes the player's eyesight and optical zoom.
  `interested` reports selection for the previous server snapshot and starts
  at zero. These are clues about what a player could see. They cannot establish
  packet delivery, actual on-screen visibility or how much foliage hid a model.
- Player and active non-idle positions are sampled twice per simulated second.
  Events use the AI's own checks. Repeated stationary idle misses are limited
  to one every five seconds. Distant inactive actors have no track. A background
  writer drains an 8,192-record queue and compresses the CSV in independent
  Zstandard frames. If it falls behind, the simulation drops
  records. The file stops growing at about 128 MiB per session. Check the
  summary for warnings about missing rows, a size cutoff or an unfinished file.

To compile out recording for distribution, set `GD_CAMPAIGN_TRACE` to `0` in
[`src/zombie_trace.hpp`](../src/zombie_trace.hpp) and rebuild the client and
server. It defaults to `1` for current internal builds.

## Validation

Build the campaign tests and run the synthetic fixtures, real-map integration
and multiplayer loopback sessions from the project root.

```bash
cmake --build build -j4 --target test_campaign test_game_sessions
ctest --test-dir build -R '^multiplayer_campaign(_level|_sessions|_trace)?$' --output-on-failure
```

The two level-dependent checks are registered when the map is present at
configure time. The real-map test uses the movement controller to walk through
both open entrances and the fenced yard gate. It drives the truck in both directions with steering,
throttle and braking. It checks wheel support at both truck spawns. The server
tests cover boarding through both cab doors, reconnecting as the driver and
replacing a dead passenger. They also check seated inventory drops, a dead
driver's pose after reloading and knife recovery from beside the truck.
Other cases cover a death on the extraction tick,
standing down with injuries, post-victory casualties and gear recovery,
recall cancellation and expiry, host-only reset and restoration after restart.

The loopback test starts, retreats from and retries each mission. It also checks
host-only exit, both clients' disconnects and reopening a paused campaign.
The campaign fixtures simulate lost and
delayed commands across two retries, including a full queue of unacknowledged
inputs. They verify that movement resumes after deployment, a delayed signal
from the previous attempt never appears and a retransmitted prone toggle takes
effect once.

The fixtures also cover incompatible save rejection, late arrivals during a
personal retreat, occupied return points, changed join order on resume,
reuse of the last available house, team extraction,
neighbouring firearms, fixed map markers, crate and lid placement, cargo settling,
empty and partial truck returns, stacking supplies from different stops,
patrol movement from deployment and during sleep, last-known positions and
the distinction between patrol and garrison.

To check vehicle and actor updates around a retry, including delayed packets
and reused actor IDs, run the focused playback and replication suites.

```bash
cmake --build build -j4 --target test_vehicle_parking test_vehicle_playback \
  test_vehicle_replication test_replication test_zombie_selection test_zombie_playback
ctest --test-dir build --output-on-failure \
  -R '^(viewer_vehicle_parking|multiplayer_(vehicle_playback|vehicle_replication|replication|zombie_selection|zombie_playback))$'
```

`test_main_menu` checks campaign category layout and briefing controls, including
leader permissions. An optional capture prefix exports the briefing and campaign
screens along with the existing menu captures.
