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
AI targets. Physics, AI and vitals stop when the entire session is in briefing;
the shared network/event clock and day/night clock continue to advance.

**Escape → Abandon mission → Confirm abandon** returns the whole team to
briefing without disconnecting. The next start resets player health, loadouts,
campaign actors, ground equipment, vehicle starting poses and doors. An abandoned
campaign attempt never advances the save. Scripted/headless clients retain their
unattended start path for existing command-line sessions and automated checks.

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

Only the host writes `userdata/campaigns/mariabesnyo/<run-id>.json`, beside the
game executable. Each versioned save records the run ID, display name, campaign
ID, number of completed missions, archive state, last played time and most recent
launch mode. Last played uses Unix milliseconds and updates on launch and mission
completion; a newly created run has no played time until launched. Older version
1 saves remain readable and show an unknown last-played time until played again.
Character selection is independent of the run.
Clients never receive save paths and cannot choose or edit progress. Completion
uses validated atomic replacement before announcing the next mission. A write
failure returns to briefing with an explanation; ready/start retries the save.
Malformed saves are retained and reported.

Progress is saved at **mission checkpoints**: the completed-mission count, rather
than the exact state within an attempt. Every attempt starts from its mission
setup. Inventory, health, moved props and individual kills are not campaign
persistence. Continuing a saved run always opens the newest unfinished mission.
The map must be installed as
`mariabesnyo/mariabesnyo.glb` beneath the map/content directory (the development
copy is `output/mariabesnyo/mariabesnyo.glb`). The ordinary map fingerprint handshake
still validates joining clients. Campaign generation never modifies this map.

## Missions

1. **Escape the houses.** Each deployed survivor starts in a separate randomly
   selected family house, with an empty inventory and a gripped hunting knife
   on the ground beside them. Twenty zombies occupy each player's house. Bring
   every connected, deployed survivor to eastern extraction.
2. **Supply run.** Players start at extraction with empty inventories. A random
   clear outdoor cache contains a kei truck, two SMGs (30 loaded rounds each),
   four pistols (12 rounds each), 240 spare SMG rounds, 120 spare pistol rounds,
   six HE grenades (one equipped grenade and a stack of five), and two hunting
   knives. Acquire every tagged supply at least once, then return the truck and
   every survivor to extraction. One survivor can carry the entire cache.
   The guns have independent magazines. Each copy can be used or passed between
   players during the attempt. The game tracks pickups until the attempt ends.
3. **Clear the Basilica.** Players start at extraction. Each gets a fresh ground
   kit: one SMG with 30 loaded rounds, 60 spare rounds, and a hunting knife.
   Eliminate the Basilica's garrison (up to 40, limited by validated interior
   positions), including enemies that pursue players outside, then return every
   survivor to extraction. This completes the campaign.

Survivors start with **Punch** on **0** and **Kick** on **7**. In Inventory,
drag a gun or hunting knife to a free shortcut. In gameplay, press its number
and left-click to equip it. After the draw finishes, click again to fire,
or left-drag to swing the knife and right-click to thrust.

Extraction is a clear terrain-supported location near the middle of the eastern
map edge, inset about 22 metres. Every survivor must be alive and within a 15 m
horizontal / 5 m vertical zone at the same time. A survivor's death fails the
attempt and returns the team to briefing. An interrupted connection keeps the
survivor on the team for the 30-second reconnect window. Leaving explicitly or
letting the reservation expire removes that survivor. Mission targets appear as X
marks on **F4 Map**. Extraction is the mark at the eastern edge. Missions two and
three also mark the cache and Basilica, respectively.
Mission-owned marks cannot be deleted.

The authority uses building-use metadata to select family houses and the
Nagyboldogasszony Basilica. Mission interiors stay resident even behind closed
doors; clients receive the same building IDs. Indoor sampling uses actual
generated floor support and capsule clearance, and exact deployment preserves
the selected floor instead of invoking the general outdoor spawn search.

Rules/saves live in `multiplayer/campaign.*`, setup/objectives in
`multiplayer/server/campaign_session.*`, lifecycle in `server/world_mission.cpp`,
and briefing UI in `client/briefing_view.*` with `ui/briefing.*`.
Protocol 121 requires matching client and server builds. Snapshot mission
revisions prevent older gameplay state from crossing a briefing transition;
attempt changes discard old interpolation history while retaining acknowledged
asset metadata and monotonic actor revisions.

## Validation

`test_campaign` covers isolated saves, legacy save loading, recent-run ordering,
renaming, archiving/restoring, deletion, launch metadata, readiness/leader rules,
late joining, abandon/retry, exact house populations, extraction consensus,
repeated kicks and punches, collecting all supplies on one player, switching
between individual weapons, retry stability and church completion. It uses a synthetic map by
default:

```
./build/multiplayer/test_campaign assets/test.glb build/multiplayer/campaign-qa
```

Add the real map as a fourth argument to exercise the installed geometry:

```
./build/multiplayer/test_campaign assets/test.glb build/multiplayer/campaign-real-qa output/mariabesnyo/mariabesnyo.glb
```

`test_main_menu` checks campaign category layout and briefing controls, including
leader permissions. An optional capture prefix exports the briefing and campaign
screens along with the existing menu captures.
