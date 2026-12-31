# Simulation spatial queries and candidate reuse

This is a source inventory and optimization design aid, not a measured ranking
or an implemented frame-wide query cache. Frequencies below describe call sites;
one call can traverse many index nodes and test many candidate objects. Movement
subdivisions and collision retries can issue several calls per actor update.

The standalone loop is in [main.cpp](../src/main.cpp); authoritative multiplayer
simulation is in [server/world.cpp](../multiplayer/server/world.cpp). Both advance
movement and rigid-body simulation at 60 Hz. Standalone frames can contain zero
or several steps; queries and movement events occur per solved step. Server
player input processing can repeat movement within one tick. Client prediction
can replay movement too; an application frame is not a universal query epoch.

## Queries during movement and regular updates

| Query and purpose | Caller and cadence | Existing acceleration or reuse | Useful reuse boundary |
| --- | --- | --- | --- |
| Zombie visibility for network updates | [Server selection](../multiplayer/server/zombie_selection.cpp) per player at 20 Hz | [The replication grid](../src/zombie_spatial_index.cpp) caches up to eight neighborhoods of occupied cell keys with 20 m extra coverage. A new or vacated cell invalidates overlapping neighborhoods. | Nearby observers can share covered searches. Read current bucket membership and bounds every time. Preserve each observer's range, cell order, camera, shadow volumes, previous membership and cap. |
| Walking support: surface height, normal and type under feet | `CollisionWorld::walkingGroundAt`; player ground snapping, zombie movement and step attempts; often several times per movement update | Static triangle BVH; scenario routes and sparse gameplay behavior entries retain a bounded `WalkingGroundCache`; live boxes checked separately | Reuse static candidate triangles within a covered patch; recompute exact support for current X/Z and height limits. A terrain-grid lookup would only replace the terrain part. |
| Body contacts: capsule overlaps and penetration depths | `CollisionWorld::contacts` / `visitContacts`; zombie movement streams blockers, player/step callers retain contact lists | Static triangle/trunk BVHs; scenario routes and sparse gameplay behavior entries cache bounded `ContactCandidates`; door/box poses remain live | Gather conservative static candidates for the whole movement envelope, including all corrections and step lifts; retest exact contacts at every attempted pose. |
| Living zombie neighbors: swept body collision and sliding | `ZombieCrowd::constrainFrom` on each nonzero segment and slide | Shared 1 m X/Z grid, 8 m sector population proof for isolated sweeps and lazy reuse of live cell buckets | Reuse covers the exact padded cells in one sector. Every sweep retests current feet in the original order with the shared budget. |
| Player/living-zombie movement boundaries | `ZombiePlayerCollision`, through explicit player/zombie contact policies during movement, stance checks and step attempts | Authority reuses the living zombie grid; clients publish only tracked replica bodies into a separate lightweight grid. NPC queries compare the current behavior-step player bodies (at most eight in multiplayer). Exact vertical spans and prone boxes are retested at every pose. Root lunges retain their own swept player-contact selection for damage. | Character contacts stay live outside static contact caches. Preserve body publication on movement, death and interest removal; client prediction/replay uses the same query path without initializing authority simulation indexes. These contacts do not supply ground or weapon occlusion. |
| Living zombie neighbors: pursuit spacing and passing | `ZombieCrowd::chaseDirection`; each direct movement update outside the final 15 cm | Same crowd grid and current feet; 1.5 m radius with vertical filtering; at most 64 candidate tests, separate from collision's budget; no visibility queries | Steering candidates cover a wider neighborhood than short collision sweeps. Any reuse must preserve coverage, current positions, deterministic direction and overflow fallback. |
| Scene clearance for pursuit spreading | `zombieHasPassingClearance`; only when crowd steering would change the direct heading | Contact BVHs and live doors/props; early exit at an obstructing side within the body's height, with 3 m padding; floors/ceilings ignored | A larger neighborhood than movement contacts; any reuse must cover that padding and current dynamic geometry. This query casts no visibility rays. |
| Congested chase flanking | `zombieFlankDestination`; only direct behavior movement, with decisions after 0.45 s of poor inward progress and a 4–5 s retry delay | Previous solved velocity and sparse behavior-owned arc intent; selected attempts and active arcs use the existing 3 m scene-clearance query, with no extra neighbor scans or visibility rays | Retain the remembered target and fixed side; reset on target changes, attack entry, house routes, obstacles and timeout. Normal movement still validates every accepted step. |
| Local doorway guidance and passage queues | `ZombieCrowd::doorwayDestination`; each direct pursuit movement | Door hinge-sweep grid selects apertures within 4 m, including current opening angle; at most 64 requests per door, stable crossing priority and stale-request expiry; no visibility queries | Requests retain movement intent and the original entry side only while the local aperture remains applicable. Current door geometry/angles and collision results are read again each step. |
| Player house membership | `PlayerHouseState::update`; first observation, then every 3 simulation seconds | Immutable building footprint BVH; exact concave/ring containment and shell height ±10 m; explicit outside state | Metadata is independent of interior residency. Keep the cached ID stable between samples and own it per player. |
| House investigation route | `ZombieHouseInvestigation::prepare`; investigation entry, changed target room or graph generation | Per-resident room/door/ramp graph with supported same-floor paths; sparse actor routes, static target cache; no sight queries | Copy route waypoints and retain building/generation IDs, not pointers into evictable graphs. |
| Indoor search and follow-up sounds | `ZombieHouseInvestigation::stepSearch` and `followNoise` | Select a neighbor through local door edges at scan completion, at most twice per search. Audible events use the hearing grid and the resident graph. | Retain progress for sounds in the same room. Reuse normal staggered sight checks and cancel the search on a graph generation change. |
| Current navmesh polygon | `ZombieNavigation::follow`; navigation refreshes, about 10 Hz for distant scenario movement including physical fallback; nearby movement and numerical recovery can refresh every step | Immutable navmesh spatial index; destination polygon retained; certified coverage regions retain the current polygon | Reuse the current polygon only while geometric containment remains proven; cross-boundary moves retain a complete fallback. |
| Navmesh segment coverage | `Mesh::segmentClear`; scenario velocity validation, waypoint shortcuts, numerical corner handling and final physical movement guard | Exact same-polygon endpoint tests, certified convex coverage rectangles, plus the last exact validated X/Z step | Reuse an identical step or a segment wholly inside a certified rectangle; leaving coverage uses a full check. Route invalidation clears certificates. |
| Tree trunks near the steering horizon | `CollisionWorld::nearbyTrunks`; scenario follow when a nonzero preferred velocity is available | Separate trunk BVH, bounded padded TrunkCandidates per scenario actor, preallocated output and overflow detection; Detour skips sampling when no obstacles exist | Cached static trunk IDs retain original BVH order and are filtered for current height/range. World changes or movement outside coverage refresh the cache; overflow uses the BVH. |
| Player-proximity zombie activation | [ZombieLayer::updateBehaviorImpl](../src/zombie_behavior.cpp) per update | Standalone [retains sorted IDs](../src/zombie_spatial_index.cpp) from the 20 m grid. Multiplayer marks each player's candidates in a shared bitset and visits the union in ascending order. | Reuse the standalone list while the rectangle covers the same cells and no ID enters or leaves it. Every step checks current eligibility and exact 3D distance. See [measurements](benchmarks/activation-shadows-2026-12-21.md). |
| Player visibility and attack visibility | `observeZombiePlayer` for scheduled sight, `sampleZombieSight` for close attacks, both via `CollisionWorld::perceptionBarrier` | Range and FOV rejection, scene and trunk BVHs, live doors and boxes, shrub BVHs and [mapped plant cells](../src/crop_cover.cpp). Observations use staggered 0.1/0.2/1 s periods and attacks use 0.1 s | Share one rig pose per player per step. Check three central points, plus four side points only within 30 m under cover. Reuse static plant geometry for up to 1,024 cells. Each ray tests current occluders independently. |
| Automatic sleep guard watch | `SleepGuardWatch::update`; immediately on entry, then every 5 simulated seconds per guard | Existing living-zombie index; exact 50–100 m day/night range; nearest 20 candidates; approach-velocity rejection before at most 20 head visibility rays | Retain the per-guard observation deadline and scratch storage. Sample authoritative head poses only for selected incoming actors; never scan the complete population or use a stale rendered pose. |
| Sleep noise wake-ups | `SleepPlan::hearNoise`; once per emitted authoritative noise, per sleeper/guard until someone hears it | At most eight player ear positions; distance-only attenuation; strictly above 30 dB received level; no scene rays or crowd scan | Dispatch the same event once to the audience-filtered AI handlers and sleep logic. Zombie-impact and door-break player-only events must never feed back into AI hearing. |
| Door activation near moving objects | `DoorLayer::activateNear`; each fixed step around player/camera, each box, each ragdoll, and each active grenade during preparation | Immutable hinge-cell index and idempotent activation of previously activated doors | Gather hinge-cell candidates once per distinct covered region; retain every original exact sphere test, including differing radii. A cell ID alone does not prove the whole cell is within an activation sphere. |
| Zombies near active door sweeps | `ZombieDoorCollision::prepare`; once per fixed step, one query per active door | Zombie 20 m grid; exact horizontal/vertical filtering; selected stable IDs sorted and deduplicated | Nearby doors may share conservative bucket/candidate gathering. Re-evaluate against the correct zombie-state phase and each door's own sweep. |
| Static scene faces for rigid-body collision meshes | `PhysicsScene::prepare` for each box; `Grenades::prepare` for each active grenade | `PhysicsScene::ensureNear` checks 16 m cells and imports each cell/triangle only once | Already persistent region reuse. Repeated preparation often checks cell membership without traversing scene geometry again; measure these separately. |
| Box candidates for contacts, support, pushing and sight | `BoxLayer::query` selects live bodies for movement, support and sight. Player pushing is an explicit action. | Box3D `OverlapAABB` filters by category and layer owner. [Capsule contacts](#capsule-contacts-with-movable-props) visit parts on demand. | Candidate IDs may be shared for a covered volume at the same physics state. Exact tests need current box poses. Cached results must include newly spawned or explicitly moved boxes. |
| Rigid-body contacts and continuous collision | `PhysicsWorld::step`; fixed 60 Hz steps, potentially several steps per application frame, with Box3D substeps | Box3D's own broad phase/contact machinery | This is a separate engine-owned system; do not duplicate it with an application-wide all-body neighbor cache. |
| Detached limbs for wandering dogs | `DogLayer::findFetchPart`; every 5 simulation seconds per wandering dog, at most 10 visibility rays within 100 m | Box3D `OverlapAABB` filtered to detached limbs, exact 3D distance and nearest-ten selection; generation-bearing body IDs and metadata lookup | No separate spatial index. Refresh category proxies on severing, remove metadata before body destruction, exclude claimed limbs, and recheck target availability before pickup. |
| Dog spacing and passing | `DogLayer::steeringDirection`; direct movement without a doorway hint | Existing dog-only grid, exact 1.5 m and dog-height filtering; at most 64 contributing neighbors, direct fallback on overflow; padded dog-height contact clearance before spreading | Keep live dog positions, original targets and actual collision constraints; never add humanoid IDs or visibility rays. |
| Dog doorway passage | Dog-owned `DoorwayGuidance::destination`; direct movement updates | Indexed apertures within 4 m; dog-sized body clearance, separate dog-only requests and owners; no sight rays | Geometry queries/algorithm are shared with humanoids, but passage reservations and movement grids are independent. |
| Dog scent ascent and hunting paths | `DogLayer::tryStartHunt`; staggered once-per-second scent checks, five-second failed-attempt cooldown, at most four hunt-entry decisions per step | Sparse 20 m scent cells; strictly increasing distance-normalized ascent; peak plus up to two predecessors; immutable navmesh index/component labels and dog-owned route/search controller | Keep scent diffusion synchronous. Do not share mutable dog/zombie routes or turn failed entry attempts into behavior changes. |
| Grenade/tree overlap | `Grenades::update` for every active grenade when trunks exist; bounded retries on contact | `CollisionWorld::trunkContact` through the trunk BVH | A conservative local trunk list could serve retries; resolve each corrected sphere position independently. This fallback is overlap-based, not a continuous sweep. |
| Grenade throw clearance | `Grenades::canThrow`; each captured combat weapons update while a grenade is equipped, or per server input evaluation; checked again in `throwFrom` on an accepted throw | Body contact query at the eyes through `CollisionWorld` | Reuse within the same unchanged decision, or defer unnecessary readiness checks if weapon/input semantics permit. This is currently recurring even without a throw; a frame cache must account for the changing eye and obstacle poses. |
| Undergrowth contact along the player's swept path | `UndergrowthEmitter::update` checks accumulated paths about every 0.05 s or when its path buffer fills. Idle and discontinuity checks skip work. | Swept bounds query shrub and scrub indexes and the [mapped cell index](../src/crop_cover.cpp). Rows and dense bases share the zombie sight cache. | Overlapping plants share one cadence. Reuse candidates only while the entire accumulated path and body dimensions remain covered. |
| Audible zombie candidates | `SceneAudio::update`, standalone client audio; normally one query every 0.2 s | Zombie grid query at 42 m; current positions/deaths read every frame, audio backend applies audible range | Already amortized at 5 Hz; its cadence and radius are audio semantics, not a collision neighborhood. Preserve its reset behavior when the layer changes. |
| Nearby door sound emitters | `SceneAudio::update`; current door colliders within a 40 m half-extent box each audio update | Door hinge-sweep grid; current panel angle and pose read for slam tracking | Cache conservative door IDs while listener coverage is valid; current angles/poses still need sampling. |

Implementation entry points:

- Shared geometry queries: [collision_world.hpp](../src/collision_world.hpp),
  [collision_world.cpp](../src/collision_world.cpp),
  [door_layer.cpp](../src/door_layer.cpp), [box_layer.cpp](../src/box_layer.cpp).
- Motion: [fps_controller.cpp](../src/fps_controller.cpp),
  [player_stance.cpp](../src/player_stance.cpp),
  [character_step.cpp](../src/character_step.cpp),
  [zombie_movement.cpp](../src/zombie_movement.cpp),
  [zombie_crowd.cpp](../src/zombie_crowd.cpp),
  [zombie_crowd_steering.cpp](../src/zombie_crowd_steering.cpp),
  [zombie_navigation.cpp](../src/zombie_navigation.cpp),
  [zombie_path_follow.cpp](../src/zombie_path_follow.cpp).
- Other recurring callers: [physics_scene.cpp](../src/physics_scene.cpp),
  [physics_world.cpp](../src/physics_world.cpp),
  [zombie_door_collision.cpp](../src/zombie_door_collision.cpp),
  [undergrowth.cpp](../src/undergrowth.cpp),
  [scene_audio.cpp](../src/scene_audio.cpp).

### Capsule contacts with movable props

`CollisionWorld::visitContacts` delivers dynamic contacts in order through
doors, ordinary props, ground items, vehicles and eligible characters. A
clearance check can stop at the first **blocking** contact. A harmless floor
or overhead contact still lets the caller inspect the next part. Callers
that select the deepest penetration continue through all contacts.

For movement contacts, ground support and coarse traveler sweeps,
[CollisionWorld](../src/collision_world.cpp) checks for an empty region
once when two or more distinct prop, ground item and vehicle layers share
one Box3D world. The query accepts every shape category. A possible hit
keeps the original layer order, ownership checks and narrow-phase tests.
With separate worlds or just one layer it goes directly to those tests.
Door and character contacts stay independent. The shared world identity
is refreshed on attachment changes, and every query reads current bodies.

`BoxLayer::query` collects each candidate body once. A single overlapping
shape can admit an entire piece of furniture, so `BoxLayer::visitContacts`
transforms its parts one at a time in authored order. For a box, the distance
from the bounds of the capsule axis to the box in local space is a lower
bound on the distance from the axis itself. Only a gap exceeding the radius,
skin and Box3D speculative margin skips the exact test. This also applies to
capsule pushes, which still select the deepest contact per body. Ray queries
and oriented-box tests keep their own intersection rules.

#### Crowded street check, 2026-12-12

The [fixed-step walk](BENCHMARKS.md#first-person-gameplay-walk) compared
release builds before (`e206245`) and after the change on a Radeon 660M.
Both used the standalone viewer at frozen noon with audio off, 100 zombies
within 150 m, `--spawn -526.465 296.095 --benchmark-walk -90` and the
single-image cache. The 720p run used defaults. The 540p run used 250 m,
no shadows, no ambient occlusion and skipped the highest detail level.

| Profile | Frames per launch | CPU simulation, ms | Completed frame, ms | Time saved | Faster blocks |
|---|---:|---:|---:|---:|---:|
| 720p, original first | 2,040 | 2.461 → 1.892 | 4.026 → 3.411 | 15.3% | 15/16 |
| 540p, optimized first | 3,000 | 2.309 → 1.758 | 3.484 → 2.945 | 15.5% | 24/24 |

In a separate 720p pair with `--profile`, the zombie `contact props` stage
fell from 0.723 to 0.213 ms per simulation step. Both runs averaged 398.24
layer queries per step over all 2,040 steps. The new stage includes the
visitor's work as each contact arrives.

Each block timed 96 frames after warmup. All 80 paired scene color and
depth samples matched, as did block-end positions and visible actor counts.
The crowd limited travel to 6.1 and 7.3 m respectively. Each frame included
one simulation step. Quieter streets, GPU-bound scenes and network clients
can see smaller gains.

## Queries triggered by events

These can be repeated or expensive, but precomputing them every frame would
create work in frames where the event never occurs.

| Query | Trigger and current implementation | Reuse consideration |
| --- | --- | --- |
| Zombies that can hear a noise | Each `ZombieLayer::makeNoise` event: radius query through the separate grid of living zombies with behavior entries, then idle-state and exact attenuation checks | The behavior pool owns membership; movement and explicit bulk rebuilds update positions. Broad sounds examine only active entries; short sounds retain local cell queries. Preserve event order, levels and state changes. Do not merge their effects into one observation. |
| Shot target and world occlusion | Each accepted bullet/pellet: `ZombieSpatialIndex::queryRay`, conservative shooting bounds, then exact pose/hit checks and a world visibility segment | Pellets may share conservative candidates, but directions, hit poses and intervening deaths differ. The ray query walks padded grid strips inside current occupied bounds, with an occupied-cell scan when a sparse/extreme walk would cost more. It remains unbounded in shooting distance. |
| Multiplayer firearm hit selection | Fresh held firearm input: `Renderer::traceZombieShot` queries the existing `ZombieVisibility` block/group/member bounds, then tests last-displayed actor transforms and animation frames plus client world occlusion | Reports are reused within one rendered frame when several input ticks run. Numbered commands bind reports to authoritative firing decisions; the server applies accepted claims without another spatial query or historical index. Standalone shooting retains the preceding row. |
| Zombie blast victims | Each explosion: `queryLivingNear` then center distance, world line of sight and ragdoll activation | Query once for the blast event. Validate IDs after each mutation; different explosions can change survivors and rigid bodies. |
| Sword and axe hits on dogs | Each active melee update: dog-only grid query padded by animated asset reach, world-bounds filtering within 2.5 m of the camera, then finite sword segments or axe volume sweeps | `DogMeleeQuery` lazily poses each intersected dog once and reuses its world-space triangles for this update. Axe casts also cache target colliders. Retest death/removal per query; refresh candidates and geometry on the next update. Firearm dog traces retain their population/ray path. |
| Axe hits on zombies | Each active `AxeCombat::update`: one living-zombie grid query plus corpses created by this cut; head hull, square-handle hull and separate leading edge swept in 1/360 s angular steps | `ZombieMeleeQuery` reuses one posed set of limb capsules, remaining torso/head triangles and joint spheres. `melee_sweep` uses Box3D convex shape casts and distance refinement of angular vertex motion; the vertex chords approximate the arc to under 0.1 mm per axe step. Contacts are ordered before damage/severing; refresh the changed actor immediately after a sever. Camera/impact visibility and first-solid-contact stopping remain authoritative. |
| Rigid bodies affected by a blast | Each explosion: Box3D AABB overlap, deduplicate bodies, distance and world line of sight | Already event-local candidate gathering. Keep body ownership and collision-category filtering. |
| Box/door selection for grabbing | Interaction press: nearest box/door rays and world line of sight | `PlayerInteraction::press` selects with a ray, then the selected interaction handler repeats its ray. Passing the selected hit through the same event could remove duplication without a frame cache. |
| Interior prop support and collision-region import | First interior population following door interaction; terrain support samples and `PhysicsScene::ensureNear` | Setup for that interior, not recurring per-zombie movement. Preserve publication of new boxes to later queries. |
| Spawn/placement checks | Player spawn or scenario/population loading: ground, clearance, building containment and navmesh endpoint checks | Cold setup. Exclude it from steady-state query rates and simulation timing. |

Sources: [zombie_behavior.cpp](../src/zombie_behavior.cpp),
[zombie_shooting.cpp](../src/zombie_shooting.cpp),
[zombie_layer.cpp](../src/zombie_layer.cpp), [grenades.cpp](../src/grenades.cpp),
[player_interaction.cpp](../src/player_interaction.cpp),
[object_interaction.cpp](../src/object_interaction.cpp),
[door_interaction.cpp](../src/door_interaction.cpp),
[interior_objects.cpp](../src/interior_objects.cpp).

The shooting grid keeps occupied X/Z endpoint counts as buckets change, so a
bullet can clip its unbounded ray to the current occupied area without a full
cell scan. Its padded strip walk retains touching boundaries and stable ID order.
A work estimate selects the occupied-cell scan for sparse layouts or very wide
padding; extreme coordinates retain the slab path. The CPU-only
[ray benchmark](../tests/benchmark_zombie_spatial_rays.cpp) measures both queries
and the added bucket-change maintenance. See the
[comparison report](benchmarks/zombie-ray-grid-2026-10-28.txt) for workloads,
results and limitations.

Camera, sun-shadow, flashlight and vegetation LoD visibility queries are rendering
queries, outside this simulation inventory. Their result sets do not define
collision or AI membership. Ragdoll pose synchronization and grid/bounds updates
are maintenance work, not spatial searches; record their costs separately.

## Reusing live crowd cells

After the empty-sector check, a short sweep contained within the mover's
8 m sector can reuse the sector's candidate table. It holds a bit per known
cell and 64 pointers to live 1 m buckets. A known cell with a null pointer
is empty. An unknown cell still needs a hash lookup. The table costs 520
bytes on a 64-bit build and is allocated only on first use. Multiple bodies
can share it across queries and ticks. Empty sectors release their tables.

Bucket vectors live in stable hash map nodes. First insertion publishes the
bucket and last removal clears its slot before the node is erased. Growing
a bucket or swapping its members keeps the vector itself in place. Copies
rebuild sector ownership with cold tables. No positions or contact results
are cached. Each slide computes fresh padded bounds and reads current feet.
Boundary crossings and the sparse occupied-cell fallback use the original
searches. The order and 64-test budget apply to the same candidates.

The [cache-locality audit](benchmarks/zombie-locality-2026-12-21.md#collision-and-pursuit)
tested sharing these tables with pursuit steering and compared packed
body records with a separate array of positions. The shipped steering
query still looks up each cell directly.

## Precomputing zombie neighbor candidates

An array indexed by stable zombie ID is a useful possible interface. A compact
layout avoids allocating one vector per actor:

```text
offsets[id] .. offsets[id + 1]  -> range in neighborIds
neighborIds                   -> flat array of candidate zombie IDs
```

Per-actor lists remain a proposal. The current crowd shares live buckets
and keeps current body state by ID. `beginStep()` resets counters and retains
the sector tables. Only moving actors query neighborhoods, and idle living
actors remain collision obstacles. Corpse/removed actors are excluded.

Moving the same one-off neighborhood query to the start of a step and storing
its answer adds memory traffic without inherently reducing discovery work.
Savings need a concrete source: visiting cell pairs together, discovering an
unordered pair once and publishing both directed entries, or reusing a candidate
list across several subsegments/slides or consumers. Test sparse and dense
populations separately; eager lists for stationary actors can be wasted work.

Construction must use the spatial grid, not all N-squared actor pairs. With
bounded search regions, expected storage/work scales with actor count plus the
number of emitted candidate references. Dense or overly padded regions can
still produce quadratic pair counts. As an illustration, 100,000 actors with
16 directed neighbor IDs each need about 6.4 MB for 32-bit IDs plus 0.4 MB for
32-bit offsets. An average of 64 neighbors needs about 26 MB total. These are
examples, not safe hard limits; check allocation/index overflow explicitly.

Cache candidates, not final collision answers:

1. Build after the relevant physics synchronization and before the intended
   zombie movement phase, rather than assuming the start of a display frame is
   the correct state. The standalone and server update order differs.
2. Cover both actors' maximum displacement for the whole reuse interval, body
   radii, skin and collision-adjusted paths. A current-radius snapshot can miss
   actors that move into collision later. Use a proven bound or refresh/fallback;
   do not rely on average speed or an unbounded teleport fitting a margin.
3. During resolution, read neighbors' current committed feet from the body array
   and repeat exact swept/vertical checks. Existing behavior is sequential: later
   moves see earlier committed moves. Resolving everything against old snapshot
   positions would change collision semantics and can create overlaps.
4. Preserve actor processing order, tie decisions and neighbor-budget behavior.
   `neighborBudget == 64` bounds attempted tests across one movement's segments;
   it is not a guarantee that only 64 potentially colliding bodies exist. The
   current exhausted-budget behavior stops safely. A truncated list must never
   be treated as complete. Overflow needs a complete fallback or a safe stop.
5. Invalidate or refresh for spawns, removals, deaths, teleports, population/world
   replacement, changed body dimensions or any movement beyond the covered
   envelope. Include stationary obstacles even if only movers receive lists.

Pairs are symmetric for candidate discovery; movement decisions are not. One
pair test or one stored collision outcome cannot replace both actors' different
directed sweeps against the evolving scene state.

## Other opportunities and measurement

Static geometry/trunk candidates within a covered region can outlive a frame;
there is no need to rebuild them solely because the display frame changed.
Body contacts are especially interesting because resolution revisits nearby
geometry at several poses. A candidate set must cover every queried capsule,
including stance changes, ground corrections and step attempts, or fall back.
Keep moving door/box poses and newly created objects separate from immutable
geometry caches. A cached height or visibility boolean generally has a shorter
validity than the candidate objects used to calculate it.

Door activation regions and active-door zombie queries can overlap. Deduplicating
covered bucket discovery is worth measuring, while retaining each distinct
range/height test. Audio and undergrowth already amortize queries; their existing
cadences should not be replaced with eager per-frame queries without evidence.

Interaction selection repeats the chosen box or door ray inside its handler.
Investigate reusing that result while preserving event behavior. The
[multiplayer activation measurements](benchmarks/crowd-and-interiors-2026-12-19.md)
cover the separate change that removed the extra search for the first player.

For each proposed cache record discovery calls, index-node/bucket visits, emitted
candidates, exact tests, cache builds/reuses/fallbacks, memory and total update
time. Distinguish no candidates from no query: sparse crowds can spend time in
empty cell lookups without incrementing `neighborChecks`. Measure cache building
and reading together, and keep successful output independent of the cache path.

Check candidate completeness and movement against an independent reference for
sparse/dense crowds, cell crossings, large timesteps, slides, existing overlaps,
multi-floor separation, blocked doors, stationary actors, deaths and teleports.
Compare event results, stable collision order and safe budget exhaustion as well
as final positions. Include moving doors/boxes and server/prediction ordering
when sharing candidates beyond one subsystem.

Start with the focused query/crowd/movement tests under `tests/`. Use
[BENCHMARKS.md](BENCHMARKS.md) for performance measurement and retain the
[CPU/GPU overlap caveat](benchmarks/cpu-gpu-overlap-2026-10-22.txt): a CPU-side
change can alter GPU elapsed time indirectly on the tested integrated hardware.
This inventory adds no query batching or simulation behavior changes.
