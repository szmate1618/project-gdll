# Remaining correctness tasks

Numbers are stable identifiers for review follow-ups.

- [ ] **1. Preserve the last good map when companion publication fails.**
  In [generate.py](../src/generate.py), the validated pending GLB replaces the
  published map before `report.json` and `ATTRIBUTION.md` are written. A failed
  companion write leaves a new map alongside old metadata despite generation
  reporting failure. Stage all three outputs before publication and roll back
  already replaced files if publication fails; the existing
  [fence updater](../src/fence_scene_update.py) provides a rollback pattern.
  Acceptance: inject failures in report/attribution staging and replacement,
  verify all previous outputs remain byte-identical, and cover first generation
  where no previous outputs exist. Use synthetic fixtures; do not regenerate
  the user's town.

- [ ] **4. Guarantee road and railway surface clearance between probes.**
  [terrain_surfaces.py](../src/terrain_surfaces.py) checks triangle centroids
  and edge midpoints, which can miss terrain ridges inside a surface triangle.
  A 15 m terrain grid with at most 2 m of relief, 8 m road sampling, and a 2 cm
  offset can still leave a road 8 cm underground. Compute clearance against
  the actual rendered terrain triangles, including interior terrain vertices
  and edge intersections, or split surfaces along those triangles. Preserve
  shared seams and both road/railway callers; inspect
  [terrain_profile.py](../src/terrain_profile.py) for existing grid-crossing logic.
  Acceptance: independently compare surface and terrain heights at intersections
  and interior extrema, rather than repeating the implementation's four probes.
  Include the north-to-south height grid `[[1.5, 1, 1.5], [1.5, 0, 2],
  [1.5, 1.5, 0.5]]` over east/north bounds `(-6, -5, 24, 25)`, with a primary road from
  `(0, 4)` to `(24, 4)`; check clearance at `(2, 2)` as a regression.

- [ ] **6. [P2] Enforce self-contained multiplayer model assets.**
  [scene.cpp](../multiplayer/scene.cpp) fingerprints selected files, but
  [the model loader](../src/model.cpp) follows external buffer/image references
  inside GLBs. Changing an external `geometry.bin` can move a wall from 5 m to
  10 m while leaving the GLB and multiplayer fingerprint identical. Peers can
  therefore pass the handshake with different collision worlds. Normal generated
  runtime GLBs are self-contained; this was reproduced with a synthetic asset.
  Reject external buffer/image references for every model multiplayer loads,
  including map, tree/forest and zombie models. Embedded binary data and inline
  `data:` URIs remain valid. Keep single-player external-file support; inspect
  [guardrail validation](../src/guardrail_layer.cpp) for an existing strict check.
  Acceptance: synthetic GLBs with external buffers or images are rejected before
  joining, embedded equivalents load, and single-player external assets still
  work. Cover the multiplayer model-loading paths, not just the map extension.

- [ ] **7. [P2] Preserve skin-specific inverse binds for shared joints.**
  [animated_model.cpp](../src/animated_model.cpp) stores one inverse bind matrix
  per skeleton joint, so the last skin overwrites earlier skins' bindings.
  Baked animation uses the correct per-skin matrices, but hit geometry and live
  ragdoll skinning can disagree; a two-skin fixture showed a 2 m displacement.
  **Appears dormant with the current prepared zombie assets and their LoDs:**
  none has conflicting inverse binds for a shared joint, so this does not appear
  to affect current gameplay. Preserve the skin association through loading,
  hit queries, and ragdoll rendering before supporting assets with this layout.
  Acceptance: a synthetic asset with two skins sharing a joint but using
  different bindings keeps baked vertices, hit geometry, and the initial GPU
  ragdoll pose consistent for both skins.

- [ ] **8. [P2] Preserve unskinned animation at ragdoll handoff.**
  [zombie_renderer.cpp](../src/zombie_renderer.cpp) forces ragdolls to frame zero,
  including primitives still using baked animation instead of live skinning.
  An animated unskinned primitive can therefore jump when shot, before physics
  advances; a synthetic animation showed a 0.5 m frame difference.
  **Appears dormant with the current prepared zombie assets and their LoDs:**
  none has unskinned mesh nodes, so this does not appear to affect current
  gameplay. Preserve the captured clip, frame, and interpolation for primitives
  that remain baked, including the multiplayer snapshot handoff.
  Acceptance: GPU captures immediately before and after a shot, without a physics
  step, show no pose jump for mixed skinned/unskinned and fully unskinned assets;
  cover idle and locomotion clips while keeping skinned ragdolls working.

- [ ] **9. [P1] High priority — Fix Z-fighting on shared building walls.**
  In the Máriabesnyő mission 1 starting house (OSM way `295246189`), turn
  slightly toward the kitchen window beside the clock. A 0.1° turn can make
  the window disappear behind plaster. The neighboring building (way
  `549427713`) shares two exact footprint edges with the house. Both buildings
  render a wall in the same plane.

  For both maps, detect the shared length and height of each wall pair during
  [building generation](../src/buildings.py). Keep generated [doors and
  windows](../src/building_details.py) off the shared area, preserve openings
  on exposed sections and keep each building's collision shell closed.

  - **Offset the two rendered faces.** Try moving each shared face 0.5 mm
    perpendicular to the wall toward its own interior, creating 1 mm of
    separation. This small change preserves independent meshes, materials
    and visibility. Both faces still render, depth precision can erase the
    separation at a distance, and gaps can appear where the offset ends.
  - **Render one double-sided wall.** Split both facades at the overlap
    boundaries and emit the shared area once. This removes the competing
    surfaces at any distance without tuning an offset. It requires precise
    joins and a way to keep the correct material visible from each side
    when either building is culled or changes level of detail.

  Verify both sides of the kitchen wall during small camera turns and across
  detail transitions. Check partial overlaps, unequal heights, corner contacts
  and narrow alleys for flicker, gaps or missing openings. Confirm collision
  geometry stays unchanged and entrances remain usable.

