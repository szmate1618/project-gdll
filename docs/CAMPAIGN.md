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

Choose **Campaign → Máriabesnyő** in Single Player or Host Game. Select an
existing named run, or **New campaign run** and give it a group name, such as
“Friday friends”. Several runs can use the same campaign and even the same name;
each has a distinct ID and independent progress. Existing runs show completed
missions and the next briefing. Completed runs remain listed but cannot launch;
create another run to play again. Setup refreshes progress when reopened.

Only the host writes `userdata/campaigns/mariabesnyo/<run-id>.json`, beside the
game executable. Each versioned save records the run ID, display name, campaign ID
and number of completed missions. Character selection is independent of the run.
Clients never receive save paths and cannot choose or edit progress. Completion
uses validated atomic replacement before announcing the next mission. A write
failure returns to briefing with an explanation; ready/start retries the save.
Malformed saves are retained and reported.

Every attempt starts from its mission setup. Inventory, health, moved props and
individual kills are not campaign persistence. Starting a saved run always opens
the newest unfinished mission. The map must be installed as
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
   every survivor to extraction. Acquired supplies may be used or passed between
   players during the attempt; acquisition is session state, not a save.
3. **Clear the Basilica.** Players start at extraction. Each gets a fresh ground
   kit: one SMG with 30 loaded rounds, 60 spare rounds, and a hunting knife.
   Eliminate the Basilica's garrison (up to 40, limited by validated interior
   positions), including enemies that pursue players outside, then return every
   survivor to extraction. This completes the campaign.

Extraction is a clear terrain-supported location near the middle of the eastern
map edge, inset about 22 metres. Every survivor must be alive and within a 15 m
horizontal / 5 m vertical zone at the same time. A survivor's death fails the
attempt and returns the team to briefing. Disconnecting removes that survivor
from the current team. Mission targets appear as X marks on **F4 Map**; extraction
is the mark at the eastern edge. Mission two/three also mark the cache/Basilica.
Mission-owned marks cannot be deleted.

The authority uses building-use metadata to select family houses and the
Nagyboldogasszony Basilica. Mission interiors stay resident even behind closed
doors; clients receive the same building IDs. Indoor sampling uses actual
generated floor support and capsule clearance, and exact deployment preserves
the selected floor instead of invoking the general outdoor spawn search.

Rules/saves live in `multiplayer/campaign.*`, setup/objectives in
`multiplayer/server/campaign_session.*`, lifecycle in `server/world_mission.cpp`,
and briefing UI in `client/briefing_view.*` with `ui/briefing.*`.
Protocol 89 requires rebuilt matching clients and servers. Snapshot mission
revisions prevent older gameplay state from crossing a briefing transition;
attempt changes discard old interpolation history while retaining acknowledged
asset metadata and monotonic actor revisions.

## Validation

`test_campaign` covers isolated saves, readiness/leader rules, late joining,
abandon/retry, exact house populations, extraction consensus, cache replication,
retry stability and church completion. It uses a synthetic map by default:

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
