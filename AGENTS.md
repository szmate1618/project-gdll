# Working in this repository

This project has a Python geodata generator and a Linux C++17 / OpenGL 3.3
viewer. Keep generation, data preparation, rendering, and collision separate.
Use this guide as a navigation aid; read the relevant code for current behavior.

## Start small

- Check `git status --short` and the relevant diff before editing. Preserve the
  user's changes. When resuming interrupted work, inspect saved files and any
  running commands before repeating a generation or build step.
- Use `rg --files` and scoped `rg -n` searches. Read the relevant header/API,
  implementation, focused tests, and callers; avoid dumping entire directories.
- Choose the relevant entry below. Read its detailed documentation only as
  needed. Do not load large generated JSON/CSV files into conversation context;
  inspect their schema, counts, or a few records with a script.

| Work area | Start here |
| --- | --- |
| Visual effects backlog | [Remaining weather, lighting and vehicle ideas](tasks/visual-effects.md) |
| Suggested optimization backlog | [tasks/suggested-optimizations.md](tasks/suggested-optimizations.md), [multiplayer up to 100,000 zombies](tasks/multiplayer-100k-zombies.md) |
| Standard benchmarks and reports | [docs/BENCHMARKS.md](docs/BENCHMARKS.md), [CPU-load-dependent GPU timing on integrated hardware](docs/benchmarks/cpu-gpu-overlap-2026-10-22.txt), `tests/benchmark_*.cpp`, `src/frame_profile.hpp/.cpp`, `tools/summarize_render_benchmark.py`; rendering comparisons include the 100,000-zombie open-area case |
| GPU scenery benchmark | [OpenGL 4.3 trial](docs/benchmarks/gpu-scenery-2026-12-20.md), `tests/benchmark_render_wins.cpp`, `src/gpu_trees.hpp/.cpp`, `src/gpu_buildings.hpp/.cpp`, `shaders/scenery_*.comp` |
| Experimental Vulkan viewer | [Build and controls](docs/VIEWER.md#experimental-vulkan-scene-viewer), [status and next steps](tasks/vulkan-renderer.md), `cmake/VulkanViewer.cmake`, `src/vulkan/`, `shaders/vulkan/`, `tests/test_vulkan_viewer.cpp` |
| Simulation spatial queries and candidate reuse | [docs/SIMULATION_QUERIES.md](docs/SIMULATION_QUERIES.md): callers, cadence, existing indexes, and requirements for batched neighbor candidates |
| Known correctness tasks | [tasks/review-follow-ups.md](tasks/review-follow-ups.md) |
| Household furnishing follow-ups | [tasks/interior-furnishing.md](tasks/interior-furnishing.md) |
| Prefab playability and household-style follow-ups | [tasks/prefab-interiors.md](tasks/prefab-interiors.md) |
| Setup, generator usage, geography | [README.md](README.md), `config.json`, `src/config.py` |
| Downloads and map publication | `src/data.py`, `src/generate.py`, `src/fence_scene_update.py`, `src/glb.py`, `src/verify.py` |
| Prepared map and scene loading | [Preparation and fallback](docs/ASSET_COMPRESSION.md#faster-map-loading), `tools/prepare_runtime_assets.py`, `tools/prepare_map.cpp`, `src/prepared_map.py`, `src/prepared_map.hpp/.cpp`, `src/prepared_map_file.cpp` (standalone scene and checksum), `src/map_binary.hpp/.cpp`, `src/map_source.hpp` (per-load GLB fingerprint), `multiplayer/scene_preload.hpp/.cpp` (menu handoff), `src/tree_manifest.hpp` (placements before role-specific assets), `src/map_compression.py`, `src/compressed_map.cpp`, `multiplayer/scene.cpp` |
| Vegetation and zombie animation compression | [Build, packaging and measurements](docs/ASSET_COMPRESSION.md), `tools/prepare_runtime_assets.py`, `tools/prepare_vegetation.cpp`, `src/vegetation_preparation.py`, `src/prepared_vegetation.cpp`, `src/vegetation_texture.cpp` (shared crop and scrub filtering), `src/vegetation_ktx.cpp`, `tools/prepare_zombie_animations.cpp`, `src/zombie_animation_preparation.py`, `src/zombie_animation_cache.hpp/.cpp`, `src/zombie_models.hpp/.cpp` (ordered model loading and placement), `cmake/AssetCompression.cmake` |
| Resident collision, building geometry and OpenGL upload cleanup | [Runtime layout and measurements](docs/ASSET_COMPRESSION.md#resident-collision-and-building-geometry), `src/collision_world.cpp`, `src/building_geometry.hpp/.cpp`, `src/scene_upload_memory.hpp`, `multiplayer/client/upload_memory.hpp` |
| Terrain and town geometry | `src/terrain.py`, `src/osm.py`, `src/buildings.py`, `src/building_details.py`, `src/wall_openings.py`, `src/facade_surface.py`, `src/building_caps.py`, `src/roads.py`, `src/crosswalks.py`, `src/road_scene_update.py`, `src/terrain_surface_update.py`, `src/scene_mesh_update.py`, `tools/update_road_offset.py`, `src/railways.py`, `src/fences.py`, `src/terrain_surfaces.py`, `src/terrain_profile.py` |
| Railway texture and existing-map update | [assets/railways/README.md](assets/railways/README.md), `src/railway_texture.py`, `src/railway_texture_apply.py`, `tools/apply_railway_texture.py` |
| Mapped water, graded banks and bridge slabs | [viewer guide](docs/VIEWER.md#mapped-water-and-crossings), `tools/prepare_water.py`, `src/osm_water.py`, `src/water_features.py`, `src/water_terrain.py`, `src/water_banks.py` (pavement edges), `src/water_crossings.py`, `src/crossing_pavement.py` (road and path joints), `src/bridge_handrails.py`, `src/water_surface.py` (shore tint and creek flow), `src/renderer_water.cpp` (camera submersion and terrain shading under open water), `src/water_world.hpp/.cpp` (indexed surface and current queries), `src/player_water.cpp` (swimming and breath), `src/water_interaction.hpp` (combat and carried cloth), `src/player_noise.cpp` and `src/blood_mist_renderer.cpp` (splashes and submerged clouds), `src/water_forces.cpp` (prop and ragdoll buoyancy), `tests/test_water_dynamics.cpp`, `src/water_scene.py`, `src/water_layer.cpp`, `src/water_bank_profile.cpp` and `src/water_barriers.cpp` (fence and guardrail fitting) |
| Tree assets and preprocessing | [docs/TREES.md](docs/TREES.md), [assets/README.md](assets/README.md), `tools/*tree*.py`, `tools/apply_pine_clusters.py`, `src/tree_*.py`, `src/satellite_tree_*.py` |
| Runtime forest polygons, placement and LoD | [docs/FORESTS.md](docs/FORESTS.md), `forest_patches.json`, `forest_patches_astra.json`, `src/osm_vegetation*.py`, `tools/prepare_osm_vegetation.py`, `src/forest_review.py`, `src/forest_comparison*.py`, `tools/compare_forests.py`, `tools/build_astra_forests.py`, `src/forest_layer.hpp/.cpp`, `src/forest_geometry.hpp/.cpp`, `src/forest_placement.hpp/.cpp`, `src/forest_shrub.hpp/.cpp`, `src/forest_visibility.hpp/.cpp`, `src/forest_tree_visibility.hpp/.cpp`, `src/tree_frustum_cache.cpp` (per-branch camera movement limits), `src/forest_volume_batch.hpp/.cpp`, `src/forest_renderer.cpp` |
| Scene and tree loading, canopy shading, card splitting, single-card LoD, depth ordering, wind and blast response | `src/model.hpp/.cpp`, `src/model_merge.hpp/.cpp`, `src/tree_layer.hpp/.cpp`, `src/tree_canopy.hpp/.cpp`, `src/tree_card_split.hpp/.cpp`, `src/tree_billboard.hpp/.cpp`, `src/tree_depth_order.hpp/.cpp`, `src/vegetation_blast.hpp/.cpp`, `src/tree_renderer.cpp`, `src/file_fingerprint.hpp/.cpp` |
| Mapped utility columns and approximate HÉV masts | `tools/prepare_pole_instances.py`, `src/pole_placements.py`, `src/hev_pole_placements.py`, `src/pole_layer.hpp/.cpp`, `src/building_draw_buffer.hpp/.cpp` (shared pole ranges), [docs/VIEWER.md](docs/VIEWER.md#mapped-pole-columns) |
| Optional night streetlights | `tools/prepare_streetlights.py`, `src/map_osm.py`, `src/streetlight_placements.py`, `src/streetlight_layer.hpp/.cpp`, `src/streetlight_field.hpp/.cpp` (clipped pools for moving surfaces), `src/streetlight_renderer.hpp/.cpp`, `shaders/streetlight.glsl`, [viewer guide](docs/VIEWER.md#optional-streetlights) |
| Mapped roadside guardrails | `tools/prepare_guardrails.py`, `src/guardrails.py`, `src/guardrail_scene.py`, `src/guardrail_layer.hpp/.cpp`, [assets/guardrails/README.md](assets/guardrails/README.md), [docs/VIEWER.md](docs/VIEWER.md#mapped-guardrails) |
| Animated zombie crowd, perception, and shooting | [assets/zombies/README.md](assets/zombies/README.md), `src/animated_model.hpp/.cpp`, `src/zombie_animation.hpp/.cpp`, `src/zombie_animation_blend.hpp/.cpp` (local pose crossfades), `src/zombie_animation_transition.cpp` (nearby render transitions), `src/zombie_animation_buffer.hpp/.cpp` (FP16 GPU storage), `src/zombie_lod.hpp/.cpp`, `src/zombie_lod_assets.cpp`, `src/zombie_lod.py`, `tools/prepare_zombie_lods.py`, `src/zombie_layer.hpp/.cpp`, `src/zombie_behavior.hpp/.cpp`, `src/zombie_flanking.hpp/.cpp` (brief congestion-driven chase arcs), `src/zombie_attack.hpp/.cpp`, `src/zombie_lunge.hpp/.cpp`, `src/zombie_melee_attack.hpp/.cpp` (swipe timing and swept hand damage), `src/zombie_active_attack.cpp` (living physical attack lifecycle), `src/zombie_layer_physics.hpp` (shared corpse/attack physics ownership), `src/zombie_perception.hpp/.cpp`, `src/zombie_spatial_index.hpp/.cpp`, `src/zombie_crowd.hpp/.cpp`, `src/zombie_crowd_steering.cpp` (local pursuit spacing and passing), `src/zombie_movement.hpp/.cpp`, `src/zombie_player_collision.hpp/.cpp` (living body blocking and replica movement colliders), `src/zombie_door_collision.hpp/.cpp`, `src/zombie_doorway.hpp` and `src/doorway_guidance.hpp/.cpp` (population-owned aperture guidance and passage queues), `src/noise.hpp/.cpp`, `src/simulation_clock.hpp`, `src/zombie_hit.hpp/.cpp`, `src/zombie_hit_capsules.hpp/.cpp`, `src/zombie_damage.hpp/.cpp`, `src/zombie_dismemberment.hpp/.cpp`, `src/zombie_detached_parts.hpp/.cpp` (indexed detached limb queries and carrying), `src/zombie_shooting.cpp`, `src/zombie_shot_query.cpp` (shared read-only traces and reported contacts), `src/zombie_chase.hpp/.cpp`, `src/zombie_placement.hpp/.cpp`, `src/zombie_park.hpp/.cpp`, `src/zombie_renderer.cpp`, `src/zombie_instance_stream.hpp/.cpp` (optional persistent camera buffer), `src/zombie_gpu_crowd.hpp/.cpp` and `shaders/zombie_crowd.comp` (OpenGL 4.3 benchmark), `src/zombie_render_updates.hpp/.cpp`, `src/zombie_palette_cache.hpp/.cpp`, `src/zombie_bounds.hpp/.cpp` (shared conservative bounds), `src/zombie_visibility.hpp/.cpp` |
| Zombie navigation, scenarios and Detour steering | [runtime integration](docs/ZOMBIE_NAVIGATION_RUNTIME.md), [navmesh benchmarks](docs/ZOMBIE_PATHFINDING.md), `src/navmesh_preparation.py`, `src/map_publication.py`, `src/zombie_scenario*` (including scenario route following), `src/zombie_travel.hpp/.cpp` (distant segment refresh, full-movement fallback), `src/scenario_coordinates*`, `src/scenario_density.hpp/.cpp` (weighted endpoint images), `scenarios/test-horde/scenario.toml`, `src/zombie_navigation.hpp/.cpp`, `src/zombie_steering.hpp/.cpp`, `src/zombie_path_follow.hpp/.cpp`, `src/zombie_navmesh*`, `tools/bake_zombie_navmesh.py`, `tools/merge_zombie_navmesh.py`; map generation bakes navigation; scenario loaders share one mesh per standalone/server population and preplan once; original behaviors never request paths; clients never initialize it |
| Prototype weapons, inventory, ammo, recoil, scope and muzzle light | `storage/weapons/*.gameplay.toml`, [inventory descriptors and tags](storage/weapons/README.md), `src/inventory/item_config.hpp/.cpp`, `inventory.toml`, `src/weapons.hpp/.cpp`, `src/action_selection.hpp/.cpp` (hotbar preview/confirmation), `src/weapon_switch.hpp/.cpp` (draw/storage delay), `src/weapon_reload.hpp/.cpp` (ammo selection and reload timers), `src/weapon_overlay.hpp/.cpp`, `src/first_person_hands.hpp/.cpp` and `src/hand_geometry.cpp` (weapon and prop grips), `src/weapon_view_pose.hpp/.cpp`, `src/weapon_motion.hpp/.cpp`, `src/sword_melee.hpp/.cpp` (drag lifecycle), `src/melee_swing.hpp/.cpp` (body-driven arm arc and contact kinematics), `src/weapon_accuracy.hpp/.cpp` (movement-based hip-fire spread), `src/muzzle_flash.hpp/.cpp`, [weapon assets](assets/weapons/README.md), `tools/prepare_weapon_models.py`, `tools/build_weapon_assets.py`, [docs/VIEWER.md](docs/VIEWER.md#prototype-weapons-and-inventory) |
| Physical fists and melee contacts | `src/player_punch.hpp` (gestures and hand selection), `src/player_fighting.hpp` (stamina, guard and effects), `src/player_body.hpp/.cpp`, `src/player_fists.hpp/.cpp` (closed hands and physical pose targets), `multiplayer/server/punch_history.hpp` (intermediate arm positions), `multiplayer/client/punch_prediction.hpp/.cpp` (local arm prediction), `src/player_body_renderer.hpp/.cpp`, `src/player_body_pose.hpp/.cpp`, `src/player_presentation.hpp/.cpp` (fixed-step camera/body interpolation), `src/melee_combat.hpp/.cpp`, `src/melee_sweep.hpp/.cpp` (Box3D convex sweeps), `src/zombie_melee_query.hpp/.cpp` (update-local axe anatomy), `src/melee_contact_mesh.hpp/.cpp`, `src/zombie_bone_collision.hpp/.cpp`, `tools/benchmark_melee_collision.cpp`, [viewer controls](docs/VIEWER.md#prototype-weapons-and-inventory) |
| Thrown HE grenades, fuses and blasts | `src/grenades.hpp/.cpp`, `src/grenade_renderer.cpp`, `src/physics_scene.hpp/.cpp`, `src/zombie_layer.hpp/.cpp`, `storage/weapons/he_grenade.gameplay.toml`, `assets/weapons/he_grenade.json`, `tools/prepare_grenade_model.py` |
| Dropped equippable weapons | `src/dropped_weapons.hpp/.cpp`, `src/ground_items.hpp/.cpp` (shared physical ground inventory), `src/canopy.hpp/.cpp` (6×6 articulated shelter fabric), `src/dropped_weapon_renderer.cpp`, `src/weapons.hpp/.cpp`, `src/box_layer.hpp/.cpp`, [docs/VIEWER.md](docs/VIEWER.md#discarding-and-picking-up-weapons) |
| Audio listener, effects, ambience, shrub noise and zombie voices | [docs/AUDIO.md](docs/AUDIO.md), [asset credits](assets/audio/CREDITS.md), `src/audio.hpp/.cpp`, `src/audio_wave.hpp/.cpp`, `src/weather_shelter.hpp/.cpp` (indoor weather filtering), `src/thunder_audio.hpp/.cpp` (delayed thunder), `src/scene_audio.hpp/.cpp`, `src/undergrowth.hpp/.cpp`, `src/undergrowth_audio.hpp/.cpp`, `src/zombie_audio.hpp/.cpp`, `src/door_audio.hpp/.cpp`, `multiplayer/client/audio_playback.hpp/.cpp`, `multiplayer/client/weapon_audio.hpp/.cpp`, `multiplayer/client/weapon_feedback.hpp/.cpp` (shared local shot effects), `multiplayer/client/remote_weapon_playback.hpp/.cpp` (event-timed remote guns), `multiplayer/client/sound_cues.hpp/.cpp`, `multiplayer/server/sounds.hpp/.cpp`, `multiplayer/sound_events.hpp`, `tools/create_audio_assets.py`, `tools/prepare_audio_assets.py` |
| Multiplayer Opus voice chat | [controls and limits](docs/AUDIO.md#multiplayer-voice-chat), `src/voice_settings.hpp`, `multiplayer/voice_packet.hpp`, `multiplayer/voice_codec.hpp/.cpp`, `multiplayer/client/voice.hpp/.cpp`, `multiplayer/server/voice_relay.hpp/.cpp`, `src/gui/voice_view.hpp/.cpp`, `cmake/Voice.cmake` |
| Breakable windows, hinged leaves and persistent debris | [controls](docs/VIEWER.md), `src/window_state.hpp`, `src/window_layer.hpp/.cpp`, `src/window_collision.cpp`, `src/melee_windows.hpp/.cpp`, `src/window_quads.hpp/.cpp` and `shaders/window.vert` (intact glass), `src/window_shards.hpp/.cpp`, `src/window_renderer.cpp`, `src/window_save.hpp/.cpp`, `src/physics_scene.cpp`, `multiplayer/server/replication.cpp`, `multiplayer/client/snapshots.cpp`, `tests/test_windows.cpp` |
| Door interaction, hinges and shared rigid-body physics | `src/door_interaction.hpp/.cpp`, `src/physics_world.hpp/.cpp`, `src/physics_scene.hpp/.cpp` (shared ground sections), `src/physics_mesh_adjacency.hpp/.cpp` (section seams), `src/corpse_settling.hpp/.cpp` (supported corpse sleep), `src/door_geometry.hpp/.cpp`, `src/door_layer.hpp/.cpp`, `src/door_collision.hpp/.cpp`, [docs/VIEWER.md](docs/VIEWER.md) |
| Vehicle model downloads, licenses, simplification and comparisons | [assets/vehicles/README.md](assets/vehicles/README.md), `tools/download_vehicle_models.py`, `tools/prepare_vehicle_models.py`, `tools/vehicle_mesh_simplify.cpp`, `src/vehicle_assets.py`, `src/vehicle_asset_render.py`, `tools/prepare_vehicle_lods.py`, `src/vehicle_lod.py`, `src/vehicle_body_fit.py` (passenger car bodies and wheels), `src/kei_truck_fit.py` (Acty body, wheelbase and tire refit), `src/ural_fit.py`, `src/vehicle_lod.hpp/.cpp`, `src/vehicle_wheels.py`, `src/vehicle_wheel_detail.hpp/.cpp` (rounded tires), `src/vehicle_rolling_wheels.hpp/.cpp` (posed wheel instances), [LoD preparation](assets/vehicles/README.md#vehicle-lods) |
| Vehicle interiors, doors, glass and luggage lids | [controls](docs/VIEWER.md#prototype-vehicles), `src/vehicle_interior.hpp/.cpp` (cabin, rotating wheel and trunk), `src/vehicle_seat_fit.hpp` (shared wheel and hand transforms), `src/vehicle_panels.hpp/.cpp` (fits and poses), `src/vehicle_panel_query.cpp`, `src/door_interaction.cpp`, `src/vehicle_panel_draws.hpp/.cpp` (existing shell surfaces), `tests/test_vehicle_interior.cpp`, `tests/test_vehicle_panels.cpp`, `tests/test_vehicle_lod_renderer.cpp` |
| Racing scenarios, generated courses and starting grids | [format and runtime](docs/RACING.md), `scenarios/racing/`, `src/race_scenario_config.hpp/.cpp`, `src/race_scenario_generator.hpp/.cpp` (In-town), `src/procedural_race.hpp/.cpp` (canonical landscapes and reconstruction), `src/procedural_race_terrain.hpp/.cpp` (authority noise), `src/procedural_race_track.hpp/.cpp` (contour controls and starting grid), `src/procedural_race_surface.hpp/.cpp` (road grading and local cut/fill), `multiplayer/procedural_race_session.hpp/.cpp`, `multiplayer/race_level.hpp/.cpp`, `multiplayer/race_progress.hpp/.cpp`, `multiplayer/server/race_session.hpp/.cpp`, `multiplayer/tests/test_racing.cpp` |
| Prototype cars, suspension, driving and impacts | `src/vehicle_layer.hpp/.cpp`, `src/vehicle_physics.hpp/.cpp`, `src/vehicle_water.cpp` (tire drag, buoyancy, flooding and stalls), `tests/test_vehicle_water.cpp`, `src/vehicle_damage.hpp/.cpp` ([damage and crash yard](docs/VIEWER.md#vehicle-damage-prototype)), `src/vehicle_collision.hpp/.cpp` (body profiles, tire contacts and cargo decks), `src/vehicle_placement.hpp/.cpp`, `src/vehicle_geometry.cpp`, `src/vehicle_traction.hpp/.cpp`, `src/vehicle_steering.hpp/.cpp`, `src/vehicle_braking.hpp/.cpp` (per-wheel braking slip control), `src/vehicle_cornering.hpp/.cpp` (arcade steering and brake-turn assistance), `src/vehicle_drivetrain.hpp/.cpp` (open torque sharing), `src/vehicle_powertrain.hpp/.cpp` (engines, automatic gears and road resistance), [Box3D extension](patches/README.md), `src/vehicle_access.hpp/.cpp` (walking through doors and luggage lids), `src/vehicle_player.hpp/.cpp`, `src/vehicle_zombie_collision.hpp/.cpp`, `src/vehicle_renderer.cpp`, `src/vehicle_appearance.hpp/.cpp` (window and lens bounds), `src/vehicle_patch_renderer.hpp/.cpp` (contact shadows and open cab reflections), `src/vehicle_visibility.cpp`, `multiplayer/server/vehicle_seats.hpp/.cpp`, `src/vehicle_config.hpp/.cpp`, [vehicle definitions](vehicles/README.md), [docs/VIEWER.md](docs/VIEWER.md#prototype-vehicles) |
| Runtime family-house floorplans and streaming | [docs/FLOORPLANS.md](docs/FLOORPLANS.md), `src/house_floorplan.hpp/.cpp` (shell heuristic and storeys), `src/basic_floorplan.hpp/.cpp` (fallback ground slabs), `src/house_polygon.hpp/.cpp` (concave footprint clipping and containment), `src/building_footprints.hpp/.cpp` and `src/player_house.hpp/.cpp` (indexed footprint membership and three-second player cache), `src/house_navigation.hpp/.cpp` and `src/house_navigation_geometry.hpp/.cpp` (room/door/ramp graph and supported walking paths), `src/zombie_house_investigation.hpp/.cpp` (indoor routing), `src/zombie_house_search.cpp` (room searches and follow-up sounds), `src/house_layout.hpp/.cpp` (ground rooms and first staircase), `src/house_layout_rules.hpp/.cpp` (shared clearance and fitting), `src/house_upper_layout.cpp` (successive storeys), `src/house_layout_geometry.cpp` (partitions, ramps and floor cutouts), `src/floorplan_layer.hpp/.cpp` (20/30 m residency and stable interior door IDs), `src/floorplan_renderer.cpp`, `tests/test_house_layout.cpp`, `tests/test_house_upper_layout.cpp`, `tests/test_house_footprint.cpp`, `tests/test_floorplans.cpp`, `multiplayer/tests/test_floorplans.cpp` |
| Authored palace and police-station overrides | [palace sources](assets/buildings/godollo-palace/README.md), [fictional station layout](assets/buildings/godollo-police-station/README.md), `src/authored_building_layout.py`, `src/authored_scene_update.py`, `src/police_station_floorplan.py`, `src/police_station_scene_update.py`, `src/authored_floorplan.hpp/.cpp`, `src/authored_floorplan_io.cpp`, `tools/apply_police_station_floorplan.py` |
| Runtime small-building interiors | [docs/FLOORPLANS.md](docs/FLOORPLANS.md#small-buildings), `src/small_building_floorplan.hpp/.cpp` (open rooms and safe ramps), `src/building_storeys.hpp/.cpp` (shared door/window height inference), `tests/test_small_building_floorplan.cpp` |
| Explicit OSM use, industrial halls and garages | [docs/FLOORPLANS.md](docs/FLOORPLANS.md#explicit-osm-use-industrial-buildings-and-garages), `src/building_use.py`, `src/building_use.hpp/.cpp` (source metadata and priority), `src/utility_floorplan.hpp/.cpp` (open halls/garages and explicit levels), `tools/apply_building_use.py` (existing-map metadata update), `tests/test_building_use.py`, `tests/test_utility_floorplan.cpp` |
| Garage, workshop and warehouse furnishings | [docs/INDUSTRIAL_INTERIORS.md](docs/INDUSTRIAL_INTERIORS.md), `src/industrial_floorplan.hpp/.cpp`, `src/utility_service_rooms.hpp/.cpp` (shared safe service partitions), `src/industrial_furniture.hpp/.cpp`, `src/industrial_furnishing.hpp/.cpp`, `src/interior_prop_placement.hpp/.cpp` (shared nonresidential prop fitting), `tests/test_industrial_*.cpp` |
| Runtime small shops and convenience stores | [shop interiors](docs/SHOPS.md), [layout rules](docs/FLOORPLANS.md#small-shops-and-convenience-stores), `src/shop_floorplan.hpp/.cpp` (evidence-based ground rooms and stable staff doors), `src/shop_furnishing.hpp/.cpp` (physical fixtures, merchandise and reserved walking routes), `src/shop_furniture.hpp/.cpp` (native box models), `tests/shop_fixture.hpp`, `tests/test_shop_floorplan.cpp`, `tests/test_shop_furnishing.cpp`, `tools/audit_shop_interiors.cpp` |
| Secondary building activities and special structures | [docs/FLOORPLANS.md](docs/FLOORPLANS.md#secondary-activity-evidence), `src/building_activity.hpp/.cpp` (direct OSM evidence, workshops, shops, services and tank exclusions), `tests/test_building_activity.cpp` |
| Runtime general low-rise interiors | [docs/FLOORPLANS.md](docs/FLOORPLANS.md#general-low-rise-buildings), `src/low_rise_floorplan.hpp/.cpp` (corridor, compact and open variants), `src/open_building_layout.hpp/.cpp` (shared small-building/open-hall rooms and ramps), `tests/test_low_rise_floorplan.cpp` |
| Runtime complex footprints and connected wings | [docs/FLOORPLANS.md](docs/FLOORPLANS.md#complex-footprints-and-connected-wings), `src/building_sections.hpp/.cpp` (exact decomposition, courtyard voids and local roof limits), `src/complex_floorplan.hpp/.cpp` (wing fitting, explicit passages and per-wing basement elevations), `src/house_navigation_space.hpp/.cpp` (continuous open-seam walking spaces and cached visibility), `tests/section_fixture.hpp`, `tests/test_building_sections.cpp`, `tests/test_house_navigation_space.cpp` |
| Runtime prefab apartment blocks | [docs/FLOORPLANS.md](docs/FLOORPLANS.md#prefab-apartment-blocks), `src/building_shell.hpp/.cpp` (shared shell geometry), `src/prefab_floorplan.hpp/.cpp` (shell-only classification and storeys), `src/apartment_layout.hpp/.cpp` (corridors, apartments, repeated stair core), `src/apartment_rooms.hpp/.cpp` (owned flat rooms and internal doors), `src/apartment_common.hpp/.cpp` (fixed rails, numbers and lobby fixtures), `tests/test_apartment_layout.cpp`, `tests/test_apartment_common.cpp`, `tests/test_apartment_furniture.cpp`, `tools/audit_prefab_interiors.cpp` |
| Interior zombie encounters and reserved actors | [allocation, lifecycle and memory](docs/FLOORPLANS.md#interior-zombie-encounters), `src/interior_zombies.hpp/.cpp` (shared session pool), `src/interior_zombie_placement.cpp` (doorway/corner ambushers and rare groups), `src/zombie_interior_behavior.cpp` (hiding/midnight spawn policies and streamed wake-up), `tests/test_interior_zombies.cpp` |
| Runtime interior furniture, boxes, grabbing and pushing | [furniture models and placement](docs/FURNITURE.md), `src/furniture.hpp/.cpp` (catalog), `src/household_furniture.hpp/.cpp` (storage and appliances), `src/household_clutter.hpp/.cpp` (small belongings), `src/home_fixtures.hpp/.cpp` and `src/home_decor.hpp/.cpp` (sinks, fixtures and decor), `src/interior_furniture.hpp/.cpp` (placement), `src/interior_wall_mount.hpp/.cpp`, `src/ground_item_mount.cpp`, `src/physics_mount.hpp/.cpp`, `src/interior_objects.hpp/.cpp`, `src/box_layer.hpp/.cpp`, `src/physics_prop.hpp/.cpp`, `src/physics_grab.hpp/.cpp`, `src/object_interaction.hpp/.cpp`, `src/player_interaction.hpp/.cpp`, `src/physics_scene.hpp/.cpp`, `src/box_renderer.cpp`, [docs/VIEWER.md](docs/VIEWER.md) |
| Streamed forest doodads and persistent moved props | [docs/DOODADS.md](docs/DOODADS.md), `src/doodad_placement.hpp/.cpp`, `src/doodad_state.hpp/.cpp`, `src/doodad_layer.hpp/.cpp`, `src/doodad_renderer.cpp`, [assets/doodads/README.md](assets/doodads/README.md), `cmake/Doodads.cmake` |
| Zombie ragdoll handoff, head/torso wounds and cavity contents | `src/zombie_ragdoll_pose.hpp/.cpp`, `src/zombie_ragdoll.hpp/.cpp`, `src/zombie_scene_physics.cpp` (shared scene support), `src/zombie_wounds.hpp/.cpp`, `src/zombie_wound_surface.hpp/.cpp`, `src/zombie_cavity_physics.hpp/.cpp`, `src/zombie_gore_geometry.hpp/.cpp` (cavity meshes and severed surfaces), `src/zombie_wound_renderer.cpp`, [docs/VIEWER.md](docs/VIEWER.md) |
| Blood mist, droplets, body stains and surface marks | `src/blood_mist.hpp/.cpp`, `src/blood_spurt.hpp/.cpp`, `src/zombie_stains.hpp`, `multiplayer/client/blood_playback.hpp/.cpp`, `src/blood_particles.hpp/.cpp`, `src/zombie_blood.cpp`, `src/blood_mist_renderer.hpp/.cpp`, `shaders/blood_mist.vert/.frag`, [docs/VIEWER.md](docs/VIEWER.md) |
| Mapped fields, hedges, reeds and scrub | [Plant cover and textures](assets/crops/README.md), `tools/prepare_crops.py`, `src/crop_fields.py`, `src/crop_layer.hpp/.cpp`, `src/crop_rows.cpp`, `src/crop_cover.hpp/.cpp` (zombie sight and movement noise), `tests/test_crop_cover.cpp`, `src/scrub_clumps.hpp/.cpp`, `src/crop_renderer.hpp/.cpp`, `shaders/crop.vert` (wind and grenade motion), `shaders/scrub_depth.frag`, `tests/crop_views.txt`, `tests/cover_views.txt`, `tests/scrub*_views.txt` |
| Nearby ground detail | [Surface textures, road shoulders, soil and grass tufts](assets/terrain/README.md), `src/ground_detail.hpp/.cpp`, `src/ground_textures.cpp`, `src/terrain_shading.hpp/.cpp` (adaptive terrain colour), `shaders/ground_field.vert/.frag`, `shaders/grass_tuft.vert`, `shaders/basic.frag`, `tests/test_terrain_grass_renderer.cpp` |
| Nearby material reuse and crowd shading | [World-space cache and opaque zombies](docs/benchmarks/world-space-shading-2026-12-13.md), `src/world_shading.hpp/.cpp`, `src/visibility_buffer.hpp/.cpp`, `src/surface_buffer.hpp/.cpp`, `shaders/basic.vert/.frag`, `tests/test_actor_eyesight.cpp` |
| Distant scenery cache | [behavior and benchmarks](docs/DISTANT_SCENE_CACHE.md), `src/distant_scene_cache.hpp/.cpp`, `src/renderer_distant.cpp` (single image), `src/vegetation_cache.hpp/.cpp` (stationary vegetation), `src/scenery_atlas.hpp/.cpp`, `src/renderer_atlas.cpp`, `shaders/scenery_*.vert/.frag` (optional depth atlas), `src/visibility.hpp/.cpp`, `src/visibility_simd.cpp` (shared visibility queries), `src/frustum_cache.hpp/.cpp` (motion limits for buildings, chunks, trees and zombie blocks), `src/tree_frustum_cache.cpp` (forest group queries), `src/scenery_occlusion.hpp/.cpp`, `src/scenery_panels.hpp/.cpp`, `src/scenery_projection.cpp` (optional foreground coverage and scalar/AVX2 queries), `src/renderer_chunks.cpp` (terrain/road visibility and cache index ranges) |
| Rendering, lighting, and visibility | `src/renderer.hpp/.cpp`, `src/renderer_meshes.cpp` (mesh upload, shared building pages and local indices), `src/renderer_presentation.cpp` (scene upscaling, native-resolution GUI target, captures), `src/graphics_settings.hpp/.cpp` (live display and render settings), `src/settings.hpp` and `src/settings_file.hpp/.cpp` (shared graphics/audio preferences), `src/scene_depth.hpp` (scoped camera depth convention), `src/ambient_occlusion.hpp/.cpp` (optional screen-space contact shading), `src/renderer_shadows.cpp`, `src/building_appearance.hpp/.cpp` (facade mapping and frames), `src/wall_finish.hpp/.cpp` (wall palettes and weathering texture), `src/building_batch.hpp/.cpp`, `src/building_draw_buffer.hpp/.cpp` (shared cell geometry and material ranges), `src/railing_visibility.hpp/.cpp` (balcony mask mip levels and projection bounds), `src/building_visibility.hpp/.cpp` (camera fixed-exterior/distant-wall batch BVH), `src/opaque_scene_order.hpp/.cpp` (opaque source ID ordering), `src/camera_occlusion.hpp/.cpp` and `src/occlusion_tiles.hpp/.cpp` (whole-view indoor culling and optional partial-coverage trials), `src/building_renderer.cpp`, `src/indoor_portal_builder.hpp/.cpp` and `src/indoor_portal_grid.hpp/.cpp` (doorway eligibility, static aperture geometry and camera traversal), `src/sun_lighting.hpp/.cpp`, `src/shadow_map.hpp/.cpp`, `src/flashlight.hpp/.cpp`, `src/atmosphere.hpp`, `src/ground_effect_grid.hpp` (shared placement cache), `src/fog_patch_renderer.hpp/.cpp` (drifting mist), `src/wind_debris_renderer.hpp/.cpp` (wind-blown leaves and paper), `src/night_lighting.hpp`, `src/rain_effects.hpp` (local rain options), `src/rain_renderer.hpp/.cpp` (streaks, splashes, tire spray and height map), `src/renderer_weather.cpp` (wet asphalt, puddles and wheel selection), `src/flashlight_dust.hpp/.cpp`, `src/shader_program.hpp/.cpp`, `src/basic_shader_uniforms.hpp/.cpp` (per-program uniform locations), `src/visibility.hpp/.cpp`, `src/model_visibility.hpp/.cpp`, `src/tree_visibility.hpp/.cpp`, `src/gpu_timer.hpp/.cpp`, `shaders/` |
| Bird flocks, fly-through attacks and pigeon LoDs | [bird flock prototype](docs/VIEWER.md#bird-flocks), [fixed-point synchronization](docs/BOIDS.md), [pigeon assets](assets/pigeon/README.md), `src/boid/` (including `dive.hpp/.cpp` for committed passes and `dive_feedback.hpp/.cpp` for warnings), `src/bird_sounds.cpp`, `tools/prepare_pigeon_flock.cpp`, `multiplayer/server/birds.hpp/.cpp`, `shaders/bird.vert/.frag`, `tests/test_bird_assets.cpp`, `tests/test_bird_renderer.cpp`, `tests/test_bird_flock.cpp`, `tests/test_boid_simulation.cpp` |
| Undead dog runtime, behavior, rendering, LoDs and multiplayer | [runtime guide](docs/DOGS.md), `src/dog_layer.hpp/.cpp`, `src/dog_hit_query.hpp/.cpp` (dog shot traces and update-local melee candidates/posed surfaces), `src/dog_scenario.hpp/.cpp` (seeded density-weighted scenario packs), `src/dog_behavior.cpp`, `src/dog_wandering.hpp/.cpp` (minute selection and homeward routes), `src/dog_fetch.hpp/.cpp` (limb detection and fetch trips), `src/physics_attachment.hpp/.cpp` (firm carry joints), `src/dog_movement.cpp` (ground support, step-up and wall sliding), `src/dog_steering.cpp` (dog-only spacing and passing), `src/scent_grid.hpp/.cpp` (20 m blood-scent diffusion and ascent), `src/dog_hunting.hpp/.cpp` (navmesh hunting, five-meter searches and spawn-home returns), `src/doorway_guidance.hpp/.cpp` (separate dog passage queues), `src/dog_renderer.cpp`, `tools/prepare_dog_lods.py`, `multiplayer/dog_state.hpp`, `multiplayer/server/dog_replication.hpp/.cpp`, `multiplayer/client/dog_playback.hpp/.cpp`, `tests/test_dogs.cpp`, `tests/test_dog_wandering.cpp`, `tests/test_dog_fetch.cpp`, `tests/test_dog_movement.cpp`, `tests/test_dog_steering.cpp`, `tests/test_scent_grid.cpp`, `tests/test_dog_hunting.cpp`, `multiplayer/tests/test_dogs.cpp` |
| Undead dog assets, tongue geometry, coat variants and shared palette | [approved assets and handoff](assets/undead_dog/HANDOFF.md), [asset guide](assets/undead_dog/README.md), [palette](assets/palettes/README.md), `tools/prepare_undead_dog.py`, `src/undead_dog_geometry.py`, `src/undead_dog_variants.py` |
| Day/night clock, weather, sky and lightning | `src/weather.hpp/.cpp` ([changing weather](docs/VIEWER.md#changing-weather)), `src/day_night_clock.hpp/.cpp` (clock and midnight scheduling), `src/day_night.hpp/.cpp` (lighting and rain flashes), `src/sky_renderer.hpp/.cpp` (gradient, sun, moon and stars), `src/cloud_renderer.hpp/.cpp` (drifting cloud layers), `src/lightning_renderer.hpp/.cpp` (forked bolts), [day/night](docs/VIEWER.md#daynight-cycle), [rain](docs/VIEWER.md#rain) |
| Sleep, shared proposals and acceleration | `src/sleep_plan.hpp/.cpp` (calendar, agreement, sleep lifecycle and 30× rate), `src/sleep_threat.hpp/.cpp` (60 m wake queries), `src/gui/sleep_drawer.hpp/.cpp`, `ui/sleep-drawer.rcss`, `src/zombie_scenario_routes.cpp` (coarse sleep travel), `multiplayer/tests/test_sleep.cpp` |
| Player health, stamina, strain and weariness | [attribute defaults and base stats](docs/PLAYER_ATTRIBUTES.md), [injury follow-ups](tasks/player-injuries.md), `src/player_attributes.hpp` (capacities, regeneration and pain tolerance), [viewer behavior](docs/VIEWER.md), `src/player_hit_location.hpp/.cpp` (contact regions and guarding forearms), `src/player_vitals.hpp` (combat damage and severity), `src/player_health.hpp` and `src/player_injury.hpp` (localized injury storage), `src/player_injury_profile.hpp` (causes, wound scores and treatment rates), `src/player_fighting.hpp` (contact and landing injuries), `src/player_injury_movement.hpp` and `src/player_injury_arms.hpp` (limb penalties), `src/player_medical.hpp` (treatment), `src/gui/health_view.cpp` and `src/gui/health_details.cpp` (F3), `src/player_injury_animation.hpp/.cpp` (limp, arm lowering and guard break), `src/player_exertion.hpp` (stamina, strain, movement load and recovery tuning), `src/player_movement.cpp`, `src/gui/hud.hpp/.cpp`, `multiplayer/server/world.hpp/.cpp`, `tests/test_player_hit_location.cpp`, `tests/test_player_health.cpp`, `tests/test_player_medical.cpp`, `tests/test_player_injury_movement.cpp`, `tests/test_player_vitals.cpp`, `tests/test_player_exertion.cpp`, `multiplayer/tests/test_zombie_attacks.cpp` |
| Player clothing and glove fitting | [Player clothing](assets/player/README.md#player-clothing), `tools/player_locomotion/clothing.py`, `wardrobe.py` and `headwear.py`, `assets/player/work_gloves.toml`, `assets/player/wardrobe.toml`, `assets/player/clothing/styles.inc` (editor items and dyes), `src/character_outfit.hpp` (saved outfit), `src/player_clothing.hpp/.cpp` (outfits and fitted panels), `multiplayer/client/character_clothes.cpp` (try-on and garment previews), `multiplayer/client/clothes_view.hpp/.cpp` (Clothes tab), `src/player_fists.cpp` (skinned hands and cuffs), `src/hand_geometry.cpp` (moving grips), `tests/test_player_clothing.py`, `tests/test_player_clothing.cpp` |
| Player locomotion demo, rig and remote animation | [Player locomotion](tasks/player-locomotion.md), [clips](assets/player/README.md), `tools/player_locomotion/`, `src/player_gaits.hpp/.cpp`, `src/player_motion_matching.hpp/.cpp` (pose search and trajectory prediction), `src/player_inertialization.hpp/.cpp` (interrupted motion), `src/player_locomotion.hpp/.cpp`, `src/player_ground.hpp/.cpp` (foot placement), `src/player_terrain.cpp` (curbs and grades), `src/stair_geometry.hpp/.cpp` (visible treads and contact heights), `src/player_posture.cpp` (low gaits, vaults, ledge hangs and pull-ups), `src/player_seated.hpp/.cpp` and `assets/player/seats.json` (per-vehicle rim and footwell fits), `src/player_rig.hpp/.cpp` (skinning, look and arm IK), `src/player_body_ik.cpp` (reach and balance), `src/player_model.hpp` and `src/player_skin.cpp` (embedded player mesh), `src/player_grip.hpp/.cpp` (shared prop contacts), `multiplayer/client/player_playback.hpp/.cpp` (buffered movement and corrections), `multiplayer/client/remote_locomotion.hpp/.cpp` (seat and prop contacts), `multiplayer/client/players.cpp`, `tools/player_locomotion/debug_overlay.cpp` (motion inspector), `tests/test_player_locomotion.cpp`, `tests/test_player_adaptation.cpp`, `tests/benchmark_player_locomotion.cpp`, `multiplayer/tests/test_player_playback.cpp`, `multiplayer/tests/test_remote_locomotion.cpp`, `multiplayer/tests/test_players_render.cpp` |
| Cameras, walking, stances, collision, and player noise | [docs/VIEWER.md](docs/VIEWER.md), `src/camera*`, `src/combat_camera_feedback.hpp/.cpp` (confirmed melee jolts and directional hit sway), `src/fps_controller*`, `src/player_stance.cpp`, `src/player_vault.cpp` (vaults, fence and window crossings, climbs and ledge grabs), `src/player_passage.cpp` (ducking, narrow gaps and pushing), `tests/test_player_vault.cpp`, `tests/test_player_traversal.cpp`, `src/player_movement.cpp` (directional speeds, acceleration and braking), `src/character_step.hpp/.cpp`, `src/player_noise.hpp/.cpp`, `src/collision_world*`, `src/collision_debug*` |
| App wiring and checks | `src/main.cpp`, `src/presentation_viewport.hpp` (fitted scene and pointer mapping), `src/vegetation_selection.hpp/.cpp`, `CMakeLists.txt`, corresponding `tests/test_*` files |
| Linux Release optimization and packaging | [ThinLTO and PGO](docs/VIEWER.md#linux-distribution-with-thinlto-and-pgo), `cmake/ReleaseOptimizations.cmake`, `tools/build_linux_distribution.py`, `multiplayer/linux/package.cmake`, `tests/test_linux_distribution.py` |
| Startup and live window modes | `src/window_mode.hpp/.cpp` (shared maximized window creation with visible title bar), `src/graphics_settings.hpp/.cpp` (live switching and window restoration), `multiplayer/client/window.hpp/.cpp`, `multiplayer/client/display.hpp` |
| Item definitions, player inventory and storage transactions | [code and query API](docs/INVENTORY.md), [storage configuration](storage/SCHEMA.md), `src/inventory/item.hpp/.cpp`, `src/inventory/item_config.hpp/.cpp`, `src/inventory/inventory_config.hpp/.cpp`, `src/inventory/player_inventory.hpp/.cpp`, `src/inventory/storage_config.hpp/.cpp`, `src/inventory/inventory_placement.hpp/.cpp`, `src/inventory/inventory_access.hpp/.cpp` (backpack obstruction/support), `src/inventory/inventory_drag.hpp/.cpp`, `src/inventory/inventory_action.hpp` (multiplayer inventory operations), `multiplayer/inventory_state.hpp/.cpp` (ownership and ground snapshots), `storage/ammo/` (stack definitions), `src/weapon_config.hpp/.cpp`, `cmake/Inventory.cmake`, `tests/test_player_inventory.cpp`, `tests/test_inventory*.cpp`, `tests/test_item_config.cpp`, `tests/test_storage_config.cpp` |
| Shared RmlUi HUD, skills and minimap | [HUD](docs/VIEWER.md#hud), `ui/` (RmlUi documents/layout), `ui/palette.rcss` (shared HUD/loadout colors), `src/gui/hud.hpp/.cpp`, `src/gui/ui_runtime.hpp/.cpp` (shared menu/HUD lifetime), `src/gui/hud_render_interface.hpp/.cpp`, `src/gui/hud_backdrop.hpp/.cpp` (GPU adaptive charcoal backing), `src/command_wheel.hpp` (signal/page selection), `src/hud_screen.hpp` (shared page IDs), `src/gui/command_wheel.hpp/.cpp` (shared HUD wheel and signal labels), `src/gui/inventory_view.hpp/.cpp`, `src/gui/body_storage_layout.hpp/.cpp` (equipped pockets on the shared `src/gui/body_diagram.hpp`), `src/gui/inventory_interaction.hpp/.cpp`, `src/gui/hud_pointer.hpp` (local pointer events), `src/map_view.hpp/.cpp` (projection and measurement state), `src/gui/map_view.hpp/.cpp` (map controls and shared mark deletion), `src/gui/map_markers.hpp/.cpp` (map/minimap player and X symbols), `src/gui/mission_menu.hpp/.cpp` (resume and confirmed abandonment), `src/gui/action_hotbar.hpp/.cpp`, `src/gui/skills_view.hpp/.cpp`, `skills.toml`, `skills/melee/*.skill.toml`, `src/skills/skills_config.hpp/.cpp`, `src/minimap.hpp/.cpp` (published terrain UV mapping), `src/minimap_roads.hpp/.cpp` (road preparation), `src/gui/minimap_road_renderer.hpp/.cpp` (cached road batches and BVH), `cmake/Hud.cmake`, `tests/test_hud.cpp`, `tests/test_map_view.cpp`, `tests/test_skills_config.cpp`, `tests/test_minimap*.cpp` |
| Optional multiplayer client/server and asset packaging | [multiplayer/README.md](multiplayer/README.md), `tools/package_multiplayer_assets.py`, `tools/package_github_clients.py`, `src/github_client_builds.py`, `src/client_bundle.py` (downloaded client and content bundling), `src/asset_pack_runtime.py` (navigation companions and pack launchers), `src/asset_pack_vehicles.py` (fleet and dimensions), `multiplayer/CMakeLists.txt`, `multiplayer/protocol.hpp/.cpp`, `multiplayer/ragdoll_pose_codec.hpp/.cpp` (compact joint poses), `multiplayer/character_appearance_data.hpp/.cpp` (lossless texture codec), `multiplayer/character_appearances.hpp/.cpp` (bounded upload/distribution and late joins), `multiplayer/scene.hpp/.cpp`, `multiplayer/asset_validation.hpp/.cpp`, `multiplayer/outgoing_snapshots.hpp/.cpp`, `multiplayer/network.hpp/.cpp`, [Windows UDP binding patch](patches/gamenetworkingsockets-README.md), `multiplayer/server/replication.hpp/.cpp`, `multiplayer/server/vehicle_replication.hpp/.cpp` (acknowledged car changes), `multiplayer/server/zombie_selection.hpp/.cpp` (cell-ordered interest), `multiplayer/client/snapshots.hpp/.cpp` (persistent ID-ordered playback), `multiplayer/client/vehicle_playback.hpp/.cpp` (sparse car states and extrapolation), `multiplayer/client/zombie_prediction.hpp/.cpp` (living root and animation prediction), `multiplayer/client/zombie_presentation_clock.hpp/.cpp` (continuous clock and timing correction), `multiplayer/client/ragdoll_playback.hpp/.cpp`, `multiplayer/client/ragdoll_interpolation.hpp/.cpp` (buffered joint-pose smoothing), `multiplayer/server/runtime.hpp/.cpp` (dedicated/embedded server lifecycle), `multiplayer/server/player_sessions.hpp/.cpp` (player reservations and reconnect tokens), `multiplayer/client/connection.hpp/.cpp` (automatic reconnect), `multiplayer/client/hosted_session.hpp/.cpp` (host client recovery), `multiplayer/client/main.cpp` (game modes), `multiplayer/client/menu.hpp/.cpp`, `multiplayer/client/menu_view.hpp/.cpp` (shared RmlUi menu and two themes), `multiplayer/client/host_setup.hpp/.cpp` (scenario catalog and hosting draft), `multiplayer/client/host_setup_view.hpp/.cpp`, `multiplayer/client/campaign_run_view.hpp/.cpp` (named runs and save management), [campaigns](docs/CAMPAIGN.md), `ui/host-game.rcss`, `multiplayer/session_settings.hpp/.cpp` and `multiplayer/client/session_setup.hpp/.cpp` (world-setting discovery before the fingerprint handshake), `ui/main-menu*.rcss`, `ui/fonts/README.md`, `multiplayer/client/character_creation.hpp/.cpp` (local character preview), `multiplayer/client/character_mesh.hpp/.cpp` (shared player model and paint mapping), `multiplayer/client/character_paint.hpp/.cpp` (model picking and sphere brush), `multiplayer/client/character_editor.hpp/.cpp` (RmlUi roster, editor and draft/retirement dialogs), `multiplayer/client/character_preview.hpp/.cpp` (embedded 3D preview), `multiplayer/client/character_profile.hpp/.cpp` (local appearance saves), `multiplayer/client/character_library.hpp/.cpp` (names, stable IDs, active selection, migration and retirement), `multiplayer/client/character_faces.hpp/.cpp` (shared icon loading), `multiplayer/client/character_skin.hpp/.cpp` (saved appearance composition for sessions), `multiplayer/client/character_canvas.hpp/.cpp` (sphere brush and layered colors/face pixels), `multiplayer/client/display.hpp`, `multiplayer/client/window.hpp/.cpp` (fullscreen and native HUD presentation), `multiplayer/client/session.hpp/.cpp`, `multiplayer/client/firearm_hits.hpp/.cpp` (trusted displayed-pose hit reports), `multiplayer/tests/` |
| Multiplayer client builds and packaging | [Linux package](multiplayer/linux/README.md), [Windows package](multiplayer/windows/README.md), `multiplayer/linux/package.cmake`, `multiplayer/tests/linux_package.py`, `multiplayer/tests/vehicle_package.py` (both platforms), `multiplayer/windows/vcpkg.json`, `multiplayer/windows/run-game.cmd`, `multiplayer/tests/windows_package.py`, `.github/workflows/build-apps.yml`, `src/opengl.hpp`, `multiplayer/resources.hpp/.cpp` |
| Multiplayer install paths and player saves | `src/application_paths.hpp/.cpp` (shared executable and userdata directories), `multiplayer/application_paths.hpp/.cpp` (client compatibility API), `multiplayer/client/character_profile.hpp/.cpp` (save base override), [Characters](multiplayer/README.md#characters) |
| Clickable in-game page tabs | `src/gui/loadout_navigation.hpp/.cpp` (tab requests, pointer hover and gesture routing), `src/gui/settings_view.hpp/.cpp` and `ui/settings.rml/.rcss` (F12 Settings page with Graphics/Audio tabs), `ui/loadout.rml`, `ui/loadout.rcss`, `Hud::takeScreenRequest()` and its viewer/client callers |

## Organize code for people

- Use "equippable" for equipment/inventory objects. Physics-hand props are
  "grabbable"; "pick up" describes the action of acquiring an equippable item.
- Prefer a focused new file/module for a new responsibility instead of growing
  an unrelated existing file. Keep CLI entry points and `main.cpp` centered on
  orchestration; put reusable behavior in named modules.
- **Extract or split existing code when doing so makes it more human-readable
  or maintainable.** Routine, task-related refactoring is encouraged. Keep moves
  behavior-preserving where possible and distinguish them from behavior changes.
- Name modules after their purpose. Use small, explicit interfaces and clear
  data ownership. Keep parsing, geometry calculations, spatial queries, GPU
  resources, and user interaction independently understandable and testable.
- Avoid catch-all `utils` files, speculative frameworks, and a separate file
  for every tiny function. Split along meaningful responsibilities, not an
  arbitrary line limit. Keep unrelated rewrites outside the current task.
- Update imports/includes, CMake targets, callers, tests, and documentation when
  moving code. Preserve existing public contracts unless changing them is part
  of the task; version incompatible data-format changes.
- Document units, coordinate frames, ownership, and reasons for non-obvious
  choices. Prefer clear names and short functions over comments that narrate code.
- When a distinctive algorithm or technique comes from an identifiable person,
  paper, talk, article, or discussion, update [algorithm credits](credits/ALGORITHMS.md)
  in the same change. Name the authors, link the original source and local
  implementation, and explain what we learned and what we adapted. Distinguish
  inspiration from code reuse, preserve applicable license notices, and avoid
  guessing at origins.
- For parallel work, agree on interfaces and non-overlapping file ownership
  first. Review the combined result and verify integration before reporting done.

## Preserve these contracts

### Attribute and stat percentages

- Unless stated otherwise, percentage buffs, nerfs, and penalties refer to the
  affected attribute/stat's base value. For players, this is the value after
  allocation and dependent recalculation.
  Percentages used to calculate a base stat itself follow that formula's inputs.
  See [percentage conventions](docs/PLAYER_ATTRIBUTES.md#percentage-conventions).

### Geography and generated data

- `config.json` is the user's area/configuration. Derive the frame through
  `src/config.py`; do not hardcode a center, map size, or machine-specific path.
  Geographic bounding boxes are `[west, south, east, north]` in longitude/latitude.
- Generator geometry uses local east/north/up meters. The exported glTF/runtime
  frame is **X east, Y up, Z south**. Apply scene-node transforms once. Terrain
  heights are already relative to the recorded datum; do not subtract it again.
- Ground placement must match the rendered triangle surface. Tree preparation
  reads the published GLB through `src/tree_map.py`: cached terrain files can
  belong to a newer, failed generation. Preserve map/asset fingerprint checks.
- Detector boxes are image pixels, not meters or tree heights. Use the matching
  TIFF transform and usable CRS; a local-only CRS needs an explicit override.
  Preserve separate horizontal scales and provenance. See the tree docs for
  the existing EOV dataset; do not assume every future input uses that CRS.
- Keep building solids closed with consistent outward winding, including after
  float32 GLB export. Retain courtyard holes and boundary vertices. Validate
  geometry rather than disabling checks to make an export succeed.
- Preserve atomic publication: validate temporary output before replacing the
  last good map, merged CSV, or placement JSON.

### Viewer and trees

- Tree matrices are authoritative and column-major. Preserve rotation,
  reflection, and shear; rendering composes `instance * asset-node transform`.
- Share tree meshes/textures and batch instances. Cull using full transformed
  geometry bounds, including transparent padding. Visible canopy dimensions
  have a different purpose from conservative rendering bounds.
- Authored impostors use double-sided, unlit alpha masks; camera-facing distant
  cards are single-sided. Keep opaque texel depth writes,
  discard transparent texels, and restore GL state between tree and town draws.
  Instance matrix attributes 4–7 belong to tree VAOs, with divisor 1.
- Canopy cards are rendering geometry. Walking receives separate trunk capsules
  with a spatial index independent of camera visibility. Ground queries exclude
  vegetation. Player positions denote feet; camera positions denote eyes.
- Preserve spatial acceleration for collision/visibility. Avoid a full forest
  scan per physics step or a draw call per tree. GPU timing stays asynchronous;
  presentation/VSync waits stay outside the render timers.

### Shipping new content

- Assume new player-facing content belongs in the packaged game by default.
  Trace it from preparation to the installed client's loading path. Explain
  any intentional omission, such as a viewer-only experiment.
- Include runtime files, dependencies and credits. Check
  `tools/package_multiplayer_assets.py` for shared and per-level content,
  `multiplayer/linux/package.cmake` and `.github/workflows/build-apps.yml`
  for the Linux and Windows applications. Keep source and editing files out.
- Add a packaging regression check and verify the feature in an extracted
  build away from the checkout so local assets cannot hide missing files.

### Multiplayer resource fingerprints

- Keep `storage/weapons/*.toml`, `storage/weapons/*.tags.txt`, `inventory.toml`,
  and `forest_patches.json` in **LF** form.
  The handshake hashes raw file bytes, so Windows CRLF conversion changes the
  fingerprint even when the parsed settings are identical, causing a content
  mismatch with Linux. Preserve their `.gitattributes` rules. When adding another
  tracked text resource to the handshake fingerprint, add a matching LF rule;
  do not bypass fingerprint validation to accommodate line-ending differences.

## Protect the workspace

- Treat ignored data as valuable. Do not delete caches, datasets, generated
  maps, or user assets as cleanup. Do not force-add generated binaries to Git;
  follow `.gitignore`. Source PNGs, prompts, docs, and configuration may be
  intentional repository inputs, so do not blanket-ignore non-code files.
- Player saves default to `userdata/` beside the multiplayer client executable;
  `GD_CHARACTER_PROFILE` overrides the base profile path. Preserve these files.
- Reuse `.venv/`, pinned dependencies, and the out-of-source `build/` when
  available. A clean checkout may lack these and the generated map/tree GLBs;
  use the documented setup and asset builders when needed.
- Prefer cached/offline inputs. The default generator can download large data;
  CMake's first configure downloads dependencies. Do not regenerate the town
  merely to check a viewer or documentation change. Even `--offline` generation
  writes project outputs; changing `--config` does not isolate those outputs.
- Use small synthetic fixtures and scratch files under `build/` or `data/tmp/`
  for experiments. Do not resize the user's configured area to speed up tests.
- When restoring experimental C++ sources/headers, do not preserve old mtimes
  (`shutil.copy2`, `cp -p`, `rsync -t`): CMake's Make/Ninja builds may reuse newer
  objects from a different variant. Use `shutil.copyfile` or refresh every
  restored file's mtime, including headers. If stale objects may already exist,
  rebuild affected translation units and their dependents, or use a separate
  build directory; rerunning CMake configuration alone does not force this.
  Check the rebuilt variant before benchmarking: mixed class layouts can cause
  ABI corruption or stack-smashing failures, not just misleading timings.
- Historical control `.cpp` files must compile against the same headers as the
  linked libraries. Quoted includes search beside the source before `-I` paths:
  flatten control sources into a scratch directory without historical headers
  and inspect compiler dependencies. Rebuild every layout-dependent consumer.
- For viewer movement benchmarks, use `--fixed-step --frames N` so every run
  advances the same simulated time. Without `--fixed-step`, wall-clock frame
  deltas make faster variants perform different movement work and change the
  per-frame frequency of timed AI updates. `--animation-time` freezes only the
  render animation input, not `SimulationClock`. Match timestep policy across
  variants and record it; keep older wall-clock results labeled separately.
- Proceed with authorized, reversible work. Ask only for genuinely missing
  decisions or unapproved destructive/external actions, not routine code edits.
  Use the environment's permission mechanism when GPU/display access requires it.

## Verify the affected behavior

Run commands from the repository root. Start with focused checks and expand
when shared behavior changes; do not repeatedly rerun passing suites without a
new reason. Run tests only after a successful rebuild; otherwise old test
executables can report success for code that failed to compile. Documentation-only
changes need link/path and whitespace checks.

```bash
# Python: example focused suite; adjust the pattern to the changed module.
.venv/bin/python -m unittest discover -s tests -p 'test_tree_*.py' -v
# Full Python suite when warranted:
.venv/bin/python -m unittest discover -s tests -v

# Configure on initial setup or after changing build wiring, then build:
cmake -S . -B build
cmake --build build -j4
# Focused C++ example; use ctest -N to see available suites:
ctest --test-dir build -R '^viewer_tree_' --output-on-failure
# Full C++ suite when warranted:
ctest --test-dir build --output-on-failure

# Graphics check: needs an accessible display/GPU even with --hidden.
./build/godollo_viewer output/godollo.glb --hidden --frames 3 \
  --screenshot build/check.ppm
```

- Pure loader, camera, culling, and collision tests run without a GPU. The
  actual-map CTest integration case is registered when the map exists at CMake
  configuration time. Use [viewer docs](docs/VIEWER.md) for dependencies and controls.
- For rendering changes, inspect a capture from a useful camera position as well
  as GL errors. A successful draw or foreground-pixel count can just show a wall.
  `--no-trees`, `--no-tree-culling`, and `--no-tree-collisions` support comparisons.
  Software rendering is a diagnostic fallback, not proof of hardware validation.
- Add focused regressions for meaningful failures, especially coordinate/frame
  errors, stale manifests, export topology, GL state, and collision boundaries.
  Test outcomes independently rather than repeating implementation formulas.
- If a test fails, investigate the baseline and fixture/data assumptions. Do not
  weaken assertions or production validation just to obtain a green run.
- Finish with `git diff --check` and a scoped diff review. Report what changed,
  checks actually run, and any remaining limitations. For interrupted work,
  leave a short handoff: objective, changed paths, verification, and next step.

Keep this file compact and update its navigation when responsibilities move.
Put detailed designs and usage in the linked docs, not here. Avoid accumulating
session history, machine-specific paths, generated counts, or old test results.