- [ ] **10. Add periodic campaign checkpoints.**
  Capture a consistent campaign save at safe points during play, starting with
  a 60-second interval. Defer while an inventory transfer is in progress.
  Encode and write in the background, preserve the last good save on failure,
  and ensure an older save cannot overwrite a later withdrawal or victory.
  Use the [beta diagnostics](../multiplayer/README.md#closed-beta-diagnostics)
  when investigating interruptions. Test abrupt exit and recovery, failed writes,
  and server tick times during saves. See [campaign saves](../multiplayer/server/world_campaign.cpp).

- [ ] **11. Tentative — Consider running the hosted server in its own process.**
  Keep [integrated hosting](../multiplayer/client/main.cpp) as the current
  design. Evaluate whether guests could keep playing through a fatal graphical
  client crash while the host relaunches and rejoins. Compare total memory use
  and startup time on the same map. Verify deliberate shutdown, host controls
  and cleanup on Linux and Windows before deciding whether to adopt it.

- [ ] **12. Test the Windows 11 beta build with Smart App Control enabled.**
  Set Smart App Control to **On** and launch the [packaged client](../multiplayer/windows/README.md)
  as a standard user. Verify that a player can join a session and record any
  blocked executables or DLLs. Verify that the game remains playable if
  Windows blocks `GodolloCrashReporter.exe`.

- [ ] **13. Sign Windows executables before the commercial release.**
  Consider [Certum Standard Code Signing in the Cloud](https://shop.certum.eu/standard-code-signing-in-the-cloud.html)
  for individual publishing. Sign and timestamp the Windows client, dedicated
  server and `GodolloCrashReporter.exe`. Verify the signatures in the final
  release package before publishing on Steam.

- [ ] **14. Review all game objects for definitions still hardcoded in C++.**
  Check where each object's geometry, dimensions, colors, materials and weight
  are defined, including objects that already use the item system. List any
  remaining hardcoded properties, their source files and which could move to
  the [existing TOML item system](../storage/items/README.md).

- [ ] **16. Account for contact area in blunt melee damage.**
  Estimate the contact area from the shape and orientation of the part that
  [hits the target first](../src/crafted_combat.cpp). At equal impact energy,
  a narrower contact should concentrate the impact and deal more damage.
  Test this by striking with the narrow side and broad face of the same
  crafted part. Keep both hits blunt, with no special tags for striking
  surfaces. Preserve cutting edge, thrust point and dismemberment behavior.

- [ ] **17. Revisit guest crash recovery only if normal campaign rejoining proves inadequate.**
  We tried a 90-second slot reservation and a reconnect token saved for up
  to two minutes using Windows DPAPI or a private Linux file. We abandoned
  that approach as too complex for co-op. The longer wait also left players
  vulnerable. Suspending them raised further issues with extraction, sleep
  and vehicles. Keep [30-second in-memory reconnects](../multiplayer/README.md#reconnecting-during-play)
  and let returning guests rejoin with their surviving campaign operator.

- [ ] **18. Tentative — Reconsider zombie spacing around windows.**
  At broken windows, animated arms can pass through neighboring zombies.
  Before changing steering, weigh the visual improvement against the extra
  complexity. One option is to keep the 30 cm collision radius and let
  zombies prefer 75–85 cm between centers where space permits.
  [Pursuit](../src/zombie_chase.cpp) currently suppresses sideways steering
  near walls to keep doorways clear.

  Allow close combat, narrow passages and rows pushing toward a closed door
  to compress to the existing 60 cm minimum. [Door pressure](../src/zombie_door_pressure.cpp)
  needs blocked forward movement and at most 61 cm between neighbors.
  Let the queue close up on approach so pressure can build.

  If revisited, try 15 zombies at a broken window beside a door. Move the
  target from the window to the entrance and check for clipping, jitter and
  blocked passage. Compare solo and group entry times with and without a
  barricade. Measure CPU cost in dense pursuit using the existing
  [neighbor search](../src/zombie_crowd_steering.cpp).

- [ ] **19. Preserve zombie corpses across campaign saves.**
  Save both active corpses and those in unloaded buildings. Extend the
  [live streaming records](../src/zombie_scene_physics.cpp) with the actor
  and pose data needed to rebuild each rig after a restart. Preserve wounds,
  blood stains, severed limbs and remaining loose contents. Restore outdoor
  bodies immediately and indoor bodies once their floors load.

  Version and validate the [checkpoint format](../multiplayer/campaign_checkpoint.hpp).
  Check that a heavily populated save fits the 15 MiB budget. Test saving
  mid-fall and saving twice with an upstairs corpse unloaded. On return,
  verify the body stays upstairs, the enemy stays dead and looted parts
  stay gone.
