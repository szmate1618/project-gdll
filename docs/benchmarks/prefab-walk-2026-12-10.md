# Apartment entrances, stair turns and pursuit

The published town still generates 118 apartment layouts and 3,658 flats.
**113 blocks now connect every requested entrance and room**, up from 98.
The five remaining warnings are lower doors with excessive rises. The graph
test only covers supported routes inside the shell. The walk below also found
a shared exterior wall, a raised landing and a stair crowd. The
[pursuit follow-up](#pursuit-follow-up) records the subsequent fixes and replays.

## Publication and audit

I compared the same 139 candidates on revision `14953dc` and with the changes
here. Both runs used the existing `output/godollo.glb`, SHA-256
`b8226a9e5708254199eefefc696f7640db82ed49c6b9380b0b8e6cac2a991b1d`.
The candidate, generated and fallback ID sets matched, as did each generated
block's storey, room, door and flat counts. All 98 previous successes stayed
connected. All 21 fallbacks stayed in place, including the six unsafe fringes
[identified in November](prefab-interiors-2026-11-16.md).

The original graph applied wall clearance to open boundaries between common
rooms. A 45 cm door anchor could fall too close to a subdivision, or a lobby
fragment could lack a clear center. Common edges at least 75 cm wide now join
the adjoining walkable space on that floor. Real partitions, stair cutouts,
floor support and the 35 cm body margin still apply. The fixture builder now
reserves the graph's actual routes. An initial run with the old fixture
reservations found an obstruction. The final check passed **2,175,080**
standing-capsule samples against fixed common details at intervals up to 8 cm.
That check excludes exterior walls, occupants and movable furniture.

### All 20 original warnings

Each numeric building ID below expands to `building_way_<ID>_0`. The middle
column records the original failure. The number in parentheses after a lower
door is its threshold minus the retained basement walking surface.

| Building | Original failure | Result |
| --- | --- | --- |
| 183630399 | Lower door 161 (+3.030 m) | Leave door excluded |
| 225106330 | Lower door 448 (+0.785 m) | Leave door excluded |
| 226399586 | Isolated door 575 | Connected through open common space |
| 258508363 | Lower door 662 (+1.371 m) | Leave door excluded |
| 258508958 | Isolated door 701 | Connected and crossed in the server walk |
| 271986559 | Lower door 767 (+0.387 m) | Leave door excluded |
| 271986736 | One unreachable lobby | Connected |
| 271991282 | One unreachable lobby | Connected |
| 271991284 | Isolated door 807 | Connected |
| 271991513 | Isolated door 821 | Connected |
| 272528790 | Lower door 897 (+0.333 m) | Leave door excluded |
| 272747989 | Two unreachable lobbies | Connected |
| 272781444 | Isolated door 1143 | Connected |
| 803084397 | Two unreachable lobbies | Connected |
| 803084399 | One unreachable lobby | Connected |
| 803091714 | One unreachable lobby | Connected |
| 803091717 | Two unreachable lobbies | Connected |
| 803091722 | One unreachable lobby | Connected |
| 928630804 | Isolated door 20318 | Connected |
| 928630806 | Two unreachable lobbies | Connected |

All five excluded doors exceed the 30 cm character step limit, including its
2 mm allowance. All rooms in those blocks remain reachable from other
entrances. No isolated ramp landing remained. Restoring those five approaches
requires a supported change of elevation or a corrected source threshold.

## Walkthrough

Each case starts a fresh authoritative multiplayer world with two server
players. I used the normal 60 Hz command and movement loop, the default seed
42 and the server's furnishing seed 1. Cars and random indoor encounters were
disabled. The building was pinned and both players were placed at the start.
The entrant walked from 3 m outside. If the front edge blocked the approach,
the entrant tried the side ramp. Each player gripped and moved the exterior
door from their side, with the angle reset between attempts. The test then
set it fully open for simultaneous opposing traffic. Route doors inside were
preset open. The departing player left the session after the crossing.

Three idle zombies started 3, 4 and 5 m outside facing the entrance as the
entrant proceeded upstairs. They acquired the player through ordinary perception.
The player followed the shortest supported route to a floor-2 living room using
controller input. The test sampled the chase until two seconds after arrival
or a blocked waypoint. A second, isolated trial gave one zombie 45 cm inside
the entrance a remembered target at the living-room center. Success required
entering that room within 1.6 m of the target. On a failed player walk the
harness positioned the player at the goal only for that separate trial.
These are in-process server tests. Network latency and human input remain untested.

| Block | Door | Floor 2 flat | Player waypoints | Objects in flat | Chasers inside / on floor 2 | Isolated zombie distance |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Compact 183872195, 4 storeys | 208 | 6 | 23/23 | 23 | 3 / 0 | 1.565 m |
| Long slab 183630400, 4 storeys | 163 | 19 | 25/25 | 21 | 0 / 0 | 1.585 m |
| Tower 258508948, 11 storeys | 678 | 0 | 22/22 | 28 | 3 / 0 | 1.581 m |

I repeated the approach to the same stacks on **floor 1**. The compact,
slab and tower walks completed 14/14, 19/19 and 14/14 waypoints and found
23, 19 and 25 objects respectively. One pursuer reached that floor in the
compact building and one in the tower. The slab group stayed outside. All
three isolated investigations entered the target living room, finishing
1.596, 1.561 and 1.552 m from the goal. The floor-1 goals have the same X/Z
as below, at Y = 17.981, 26.438 and 4.221 m respectively.

World positions are X, Y, Z in metres. Flat IDs append `/floor-2/flat-<number>`
to the building identity.

| Block | Street | Threshold | First stair bottom | Living-room goal |
| --- | --- | --- | --- | --- |
| Compact | −1013.364, 14.884, 67.755 | −1010.547, 14.991, 68.787 | −1002.151, 14.987, 73.932 | −1005.332, 20.981, 67.036 |
| Slab | 651.027, 23.074, 106.451 | 653.995, 23.448, 106.016 | 657.630, 23.444, 73.144 | 655.294, 29.438, 84.618 |
| Tower | 2.768, 1.289, −173.335 | −0.231, 1.231, −173.374 | −6.864, 1.227, −172.252 | −11.675, 7.221, −166.946 |

The three rows show the compact building, slab and tower. Each row shows
the floor cutaway, flat entrance and living room. These are separate renderer
captures of the selected buildings, floors and flats at seed 1. The renderer
furnishes the selected floor for inspection. The server run supplies the
movement evidence and the object counts.

![Three apartment floor cutaways, doorways and living rooms](prefab-walk-2026-12-10.jpg)

## Reproduced failures in priority order

1. **Blocked public doorway.** At 183630404 door 169, both players moved the
   leaf but stopped about 30 cm from opposite sides, even after yielding.
   The departing player remained at (639.351, 23.284, 144.897). A static
   contact at (639.650, 23.584, 144.855) persisted with the door open and the
   interior unloaded. The neighboring shell 286799353 has a coincident wall
   spanning the opening. Check shared facades when choosing exterior access.
   Cutting the neighboring wall without verifying its use would be unsafe.
2. **Raised entrance.** At slab door 163 the front rise measured 48 cm at
   2 m out. The player reached the landing by the side ramp. All three
   pursuers stopped at the front near (652.47, 22.90, 105.98). Guide street
   pursuit toward supported ramp approaches. At 258508950, door 684 faces
   a guarded 1.50 m drop. Both direct and side approaches failed. Check the
   other ground door 683 before treating this balcony as a street entrance.
3. **Stair crowd.** At 258508958 door 701 all three zombies entered.
   The player stopped on the first flight at (−8.796, −2.690, 198.960),
   waypoint 7/24. With pursuit disabled the same player completed 24/24
   waypoints to floor 2, flat 4, with 13 objects. Test yielding on the
   flight before changing stair geometry.
4. **Following after loss of sight.** One pursuer reached the first upper
   landing in each of the compact and tower walks. None reached floor 2
   during the recorded window. All three isolated room investigations
   succeeded. Check the last observed position and stair turn timing before
   changing target memory. The run does not establish a permanent stall or
   a furniture obstruction in these flats.

## Pursuit follow-up

I repeated the same server walks after adding entrance checks, side-ramp
guidance, stair reservations and pursuit based on the last observed crossing.
The three pursuers entered in all eight supported walks. The player reached
each furnished flat on foot and the isolated investigator entered every target
room. The count on the target floor is from natural pursuit, measured through
two seconds after player arrival. A zombie can lose the trail along the way.

| Building | Street door | Floor | Player waypoints | Pursuers on target floor | Isolated distance |
| --- | ---: | ---: | ---: | ---: | ---: |
| 183872195 | 208 | 1 | 14/14 | 2 | 1.596 m |
| 183872195 | 208 | 2 | 23/23 | 1 | 1.565 m |
| 183630400 | 163 | 1 | 19/19 | 1 | 1.588 m |
| 183630400 | 163 | 2 | 25/25 | 1 | 1.578 m |
| 258508948 | 678 | 1 | 14/14 | 1 | 1.552 m |
| 258508948 | 678 | 2 | 22/22 | 0 | 1.581 m |
| 258508958 | 701 | 2 | 24/24 | 1 | 1.597 m |
| 258508950 | 683 | 2 | 25/25 | 1 | 1.559 m |

Door 163 went from zero entrants to three via the side ramp. At door 701
the player previously stopped at waypoint 7 with pursuers present. The same
run now completes with a pursuer upstairs. In 258508950 the entrance check
rejected the drop at 684 and chose 683. In **183630404** it rejected both the
wall at 169 and the drop at 171. The walk reports no supported street entrance
before placing any players there. Access to that block still requires a
geometry change. The map, colliders and basement threshold rules are unchanged.

## Reproduction

Run from the repository root with the published map and multiplayer tests enabled.

```bash
cmake --build build -j4 --target audit_prefab_interiors walk_prefab_interiors test_apartment_renderer
./build/audit_prefab_interiors output/godollo.glb --check-common
for id in 183872195 183630400 258508948; do
  ./build/multiplayer/walk_prefab_interiors output/godollo.glb "building_way_${id}_0" --floor 1
  ./build/multiplayer/walk_prefab_interiors output/godollo.glb "building_way_${id}_0" --floor 2
done
# Additional supported walks and stair control
for id in 258508950 258508958; do
  ./build/multiplayer/walk_prefab_interiors output/godollo.glb "building_way_${id}_0"
done
./build/multiplayer/walk_prefab_interiors output/godollo.glb building_way_258508958_0 --no-pursuit
# Expected rejection of both street entrances
./build/multiplayer/walk_prefab_interiors output/godollo.glb building_way_183630404_0
# Requires a display and OpenGL
./build/test_apartment_renderer build/compact output/godollo.glb building_way_183872195_0 building_way_183872195_0/floor-2/flat-6
./build/test_apartment_renderer build/slab output/godollo.glb building_way_183630400_0 building_way_183630400_0/floor-2/flat-19
./build/test_apartment_renderer build/tower output/godollo.glb building_way_258508948_0 building_way_258508948_0/floor-2/flat-0
```

A successful run requires a player crossing, a furnished room reached on foot,
a chase starting when enabled and a successful isolated investigation.
The per-zombie output separately records how far natural pursuit got.
