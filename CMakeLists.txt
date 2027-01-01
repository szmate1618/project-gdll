cmake_minimum_required(VERSION 3.20)
project(godollo_viewer VERSION 0.1.0 LANGUAGES C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "Use an out-of-source build: cmake -S . -B build")
endif()
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT WIN32)
    message(FATAL_ERROR "Supported platforms are Linux and Windows.")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build configuration" FORCE)
endif()

include(FetchContent)
include(CTest)
option(GD_MULTIPLAYER "Build the experimental multiplayer client and server" OFF)
option(GD_CLIENT_SYMBOLS "Generate debugging symbols for optimized client builds" OFF)
if(GD_CLIENT_SYMBOLS)
    if(MSVC)
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/Z7>")
    else()
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-g1>")
    endif()
endif()
option(GD_VIEWER "Build OpenGL clients and the original single-player viewer" ON)
option(GD_VULKAN "Also build the experimental native Vulkan scene viewer" OFF)
option(GD_BOX3D_DETAILED_PROFILE "Collect individual Box3D solver stage timings as well as total step time" OFF)
include(cmake/ReleaseOptimizations.cmake)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
if(GD_VIEWER)
    find_package(OpenGL REQUIRED)
    if(WIN32)
        find_package(GLEW REQUIRED)
    endif()
endif()
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# X11 also works in Wayland sessions through XWayland. Native Wayland support
# can be enabled explicitly once the additional development packages exist.
option(GLFW_BUILD_X11 "Build the GLFW X11 backend" ON)
option(GLFW_BUILD_WAYLAND "Build the GLFW native Wayland backend" OFF)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
set(TINYGLTF_HEADER_ONLY ON CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_LOADER_EXAMPLE OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_GL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_VALIDATOR_EXAMPLE OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_BUILDER_EXAMPLE OFF CACHE BOOL "" FORCE)
set(TINYGLTF_INSTALL OFF CACHE BOOL "" FORCE)

# Pinned, hash-checked archives and all dependency outputs stay in the build
# directory. CMake reuses matching archives when configuring without a network.
FetchContent_Declare(glfw
    URL https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.4
    URL_HASH SHA256=c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01
    DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives"
    DOWNLOAD_NAME glfw-3.4.tar.gz
)
FetchContent_Declare(glm
    URL https://codeload.github.com/g-truc/glm/tar.gz/refs/tags/1.0.1
    URL_HASH SHA256=9f3174561fd26904b23f0db5e560971cbf9b3cbda0b280f04d5c379d03bf234c
    DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives"
    DOWNLOAD_NAME glm-1.0.1.tar.gz
)
FetchContent_Declare(tinygltf
    URL https://codeload.github.com/syoyo/tinygltf/tar.gz/refs/tags/v2.9.7
    URL_HASH SHA256=bf92fe53b86302f9415e77504ecd81a58659292ed04dffec873f5c71665046a0
    DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives"
    DOWNLOAD_NAME tinygltf-2.9.7.tar.gz
)
FetchContent_Declare(box3d
    URL https://codeload.github.com/erincatto/box3d/tar.gz/804557eb957ae77454c33f09b34a23bd4ffb0708
    URL_HASH SHA256=a0ac585dff1993171d797515c83278a6a61ea1cdc2b7ad883af031f3b68df6e2
    DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives"
    DOWNLOAD_NAME box3d-804557e.tar.gz
    # Keep the older patched Git checkout intact on an in-place upgrade.
    SOURCE_DIR "${FETCHCONTENT_BASE_DIR}/box3d-804557e-src"
)
set(BOX3D_SAMPLES OFF CACHE BOOL "" FORCE)
set(BOX3D_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(BOX3D_DOCS OFF CACHE BOOL "" FORCE)
set(BOX3D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BOX3D_VALIDATE OFF CACHE BOOL "" FORCE)
set(MESHOPT_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(meshoptimizer
    URL https://codeload.github.com/zeux/meshoptimizer/tar.gz/refs/tags/v1.3
    URL_HASH SHA256=ca4f47d451201593904b9e3067fa54b65db94bc34ab5173864950862b748a145
    DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives"
    DOWNLOAD_NAME meshoptimizer-v1.3.tar.gz
)
FetchContent_Declare(tomlplusplus
    URL https://codeload.github.com/marzer/tomlplusplus/tar.gz/refs/tags/v3.4.0
    URL_HASH SHA256=8517f65938a4faae9ccf8ebb36631a38c1cadfb5efa85d9a72e15b9e97d25155
    DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives"
    DOWNLOAD_NAME tomlplusplus-3.4.0.tar.gz
)
set(ALSOFT_UTILS OFF CACHE BOOL "" FORCE)
set(ALSOFT_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ALSOFT_TESTS OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_CONFIG OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_HRTF_DATA OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_AMBDEC_PRESETS OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ALSOFT_INSTALL_UTILS OFF CACHE BOOL "" FORCE)
set(ALSOFT_UPDATE_BUILD_VERSION OFF CACHE BOOL "" FORCE)
FetchContent_Declare(openal_soft
    URL https://codeload.github.com/kcat/openal-soft/tar.gz/refs/tags/1.24.3
    URL_HASH SHA256=7e1fecdeb45e7f78722b776c5cf30bd33934b961d7fd2a11e0494e064cc631ce
    DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives"
    DOWNLOAD_NAME openal-soft-1.24.3.tar.gz
)
FetchContent_MakeAvailable(glm tinygltf box3d meshoptimizer tomlplusplus)
include(cmake/AssetCompression.cmake)
# Apply on every configure, including already populated offline dependency trees.
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_box3d_directional_friction.py"
            "${box3d_SOURCE_DIR}"
    RESULT_VARIABLE box3d_patch_result)
if(NOT box3d_patch_result EQUAL 0)
    message(FATAL_ERROR "Cannot apply the pinned Box3D physics patches")
endif()
if(NOT GD_BOX3D_DETAILED_PROFILE)
    target_compile_definitions(box3d PRIVATE B3_DISABLE_PROFILE_DETAILS)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/patches/box3d-directional-friction.patch"
    "${CMAKE_CURRENT_SOURCE_DIR}/patches/box3d-spring-torque.patch"
    "${CMAKE_CURRENT_SOURCE_DIR}/patches/box3d-mesh-seams.patch"
    "${CMAKE_CURRENT_SOURCE_DIR}/patches/box3d-tire-rolling.patch"
    "${CMAKE_CURRENT_SOURCE_DIR}/patches/box3d-optional-profiling.patch"
    "${CMAKE_CURRENT_SOURCE_DIR}/patches/box3d-yaw-only.patch"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_box3d_directional_friction.py")
if(GD_VIEWER)
    FetchContent_MakeAvailable(glfw openal_soft)
endif()

# Offline asset preparation; never runs during viewer startup.
add_executable(zombie_mesh_simplify tools/zombie_mesh_simplify.cpp)
target_link_libraries(zombie_mesh_simplify PRIVATE meshoptimizer)
add_executable(vehicle_mesh_simplify tools/vehicle_mesh_simplify.cpp)
target_link_libraries(vehicle_mesh_simplify PRIVATE meshoptimizer)

function(viewer_warnings target)
    # Keep our header/encoding settings out of FetchContent dependencies.
    if(WIN32)
        target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()
viewer_warnings(zombie_mesh_simplify)

add_library(viewer_application_paths STATIC src/application_paths.cpp)
target_include_directories(viewer_application_paths PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(viewer_application_paths PRIVATE VIEWER_RESOURCE_ROOT="${PROJECT_SOURCE_DIR}")
viewer_warnings(viewer_application_paths)
add_library(viewer_settings_preferences STATIC src/settings_file.cpp)
target_include_directories(viewer_settings_preferences PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_settings_preferences PUBLIC glm::glm viewer_application_paths PRIVATE tomlplusplus::tomlplusplus)
viewer_warnings(viewer_settings_preferences)
if(BUILD_TESTING)
    add_executable(test_settings_file tests/test_settings_file.cpp)
    target_link_libraries(test_settings_file PRIVATE viewer_settings_preferences)
    viewer_warnings(test_settings_file)
    add_test(NAME viewer_settings_file COMMAND test_settings_file)
endif()

add_library(viewer_model STATIC src/model.cpp src/model_merge.cpp src/glb_document.cpp src/authored_floorplan_io.cpp
    src/stair_geometry.cpp src/building_geometry.cpp src/prepared_map.cpp src/map_binary.cpp)
target_include_directories(viewer_model PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(viewer_model SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
target_link_libraries(viewer_model PUBLIC glm::glm PRIVATE viewer_fingerprints)
viewer_warnings(viewer_model)

add_executable(prepare_map EXCLUDE_FROM_ALL tools/prepare_map.cpp)
target_link_libraries(prepare_map PRIVATE viewer_model)
viewer_warnings(prepare_map)

add_library(viewer_scenario_config STATIC src/zombie_scenario_config.cpp src/scenario_coordinates.cpp src/race_scenario_config.cpp)
target_include_directories(viewer_scenario_config PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_scenario_config PUBLIC glm::glm PRIVATE tomlplusplus::tomlplusplus)
viewer_warnings(viewer_scenario_config)

add_library(viewer_visibility STATIC src/visibility.cpp src/visibility_simd.cpp src/frustum_cache.cpp
    src/model_visibility.cpp src/occlusion_tiles.cpp
    src/indoor_portal_grid.cpp src/indoor_portal_builder.cpp)
target_link_libraries(viewer_visibility PUBLIC viewer_model)
viewer_warnings(viewer_visibility)

add_library(viewer_zombie_visibility STATIC src/zombie_visibility.cpp)
target_link_libraries(viewer_zombie_visibility PUBLIC viewer_visibility)
viewer_warnings(viewer_zombie_visibility)

add_library(viewer_zombie_animation_buffer STATIC src/zombie_animation_buffer.cpp)
target_link_libraries(viewer_zombie_animation_buffer PUBLIC viewer_model)
viewer_warnings(viewer_zombie_animation_buffer)

add_library(viewer_building_batches STATIC src/building_appearance.cpp src/wall_finish.cpp
    src/building_batch.cpp src/building_draw_buffer.cpp src/building_visibility.cpp src/terrain_horizon.cpp
    src/foundation_cover.cpp
    src/opaque_scene_order.cpp src/scenery_occlusion.cpp src/scenery_panels.cpp src/scenery_projection.cpp)
target_link_libraries(viewer_building_batches PUBLIC viewer_visibility)
viewer_warnings(viewer_building_batches)

add_library(viewer_fingerprints STATIC src/file_fingerprint.cpp src/compressed_map.cpp src/prepared_map_file.cpp)
target_include_directories(viewer_fingerprints PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_fingerprints PRIVATE OpenSSL::Crypto ${GD_ZSTD})
viewer_warnings(viewer_fingerprints)

# Navigation mesh; offline baking uses the generator's geometry environment,
# while runtime path queries are pure C++.
add_library(viewer_zombie_navmesh STATIC
    src/zombie_navmesh.cpp src/zombie_navmesh_search.cpp src/zombie_navmesh_paths.cpp)
target_include_directories(viewer_zombie_navmesh PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
viewer_warnings(viewer_zombie_navmesh)

# The pinned Detour velocity sampler is independent of Detour's navmesh format.
# Keep our existing planner and the scene's authoritative physical movement.
add_library(viewer_detour_avoidance STATIC
    third_party/recastnavigation/DetourCrowd/Source/DetourObstacleAvoidance.cpp
    third_party/recastnavigation/Detour/Source/DetourCommon.cpp
    third_party/recastnavigation/Detour/Source/DetourAlloc.cpp
    third_party/recastnavigation/Detour/Source/DetourAssert.cpp)
target_include_directories(viewer_detour_avoidance SYSTEM PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/recastnavigation/Detour/Include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/recastnavigation/DetourCrowd/Include")
add_library(viewer_zombie_steering STATIC src/zombie_steering.cpp src/zombie_path_follow.cpp)
target_link_libraries(viewer_zombie_steering PUBLIC viewer_zombie_navmesh glm::glm
    PRIVATE viewer_detour_avoidance)
target_include_directories(viewer_zombie_steering PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
viewer_warnings(viewer_zombie_steering)
add_executable(benchmark_zombie_navmesh tools/benchmark_zombie_navmesh.cpp)
target_include_directories(benchmark_zombie_navmesh SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
target_link_libraries(benchmark_zombie_navmesh PRIVATE viewer_zombie_navmesh viewer_fingerprints)
viewer_warnings(benchmark_zombie_navmesh)
if(BUILD_TESTING)
    foreach(suite zombie_navmesh zombie_navmesh_search zombie_navmesh_paths zombie_navmesh_benchmark_inputs)
        add_executable(test_${suite} tests/test_${suite}.cpp)
        target_link_libraries(test_${suite} PRIVATE viewer_zombie_navmesh)
        viewer_warnings(test_${suite})
        add_test(NAME viewer_${suite} COMMAND test_${suite})
    endforeach()
    add_test(NAME viewer_zombie_navmesh_bake
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s tests -p test_zombie_navmesh_bake.py -v)
    set_tests_properties(viewer_zombie_navmesh_bake PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME viewer_zombie_navmesh_merge
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s tests -p test_zombie_navmesh_merge.py -v)
    set_tests_properties(viewer_zombie_navmesh_merge PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

add_library(viewer_vehicle_lods STATIC src/vehicle_lod.cpp src/vehicle_wheel_detail.cpp
    src/vehicle_rolling_wheels.cpp src/vehicle_interior.cpp)
target_link_libraries(viewer_vehicle_lods PUBLIC viewer_model viewer_fingerprints)
target_include_directories(viewer_vehicle_lods SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_vehicle_lods)

add_library(viewer_vegetation STATIC src/vegetation_selection.cpp)
viewer_warnings(viewer_vegetation)

add_library(viewer_trees STATIC src/tree_layer.cpp src/tree_visibility.cpp src/tree_color.cpp src/tree_canopy.cpp
    src/forest_shrub.cpp src/prepared_vegetation.cpp src/vegetation_texture.cpp src/vegetation_palette.cpp
    src/vegetation_blast.cpp src/tree_billboard.cpp src/tree_depth_order.cpp src/tree_card_split.cpp)
target_link_libraries(viewer_trees PUBLIC viewer_model viewer_visibility viewer_fingerprints)
target_include_directories(viewer_trees SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}" "${gd_stb_SOURCE_DIR}")
viewer_warnings(viewer_trees)

add_library(viewer_poles STATIC src/pole_layer.cpp src/streetlight_layer.cpp)
target_link_libraries(viewer_poles PUBLIC viewer_model PRIVATE viewer_fingerprints)
target_include_directories(viewer_poles SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_poles)

add_library(viewer_guardrails STATIC src/guardrail_layer.cpp)
target_link_libraries(viewer_guardrails PUBLIC viewer_model PRIVATE viewer_fingerprints)
target_include_directories(viewer_guardrails SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_guardrails)

add_library(viewer_water STATIC src/water_layer.cpp src/water_barriers.cpp src/water_bank_profile.cpp)
target_link_libraries(viewer_water PUBLIC viewer_model PRIVATE viewer_collision viewer_fingerprints)
target_include_directories(viewer_water SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_water)

add_library(viewer_camera STATIC src/camera.cpp src/combat_camera_feedback.cpp)
target_include_directories(viewer_camera PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_camera PUBLIC glm::glm)
viewer_warnings(viewer_camera)

add_library(viewer_collision STATIC src/collision_world.cpp src/window_layer.cpp src/window_collision.cpp src/door_collision.cpp src/character_step.cpp src/doorway_guidance.cpp
    src/shrub_cover.cpp)
target_link_libraries(viewer_collision PUBLIC viewer_model viewer_visibility)
viewer_warnings(viewer_collision)

add_library(viewer_race_generator STATIC src/race_scenario_generator.cpp)
target_include_directories(viewer_race_generator PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_race_generator PUBLIC viewer_scenario_config viewer_collision)
viewer_warnings(viewer_race_generator)

add_library(viewer_arena STATIC src/arena_level.cpp)
target_link_libraries(viewer_arena PUBLIC viewer_model viewer_fingerprints)
viewer_warnings(viewer_arena)

add_library(viewer_procedural_race STATIC src/procedural_race.cpp src/procedural_race_terrain.cpp src/procedural_race_track.cpp src/procedural_race_surface.cpp)
if(MSVC)
    set_property(SOURCE src/procedural_race_terrain.cpp APPEND PROPERTY COMPILE_OPTIONS /fp:strict)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # Match the JS expression order before the authority quantizes its samples.
    set_property(SOURCE src/procedural_race_terrain.cpp APPEND PROPERTY COMPILE_OPTIONS -fno-fast-math -ffp-contract=off)
endif()
target_include_directories(viewer_procedural_race PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_procedural_race PUBLIC viewer_model viewer_scenario_config viewer_physics viewer_fingerprints)
viewer_warnings(viewer_procedural_race)

add_library(viewer_boids STATIC src/boid/simulation.cpp src/boid/dive.cpp src/boid/dive_feedback.cpp
    src/boid/flock_neighbors.cpp src/boid/replica.cpp)
target_include_directories(viewer_boids PUBLIC src)
target_link_libraries(viewer_boids PUBLIC glm::glm)
viewer_warnings(viewer_boids)

add_library(viewer_birds STATIC src/boid/bird_flock.cpp src/boid/bird_flight_space.cpp)
target_link_libraries(viewer_birds PUBLIC viewer_boids viewer_collision viewer_visibility)
viewer_warnings(viewer_birds)

add_library(viewer_bird_assets STATIC src/boid/bird_assets.cpp)
target_link_libraries(viewer_bird_assets PUBLIC viewer_model)
target_include_directories(viewer_bird_assets SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_bird_assets)

add_library(viewer_noise STATIC src/noise.cpp src/player_noise.cpp src/door_slam.cpp)
target_include_directories(viewer_noise PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_noise PUBLIC glm::glm)
viewer_warnings(viewer_noise)

add_library(viewer_acoustics STATIC src/acoustics.cpp)
target_include_directories(viewer_acoustics PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_acoustics PUBLIC glm::glm PRIVATE tomlplusplus::tomlplusplus)
viewer_warnings(viewer_acoustics)

add_library(viewer_undergrowth STATIC src/undergrowth.cpp)
target_link_libraries(viewer_undergrowth PUBLIC viewer_trees viewer_noise viewer_visibility)
viewer_warnings(viewer_undergrowth)

find_package(Threads REQUIRED)
if(GD_VIEWER)
add_library(viewer_audio STATIC src/audio.cpp src/audio_suspension.cpp src/audio_wave.cpp src/radio_audio.cpp
    src/weather_shelter.cpp src/thunder_audio.cpp
    src/impact_synthesis.cpp src/impact_audio.cpp src/bird_sounds.cpp)
target_include_directories(viewer_audio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_audio PUBLIC glm::glm viewer_acoustics PRIVATE OpenAL::OpenAL Threads::Threads ${CMAKE_DL_LIBS})
if(WIN32)
    target_link_libraries(viewer_audio PRIVATE wtsapi32)
endif()
viewer_warnings(viewer_audio)

add_library(viewer_undergrowth_audio STATIC src/undergrowth_audio.cpp)
target_link_libraries(viewer_undergrowth_audio PUBLIC viewer_audio viewer_undergrowth)
viewer_warnings(viewer_undergrowth_audio)

set(VIEWER_AUDIO_DIR "${CMAKE_CURRENT_BINARY_DIR}/audio")
set(VIEWER_AUDIO_FILES)
foreach(sound landing wind explosion car_radio)
    list(APPEND VIEWER_AUDIO_FILES "${VIEWER_AUDIO_DIR}/${sound}.wav")
endforeach()
file(GLOB VIEWER_RECORDED_AUDIO CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/audio/*.wav")
foreach(source IN LISTS VIEWER_RECORDED_AUDIO)
    get_filename_component(name "${source}" NAME)
    list(APPEND VIEWER_AUDIO_FILES "${VIEWER_AUDIO_DIR}/${name}")
endforeach()
list(APPEND VIEWER_AUDIO_FILES "${VIEWER_AUDIO_DIR}/CREDITS.md" "${VIEWER_AUDIO_DIR}/sources.json")
add_custom_command(
    OUTPUT ${VIEWER_AUDIO_FILES}
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/create_audio_assets.py"
        --output "${VIEWER_AUDIO_DIR}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${VIEWER_RECORDED_AUDIO} "${VIEWER_AUDIO_DIR}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/audio/CREDITS.md"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/audio/sources.json" "${VIEWER_AUDIO_DIR}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/create_audio_assets.py" ${VIEWER_RECORDED_AUDIO}
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/audio/CREDITS.md" "${CMAKE_CURRENT_SOURCE_DIR}/assets/audio/sources.json"
    COMMENT "Preparing audio effects, ambience and car radio"
    VERBATIM
)
add_custom_target(viewer_audio_assets DEPENDS ${VIEWER_AUDIO_FILES})
endif()

add_library(viewer_physics STATIC src/vehicle_config.cpp src/door_config.cpp src/physics_world.cpp src/physics_impacts.cpp src/player_body.cpp src/player_body_pose.cpp src/player_presentation.cpp src/physics_prop.cpp src/prop_item_geometry.cpp src/physics_grab.cpp src/physics_attachment.cpp src/door_geometry.cpp src/door_layer.cpp src/box_layer.cpp src/vehicle_layer.cpp src/vehicle_damage.cpp src/vehicle_collision.cpp src/vehicle_physics.cpp src/vehicle_geometry.cpp src/vehicle_traction.cpp src/vehicle_steering.cpp src/vehicle_suspension.cpp src/vehicle_drivetrain.cpp src/vehicle_powertrain.cpp src/vehicle_braking.cpp src/vehicle_cornering.cpp)
target_sources(viewer_physics PRIVATE src/physics_mount.cpp src/water_world.cpp src/water_forces.cpp src/vehicle_water.cpp
    src/vehicle_panels.cpp src/vehicle_panel_query.cpp src/vehicle_radio.cpp src/vehicle_horn.cpp src/vehicle_cabin.cpp)
target_link_libraries(viewer_physics PRIVATE viewer_visibility)
target_link_libraries(viewer_physics PUBLIC viewer_model viewer_acoustics viewer_noise box3d::box3d PRIVATE tomlplusplus::tomlplusplus)
target_sources(viewer_physics PRIVATE src/collision_box.cpp src/melee_sweep.cpp src/physics_mesh_adjacency.cpp src/corpse_settling.cpp)
viewer_warnings(viewer_physics)
target_link_libraries(viewer_collision PUBLIC viewer_physics)

add_library(viewer_forests STATIC src/crop_layer.cpp src/crop_rows.cpp src/crop_cover.cpp src/scrub_clumps.cpp
    src/forest_layer.cpp src/forest_geometry.cpp src/forest_placement.cpp
    src/forest_tree_visibility.cpp src/tree_frustum_cache.cpp
    src/forest_volume_batch.cpp src/forest_visibility.cpp)
target_link_libraries(viewer_forests PUBLIC viewer_trees viewer_collision viewer_undergrowth)
target_include_directories(viewer_forests SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_forests)

add_library(viewer_day_night_clock STATIC src/day_night_clock.cpp)
target_include_directories(viewer_day_night_clock PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
viewer_warnings(viewer_day_night_clock)

add_library(viewer_sleep STATIC src/sleep_plan.cpp)
target_link_libraries(viewer_sleep PUBLIC viewer_day_night_clock viewer_noise glm::glm)
viewer_warnings(viewer_sleep)

add_library(viewer_sleep_world STATIC src/sleep_threat.cpp src/sleep_watch.cpp)
target_link_libraries(viewer_sleep_world PUBLIC viewer_sleep viewer_zombies viewer_dogs viewer_sun_lighting)
viewer_warnings(viewer_sleep_world)

add_library(viewer_zombies STATIC src/zombie_animation_cache.cpp src/animated_model.cpp src/skinning_palette.cpp src/zombie_placement.cpp src/zombie_park.cpp src/interior_zombie_placement.cpp src/interior_zombies.cpp src/zombie_interior_behavior.cpp src/zombie_respawn.cpp src/zombie_player_collision.cpp
    src/zombie_layer.cpp src/zombie_models.cpp src/zombie_paint.cpp src/zombie_bounds.cpp src/zombie_lod.cpp src/zombie_lod_assets.cpp src/zombie_hit.cpp src/zombie_damage.cpp src/zombie_dismemberment.cpp src/zombie_shooting.cpp src/zombie_chase.cpp src/zombie_attack.cpp src/zombie_lunge.cpp src/zombie_melee_attack.cpp src/zombie_behavior.cpp src/zombie_flanking.cpp src/zombie_animation.cpp src/zombie_animation_blend.cpp
    src/melee_combat.cpp src/melee_contact_mesh.cpp src/zombie_bone_collision.cpp src/zombie_ragdoll.cpp src/zombie_detached_parts.cpp src/zombie_ragdoll_pose.cpp src/zombie_active_attack.cpp src/zombie_knockdown.cpp src/zombie_spatial_index.cpp src/zombie_crowd.cpp src/zombie_crowd_steering.cpp src/zombie_movement.cpp
    src/zombie_door_collision.cpp src/zombie_door_pressure.cpp src/zombie_perception.cpp src/zombie_render_updates.cpp
    src/zombie_fence_search.cpp src/zombie_investigation_recovery.cpp src/zombie_vehicle_attack.cpp
    src/zombie_navigation.cpp src/zombie_scenario.cpp src/scenario_density.cpp src/zombie_scenario_routes.cpp src/zombie_travel.cpp src/zombie_hit_capsules.cpp src/zombie_shot_query.cpp src/zombie_melee_hit.cpp src/zombie_melee_query.cpp
    src/zombie_wounds.cpp src/zombie_wound_skinning.cpp src/zombie_wound_surface.cpp src/zombie_cavity_physics.cpp
    src/zombie_house_investigation.cpp src/zombie_house_movement.cpp src/zombie_house_search.cpp
    src/blood_mist.cpp src/blood_spurt.cpp src/blood_particles.cpp src/zombie_blood.cpp src/zombie_gore_geometry.cpp src/zombie_scene_physics.cpp)
target_link_libraries(viewer_zombies PUBLIC viewer_model viewer_collision viewer_noise viewer_physics viewer_objects viewer_fingerprints
    viewer_zombie_steering viewer_scenario_config viewer_visibility viewer_zombie_animation_buffer viewer_day_night_clock)
target_include_directories(viewer_zombies SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_zombies)
target_link_libraries(viewer_zombies PRIVATE ${GD_ZSTD} Threads::Threads)

add_executable(prepare_zombie_animations EXCLUDE_FROM_ALL tools/prepare_zombie_animations.cpp)
target_link_libraries(prepare_zombie_animations PRIVATE viewer_zombies ${GD_ZSTD})
viewer_warnings(prepare_zombie_animations)

add_executable(prepare_pigeon_flock EXCLUDE_FROM_ALL tools/prepare_pigeon_flock.cpp)
target_link_libraries(prepare_pigeon_flock PRIVATE viewer_zombies viewer_bird_assets meshoptimizer)
target_include_directories(prepare_pigeon_flock SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(prepare_pigeon_flock)

add_library(viewer_dogs STATIC src/dog_layer.cpp src/dog_ragdoll.cpp src/dog_hit_query.cpp src/dog_behavior.cpp src/dog_movement.cpp src/dog_steering.cpp src/dog_wandering.cpp src/dog_fetch.cpp src/scent_grid.cpp src/dog_hunting.cpp src/dog_scenario.cpp)
target_link_libraries(viewer_dogs PUBLIC viewer_zombies)
target_include_directories(viewer_dogs SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_dogs)
if(BUILD_TESTING)
    add_executable(test_dogs tests/test_dogs.cpp)
    target_link_libraries(test_dogs PRIVATE viewer_dogs)
    viewer_warnings(test_dogs)
    add_test(NAME viewer_dogs COMMAND test_dogs)
    add_executable(test_dog_wandering tests/test_dog_wandering.cpp)
    target_link_libraries(test_dog_wandering PRIVATE viewer_dogs)
    viewer_warnings(test_dog_wandering)
    add_test(NAME viewer_dog_wandering COMMAND test_dog_wandering)
    add_executable(test_dog_fetch tests/test_dog_fetch.cpp)
    target_link_libraries(test_dog_fetch PRIVATE viewer_dogs)
    viewer_warnings(test_dog_fetch)
    add_test(NAME viewer_dog_fetch COMMAND test_dog_fetch)
    add_executable(test_dog_movement tests/test_dog_movement.cpp)
    target_link_libraries(test_dog_movement PRIVATE viewer_dogs viewer_fps)
    viewer_warnings(test_dog_movement)
    add_test(NAME viewer_dog_movement COMMAND test_dog_movement)
    add_executable(test_dog_steering tests/test_dog_steering.cpp)
    target_link_libraries(test_dog_steering PRIVATE viewer_dogs)
    viewer_warnings(test_dog_steering)
    add_test(NAME viewer_dog_steering COMMAND test_dog_steering)
    foreach(suite scent_grid dog_hunting)
        add_executable(test_${suite} tests/test_${suite}.cpp)
        target_link_libraries(test_${suite} PRIVATE viewer_dogs)
        viewer_warnings(test_${suite})
        add_test(NAME viewer_${suite} COMMAND test_${suite})
    endforeach()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/output/godollo.glb")
        add_test(NAME viewer_dog_movement_godollo COMMAND test_dog_movement "${CMAKE_CURRENT_SOURCE_DIR}/output/godollo.glb")
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/undead_dog/models/lods.json")
        add_test(NAME viewer_dog_assets COMMAND test_dogs "${CMAKE_CURRENT_SOURCE_DIR}/assets/undead_dog/models")
        add_executable(test_dog_ragdoll tests/test_dog_ragdoll.cpp)
        target_link_libraries(test_dog_ragdoll PRIVATE viewer_dogs)
        viewer_warnings(test_dog_ragdoll)
        add_test(NAME viewer_dog_ragdoll COMMAND test_dog_ragdoll "${CMAKE_CURRENT_SOURCE_DIR}/assets/undead_dog/models")
    endif()
endif()

add_executable(benchmark_melee_collision EXCLUDE_FROM_ALL tools/benchmark_melee_collision.cpp)
target_link_libraries(benchmark_melee_collision PRIVATE viewer_zombies)
target_compile_definitions(benchmark_melee_collision PRIVATE MELEE_BENCH_RIGID_STATS)
viewer_warnings(benchmark_melee_collision)

add_library(viewer_fps STATIC src/fps_controller.cpp src/player_water.cpp src/player_lean.cpp src/player_movement.cpp src/player_stance.cpp
    src/player_collision.cpp src/player_passage.cpp src/player_vault.cpp src/player_hit_location.cpp src/player_landing.cpp src/camera_rig.cpp)
target_link_libraries(viewer_fps PUBLIC viewer_collision viewer_camera viewer_noise)
viewer_warnings(viewer_fps)

set(VIEWER_PLAYER_GAITS "${CMAKE_CURRENT_SOURCE_DIR}/assets/player/locomotion.json")
# The game carries its encoded skin inside the executable. No raw mesh or
# local override key is copied into either platform's package.
set(player_mesh "${CMAKE_CURRENT_SOURCE_DIR}/assets/player/skin.gdp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${player_mesh}")
file(READ "${player_mesh}" player_bytes HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," player_bytes "${player_bytes}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/player_mesh.inc" CONTENT "${player_bytes}\n" @ONLY)
unset(player_bytes)
add_library(viewer_player_locomotion STATIC src/player_locomotion.cpp src/player_ground.cpp src/player_terrain.cpp src/player_posture.cpp src/player_gaits.cpp
    src/player_motion_matching.cpp src/player_inertialization.cpp src/player_rig.cpp src/player_body_ik.cpp
    src/player_seated.cpp src/player_skin.cpp src/player_clothing.cpp src/player_fists.cpp src/player_injury_animation.cpp)
target_link_libraries(viewer_player_locomotion PUBLIC viewer_fps PRIVATE OpenSSL::Crypto ${GD_ZSTD})
target_include_directories(viewer_player_locomotion PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(viewer_player_locomotion SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_player_locomotion)

add_library(viewer_player_kick STATIC src/player_kick.cpp)
target_link_libraries(viewer_player_kick PUBLIC viewer_player_locomotion viewer_zombies)
viewer_warnings(viewer_player_kick)

add_library(viewer_interaction STATIC src/door_interaction.cpp src/object_interaction.cpp src/object_throw.cpp src/player_interaction.cpp)
target_link_libraries(viewer_interaction PUBLIC viewer_camera viewer_collision viewer_physics)
viewer_warnings(viewer_interaction)

add_library(viewer_weapon_config STATIC src/weapon_config.cpp)
target_include_directories(viewer_weapon_config PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_weapon_config PUBLIC glm::glm PRIVATE tomlplusplus::tomlplusplus)
viewer_warnings(viewer_weapon_config)
include(cmake/Inventory.cmake)

add_library(viewer_item_models STATIC src/item_model_geometry.cpp src/crafted_melee_geometry.cpp src/sword_geometry.cpp)
target_link_libraries(viewer_item_models PUBLIC viewer_model viewer_items)
viewer_warnings(viewer_item_models)
add_library(viewer_item_previews STATIC src/item_preview.cpp src/item_preview_cache.cpp)
target_link_libraries(viewer_item_previews PUBLIC viewer_item_models PRIVATE viewer_fingerprints)
target_include_directories(viewer_item_previews SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_item_previews)
add_executable(render_item_previews EXCLUDE_FROM_ALL tools/render_item_previews.cpp)
target_link_libraries(render_item_previews PRIVATE viewer_item_previews)
viewer_warnings(render_item_previews)
add_library(viewer_liquid_geometry STATIC src/liquid_geometry.cpp)
target_link_libraries(viewer_liquid_geometry PUBLIC viewer_items)
viewer_warnings(viewer_liquid_geometry)
if(BUILD_TESTING)
    add_executable(test_liquid_geometry tests/test_liquid_geometry.cpp)
    target_link_libraries(test_liquid_geometry PRIVATE viewer_liquid_geometry)
    viewer_warnings(test_liquid_geometry)
    add_test(NAME viewer_liquid_geometry COMMAND test_liquid_geometry)
    add_executable(test_item_model tests/test_item_model.cpp)
    target_link_libraries(test_item_model PRIVATE viewer_item_models)
    target_compile_definitions(test_item_model PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_item_model)
    add_test(NAME viewer_item_model COMMAND test_item_model)
endif()

add_library(viewer_weapons STATIC src/weapons.cpp src/weapon_reload.cpp src/weapon_motion.cpp src/weapon_accuracy.cpp src/weapon_switch.cpp src/action_selection.cpp src/sword_melee.cpp src/axe_geometry.cpp src/crafted_swing.cpp src/blunt_damage.cpp src/torch_item.cpp)
target_include_directories(viewer_weapons PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_sources(viewer_weapons PRIVATE src/inventory/item_instances.cpp src/melee_swing.cpp src/melee_thrust.cpp src/weapon_aim.cpp)
target_link_libraries(viewer_weapons PUBLIC viewer_weapon_config viewer_camera viewer_inventory PRIVATE tomlplusplus::tomlplusplus viewer_application_paths)
viewer_warnings(viewer_weapons)
if(BUILD_TESTING)
    add_executable(test_melee_swing tests/test_melee_swing.cpp)
    target_link_libraries(test_melee_swing PRIVATE viewer_weapons)
    viewer_warnings(test_melee_swing)
    add_test(NAME viewer_melee_swing COMMAND test_melee_swing)
    add_executable(test_melee_thrust tests/test_melee_thrust.cpp)
    target_link_libraries(test_melee_thrust PRIVATE viewer_weapons)
    viewer_warnings(test_melee_thrust)
    add_test(NAME viewer_melee_thrust COMMAND test_melee_thrust)
    add_executable(test_blunt_damage tests/test_blunt_damage.cpp)
    target_link_libraries(test_blunt_damage PRIVATE viewer_weapons)
    viewer_warnings(test_blunt_damage)
    add_test(NAME viewer_blunt_damage COMMAND test_blunt_damage)
    add_executable(test_crafted_swing tests/test_crafted_swing.cpp)
    target_link_libraries(test_crafted_swing PRIVATE viewer_weapons)
    target_compile_definitions(test_crafted_swing PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_crafted_swing)
    add_test(NAME viewer_crafted_swing COMMAND test_crafted_swing)
endif()

add_library(viewer_objects STATIC src/building_shell.cpp src/building_use.cpp src/building_activity.cpp src/utility_floorplan.cpp src/building_sections.cpp src/building_storeys.cpp src/building_footprints.cpp src/player_house.cpp src/house_navigation.cpp src/house_navigation_geometry.cpp src/house_navigation_space.cpp src/prefab_floorplan.cpp src/apartment_layout.cpp src/house_polygon.cpp src/house_floorplan.cpp src/basic_floorplan.cpp src/small_building_floorplan.cpp src/low_rise_floorplan.cpp src/complex_floorplan.cpp src/open_building_layout.cpp src/authored_floorplan.cpp src/house_basement.cpp src/house_layout.cpp src/house_layout_rules.cpp src/house_upper_layout.cpp src/house_layout_geometry.cpp src/floorplan_layer.cpp src/interior_objects.cpp src/physics_scene.cpp src/ground_items.cpp src/ground_item_acquisition.cpp src/canopy.cpp src/hand_inventory.cpp src/nail_placement.cpp src/binding_geometry.cpp src/binding_placement.cpp src/grip_placement.cpp src/crafting_interaction.cpp)
target_sources(viewer_objects PRIVATE src/player_grip.cpp src/window_shards.cpp src/window_save.cpp)
target_link_libraries(viewer_objects PRIVATE viewer_fingerprints)
target_sources(viewer_objects PRIVATE src/interior_furniture.cpp src/interior_wall_mount.cpp src/ground_item_mount.cpp
    src/interior_streaming.cpp src/ground_item_state.cpp)
target_sources(viewer_objects PRIVATE src/apartment_rooms.cpp src/apartment_common.cpp)
target_sources(viewer_objects PRIVATE src/shop_floorplan.cpp src/shop_furnishing.cpp)
target_sources(viewer_objects PRIVATE src/industrial_floorplan.cpp src/utility_service_rooms.cpp)
target_sources(viewer_objects PRIVATE src/industrial_furnishing.cpp src/interior_prop_placement.cpp)
target_sources(viewer_objects PRIVATE src/ground_weapon_shortcuts.cpp src/spray_paint.cpp src/paint_geometry.cpp src/bullet_holes.cpp src/ground_item_liquids.cpp src/liquid_effects.cpp src/ground_item_absorption.cpp)
target_link_libraries(viewer_objects PUBLIC viewer_collision viewer_physics viewer_weapons viewer_visibility viewer_interaction viewer_item_models viewer_application_paths viewer_liquid_geometry)
viewer_warnings(viewer_objects)
include(cmake/Doodads.cmake)

add_library(viewer_vehicles STATIC src/vehicle_player.cpp src/vehicle_access.cpp src/vehicle_escape.cpp src/context_action.cpp
    src/vehicle_placement.cpp src/vehicle_ground.cpp src/vehicle_zombie_collision.cpp)
target_link_libraries(viewer_vehicles PUBLIC viewer_objects viewer_fps viewer_zombies viewer_player_fall)
target_include_directories(viewer_vehicles SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_vehicles)

add_library(viewer_player_fall STATIC src/player_fall.cpp src/player_fall_pose.cpp)
target_link_libraries(viewer_player_fall PUBLIC viewer_fps viewer_zombies)
viewer_warnings(viewer_player_fall)
if(BUILD_TESTING)
    add_executable(test_player_fall tests/test_player_fall.cpp)
    target_link_libraries(test_player_fall PRIVATE viewer_player_fall viewer_vehicles)
    target_compile_definitions(test_player_fall PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_player_fall)
    add_test(NAME viewer_player_fall COMMAND test_player_fall)
endif()

set(VIEWER_TEST_ASSET "${CMAKE_CURRENT_SOURCE_DIR}/assets/test.glb")
set(VIEWER_TEST_NAVMESH "${CMAKE_CURRENT_SOURCE_DIR}/assets/test.navmesh")
add_custom_command(
    OUTPUT "${VIEWER_TEST_ASSET}" "${VIEWER_TEST_NAVMESH}"
    COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/create_test_asset.py"
        --output "${VIEWER_TEST_ASSET}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/create_test_asset.py"
    COMMENT "Generating the small textured GLB test scene"
    VERBATIM
)
add_custom_target(viewer_test_asset DEPENDS "${VIEWER_TEST_ASSET}" "${VIEWER_TEST_NAVMESH}")

set(VIEWER_WEAPON_ASSETS "${CMAKE_CURRENT_BINARY_DIR}/assets/weapons")
set(VIEWER_WEAPON_MODELS)
foreach(weapon pistol submachine_gun shotgun sniper he_grenade molotov stake)
    list(APPEND VIEWER_WEAPON_MODELS "${VIEWER_WEAPON_ASSETS}/${weapon}.glb")
endforeach()
add_custom_command(
    OUTPUT ${VIEWER_WEAPON_MODELS}
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_weapon_assets.py"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/assets/weapons/models.json"
        --grenade-source "${CMAKE_CURRENT_SOURCE_DIR}/assets/weapons/he_grenade.json"
        --molotov-source "${CMAKE_CURRENT_SOURCE_DIR}/assets/weapons/molotov.json"
        --stake-source "${CMAKE_CURRENT_SOURCE_DIR}/assets/weapons/stake.json"
        --output-dir "${VIEWER_WEAPON_ASSETS}"
    DEPENDS tools/build_weapon_assets.py assets/weapons/models.json assets/weapons/he_grenade.json assets/weapons/molotov.json assets/weapons/stake.json
    COMMENT "Building the low-poly Durango weapon models (offline)"
    VERBATIM
)
add_custom_target(viewer_weapon_assets DEPENDS ${VIEWER_WEAPON_MODELS})
add_dependencies(render_item_previews viewer_weapon_assets)
if(BUILD_TESTING)
    add_executable(test_item_previews tests/test_item_previews.cpp)
    target_link_libraries(test_item_previews PRIVATE viewer_item_previews)
    target_compile_definitions(test_item_previews PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}" VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}")
    add_dependencies(test_item_previews viewer_weapon_assets)
    viewer_warnings(test_item_previews)
    add_test(NAME viewer_item_previews COMMAND test_item_previews)
endif()

set(VIEWER_GRIP_MODEL "${CMAKE_CURRENT_BINARY_DIR}/assets/crafting/grip_hand.glb")
add_custom_command(
    OUTPUT "${VIEWER_GRIP_MODEL}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_grip_hand.py"
        --source "${CMAKE_CURRENT_SOURCE_DIR}/assets/crafting/grip_hand/grip_hand.json"
        --output "${VIEWER_GRIP_MODEL}"
    DEPENDS tools/build_grip_hand.py tools/build_weapon_assets.py assets/crafting/grip_hand/grip_hand.json
    COMMENT "Building the cropped PSX crafting hand (offline)"
    VERBATIM
)
add_custom_target(grip_hand_assets DEPENDS "${VIEWER_GRIP_MODEL}")

add_library(viewer_weapon_pose STATIC src/weapon_view_pose.cpp)
target_link_libraries(viewer_weapon_pose PUBLIC viewer_model)
viewer_warnings(viewer_weapon_pose)

add_library(viewer_sun_lighting STATIC src/sun_lighting.cpp src/day_night.cpp src/night_lighting.cpp
    src/weather.cpp src/cloud_field.cpp src/flashlight.cpp src/muzzle_flash.cpp)
target_include_directories(viewer_sun_lighting PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(viewer_sun_lighting PUBLIC glm::glm viewer_camera viewer_day_night_clock)
viewer_warnings(viewer_sun_lighting)

add_library(viewer_sword_combat STATIC src/sword_combat.cpp src/axe_combat.cpp src/crafted_combat.cpp src/melee_initial_overlaps.cpp src/melee_windows.cpp)
target_link_libraries(viewer_sword_combat PUBLIC viewer_weapons viewer_zombies viewer_dogs viewer_item_models)
viewer_warnings(viewer_sword_combat)

add_library(viewer_stakes STATIC src/stake_projectiles.cpp)
target_link_libraries(viewer_stakes PUBLIC viewer_objects viewer_zombies)
viewer_warnings(viewer_stakes)

add_library(viewer_grenades STATIC src/grenades.cpp src/fire_effects.cpp src/fire_surfaces.cpp)
target_link_libraries(viewer_grenades PUBLIC viewer_physics viewer_zombies viewer_dogs viewer_objects viewer_sun_lighting)
viewer_warnings(viewer_grenades)

if(GD_VIEWER)
add_executable(prepare_vegetation EXCLUDE_FROM_ALL tools/prepare_vegetation.cpp src/vegetation_ktx.cpp)
target_include_directories(prepare_vegetation SYSTEM PRIVATE "${gd_stb_SOURCE_DIR}")
target_link_libraries(prepare_vegetation PRIVATE viewer_trees ktx)
viewer_warnings(prepare_vegetation)

# Offline source artwork. The checked-in atlas ships on every platform.
add_executable(bake_grass_views EXCLUDE_FROM_ALL tools/bake_grass_views.cpp)
target_include_directories(bake_grass_views SYSTEM PRIVATE "${gd_stb_SOURCE_DIR}")
target_link_libraries(bake_grass_views PRIVATE glm::glm)
viewer_warnings(bake_grass_views)

add_library(viewer_ground_textures STATIC src/ground_textures.cpp)
target_include_directories(viewer_ground_textures SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
target_link_libraries(viewer_ground_textures PUBLIC viewer_model)
viewer_warnings(viewer_ground_textures)

add_library(viewer_renderer STATIC src/renderer.cpp src/renderer_meshes.cpp src/renderer_shadows.cpp src/binding_renderer.cpp src/grip_renderer.cpp src/basic_shader_uniforms.cpp src/graphics_settings.cpp
    src/building_vertex_buffer.cpp
    src/distant_scene_cache.cpp src/renderer_distant.cpp src/scenery_atlas.cpp src/renderer_atlas.cpp
    src/renderer_chunks.cpp src/renderer_water.cpp src/camera_occlusion.cpp src/visibility_buffer.cpp src/surface_buffer.cpp
    src/renderer_warmup.cpp src/material_programs.cpp src/ground_detail.cpp src/world_shading.cpp src/terrain_shading.cpp
    src/renderer_presentation.cpp src/window_mode.cpp
    src/tunnel_vision.cpp
    src/boid/bird_renderer.cpp
    src/gpu_timer.cpp src/gpu_frame_queue.cpp
    src/box_renderer.cpp
    src/floorplan_renderer.cpp src/interior_sun_mask.cpp src/window_renderer.cpp src/window_quads.cpp
    src/doodad_renderer.cpp
    src/dropped_weapon_renderer.cpp
    src/liquid_renderer.cpp
    src/grenade_renderer.cpp
    src/vehicle_renderer.cpp src/vehicle_visibility.cpp src/vehicle_appearance.cpp src/vehicle_paint.cpp src/vehicle_patch_renderer.cpp
    src/vehicle_finish.cpp src/vehicle_photo_finish.cpp src/vehicle_panel_draws.cpp
    src/weapon_overlay.cpp src/first_person_hands.cpp src/hand_geometry.cpp src/player_body_renderer.cpp
    src/building_renderer.cpp src/railing_visibility.cpp src/gpu_buildings.cpp src/gpu_trees.cpp
    src/tree_renderer.cpp src/forest_renderer.cpp src/crop_renderer.cpp src/vegetation_cache.cpp
    src/dog_renderer.cpp src/zombie_renderer.cpp src/zombie_instance_stream.cpp src/zombie_gpu_crowd.cpp
    src/zombie_animation_transition.cpp src/zombie_wound_renderer.cpp src/zombie_palette_cache.cpp src/shadow_map.cpp
    src/ambient_occlusion.cpp src/renderer_weather.cpp src/fog_patch_renderer.cpp src/wind_debris_renderer.cpp
    src/sky_renderer.cpp src/cloud_renderer.cpp
    src/rain_renderer.cpp src/lightning_renderer.cpp src/streetlight_renderer.cpp src/streetlight_field.cpp
    src/flashlight_dust.cpp src/paint_renderer.cpp src/blood_mist_renderer.cpp src/fire_renderer.cpp src/shader_program.cpp)
target_link_libraries(viewer_renderer PUBLIC
    viewer_birds viewer_doodads viewer_vehicle_lods viewer_model viewer_weapon_pose viewer_weapons viewer_building_batches viewer_visibility viewer_zombie_visibility viewer_camera viewer_trees viewer_forests viewer_zombies viewer_dogs viewer_sun_lighting viewer_grenades OpenGL::GL)
target_link_libraries(viewer_renderer PRIVATE viewer_zombie_animation_buffer viewer_poles viewer_collision viewer_player_locomotion)
target_link_libraries(viewer_renderer PRIVATE glfw viewer_ground_textures)
target_sources(viewer_renderer PRIVATE src/vegetation_ktx.cpp)
target_link_libraries(viewer_renderer PRIVATE ktx_read)
target_link_libraries(viewer_renderer PUBLIC viewer_settings_preferences)
target_link_libraries(viewer_renderer PUBLIC viewer_bird_assets)
if(WIN32)
    target_link_libraries(viewer_renderer PUBLIC GLEW::GLEW)
endif()
target_compile_definitions(viewer_renderer PRIVATE GL_GLEXT_PROTOTYPES)
target_include_directories(viewer_renderer SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
viewer_warnings(viewer_renderer)
include(cmake/Hud.cmake)
include(cmake/Replay.cmake)
add_library(viewer_replay STATIC src/replay/recorder.cpp src/replay/capture.cpp src/replay/export.cpp
    src/replay/ffmpeg.cpp src/replay/hud_archive.cpp src/replay/movie.cpp src/replay/timings.cpp src/replay/video.cpp src/reticle_overlay.cpp)
target_link_libraries(viewer_replay PUBLIC viewer_hud viewer_renderer PRIVATE replay_av viewer_application_paths glfw Threads::Threads ${GD_ZSTD})
target_compile_definitions(viewer_replay PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
viewer_warnings(viewer_replay)
endif()

add_library(viewer_audio_cues STATIC src/zombie_audio.cpp src/door_audio.cpp)
target_link_libraries(viewer_audio_cues PUBLIC viewer_noise glm::glm)
target_include_directories(viewer_audio_cues PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
viewer_warnings(viewer_audio_cues)

if(GD_VIEWER)
add_library(viewer_scene_audio STATIC src/scene_audio.cpp)
target_link_libraries(viewer_scene_audio PUBLIC viewer_audio viewer_audio_cues viewer_fps viewer_zombies viewer_undergrowth_audio)
viewer_warnings(viewer_scene_audio)

add_executable(vehicle_damage_demo EXCLUDE_FROM_ALL tools/vehicle_damage_demo.cpp)
target_link_libraries(vehicle_damage_demo PRIVATE viewer_renderer viewer_vehicles glfw)
target_include_directories(vehicle_damage_demo PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_compile_definitions(vehicle_damage_demo PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
    DEMO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
viewer_warnings(vehicle_damage_demo)

add_executable(godollo_viewer src/main.cpp src/collision_debug.cpp src/frame_profile.cpp)
target_link_libraries(godollo_viewer PRIVATE viewer_player_fall viewer_sword_combat viewer_player_kick viewer_vegetation
    viewer_renderer viewer_hud viewer_fps viewer_interaction viewer_objects viewer_stakes viewer_vehicles viewer_poles viewer_guardrails viewer_water viewer_weapons viewer_scene_audio glfw
)
replay_client(godollo_viewer)
target_compile_definitions(godollo_viewer PRIVATE
    VIEWER_PLAYER_GAITS="${VIEWER_PLAYER_GAITS}"
    GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
    VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders"
    VIEWER_HUD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui"
    VIEWER_DEFAULT_ASSET="${VIEWER_TEST_ASSET}"
    VIEWER_DOG_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/assets/undead_dog/models"
    VIEWER_BIRD_ASSET="${CMAKE_CURRENT_SOURCE_DIR}/assets/pigeon/flock.json"
    VIEWER_ZOMBIE_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/assets/zombies/models"
    VIEWER_ZOMBIE_PARK="${CMAKE_CURRENT_SOURCE_DIR}/assets/zombies/grassalkovich_park.json"
    VIEWER_FOREST_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/forest_patches.json"
    VIEWER_WEAPON_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/storage/weapons"
    VIEWER_VEHICLES="${CMAKE_CURRENT_SOURCE_DIR}/vehicles"
    VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}"
    VIEWER_GRIP_MODEL="${VIEWER_GRIP_MODEL}"
    VIEWER_DOODAD_ASSETS="${VIEWER_DOODAD_ASSETS}"
    VIEWER_INVENTORY="${CMAKE_CURRENT_SOURCE_DIR}/inventory.toml"
    VIEWER_DOOR_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/doors.toml"
    VIEWER_AUDIO_DIR="${VIEWER_AUDIO_DIR}"
)
add_dependencies(godollo_viewer viewer_test_asset viewer_audio_assets viewer_weapon_assets viewer_doodad_assets grip_hand_assets)
if(GD_VULKAN)
    include(cmake/VulkanViewer.cmake)
endif()
viewer_warnings(godollo_viewer)

add_library(player_demo_support STATIC tools/player_locomotion/mannequin.cpp
    tools/player_locomotion/debug_overlay.cpp src/shader_program.cpp src/window_mode.cpp)
target_include_directories(player_demo_support PUBLIC tools/player_locomotion)
target_link_libraries(player_demo_support PUBLIC viewer_player_locomotion viewer_fps glfw OpenGL::GL PRIVATE Freetype::Freetype)
if(WIN32)
    target_link_libraries(player_demo_support PUBLIC GLEW::GLEW)
endif()
target_compile_definitions(player_demo_support PRIVATE VIEWER_PLAYER_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui/fonts/plex"
    PUBLIC GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
    VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders" VIEWER_PLAYER_GAITS="${VIEWER_PLAYER_GAITS}")
viewer_warnings(player_demo_support)

add_executable(player_locomotion_demo tools/player_locomotion/main.cpp tools/player_locomotion/course.cpp
    tools/player_locomotion/display.cpp)
target_link_libraries(player_locomotion_demo PRIVATE player_demo_support)
viewer_warnings(player_locomotion_demo)

add_executable(player_punch_demo EXCLUDE_FROM_ALL tools/player_locomotion/punch/main.cpp
    tools/player_locomotion/punch/motion.cpp)
target_link_libraries(player_punch_demo PRIVATE player_demo_support)
target_compile_definitions(player_punch_demo PRIVATE PLAYER_DEMO_BUILD_DIR="${CMAKE_CURRENT_BINARY_DIR}")
viewer_warnings(player_punch_demo)
endif()

if(BUILD_TESTING)
    add_executable(test_player_locomotion tests/test_player_locomotion.cpp tools/player_locomotion/course.cpp)
    target_include_directories(test_player_locomotion PRIVATE tools/player_locomotion)
    target_link_libraries(test_player_locomotion PRIVATE viewer_player_locomotion viewer_fps)
    target_compile_definitions(test_player_locomotion PRIVATE VIEWER_PLAYER_GAITS="${VIEWER_PLAYER_GAITS}")
    viewer_warnings(test_player_locomotion)
    add_test(NAME viewer_player_locomotion COMMAND test_player_locomotion)
    add_executable(test_player_clothing tests/test_player_clothing.cpp)
    target_link_libraries(test_player_clothing PRIVATE viewer_player_locomotion)
    viewer_warnings(test_player_clothing)
    add_test(NAME viewer_player_clothing COMMAND test_player_clothing)
    add_executable(test_player_adaptation tests/test_player_adaptation.cpp tools/player_locomotion/course.cpp)
    target_include_directories(test_player_adaptation PRIVATE tools/player_locomotion)
    target_link_libraries(test_player_adaptation PRIVATE viewer_player_locomotion viewer_fps)
    target_compile_definitions(test_player_adaptation PRIVATE VIEWER_PLAYER_GAITS="${VIEWER_PLAYER_GAITS}")
    viewer_warnings(test_player_adaptation)
    add_test(NAME viewer_player_adaptation COMMAND test_player_adaptation)

    add_executable(benchmark_player_locomotion EXCLUDE_FROM_ALL
        tests/benchmark_player_locomotion.cpp tools/player_locomotion/course.cpp)
    target_include_directories(benchmark_player_locomotion PRIVATE tools/player_locomotion)
    target_link_libraries(benchmark_player_locomotion PRIVATE viewer_player_locomotion viewer_fps)
    target_compile_definitions(benchmark_player_locomotion PRIVATE VIEWER_PLAYER_GAITS="${VIEWER_PLAYER_GAITS}")
    viewer_warnings(benchmark_player_locomotion)

    add_executable(test_boid_simulation tests/test_boid_simulation.cpp)
    add_executable(test_bird_assets tests/test_bird_assets.cpp)
    target_link_libraries(test_bird_assets PRIVATE viewer_bird_assets)
    target_include_directories(test_bird_assets SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    viewer_warnings(test_bird_assets)
    add_test(NAME viewer_bird_assets COMMAND test_bird_assets
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/pigeon/flock.json" "${CMAKE_CURRENT_BINARY_DIR}/pigeon-palette")
    target_link_libraries(test_boid_simulation PRIVATE viewer_boids)
    viewer_warnings(test_boid_simulation)
    add_test(NAME viewer_boid_simulation COMMAND test_boid_simulation)
    add_executable(test_bird_flock tests/test_bird_flock.cpp)
    target_link_libraries(test_bird_flock PRIVATE viewer_birds viewer_fps)
    viewer_warnings(test_bird_flock)
    add_test(NAME viewer_bird_flock COMMAND test_bird_flock)
    add_executable(benchmark_bird_flock EXCLUDE_FROM_ALL tests/benchmark_bird_flock.cpp)
    target_link_libraries(benchmark_bird_flock PRIVATE viewer_birds)
    viewer_warnings(benchmark_bird_flock)
    add_executable(test_zombie_steering tests/test_zombie_steering.cpp)
    target_link_libraries(test_zombie_steering PRIVATE viewer_zombie_steering viewer_detour_avoidance)
    viewer_warnings(test_zombie_steering)
    add_test(NAME viewer_zombie_steering COMMAND test_zombie_steering)
    add_executable(test_zombie_path_follow tests/test_zombie_path_follow.cpp)
    target_link_libraries(test_zombie_path_follow PRIVATE viewer_zombie_steering)
    viewer_warnings(test_zombie_path_follow)
    add_test(NAME viewer_zombie_path_follow COMMAND test_zombie_path_follow)
    add_executable(capture_collision_queries EXCLUDE_FROM_ALL tests/capture_collision_queries.cpp)
    target_link_libraries(capture_collision_queries PRIVATE viewer_collision)
    viewer_warnings(capture_collision_queries)
    add_executable(test_capsule_triangle_projection tests/test_capsule_triangle_projection.cpp)
    target_link_libraries(test_capsule_triangle_projection PRIVATE viewer_collision)
    viewer_warnings(test_capsule_triangle_projection)
    add_test(NAME viewer_capsule_triangle_projection COMMAND test_capsule_triangle_projection)
    add_executable(test_collision_nearby_trunks tests/test_collision_nearby_trunks.cpp)
    target_link_libraries(test_collision_nearby_trunks PRIVATE viewer_collision)
    viewer_warnings(test_collision_nearby_trunks)
    add_test(NAME viewer_collision_nearby_trunks COMMAND test_collision_nearby_trunks)
    add_executable(test_zombie_travel tests/test_zombie_travel.cpp)
    target_link_libraries(test_zombie_travel PRIVATE viewer_zombies)
    viewer_warnings(test_zombie_travel)
    add_test(NAME viewer_zombie_travel COMMAND test_zombie_travel)
    add_executable(test_zombie_navigation tests/test_zombie_navigation.cpp)
    target_link_libraries(test_zombie_navigation PRIVATE viewer_zombies)
    viewer_warnings(test_zombie_navigation)
    add_test(NAME viewer_zombie_navigation COMMAND test_zombie_navigation)
    add_executable(benchmark_actor_transforms EXCLUDE_FROM_ALL tests/benchmark_actor_transforms.cpp)
    target_link_libraries(benchmark_actor_transforms PRIVATE viewer_dogs)
    viewer_warnings(benchmark_actor_transforms)

    add_executable(benchmark_zombie_scenario_motion EXCLUDE_FROM_ALL tests/benchmark_zombie_scenario_motion.cpp)
    target_link_libraries(benchmark_zombie_scenario_motion PRIVATE viewer_zombies)
    viewer_warnings(benchmark_zombie_scenario_motion)
    add_executable(test_zombie_scenario_config tests/test_zombie_scenario_config.cpp)
    target_link_libraries(test_zombie_scenario_config PRIVATE viewer_scenario_config)
    viewer_warnings(test_zombie_scenario_config)
    add_test(NAME viewer_zombie_scenario_config COMMAND test_zombie_scenario_config
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/test-horde/scenario.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/100k-horde/scenario.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/20k-horde/scenario.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/old-forest-damage/scenario.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/car-park-horde/scenario.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/gray-scott-corridors/scenario.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/gray-scott-corridors-2/scenario.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/walker-patrol/scenario.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/racing/town-circuit/scenario.toml")
    add_executable(test_zombie_scenario tests/test_zombie_scenario.cpp)
    target_link_libraries(test_zombie_scenario PRIVATE viewer_zombies)
    viewer_warnings(test_zombie_scenario)
    add_test(NAME viewer_zombie_scenario COMMAND test_zombie_scenario)
    add_executable(test_race_scenario tests/test_race_scenario.cpp)
    target_link_libraries(test_race_scenario PRIVATE viewer_race_generator)
    viewer_warnings(test_race_scenario)
    add_test(NAME viewer_race_scenario COMMAND test_race_scenario)
    add_executable(test_procedural_race tests/test_procedural_race.cpp)
    target_link_libraries(test_procedural_race PRIVATE viewer_procedural_race viewer_collision)
    viewer_warnings(test_procedural_race)
    add_test(NAME viewer_procedural_race COMMAND test_procedural_race "${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    # The 24-seed sweep rebuilds the terrain and collision world on each pass.
    set_tests_properties(viewer_procedural_race PROPERTIES TIMEOUT "$<IF:$<CONFIG:Debug>,360,120>")
    add_executable(test_procedural_race_terrain tests/test_procedural_race_terrain.cpp)
    target_link_libraries(test_procedural_race_terrain PRIVATE viewer_procedural_race)
    viewer_warnings(test_procedural_race_terrain)
    add_test(NAME viewer_procedural_race_terrain COMMAND test_procedural_race_terrain
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/reference/terrain-noise/samples.csv")
    add_executable(test_scenario_density tests/test_scenario_density.cpp)
    target_link_libraries(test_scenario_density PRIVATE viewer_dogs)
    target_include_directories(test_scenario_density SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    viewer_warnings(test_scenario_density)
    add_test(NAME viewer_scenario_density COMMAND test_scenario_density
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/scenario_density/weights16.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/density/gray_scott_corridors_cropped.png")

    add_executable(test_vehicle_zombie_collision tests/test_vehicle_zombie_collision.cpp)
    target_include_directories(test_vehicle_zombie_collision PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(test_vehicle_zombie_collision PRIVATE viewer_vehicles)
    target_compile_definitions(test_vehicle_zombie_collision PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_vehicle_zombie_collision)
    add_test(NAME viewer_vehicle_zombie_collision COMMAND test_vehicle_zombie_collision)
    add_executable(test_melee tests/test_melee.cpp)
    add_executable(test_zombie_player_collision tests/test_zombie_player_collision.cpp)
    target_link_libraries(test_zombie_player_collision PRIVATE viewer_zombies viewer_fps)
    viewer_warnings(test_zombie_player_collision)
    add_test(NAME viewer_zombie_player_collision COMMAND test_zombie_player_collision)
    target_link_libraries(test_melee PRIVATE viewer_zombies)
    viewer_warnings(test_melee)
    add_test(NAME viewer_melee COMMAND test_melee)
    add_test(NAME viewer_melee_retract_pause COMMAND test_melee --retract-pause)
    add_test(NAME viewer_melee_pelvis_upright COMMAND test_melee --pelvis-upright)
    add_test(NAME viewer_melee_torso_punch COMMAND test_melee --torso-punch)
    add_executable(test_melee_timing tests/test_melee_timing.cpp)
    target_link_libraries(test_melee_timing PRIVATE viewer_zombies viewer_fps viewer_weapons)
    target_compile_definitions(test_melee_timing PRIVATE
        VIEWER_WEAPON_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/storage/weapons"
        VIEWER_INVENTORY="${CMAKE_CURRENT_SOURCE_DIR}/inventory.toml")
    viewer_warnings(test_melee_timing)
    add_test(NAME viewer_melee_timing COMMAND test_melee_timing)
    add_executable(test_player_kick tests/test_player_kick.cpp)
    target_link_libraries(test_player_kick PRIVATE viewer_player_kick)
    target_compile_definitions(test_player_kick PRIVATE VIEWER_PLAYER_GAITS="${VIEWER_PLAYER_GAITS}")
    viewer_warnings(test_player_kick)
    add_test(NAME viewer_player_kick COMMAND test_player_kick)
    add_executable(test_melee_contact_mesh tests/test_melee_contact_mesh.cpp)
    target_link_libraries(test_melee_contact_mesh PRIVATE viewer_zombies)
    viewer_warnings(test_melee_contact_mesh)
    add_test(NAME viewer_melee_contact_mesh COMMAND test_melee_contact_mesh)
    add_executable(test_zombie_bone_collision tests/test_zombie_bone_collision.cpp)
    target_link_libraries(test_zombie_bone_collision PRIVATE viewer_zombies)
    viewer_warnings(test_zombie_bone_collision)
    add_test(NAME viewer_zombie_bone_collision COMMAND test_zombie_bone_collision)
endif()

if(BUILD_TESTING AND GD_VIEWER)
    add_executable(test_grip_renderer tests/test_grip_renderer.cpp)
    target_link_libraries(test_grip_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_grip_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}" VIEWER_GRIP_MODEL="${VIEWER_GRIP_MODEL}")
    add_dependencies(test_grip_renderer grip_hand_assets)
    viewer_warnings(test_grip_renderer)
    add_test(NAME viewer_grip_renderer COMMAND test_grip_renderer)
    set_tests_properties(viewer_grip_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_doodad_renderer tests/test_doodad_renderer.cpp)
    target_link_libraries(test_doodad_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_doodad_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        VIEWER_DOODAD_ASSETS="${VIEWER_DOODAD_ASSETS}")
    add_dependencies(test_doodad_renderer viewer_doodad_assets)
    viewer_warnings(test_doodad_renderer)
    add_test(NAME viewer_doodad_renderer COMMAND test_doodad_renderer)
    set_tests_properties(viewer_doodad_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_bird_renderer tests/test_bird_renderer.cpp)
    target_link_libraries(test_bird_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_bird_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        VIEWER_BIRD_ASSET="${CMAKE_CURRENT_SOURCE_DIR}/assets/pigeon/flock.json")
    viewer_warnings(test_bird_renderer)
    add_test(NAME viewer_bird_renderer COMMAND test_bird_renderer)
    set_tests_properties(viewer_bird_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_paint_renderer tests/test_paint_renderer.cpp)
    target_link_libraries(test_paint_renderer PRIVATE viewer_renderer viewer_hud viewer_objects glfw)
    target_compile_definitions(test_paint_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}" VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}")
    add_dependencies(test_paint_renderer viewer_weapon_assets)
    viewer_warnings(test_paint_renderer)
    add_test(NAME viewer_paint_renderer COMMAND test_paint_renderer)
    set_tests_properties(viewer_paint_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_ground_item_renderer tests/test_ground_item_renderer.cpp)
    target_link_libraries(test_ground_item_renderer PRIVATE viewer_renderer viewer_objects glfw)
    target_compile_definitions(test_ground_item_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}" VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}")
    viewer_warnings(test_ground_item_renderer)
    add_dependencies(test_ground_item_renderer viewer_weapon_assets)
    add_test(NAME viewer_ground_item_renderer COMMAND test_ground_item_renderer)
    set_tests_properties(viewer_ground_item_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_hud tests/test_hud.cpp)
    target_link_libraries(test_hud PRIVATE viewer_hud viewer_objects RmlUi::Core glfw)
    target_compile_definitions(test_hud PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_HUD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui" VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}")
    viewer_warnings(test_hud)
    add_test(NAME viewer_hud COMMAND test_hud)
    set_tests_properties(viewer_hud PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_replay tests/test_replay.cpp)
    replay_client(test_replay)
    target_link_libraries(test_replay PRIVATE replay_av)
    viewer_warnings(test_replay)
    add_test(NAME viewer_replay COMMAND test_replay)
    add_executable(test_replay_renderer tests/test_replay_renderer.cpp)
    replay_client(test_replay_renderer)
    target_link_libraries(test_replay_renderer PRIVATE viewer_objects glfw ${GD_ZSTD})
    target_compile_definitions(test_replay_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_ROOT="${CMAKE_CURRENT_SOURCE_DIR}" VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}")
    viewer_warnings(test_replay_renderer)
    add_test(NAME viewer_replay_renderer COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/replay_export.py" "$<TARGET_FILE:test_replay_renderer>")
    set_tests_properties(viewer_replay_renderer PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90)
    add_executable(test_hud_backdrop tests/test_hud_backdrop.cpp)
    target_link_libraries(test_hud_backdrop PRIVATE viewer_hud RmlUi::Core glfw)
    target_compile_definitions(test_hud_backdrop PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_HUD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui")
    viewer_warnings(test_hud_backdrop)
    add_test(NAME viewer_hud_backdrop COMMAND test_hud_backdrop)
    set_tests_properties(viewer_hud_backdrop PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(benchmark_minimap_roads EXCLUDE_FROM_ALL tests/benchmark_minimap_roads.cpp)
    target_link_libraries(benchmark_minimap_roads PRIVATE viewer_hud glfw)
    target_compile_definitions(benchmark_minimap_roads PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_HUD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui")
    viewer_warnings(benchmark_minimap_roads)
    add_executable(benchmark_visibility EXCLUDE_FROM_ALL tests/benchmark_visibility.cpp)
    target_link_libraries(benchmark_visibility PRIVATE viewer_visibility viewer_building_batches)
    viewer_warnings(benchmark_visibility)

    add_executable(test_visibility tests/test_visibility.cpp)
    target_link_libraries(test_visibility PRIVATE viewer_visibility)
    viewer_warnings(test_visibility)
    add_test(NAME viewer_visibility COMMAND test_visibility)
    add_executable(test_indoor_portals tests/test_indoor_portals.cpp)
    target_link_libraries(test_indoor_portals PRIVATE viewer_visibility)
    viewer_warnings(test_indoor_portals)
    add_test(NAME viewer_indoor_portals COMMAND test_indoor_portals)

    add_executable(test_occlusion_tiles tests/test_occlusion_tiles.cpp)
    target_link_libraries(test_occlusion_tiles PRIVATE viewer_visibility)
    viewer_warnings(test_occlusion_tiles)
    add_test(NAME viewer_occlusion_tiles COMMAND test_occlusion_tiles)

    add_executable(test_undergrowth tests/test_undergrowth.cpp)
    target_link_libraries(test_undergrowth PRIVATE viewer_undergrowth)
    viewer_warnings(test_undergrowth)
    add_test(NAME viewer_undergrowth COMMAND test_undergrowth)

    add_executable(test_shrub_cover tests/test_shrub_cover.cpp)
    target_link_libraries(test_shrub_cover PRIVATE viewer_zombies)
    viewer_warnings(test_shrub_cover)
    add_test(NAME viewer_shrub_cover COMMAND test_shrub_cover)

    add_executable(benchmark_undergrowth EXCLUDE_FROM_ALL tests/benchmark_undergrowth.cpp)
    target_link_libraries(benchmark_undergrowth PRIVATE viewer_undergrowth viewer_forests)
    viewer_warnings(benchmark_undergrowth)

    add_executable(test_audio_cues tests/test_audio_cues.cpp)
    target_link_libraries(test_audio_cues PRIVATE viewer_audio_cues)
    viewer_warnings(test_audio_cues)
    add_test(NAME viewer_audio_cues COMMAND test_audio_cues)

    add_executable(test_audio_wave tests/test_audio_wave.cpp)
    target_link_libraries(test_audio_wave PRIVATE viewer_audio)
    viewer_warnings(test_audio_wave)
    add_test(NAME viewer_audio_wave COMMAND test_audio_wave "${CMAKE_CURRENT_BINARY_DIR}/audio-tests/wave")

    add_executable(test_audio tests/test_audio.cpp)
    target_link_libraries(test_audio PRIVATE viewer_audio viewer_camera OpenAL::OpenAL)
    viewer_warnings(test_audio)
    add_test(NAME viewer_audio COMMAND test_audio "${CMAKE_CURRENT_BINARY_DIR}/audio-tests/backend")
    set_tests_properties(viewer_audio PROPERTIES ENVIRONMENT "ALSOFT_DRIVERS=null;ALSOFT_LOGLEVEL=0" TIMEOUT 15)
    add_test(NAME viewer_audio_unavailable COMMAND test_audio "${CMAKE_CURRENT_BINARY_DIR}/audio-tests/unavailable" unavailable)
    set_tests_properties(viewer_audio_unavailable PROPERTIES ENVIRONMENT "ALSOFT_DRIVERS=gdll-unavailable;ALSOFT_LOGLEVEL=0" TIMEOUT 15)

    add_executable(test_radio_audio tests/test_radio_audio.cpp)
    target_link_libraries(test_radio_audio PRIVATE viewer_vehicles viewer_audio OpenAL::OpenAL)
    viewer_warnings(test_radio_audio)
    add_dependencies(test_radio_audio viewer_audio_assets)
    add_test(NAME viewer_radio_audio COMMAND test_radio_audio "${VIEWER_AUDIO_DIR}")
    set_tests_properties(viewer_radio_audio PROPERTIES ENVIRONMENT "ALSOFT_DRIVERS=null;ALSOFT_LOGLEVEL=0" TIMEOUT 15)

    add_executable(test_rain_audio tests/test_rain_audio.cpp)
    target_link_libraries(test_rain_audio PRIVATE viewer_audio OpenAL::OpenAL)
    viewer_warnings(test_rain_audio)
    add_dependencies(test_rain_audio viewer_audio_assets)
    add_test(NAME viewer_rain_audio COMMAND test_rain_audio "${VIEWER_AUDIO_DIR}")
    set_tests_properties(viewer_rain_audio PROPERTIES ENVIRONMENT "ALSOFT_DRIVERS=null;ALSOFT_LOGLEVEL=0" TIMEOUT 15)

    add_executable(test_impact_audio tests/test_impact_audio.cpp)
    target_link_libraries(test_impact_audio PRIVATE viewer_audio OpenAL::OpenAL)
    viewer_warnings(test_impact_audio)
    add_dependencies(test_impact_audio viewer_audio_assets)
    add_test(NAME viewer_impact_audio COMMAND test_impact_audio "${VIEWER_AUDIO_DIR}")
    set_tests_properties(viewer_impact_audio PROPERTIES ENVIRONMENT "ALSOFT_DRIVERS=null;ALSOFT_LOGLEVEL=0" TIMEOUT 30)

    add_executable(test_scene_audio tests/test_scene_audio.cpp)
    target_link_libraries(test_scene_audio PRIVATE viewer_scene_audio)
    viewer_warnings(test_scene_audio)
    add_dependencies(test_scene_audio viewer_audio_assets)
    add_test(NAME viewer_scene_audio COMMAND test_scene_audio "${VIEWER_AUDIO_DIR}")
    set_tests_properties(viewer_scene_audio PROPERTIES ENVIRONMENT "ALSOFT_DRIVERS=null;ALSOFT_LOGLEVEL=0" TIMEOUT 15)

    add_executable(test_weapons tests/test_weapons.cpp)
    target_link_libraries(test_weapons PRIVATE viewer_weapons)
    target_compile_definitions(test_weapons PRIVATE
        VIEWER_WEAPON_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/storage/weapons"
        VIEWER_INVENTORY="${CMAKE_CURRENT_SOURCE_DIR}/inventory.toml")
    viewer_warnings(test_weapons)
    add_test(NAME viewer_weapons COMMAND test_weapons)
    add_executable(test_canopy_renderer tests/test_canopy_renderer.cpp)
    target_link_libraries(test_canopy_renderer PRIVATE viewer_renderer viewer_stakes glfw)
    target_compile_definitions(test_canopy_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}" VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}")
    add_dependencies(test_canopy_renderer viewer_weapon_assets)
    viewer_warnings(test_canopy_renderer)
    add_test(NAME viewer_canopy_renderer COMMAND test_canopy_renderer)
    set_tests_properties(viewer_canopy_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_canopy tests/test_canopy.cpp)
    target_link_libraries(test_canopy PRIVATE viewer_stakes)
    target_compile_definitions(test_canopy PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_canopy)
    add_test(NAME viewer_canopy COMMAND test_canopy)
    add_executable(test_stakes tests/test_stakes.cpp)
    target_link_libraries(test_stakes PRIVATE viewer_stakes)
    target_compile_definitions(test_stakes PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_stakes)
    add_test(NAME viewer_stakes COMMAND test_stakes)
    add_executable(test_ground_items tests/test_ground_items.cpp)
    target_link_libraries(test_ground_items PRIVATE viewer_objects)
    target_compile_definitions(test_ground_items PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_ground_items)
    add_test(NAME viewer_ground_items COMMAND test_ground_items)
    add_executable(test_liquid_containers tests/test_liquid_containers.cpp)
    target_link_libraries(test_liquid_containers PRIVATE viewer_objects)
    target_compile_definitions(test_liquid_containers PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_liquid_containers)
    add_test(NAME viewer_liquid_containers COMMAND test_liquid_containers)
    add_executable(test_liquid_reload tests/test_liquid_reload.cpp)
    target_link_libraries(test_liquid_reload PRIVATE viewer_weapons)
    target_compile_definitions(test_liquid_reload PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_liquid_reload)
    add_test(NAME viewer_liquid_reload COMMAND test_liquid_reload)
    add_executable(test_liquid_absorption tests/test_liquid_absorption.cpp)
    target_link_libraries(test_liquid_absorption PRIVATE viewer_objects)
    target_compile_definitions(test_liquid_absorption PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_liquid_absorption)
    add_test(NAME viewer_liquid_absorption COMMAND test_liquid_absorption)
    add_executable(test_torch_item tests/test_torch_item.cpp)
    target_link_libraries(test_torch_item PRIVATE viewer_weapons)
    target_compile_definitions(test_torch_item PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_torch_item)
    add_test(NAME viewer_torch_item COMMAND test_torch_item)
    add_executable(test_world_item_acquisition tests/test_world_item_acquisition.cpp)
    target_link_libraries(test_world_item_acquisition PRIVATE viewer_objects)
    target_compile_definitions(test_world_item_acquisition PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_world_item_acquisition)
    add_test(NAME viewer_world_item_acquisition COMMAND test_world_item_acquisition)
    add_executable(test_prop_item_geometry tests/test_prop_item_geometry.cpp)
    target_link_libraries(test_prop_item_geometry PRIVATE viewer_zombies viewer_physics)
    viewer_warnings(test_prop_item_geometry)
    add_test(NAME viewer_prop_item_geometry COMMAND test_prop_item_geometry)
    add_executable(test_crafted_melee tests/test_crafted_melee.cpp)
    target_link_libraries(test_crafted_melee PRIVATE viewer_sword_combat viewer_fps)
    target_compile_definitions(test_crafted_melee PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_crafted_melee)
    add_test(NAME viewer_crafted_melee COMMAND test_crafted_melee)
    add_executable(test_hand_inventory tests/test_hand_inventory.cpp)
    target_link_libraries(test_hand_inventory PRIVATE viewer_objects)
    target_compile_definitions(test_hand_inventory PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_hand_inventory)
    add_test(NAME viewer_hand_inventory COMMAND test_hand_inventory)
    add_executable(test_grip_placement tests/test_grip_placement.cpp)
    target_link_libraries(test_grip_placement PRIVATE viewer_objects)
    target_compile_definitions(test_grip_placement PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_grip_placement)
    add_test(NAME viewer_grip_placement COMMAND test_grip_placement)
    add_executable(test_nail_placement tests/test_nail_placement.cpp)
    target_link_libraries(test_nail_placement PRIVATE viewer_objects)
    target_compile_definitions(test_nail_placement PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_nail_placement)
    add_test(NAME viewer_nail_placement COMMAND test_nail_placement)
    add_executable(test_binding_geometry tests/test_binding_geometry.cpp)
    target_link_libraries(test_binding_geometry PRIVATE viewer_objects)
    viewer_warnings(test_binding_geometry)
    add_test(NAME viewer_binding_geometry COMMAND test_binding_geometry)
    add_executable(test_binding_placement tests/test_binding_placement.cpp)
    target_link_libraries(test_binding_placement PRIVATE viewer_objects)
    target_compile_definitions(test_binding_placement PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_binding_placement)
    add_test(NAME viewer_binding_placement COMMAND test_binding_placement)
    add_executable(test_weapon_reload tests/test_weapon_reload.cpp)
    target_link_libraries(test_weapon_reload PRIVATE viewer_objects)
    target_compile_definitions(test_weapon_reload PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_weapon_reload)
    add_test(NAME viewer_weapon_reload COMMAND test_weapon_reload)
    add_executable(test_sword tests/test_sword.cpp)
    target_link_libraries(test_sword PRIVATE viewer_sword_combat)
    target_compile_definitions(test_sword PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_sword)
    add_test(NAME viewer_sword COMMAND test_sword)

    add_executable(test_axe tests/test_axe.cpp)
    target_link_libraries(test_axe PRIVATE viewer_sword_combat)
    target_compile_definitions(test_axe PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_axe)
    add_test(NAME viewer_axe COMMAND test_axe)

    add_executable(test_melee_initial_overlaps tests/test_melee_initial_overlaps.cpp)
    target_link_libraries(test_melee_initial_overlaps PRIVATE viewer_sword_combat)
    viewer_warnings(test_melee_initial_overlaps)
    add_test(NAME viewer_melee_initial_overlaps COMMAND test_melee_initial_overlaps)

    add_executable(test_weapon_selection tests/test_weapon_selection.cpp)
    target_link_libraries(test_weapon_selection PRIVATE viewer_weapons)
    target_compile_definitions(test_weapon_selection PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_weapon_selection)
    add_test(NAME viewer_weapon_selection COMMAND test_weapon_selection)

    add_executable(test_weapon_motion tests/test_weapon_motion.cpp)
    target_link_libraries(test_weapon_motion PRIVATE viewer_weapons)
    viewer_warnings(test_weapon_motion)
    add_test(NAME viewer_weapon_motion COMMAND test_weapon_motion)

    add_executable(test_combat_camera_feedback tests/test_combat_camera_feedback.cpp)
    target_link_libraries(test_combat_camera_feedback PRIVATE viewer_camera)
    viewer_warnings(test_combat_camera_feedback)
    add_test(NAME viewer_combat_camera_feedback COMMAND test_combat_camera_feedback)

    add_executable(test_weapon_accuracy tests/test_weapon_accuracy.cpp)
    target_link_libraries(test_weapon_accuracy PRIVATE viewer_weapons)
    viewer_warnings(test_weapon_accuracy)
    add_test(NAME viewer_weapon_accuracy COMMAND test_weapon_accuracy "${PROJECT_SOURCE_DIR}/storage/weapons")

    add_executable(test_muzzle_flash tests/test_muzzle_flash.cpp)
    target_link_libraries(test_muzzle_flash PRIVATE viewer_sun_lighting)
    viewer_warnings(test_muzzle_flash)
    add_test(NAME viewer_muzzle_flash COMMAND test_muzzle_flash)

    add_executable(test_fire_effects tests/test_fire_effects.cpp)
    target_link_libraries(test_fire_effects PRIVATE viewer_grenades)
    viewer_warnings(test_fire_effects)
    add_test(NAME viewer_fire_effects COMMAND test_fire_effects)

    add_executable(test_grenades tests/test_grenades.cpp)
    target_link_libraries(test_grenades PRIVATE viewer_grenades)
    target_compile_definitions(test_grenades PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_grenades)
    add_test(NAME viewer_grenades COMMAND test_grenades)

    # Opt-in CPU benchmark; timing assertions do not belong in CTest.
    add_executable(benchmark_grenade_trees EXCLUDE_FROM_ALL tests/benchmark_grenade_trees.cpp)
    target_link_libraries(benchmark_grenade_trees PRIVATE viewer_grenades)
    viewer_warnings(benchmark_grenade_trees)

    add_library(visibility_graph_trial STATIC EXCLUDE_FROM_ALL tests/visibility_graph_trial.cpp)
    target_include_directories(visibility_graph_trial SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    target_link_libraries(visibility_graph_trial PUBLIC viewer_renderer)
    viewer_warnings(visibility_graph_trial)
    add_executable(benchmark_zombie_crowd EXCLUDE_FROM_ALL tests/benchmark_zombie_crowd.cpp src/frame_profile.cpp)
    target_link_libraries(benchmark_zombie_crowd PRIVATE visibility_graph_trial)
    target_link_libraries(benchmark_zombie_crowd PRIVATE viewer_renderer glfw)
    target_compile_definitions(benchmark_zombie_crowd PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
    viewer_warnings(benchmark_zombie_crowd)

    add_executable(test_dog_renderer EXCLUDE_FROM_ALL tests/test_dog_renderer.cpp)
    target_link_libraries(test_dog_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_dog_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        DOG_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/undead_dog/models")
    viewer_warnings(test_dog_renderer)

    add_executable(benchmark_zombie_lod_quality EXCLUDE_FROM_ALL
        tests/benchmark_zombie_lod_quality.cpp src/shader_program.cpp)
    target_include_directories(benchmark_zombie_lod_quality SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    target_link_libraries(benchmark_zombie_lod_quality PRIVATE viewer_zombies glfw OpenGL::GL)
    if(WIN32)
        target_link_libraries(benchmark_zombie_lod_quality PRIVATE GLEW::GLEW)
    endif()
    target_compile_definitions(benchmark_zombie_lod_quality PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
    viewer_warnings(benchmark_zombie_lod_quality)

    add_executable(benchmark_tree_card_split EXCLUDE_FROM_ALL tests/benchmark_tree_card_split.cpp src/frame_profile.cpp)
    target_link_libraries(benchmark_tree_card_split PRIVATE viewer_renderer viewer_fps viewer_undergrowth glfw)
    target_compile_definitions(benchmark_tree_card_split PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
    viewer_warnings(benchmark_tree_card_split)

    add_executable(benchmark_shadow_resolution EXCLUDE_FROM_ALL tests/benchmark_shadow_resolution.cpp src/frame_profile.cpp)
    target_link_libraries(benchmark_shadow_resolution PRIVATE viewer_renderer viewer_fps viewer_undergrowth glfw)
    target_compile_definitions(benchmark_shadow_resolution PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
    viewer_warnings(benchmark_shadow_resolution)

    add_executable(benchmark_zombie_spatial_rays EXCLUDE_FROM_ALL tests/benchmark_zombie_spatial_rays.cpp)
    target_link_libraries(benchmark_zombie_spatial_rays PRIVATE viewer_zombies)
    viewer_warnings(benchmark_zombie_spatial_rays)

    add_executable(benchmark_zombie_visibility EXCLUDE_FROM_ALL tests/benchmark_zombie_visibility.cpp)
    target_link_libraries(benchmark_zombie_visibility PRIVATE viewer_zombie_visibility)
    viewer_warnings(benchmark_zombie_visibility)

    add_executable(benchmark_zombie_render_preparation EXCLUDE_FROM_ALL tests/benchmark_zombie_render_preparation.cpp)
    target_link_libraries(benchmark_zombie_render_preparation PRIVATE viewer_renderer glfw)
    target_compile_definitions(benchmark_zombie_render_preparation PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
    viewer_warnings(benchmark_zombie_render_preparation)

    add_executable(benchmark_distant_scene EXCLUDE_FROM_ALL tests/benchmark_distant_scene.cpp src/frame_profile.cpp)
    target_link_libraries(benchmark_distant_scene PRIVATE viewer_renderer glfw)
    target_compile_definitions(benchmark_distant_scene PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
    viewer_warnings(benchmark_distant_scene)

    add_executable(benchmark_render_wins EXCLUDE_FROM_ALL tests/benchmark_render_wins.cpp src/frame_profile.cpp)
    target_link_libraries(benchmark_render_wins PRIVATE viewer_renderer viewer_water glfw)
    target_compile_definitions(benchmark_render_wins PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
    viewer_warnings(benchmark_render_wins)

    add_executable(benchmark_camera_occlusion EXCLUDE_FROM_ALL tests/benchmark_camera_occlusion.cpp)
    target_link_libraries(benchmark_camera_occlusion PRIVATE visibility_graph_trial viewer_poles viewer_guardrails)
    target_link_libraries(benchmark_camera_occlusion PRIVATE viewer_renderer glfw)
    target_compile_definitions(benchmark_camera_occlusion PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
    viewer_warnings(benchmark_camera_occlusion)

    add_executable(test_muzzle_flash_render tests/test_muzzle_flash_render.cpp)
    target_link_libraries(test_muzzle_flash_render PRIVATE viewer_renderer viewer_weapons glfw)
    target_compile_definitions(test_muzzle_flash_render PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}"
        VIEWER_WEAPON_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/storage/weapons" VIEWER_INVENTORY="${CMAKE_CURRENT_SOURCE_DIR}/inventory.toml")
    add_dependencies(test_muzzle_flash_render viewer_weapon_assets)
    viewer_warnings(test_muzzle_flash_render)
    add_test(NAME viewer_muzzle_flash_render COMMAND test_muzzle_flash_render)
    set_tests_properties(viewer_muzzle_flash_render PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_weapon_overlay tests/test_weapon_overlay.cpp)
    target_link_libraries(test_weapon_overlay PRIVATE viewer_renderer viewer_vehicles glfw)
    target_compile_definitions(test_weapon_overlay PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}")
    add_dependencies(test_weapon_overlay viewer_weapon_assets)
    viewer_warnings(test_weapon_overlay)
    add_test(NAME viewer_weapon_overlay COMMAND test_weapon_overlay)
    set_tests_properties(viewer_weapon_overlay PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_reticle tests/test_reticle.cpp src/reticle_overlay.cpp)
    target_link_libraries(test_reticle PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_reticle PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_reticle)
    add_test(NAME viewer_reticle COMMAND test_reticle "${CMAKE_CURRENT_BINARY_DIR}/reticle-check")
    set_tests_properties(viewer_reticle PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_weapon_models tests/test_weapon_models.cpp)
    target_link_libraries(test_weapon_models PRIVATE viewer_model viewer_weapons)
    target_compile_definitions(test_weapon_models PRIVATE VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}"
        VIEWER_WEAPON_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/storage/weapons" VIEWER_INVENTORY="${CMAKE_CURRENT_SOURCE_DIR}/inventory.toml")
    add_dependencies(test_weapon_models viewer_weapon_assets)
    viewer_warnings(test_weapon_models)
    add_test(NAME viewer_weapon_models COMMAND test_weapon_models)

    add_executable(test_weapon_view_pose tests/test_weapon_view_pose.cpp)
    target_link_libraries(test_weapon_view_pose PRIVATE viewer_weapon_pose)
    target_compile_definitions(test_weapon_view_pose PRIVATE VIEWER_WEAPON_ASSETS="${VIEWER_WEAPON_ASSETS}")
    add_dependencies(test_weapon_view_pose viewer_weapon_assets)
    viewer_warnings(test_weapon_view_pose)
    add_test(NAME viewer_weapon_view_pose COMMAND test_weapon_view_pose)
    add_executable(test_object_interaction tests/test_object_interaction.cpp)
    target_link_libraries(test_object_interaction PRIVATE viewer_interaction viewer_objects)
    viewer_warnings(test_object_interaction)
    add_test(NAME viewer_object_interaction COMMAND test_object_interaction)
    add_executable(test_house_layout tests/test_house_layout.cpp)
    target_link_libraries(test_house_layout PRIVATE viewer_objects viewer_fps)
    viewer_warnings(test_house_layout)
    add_test(NAME viewer_house_layout COMMAND test_house_layout)
    add_executable(test_house_upper_layout tests/test_house_upper_layout.cpp)
    target_link_libraries(test_house_upper_layout PRIVATE viewer_objects)
    viewer_warnings(test_house_upper_layout)
    add_test(NAME viewer_house_upper_layout COMMAND test_house_upper_layout)
    add_executable(test_house_footprint tests/test_house_footprint.cpp)
    target_link_libraries(test_house_footprint PRIVATE viewer_zombies)
    viewer_warnings(test_house_footprint)
    add_test(NAME viewer_house_footprint COMMAND test_house_footprint)
    add_executable(test_apartment_layout tests/test_apartment_layout.cpp)
    target_link_libraries(test_apartment_layout PRIVATE viewer_objects viewer_fps)
    viewer_warnings(test_apartment_layout)
    add_test(NAME viewer_apartment_layout COMMAND test_apartment_layout)
    add_executable(test_shop_floorplan tests/test_shop_floorplan.cpp)
    target_link_libraries(test_shop_floorplan PRIVATE viewer_objects)
    viewer_warnings(test_shop_floorplan)
    add_test(NAME viewer_shop_floorplan COMMAND test_shop_floorplan)
    add_executable(test_industrial_floorplan tests/test_industrial_floorplan.cpp)
    target_link_libraries(test_industrial_floorplan PRIVATE viewer_objects)
    viewer_warnings(test_industrial_floorplan)
    add_test(NAME viewer_industrial_floorplan COMMAND test_industrial_floorplan)
    add_executable(audit_shop_interiors tools/audit_shop_interiors.cpp)
    target_link_libraries(audit_shop_interiors PRIVATE viewer_objects)
    viewer_warnings(audit_shop_interiors)
    add_executable(audit_industrial_interiors tools/audit_industrial_interiors.cpp)
    target_link_libraries(audit_industrial_interiors PRIVATE viewer_objects)
    viewer_warnings(audit_industrial_interiors)
    add_executable(test_apartment_common tests/test_apartment_common.cpp)
    target_link_libraries(test_apartment_common PRIVATE viewer_objects)
    viewer_warnings(test_apartment_common)
    add_test(NAME viewer_apartment_common COMMAND test_apartment_common)
    add_executable(audit_prefab_interiors tools/audit_prefab_interiors.cpp)
    target_link_libraries(audit_prefab_interiors PRIVATE viewer_objects)
    viewer_warnings(audit_prefab_interiors)
    add_executable(test_interior_zombies tests/test_interior_zombies.cpp)
    target_link_libraries(test_interior_zombies PRIVATE viewer_zombies)
    viewer_warnings(test_interior_zombies)
    add_test(NAME viewer_interior_zombies COMMAND test_interior_zombies)
    add_executable(test_floorplans tests/test_floorplans.cpp)
    add_executable(test_house_navigation tests/test_house_navigation.cpp)
    target_link_libraries(test_house_navigation PRIVATE viewer_objects)
    viewer_warnings(test_house_navigation)
    add_test(NAME viewer_house_navigation COMMAND test_house_navigation)
    target_link_libraries(test_floorplans PRIVATE viewer_objects viewer_interaction)
    viewer_warnings(test_floorplans)
    add_test(NAME viewer_floorplans COMMAND test_floorplans)
    add_executable(test_small_building_floorplan tests/test_small_building_floorplan.cpp)
    target_link_libraries(test_small_building_floorplan PRIVATE viewer_objects viewer_fps)
    viewer_warnings(test_small_building_floorplan)
    add_test(NAME viewer_small_building_floorplan COMMAND test_small_building_floorplan)
    add_executable(test_low_rise_floorplan tests/test_low_rise_floorplan.cpp)
    target_link_libraries(test_low_rise_floorplan PRIVATE viewer_objects viewer_fps)
    viewer_warnings(test_low_rise_floorplan)
    add_test(NAME viewer_low_rise_floorplan COMMAND test_low_rise_floorplan)
    add_executable(test_house_navigation_space tests/test_house_navigation_space.cpp)
    target_link_libraries(test_house_navigation_space PRIVATE viewer_objects)
    viewer_warnings(test_house_navigation_space)
    add_test(NAME viewer_house_navigation_space COMMAND test_house_navigation_space)
    add_executable(test_building_activity tests/test_building_activity.cpp)
    target_link_libraries(test_building_activity PRIVATE viewer_objects viewer_fps)
    viewer_warnings(test_building_activity)
    add_test(NAME viewer_building_activity COMMAND test_building_activity)
    add_executable(test_utility_floorplan tests/test_utility_floorplan.cpp)
    target_link_libraries(test_utility_floorplan PRIVATE viewer_objects viewer_fps)
    viewer_warnings(test_utility_floorplan)
    add_test(NAME viewer_utility_floorplan COMMAND test_utility_floorplan)
    add_executable(test_building_sections tests/test_building_sections.cpp)
    target_link_libraries(test_building_sections PRIVATE viewer_objects viewer_fps)
    viewer_warnings(test_building_sections)
    add_test(NAME viewer_building_sections COMMAND test_building_sections)
    set(PALACE_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/palace-fixture.glb")
    add_custom_command(OUTPUT "${PALACE_FIXTURE}"
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}"
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/palace_fixture.py" "${PALACE_FIXTURE}"
        DEPENDS tests/palace_fixture.py assets/buildings/godollo-palace/layout.json
            assets/buildings/godollo-palace/roof.json src/palace_roof.py
            src/palace_floorplan.py src/authored_building_layout.py src/buildings.py src/building_details.py src/wall_openings.py
            src/building_caps.py src/facade_surface.py src/building_entrances.py
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_custom_target(palace_fixture DEPENDS "${PALACE_FIXTURE}")
    add_executable(test_authored_floorplan tests/test_authored_floorplan.cpp)
    target_link_libraries(test_authored_floorplan PRIVATE viewer_objects viewer_fps)
    target_compile_definitions(test_authored_floorplan PRIVATE PALACE_FIXTURE="${PALACE_FIXTURE}")
    add_dependencies(test_authored_floorplan palace_fixture)
    viewer_warnings(test_authored_floorplan)
    add_test(NAME viewer_authored_floorplan COMMAND test_authored_floorplan)
    set(BASILICA_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/basilica-fixture.glb")
    add_custom_command(OUTPUT "${BASILICA_FIXTURE}"
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}"
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/basilica_fixture.py" "${BASILICA_FIXTURE}"
        DEPENDS tests/basilica_fixture.py maps/mariabesnyo/config.json
            assets/buildings/mariabesnyo-basilica/exterior.json assets/buildings/mariabesnyo-basilica/layout.json
            src/basilica.py src/basilica_facade.py src/basilica_roof.py src/architectural_solids.py
            src/basilica_floorplan.py src/basilica_fittings.py src/authored_building_layout.py
            src/buildings.py src/building_details.py src/wall_openings.py src/building_caps.py
            src/facade_surface.py src/building_entrances.py
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_custom_target(basilica_fixture DEPENDS "${BASILICA_FIXTURE}")
    add_executable(test_basilica_floorplan tests/test_basilica_floorplan.cpp)
    target_link_libraries(test_basilica_floorplan PRIVATE viewer_objects viewer_fps viewer_zombies)
    target_compile_definitions(test_basilica_floorplan PRIVATE BASILICA_FIXTURE="${BASILICA_FIXTURE}")
    add_dependencies(test_basilica_floorplan basilica_fixture)
    viewer_warnings(test_basilica_floorplan)
    add_test(NAME viewer_basilica_floorplan COMMAND test_basilica_floorplan)
    add_executable(test_palace_zombies tests/test_palace_zombies.cpp)
    target_link_libraries(test_palace_zombies PRIVATE viewer_zombies)
    target_compile_definitions(test_palace_zombies PRIVATE PALACE_FIXTURE="${PALACE_FIXTURE}")
    add_dependencies(test_palace_zombies palace_fixture)
    viewer_warnings(test_palace_zombies)
    add_test(NAME viewer_palace_zombies COMMAND test_palace_zombies)
    set(STATION_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/police-station-fixture.glb")
    add_custom_command(OUTPUT "${STATION_FIXTURE}"
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}"
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/police_station_fixture.py" "${STATION_FIXTURE}"
        DEPENDS tests/police_station_fixture.py assets/buildings/godollo-police-station/layout.json
            src/police_station_floorplan.py src/authored_building_layout.py src/buildings.py
            src/building_details.py src/wall_openings.py src/building_caps.py src/facade_surface.py
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_custom_target(police_station_fixture DEPENDS "${STATION_FIXTURE}")
    add_executable(test_police_station_floorplan tests/test_police_station_floorplan.cpp)
    target_link_libraries(test_police_station_floorplan PRIVATE viewer_objects viewer_fps)
    target_compile_definitions(test_police_station_floorplan PRIVATE STATION_FIXTURE="${STATION_FIXTURE}")
    add_dependencies(test_police_station_floorplan police_station_fixture)
    viewer_warnings(test_police_station_floorplan)
    add_test(NAME viewer_police_station_floorplan COMMAND test_police_station_floorplan)
    add_executable(test_interior_objects tests/test_interior_objects.cpp)
    target_link_libraries(test_interior_objects PRIVATE viewer_objects viewer_interaction)
    viewer_warnings(test_interior_objects)
    add_test(NAME viewer_interior_objects COMMAND test_interior_objects)
    add_executable(test_furniture tests/test_furniture.cpp)
    target_link_libraries(test_furniture PRIVATE viewer_item_models)
    viewer_warnings(test_furniture)
    add_test(NAME viewer_furniture COMMAND test_furniture)
    add_executable(test_shop_furniture tests/test_shop_furniture.cpp)
    target_link_libraries(test_shop_furniture PRIVATE viewer_item_models)
    viewer_warnings(test_shop_furniture)
    add_test(NAME viewer_shop_furniture COMMAND test_shop_furniture)
    add_executable(test_industrial_furniture tests/test_industrial_furniture.cpp)
    target_link_libraries(test_industrial_furniture PRIVATE viewer_item_models)
    viewer_warnings(test_industrial_furniture)
    add_test(NAME viewer_industrial_furniture COMMAND test_industrial_furniture)
    add_executable(test_shop_furnishing tests/test_shop_furnishing.cpp)
    target_link_libraries(test_shop_furnishing PRIVATE viewer_objects)
    viewer_warnings(test_shop_furnishing)
    add_test(NAME viewer_shop_furnishing COMMAND test_shop_furnishing)
    add_executable(test_industrial_furnishing tests/test_industrial_furnishing.cpp)
    target_link_libraries(test_industrial_furnishing PRIVATE viewer_objects)
    viewer_warnings(test_industrial_furnishing)
    add_test(NAME viewer_industrial_furnishing COMMAND test_industrial_furnishing)
    add_executable(test_household_furniture tests/test_household_furniture.cpp)
    target_link_libraries(test_household_furniture PRIVATE viewer_item_models)
    viewer_warnings(test_household_furniture)
    add_test(NAME viewer_household_furniture COMMAND test_household_furniture)
    add_executable(test_household_clutter tests/test_household_clutter.cpp)
    target_link_libraries(test_household_clutter PRIVATE viewer_item_models)
    viewer_warnings(test_household_clutter)
    add_test(NAME viewer_household_clutter COMMAND test_household_clutter)
    add_executable(test_household_physics tests/test_household_physics.cpp)
    target_link_libraries(test_household_physics PRIVATE viewer_objects)
    viewer_warnings(test_household_physics)
    add_test(NAME viewer_household_physics COMMAND test_household_physics)
    add_executable(test_home_fixtures tests/test_home_fixtures.cpp)
    target_link_libraries(test_home_fixtures PRIVATE viewer_item_models)
    viewer_warnings(test_home_fixtures)
    add_test(NAME viewer_home_fixtures COMMAND test_home_fixtures)
    add_executable(test_home_decor tests/test_home_decor.cpp)
    target_link_libraries(test_home_decor PRIVATE viewer_item_models)
    viewer_warnings(test_home_decor)
    add_test(NAME viewer_home_decor COMMAND test_home_decor)
    add_executable(test_wall_fixtures tests/test_wall_fixtures.cpp)
    target_link_libraries(test_wall_fixtures PRIVATE viewer_objects)
    target_compile_definitions(test_wall_fixtures PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_wall_fixtures)
    add_test(NAME viewer_wall_fixtures COMMAND test_wall_fixtures)
    add_executable(test_interior_furniture tests/test_interior_furniture.cpp)
    target_link_libraries(test_interior_furniture PRIVATE viewer_objects)
    viewer_warnings(test_interior_furniture)
    add_test(NAME viewer_interior_furniture COMMAND test_interior_furniture)
    add_executable(test_apartment_furniture tests/test_apartment_furniture.cpp)
    target_link_libraries(test_apartment_furniture PRIVATE viewer_objects)
    viewer_warnings(test_apartment_furniture)
    add_test(NAME viewer_apartment_furniture COMMAND test_apartment_furniture)
    add_executable(test_ground_item_collision tests/test_ground_item_collision.cpp)
    target_link_libraries(test_ground_item_collision PRIVATE viewer_collision)
    viewer_warnings(test_ground_item_collision)
    add_test(NAME viewer_ground_item_collision COMMAND test_ground_item_collision)
    add_executable(test_visibility_refit tests/test_visibility_refit.cpp)
    target_link_libraries(test_visibility_refit PRIVATE viewer_visibility)
    viewer_warnings(test_visibility_refit)
    add_test(NAME viewer_visibility_refit COMMAND test_visibility_refit)

    add_executable(test_vehicle_renderer tests/test_vehicle_renderer.cpp)
    target_link_libraries(test_vehicle_renderer PRIVATE viewer_renderer viewer_vehicles glfw)
    target_compile_definitions(test_vehicle_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_vehicle_renderer)
    add_test(NAME viewer_vehicle_renderer COMMAND test_vehicle_renderer)
    set_tests_properties(viewer_vehicle_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_vehicle_lod_renderer tests/test_vehicle_lod_renderer.cpp)
    target_link_libraries(test_vehicle_lod_renderer PRIVATE viewer_renderer viewer_vehicles glfw)
    target_compile_definitions(test_vehicle_lod_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_vehicle_lod_renderer)
    add_test(NAME viewer_vehicle_lod_renderer COMMAND test_vehicle_lod_renderer
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/vehicles/models" "${CMAKE_CURRENT_SOURCE_DIR}/vehicles"
        "${CMAKE_CURRENT_BINARY_DIR}/vehicle-lod-renderer")
    set_tests_properties(viewer_vehicle_lod_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME viewer_vehicle_lod_assets COMMAND test_vehicle_lod_renderer
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/vehicles/models" "${CMAKE_CURRENT_SOURCE_DIR}/vehicles"
        "${CMAKE_CURRENT_BINARY_DIR}/vehicle-lod-assets" --cpu-only)
    set_tests_properties(viewer_vehicle_lod_assets PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_vehicle_damage tests/test_vehicle_damage.cpp)
    target_link_libraries(test_vehicle_damage PRIVATE viewer_physics)
    viewer_warnings(test_vehicle_damage)
    add_test(NAME viewer_vehicle_damage COMMAND test_vehicle_damage)

    add_executable(test_vehicle_interior tests/test_vehicle_interior.cpp)
    target_link_libraries(test_vehicle_interior PRIVATE viewer_vehicle_lods viewer_physics viewer_player_locomotion)
    viewer_warnings(test_vehicle_interior)
    add_test(NAME viewer_vehicle_interior COMMAND test_vehicle_interior "${CMAKE_CURRENT_SOURCE_DIR}/vehicles")

    add_executable(test_vehicle_panels tests/test_vehicle_panels.cpp)
    target_link_libraries(test_vehicle_panels PRIVATE viewer_vehicles viewer_interaction viewer_objects viewer_sword_combat)
    viewer_warnings(test_vehicle_panels)
    add_test(NAME viewer_vehicle_panels COMMAND test_vehicle_panels "${CMAKE_CURRENT_SOURCE_DIR}/vehicles")

    add_executable(test_zombie_vehicle_attack tests/test_zombie_vehicle_attack.cpp)
    target_link_libraries(test_zombie_vehicle_attack PRIVATE viewer_zombies)
    viewer_warnings(test_zombie_vehicle_attack)
    add_test(NAME viewer_zombie_vehicle_attack COMMAND test_zombie_vehicle_attack "${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/zombies/models/ZombieMale_A.glb")
        add_test(NAME viewer_zombie_vehicle_attack_model COMMAND test_zombie_vehicle_attack
            "${CMAKE_CURRENT_SOURCE_DIR}/vehicles" "${CMAKE_CURRENT_SOURCE_DIR}/assets/zombies/models/ZombieMale_A.glb")
    endif()

    add_executable(test_context_action tests/test_context_action.cpp)
    target_link_libraries(test_context_action PRIVATE viewer_vehicles)
    viewer_warnings(test_context_action)
    add_test(NAME viewer_context_action COMMAND test_context_action "${CMAKE_CURRENT_SOURCE_DIR}/vehicles")

    add_executable(test_vehicle_rolling tests/test_vehicle_rolling.cpp)
    target_link_libraries(test_vehicle_rolling PRIVATE viewer_physics)
    viewer_warnings(test_vehicle_rolling)
    add_test(NAME viewer_vehicle_rolling COMMAND test_vehicle_rolling)

    add_executable(test_vehicle_traction tests/test_vehicle_traction.cpp)
    target_link_libraries(test_vehicle_traction PRIVATE viewer_physics)
    viewer_warnings(test_vehicle_traction)
    add_test(NAME viewer_vehicle_traction COMMAND test_vehicle_traction)

    add_executable(test_wheel_motor tests/test_wheel_motor.cpp)
    target_link_libraries(test_wheel_motor PRIVATE viewer_physics)
    viewer_warnings(test_wheel_motor)
    add_test(NAME viewer_wheel_motor COMMAND test_wheel_motor)

    add_executable(test_spring_torque tests/test_spring_torque.cpp)
    target_link_libraries(test_spring_torque PRIVATE viewer_physics)
    viewer_warnings(test_spring_torque)
    add_test(NAME viewer_spring_torque COMMAND test_spring_torque)

    add_executable(test_vehicle_cornering tests/test_vehicle_cornering.cpp)
    target_link_libraries(test_vehicle_cornering PRIVATE viewer_physics)
    target_compile_definitions(test_vehicle_cornering PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_vehicle_cornering)
    add_test(NAME viewer_vehicle_cornering COMMAND test_vehicle_cornering)

    add_executable(test_vehicle_steering tests/test_vehicle_steering.cpp)
    target_link_libraries(test_vehicle_steering PRIVATE viewer_physics)
    viewer_warnings(test_vehicle_steering)
    add_test(NAME viewer_vehicle_steering COMMAND test_vehicle_steering)

    add_executable(test_vehicle_drivetrain tests/test_vehicle_drivetrain.cpp)
    target_link_libraries(test_vehicle_drivetrain PRIVATE viewer_physics)
    viewer_warnings(test_vehicle_drivetrain)
    add_test(NAME viewer_vehicle_drivetrain COMMAND test_vehicle_drivetrain)

    add_executable(test_vehicle_powertrain tests/test_vehicle_powertrain.cpp)
    target_link_libraries(test_vehicle_powertrain PRIVATE viewer_physics)
    target_compile_definitions(test_vehicle_powertrain PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_vehicle_powertrain)
    add_test(NAME viewer_vehicle_powertrain COMMAND test_vehicle_powertrain)

    add_executable(test_vehicle_handling tests/test_vehicle_handling.cpp)
    target_link_libraries(test_vehicle_handling PRIVATE viewer_physics)
    target_compile_definitions(test_vehicle_handling PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_vehicle_handling)
    add_test(NAME viewer_vehicle_handling COMMAND test_vehicle_handling)

    add_executable(test_vehicle_stability tests/test_vehicle_stability.cpp)
    target_link_libraries(test_vehicle_stability PRIVATE viewer_physics)
    target_compile_definitions(test_vehicle_stability PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_vehicle_stability)
    add_test(NAME viewer_vehicle_stability COMMAND test_vehicle_stability)

    add_executable(test_vehicle_lod tests/test_vehicle_lod.cpp)
    target_link_libraries(test_vehicle_lod PRIVATE viewer_vehicle_lods)
    target_include_directories(test_vehicle_lod SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    add_test(NAME viewer_vehicle_lod COMMAND test_vehicle_lod "${CMAKE_CURRENT_BINARY_DIR}/vehicle-lod-fixture")
    viewer_warnings(test_vehicle_lod)

    add_executable(test_vehicle_placement tests/test_vehicle_placement.cpp)
    target_link_libraries(test_vehicle_placement PRIVATE viewer_vehicles)
    target_include_directories(test_vehicle_placement SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    viewer_warnings(test_vehicle_placement)
    add_test(NAME viewer_vehicle_placement COMMAND test_vehicle_placement "${CMAKE_CURRENT_BINARY_DIR}/vehicle-placement-fixture")

    add_executable(test_vehicle_ground tests/test_vehicle_ground.cpp)
    target_link_libraries(test_vehicle_ground PRIVATE viewer_vehicles)
    target_compile_definitions(test_vehicle_ground PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_vehicle_ground)
    add_test(NAME viewer_vehicle_ground COMMAND test_vehicle_ground)

    add_executable(test_vehicle_config tests/test_vehicle_config.cpp)
    target_link_libraries(test_vehicle_config PRIVATE viewer_vehicles)
    target_compile_definitions(test_vehicle_config PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_vehicle_config)
    add_test(NAME viewer_vehicle_config COMMAND test_vehicle_config "${CMAKE_CURRENT_BINARY_DIR}/vehicle-config-fixture")

    add_executable(test_vehicle_collision tests/test_vehicle_collision.cpp)
    target_link_libraries(test_vehicle_collision PRIVATE viewer_vehicles)
    target_compile_definitions(test_vehicle_collision PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_vehicle_collision)
    add_test(NAME viewer_vehicle_collision COMMAND test_vehicle_collision)

    add_executable(test_vehicle_parking tests/test_vehicle_parking.cpp)
    target_link_libraries(test_vehicle_parking PRIVATE viewer_vehicles)
    viewer_warnings(test_vehicle_parking)
    add_test(NAME viewer_vehicle_parking COMMAND test_vehicle_parking)

    add_executable(test_vehicles tests/test_vehicles.cpp)
    target_link_libraries(test_vehicles PRIVATE viewer_vehicles)
    viewer_warnings(test_vehicles)
    add_test(NAME viewer_vehicles COMMAND test_vehicles)

    add_executable(test_physics_boxes tests/test_physics_boxes.cpp)
    target_link_libraries(test_physics_boxes PRIVATE viewer_objects viewer_fps)
    viewer_warnings(test_physics_boxes)
    add_test(NAME viewer_physics_boxes COMMAND test_physics_boxes)

    add_executable(test_acoustics tests/test_acoustics.cpp)
    target_link_libraries(test_acoustics PRIVATE viewer_objects viewer_inventory)
    target_compile_definitions(test_acoustics PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_acoustics)
    add_test(NAME viewer_acoustics COMMAND test_acoustics)
    add_executable(test_interior_sun_mask tests/test_interior_sun_mask.cpp)
    target_link_libraries(test_interior_sun_mask PRIVATE viewer_renderer)
    viewer_warnings(test_interior_sun_mask)
    add_test(NAME viewer_interior_sun_mask COMMAND test_interior_sun_mask)
    add_executable(test_floorplan_renderer tests/test_floorplan_renderer.cpp)
    target_link_libraries(test_floorplan_renderer PRIVATE viewer_objects viewer_renderer glfw)
    target_compile_definitions(test_floorplan_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_floorplan_renderer)
    add_test(NAME viewer_floorplan_renderer COMMAND test_floorplan_renderer)
    set_tests_properties(viewer_floorplan_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_apartment_renderer tests/test_apartment_renderer.cpp)
    target_link_libraries(test_apartment_renderer PRIVATE viewer_objects viewer_renderer glfw)
    target_compile_definitions(test_apartment_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_apartment_renderer)
    add_test(NAME viewer_apartment_renderer COMMAND test_apartment_renderer)
    set_tests_properties(viewer_apartment_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_shop_renderer tests/test_shop_renderer.cpp)
    target_link_libraries(test_shop_renderer PRIVATE viewer_objects viewer_renderer glfw)
    target_compile_definitions(test_shop_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_shop_renderer)
    add_test(NAME viewer_shop_renderer COMMAND test_shop_renderer)
    set_tests_properties(viewer_shop_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_industrial_renderer tests/test_industrial_renderer.cpp)
    target_link_libraries(test_industrial_renderer PRIVATE viewer_objects viewer_renderer glfw)
    target_compile_definitions(test_industrial_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_industrial_renderer)
    add_test(NAME viewer_industrial_renderer COMMAND test_industrial_renderer)
    set_tests_properties(viewer_industrial_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_box_renderer tests/test_box_renderer.cpp)
    target_link_libraries(test_box_renderer PRIVATE viewer_objects viewer_renderer glfw)
    target_compile_definitions(test_box_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_box_renderer)
    add_test(NAME viewer_box_renderer COMMAND test_box_renderer)
    set_tests_properties(viewer_box_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_furniture_renderer tests/test_furniture_renderer.cpp)
    target_link_libraries(test_furniture_renderer PRIVATE viewer_objects viewer_renderer glfw)
    target_compile_definitions(test_furniture_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_ITEM_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
    viewer_warnings(test_furniture_renderer)
    add_test(NAME viewer_furniture_renderer COMMAND test_furniture_renderer)
    set_tests_properties(viewer_furniture_renderer PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(test_guardrail_layer tests/test_guardrail_layer.cpp)
    target_link_libraries(test_guardrail_layer PRIVATE viewer_guardrails viewer_collision viewer_fingerprints)
    target_include_directories(test_guardrail_layer SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    target_compile_definitions(test_guardrail_layer PRIVATE VIEWER_TEST_ASSET="${VIEWER_TEST_ASSET}")
    add_dependencies(test_guardrail_layer viewer_test_asset)
    viewer_warnings(test_guardrail_layer)
    add_test(NAME viewer_guardrail_layer COMMAND test_guardrail_layer)

    set(WATER_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/water-fixture")
    add_custom_command(OUTPUT "${WATER_FIXTURE}/town.glb" "${WATER_FIXTURE}/water.glb" "${WATER_FIXTURE}/guardrails.glb"
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}"
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/water_fixture.py" "${WATER_FIXTURE}"
        DEPENDS tests/water_fixture.py src/water_scene.py src/water_surface.py src/water_terrain.py src/water_features.py
            src/water_banks.py src/water_crossings.py src/osm_water.py src/terrain.py src/tree_map.py src/terrain_surfaces.py src/roads.py
            src/fences.py src/guardrails.py src/terrain_profile.py src/crossing_pavement.py src/bridge_handrails.py
            assets/guardrails/guardrail.png
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_custom_target(water_fixture DEPENDS "${WATER_FIXTURE}/town.glb" "${WATER_FIXTURE}/water.glb" "${WATER_FIXTURE}/guardrails.glb")
    add_executable(test_vehicle_water tests/test_vehicle_water.cpp)
    target_link_libraries(test_vehicle_water PRIVATE viewer_vehicles)
    target_compile_definitions(test_vehicle_water PRIVATE TEST_VEHICLE_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/vehicles")
    viewer_warnings(test_vehicle_water)
    add_test(NAME viewer_vehicle_water COMMAND test_vehicle_water)

    add_executable(test_water_dynamics tests/test_water_dynamics.cpp)
    target_link_libraries(test_water_dynamics PRIVATE viewer_dogs viewer_fps viewer_objects)
    viewer_warnings(test_water_dynamics)
    add_test(NAME viewer_water_dynamics COMMAND test_water_dynamics)

    add_executable(test_water_layer tests/test_water_layer.cpp)
    target_link_libraries(test_water_layer PRIVATE viewer_water viewer_guardrails viewer_zombies viewer_fps)
    add_dependencies(test_water_layer water_fixture)
    viewer_warnings(test_water_layer)
    add_test(NAME viewer_water_layer COMMAND test_water_layer "${WATER_FIXTURE}")

    add_executable(test_guardrail_renderer tests/test_guardrail_renderer.cpp)
    target_link_libraries(test_guardrail_renderer PRIVATE viewer_guardrails viewer_renderer viewer_collision glfw)
    target_compile_definitions(test_guardrail_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_guardrail_renderer)
    add_test(NAME viewer_guardrail_renderer COMMAND test_guardrail_renderer)
    set_tests_properties(viewer_guardrail_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_pole_layer tests/test_pole_layer.cpp)
    target_link_libraries(test_pole_layer PRIVATE viewer_poles viewer_collision viewer_visibility)
    target_include_directories(test_pole_layer SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    viewer_warnings(test_pole_layer)
    add_test(NAME viewer_pole_layer COMMAND test_pole_layer)

    add_executable(test_pole_renderer tests/test_pole_renderer.cpp)
    target_link_libraries(test_pole_renderer PRIVATE viewer_poles viewer_renderer glfw)
    target_compile_definitions(test_pole_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_pole_renderer)
    add_test(NAME viewer_pole_renderer COMMAND test_pole_renderer)
    set_tests_properties(viewer_pole_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_streetlight_renderer tests/test_streetlight_renderer.cpp)
    target_link_libraries(test_streetlight_renderer PRIVATE viewer_renderer viewer_poles viewer_vehicles glfw)
    target_compile_definitions(test_streetlight_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_streetlight_renderer)
    add_test(NAME viewer_streetlight_renderer COMMAND test_streetlight_renderer)
    set_tests_properties(viewer_streetlight_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_building_appearance tests/test_building_appearance.cpp)
    target_link_libraries(test_building_appearance PRIVATE viewer_building_batches)
    viewer_warnings(test_building_appearance)
    add_test(NAME viewer_building_appearance COMMAND test_building_appearance)

    add_executable(test_roof_batch tests/test_roof_batch.cpp)
    target_link_libraries(test_roof_batch PRIVATE viewer_building_batches)
    viewer_warnings(test_roof_batch)
    add_test(NAME viewer_roof_batch COMMAND test_roof_batch)

    add_executable(test_scenery_occlusion tests/test_scenery_occlusion.cpp)
    target_link_libraries(test_scenery_occlusion PRIVATE viewer_building_batches)
    viewer_warnings(test_scenery_occlusion)
    add_test(NAME viewer_scenery_occlusion COMMAND test_scenery_occlusion)

    add_executable(test_building_visibility tests/test_building_visibility.cpp)
    target_link_libraries(test_building_visibility PRIVATE viewer_building_batches)
    viewer_warnings(test_building_visibility)
    add_test(NAME viewer_building_visibility COMMAND test_building_visibility)

    add_executable(test_roof_renderer tests/test_roof_renderer.cpp)
    target_link_libraries(test_roof_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_roof_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_roof_renderer)
    add_test(NAME viewer_roof_renderer COMMAND test_roof_renderer)
    set_tests_properties(viewer_roof_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_wall_batch tests/test_wall_batch.cpp)
    target_link_libraries(test_wall_batch PRIVATE viewer_building_batches)
    viewer_warnings(test_wall_batch)
    add_test(NAME viewer_wall_batch COMMAND test_wall_batch)

    add_executable(test_wall_renderer tests/test_wall_renderer.cpp)
    target_link_libraries(test_wall_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_wall_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_wall_renderer)
    add_test(NAME viewer_wall_renderer COMMAND test_wall_renderer)
    set_tests_properties(viewer_wall_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_tree_color tests/test_tree_color.cpp)
    target_link_libraries(test_tree_color PRIVATE viewer_trees)
    viewer_warnings(test_tree_color)
    add_test(NAME viewer_tree_color COMMAND test_tree_color)

    add_executable(test_tree_canopy tests/test_tree_canopy.cpp)
    target_link_libraries(test_tree_canopy PRIVATE viewer_trees)
    viewer_warnings(test_tree_canopy)
    add_test(NAME viewer_tree_canopy COMMAND test_tree_canopy)

    add_executable(test_tree_canopy_renderer tests/test_tree_canopy_renderer.cpp)
    target_link_libraries(test_tree_canopy_renderer PRIVATE viewer_renderer viewer_vehicles glfw)
    target_compile_definitions(test_tree_canopy_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_tree_canopy_renderer)
    add_test(NAME viewer_tree_canopy_renderer COMMAND test_tree_canopy_renderer)
    set_tests_properties(viewer_tree_canopy_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_door_interaction tests/test_door_interaction.cpp)
    target_link_libraries(test_door_interaction PRIVATE viewer_interaction)
    viewer_warnings(test_door_interaction)
    add_test(NAME viewer_door_interaction COMMAND test_door_interaction)
    add_executable(test_crop_rows tests/test_crop_rows.cpp)
    target_link_libraries(test_crop_rows PRIVATE viewer_forests)
    viewer_warnings(test_crop_rows)
    add_test(NAME viewer_crop_rows COMMAND test_crop_rows)

    add_executable(test_crop_cover tests/test_crop_cover.cpp)
    target_link_libraries(test_crop_cover PRIVATE viewer_forests viewer_zombies)
    target_include_directories(test_crop_cover SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    viewer_warnings(test_crop_cover)
    add_test(NAME viewer_crop_cover COMMAND test_crop_cover)

    add_executable(test_forests tests/test_forests.cpp)
    target_link_libraries(test_forests PRIVATE viewer_forests)
    target_include_directories(test_forests SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    viewer_warnings(test_forests)
    add_test(NAME viewer_forests COMMAND test_forests)

    add_executable(test_vegetation_selection tests/test_vegetation_selection.cpp)
    target_link_libraries(test_vegetation_selection PRIVATE viewer_vegetation)
    target_include_directories(test_vegetation_selection PRIVATE src)
    viewer_warnings(test_vegetation_selection)
    add_test(NAME viewer_vegetation_selection COMMAND test_vegetation_selection)
    add_test(NAME viewer_vegetation_cli
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_vegetation_cli.py"
                "$<TARGET_FILE:godollo_viewer>")

    add_executable(test_forest_render_data tests/test_forest_render_data.cpp)
    target_link_libraries(test_forest_render_data PRIVATE viewer_forests)
    viewer_warnings(test_forest_render_data)
    add_test(NAME viewer_forest_render_data COMMAND test_forest_render_data)

    add_executable(test_forest_visibility tests/test_forest_visibility.cpp)
    target_link_libraries(test_forest_visibility PRIVATE viewer_forests)
    viewer_warnings(test_forest_visibility)
    add_test(NAME viewer_forest_visibility COMMAND test_forest_visibility)

    add_executable(test_tree_billboard tests/test_tree_billboard.cpp)
    target_link_libraries(test_tree_billboard PRIVATE viewer_forests)
    viewer_warnings(test_tree_billboard)
    add_test(NAME viewer_tree_billboard COMMAND test_tree_billboard)

    add_executable(test_tree_card_split tests/test_tree_card_split.cpp)
    target_link_libraries(test_tree_card_split PRIVATE viewer_trees)
    viewer_warnings(test_tree_card_split)
    add_test(NAME viewer_tree_card_split COMMAND test_tree_card_split)

    add_executable(test_tree_billboard_renderer tests/test_tree_billboard_renderer.cpp)
    target_link_libraries(test_tree_billboard_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_tree_billboard_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_tree_billboard_renderer)
    add_test(NAME viewer_tree_billboard_renderer COMMAND test_tree_billboard_renderer)
    set_tests_properties(viewer_tree_billboard_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_tree_depth_order tests/test_tree_depth_order.cpp)
    target_link_libraries(test_tree_depth_order PRIVATE viewer_trees)
    viewer_warnings(test_tree_depth_order)
    add_test(NAME viewer_tree_depth_order COMMAND test_tree_depth_order)

    add_executable(test_tree_depth_renderer tests/test_tree_depth_renderer.cpp)
    target_link_libraries(test_tree_depth_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_tree_depth_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_tree_depth_renderer)
    add_test(NAME viewer_tree_depth_renderer COMMAND test_tree_depth_renderer)
    set_tests_properties(viewer_tree_depth_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_vegetation_blast tests/test_vegetation_blast.cpp)
    target_link_libraries(test_vegetation_blast PRIVATE viewer_forests)
    viewer_warnings(test_vegetation_blast)
    add_test(NAME viewer_vegetation_blast COMMAND test_vegetation_blast)

    add_executable(test_forest_renderer tests/test_forest_renderer.cpp)
    target_link_libraries(test_forest_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_forest_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_forest_renderer)
    add_test(NAME viewer_forest_renderer COMMAND test_forest_renderer)
    set_tests_properties(viewer_forest_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_forest_visibility_renderer tests/test_forest_visibility_renderer.cpp)
    target_link_libraries(test_forest_visibility_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_forest_visibility_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_forest_visibility_renderer)
    add_test(NAME viewer_forest_visibility_renderer COMMAND test_forest_visibility_renderer)
    set_tests_properties(viewer_forest_visibility_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_windows tests/test_windows.cpp)
    target_link_libraries(test_windows PRIVATE viewer_objects viewer_fps viewer_sword_combat)
    viewer_warnings(test_windows)
    add_test(NAME viewer_windows COMMAND test_windows)

    add_executable(test_doors tests/test_doors.cpp)
    target_link_libraries(test_doors PRIVATE viewer_physics viewer_visibility viewer_zombies)
    viewer_warnings(test_doors)
    add_test(NAME viewer_doors COMMAND test_doors)
    add_executable(test_door_config tests/test_door_config.cpp)
    target_link_libraries(test_door_config PRIVATE viewer_physics)
    viewer_warnings(test_door_config)
    add_test(NAME viewer_door_config COMMAND test_door_config "${CMAKE_CURRENT_BINARY_DIR}/door-config-fixture")
    add_executable(test_door_walking tests/test_door_walking.cpp)
    target_link_libraries(test_door_walking PRIVATE viewer_fps viewer_physics viewer_objects)
    viewer_warnings(test_door_walking)
    add_test(NAME viewer_door_walking COMMAND test_door_walking)
    set(ENTRANCE_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/building-entrance-fixture.glb")
    set(BALCONY_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/building-balcony-fixture.glb")
    set(STEP_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/building-step-fixture.glb")
    add_custom_command(OUTPUT "${ENTRANCE_FIXTURE}" "${BALCONY_FIXTURE}" "${STEP_FIXTURE}"
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}"
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/building_entrance_fixture.py" "${ENTRANCE_FIXTURE}"
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}"
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/building_entrance_fixture.py" "${BALCONY_FIXTURE}" 1.16
        COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}"
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/building_entrance_fixture.py" "${STEP_FIXTURE}" .29
        DEPENDS tests/building_entrance_fixture.py src/building_entrances.py src/building_details.py
            src/buildings.py src/wall_openings.py src/building_caps.py src/facade_surface.py
            src/terrain.py src/terrain_profile.py
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_custom_target(building_entrance_fixture DEPENDS "${ENTRANCE_FIXTURE}" "${BALCONY_FIXTURE}" "${STEP_FIXTURE}")
    add_dependencies(test_door_walking building_entrance_fixture)
    add_test(NAME viewer_building_entrances COMMAND test_door_walking --entrances-fixture "${ENTRANCE_FIXTURE}")
    add_test(NAME viewer_building_balconies COMMAND test_door_walking --balcony-fixture "${BALCONY_FIXTURE}")
    add_test(NAME viewer_building_steps COMMAND test_door_walking --step-fixture "${STEP_FIXTURE}")

    foreach(suite animated_model affine_transform zombie_animation_blend zombie_lod zombie_placement zombie_chase zombie_crowd zombie_movement zombie_motion zombie_door_collision zombie_doorway zombie_door_attack zombie_interior_behavior zombie_house_investigation zombie_attack zombie_lunge zombie_melee_attack zombie_active_attack zombie_knockdown zombie_behavior zombie_flanking zombie_fence_search zombie_investigation_recovery zombie_shooting zombie_wound_skinning zombie_hit_capsules zombie_reported_hits zombie_damage zombie_dismemberment zombie_spatial_index zombie_perception zombie_ragdoll zombie_transition zombie_render_updates player_vitals)
        add_executable(test_${suite} tests/test_${suite}.cpp)
        target_link_libraries(test_${suite} PRIVATE viewer_zombies)
        target_include_directories(test_${suite} SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
        target_compile_definitions(test_${suite} PRIVATE
            VIEWER_ZOMBIE_PARK="${CMAKE_CURRENT_SOURCE_DIR}/assets/zombies/grassalkovich_park.json")
        viewer_warnings(test_${suite})
        add_test(NAME viewer_${suite} COMMAND test_${suite})
    endforeach()

    add_executable(test_physics_ground tests/test_physics_ground.cpp)
    target_link_libraries(test_physics_ground PRIVATE viewer_zombies)
    viewer_warnings(test_physics_ground)
    add_test(NAME viewer_physics_ground COMMAND test_physics_ground)

    add_executable(test_map_limits tests/test_map_limits.cpp)
    target_link_libraries(test_map_limits PRIVATE viewer_grenades viewer_fps)
    viewer_warnings(test_map_limits)
    add_test(NAME viewer_map_limits COMMAND test_map_limits)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/output/godollo.glb")
        add_test(NAME viewer_map_limits_godollo COMMAND test_map_limits "${CMAKE_CURRENT_SOURCE_DIR}/output/godollo.glb")
    endif()

    add_executable(test_corpse_settling tests/test_corpse_settling.cpp)
    target_link_libraries(test_corpse_settling PRIVATE viewer_zombies)
    viewer_warnings(test_corpse_settling)
    add_test(NAME viewer_corpse_settling COMMAND test_corpse_settling)

    target_link_libraries(test_zombie_movement PRIVATE viewer_poles)
    target_link_libraries(test_zombie_damage PRIVATE viewer_weapons)
    target_compile_definitions(test_zombie_damage PRIVATE
        VIEWER_WEAPON_CONFIGS="${CMAKE_CURRENT_SOURCE_DIR}/storage/weapons"
        VIEWER_INVENTORY="${CMAKE_CURRENT_SOURCE_DIR}/inventory.toml")

    add_executable(test_player_health tests/test_player_health.cpp)
    target_include_directories(test_player_health PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    viewer_warnings(test_player_health)
    add_test(NAME viewer_player_health COMMAND test_player_health)

    add_executable(test_player_injury_movement tests/test_player_injury_movement.cpp)
    target_link_libraries(test_player_injury_movement PRIVATE viewer_fps)
    viewer_warnings(test_player_injury_movement)
    add_test(NAME viewer_player_injury_movement COMMAND test_player_injury_movement)

    add_executable(test_player_injury_arms tests/test_player_injury_arms.cpp)
    target_link_libraries(test_player_injury_arms PRIVATE viewer_fps viewer_zombies)
    viewer_warnings(test_player_injury_arms)
    add_test(NAME viewer_player_injury_arms COMMAND test_player_injury_arms)

    add_executable(test_player_hit_location tests/test_player_hit_location.cpp)
    target_link_libraries(test_player_hit_location PRIVATE viewer_fps)
    viewer_warnings(test_player_hit_location)
    add_test(NAME viewer_player_hit_location COMMAND test_player_hit_location)

    add_executable(test_character_step tests/test_character_step.cpp)
    target_link_libraries(test_character_step PRIVATE viewer_fps viewer_zombies)
    viewer_warnings(test_character_step)
    add_test(NAME viewer_character_step COMMAND test_character_step)

    add_executable(test_player_stance tests/test_player_stance.cpp)
    target_link_libraries(test_player_stance PRIVATE viewer_fps viewer_zombies)
    viewer_warnings(test_player_stance)
    add_test(NAME viewer_player_stance COMMAND test_player_stance)

    add_executable(test_player_exertion tests/test_player_exertion.cpp)
    target_link_libraries(test_player_exertion PRIVATE viewer_fps)
    viewer_warnings(test_player_exertion)
    add_test(NAME viewer_player_exertion COMMAND test_player_exertion)

    add_executable(test_player_muscle_mass tests/test_player_muscle_mass.cpp)
    target_link_libraries(test_player_muscle_mass PRIVATE viewer_fps)
    viewer_warnings(test_player_muscle_mass)
    add_test(NAME viewer_player_muscle_mass COMMAND test_player_muscle_mass)

    add_executable(test_player_equipment_load tests/test_player_equipment_load.cpp)
    target_link_libraries(test_player_equipment_load PRIVATE viewer_fps viewer_inventory)
    target_compile_definitions(test_player_equipment_load PRIVATE VIEWER_ITEM_ROOT="${PROJECT_SOURCE_DIR}")
    viewer_warnings(test_player_equipment_load)
    add_test(NAME viewer_player_equipment_load COMMAND test_player_equipment_load)

    add_executable(test_player_attributes tests/test_player_attributes.cpp)
    target_include_directories(test_player_attributes PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    viewer_warnings(test_player_attributes)
    add_test(NAME viewer_player_attributes COMMAND test_player_attributes)

    add_executable(test_player_eyesight tests/test_player_eyesight.cpp)
    target_include_directories(test_player_eyesight PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    viewer_warnings(test_player_eyesight)
    add_test(NAME viewer_player_eyesight COMMAND test_player_eyesight)

    add_executable(test_collision_box tests/test_collision_box.cpp)
    target_link_libraries(test_collision_box PRIVATE viewer_collision)
    viewer_warnings(test_collision_box)
    add_test(NAME viewer_collision_box COMMAND test_collision_box)

    add_executable(test_zombie_visibility tests/test_zombie_visibility.cpp)
    target_link_libraries(test_zombie_visibility PRIVATE viewer_zombie_visibility)
    viewer_warnings(test_zombie_visibility)
    add_test(NAME viewer_zombie_visibility COMMAND test_zombie_visibility)

    add_executable(test_zombie_animation_buffer tests/test_zombie_animation_buffer.cpp)
    target_link_libraries(test_zombie_animation_buffer PRIVATE viewer_zombie_animation_buffer)
    viewer_warnings(test_zombie_animation_buffer)
    add_test(NAME viewer_zombie_animation_buffer COMMAND test_zombie_animation_buffer)

    # Exercise real vertex attributes and skinning palette lookups. Machines
    # without an accessible OpenGL display skip this graphics-only regression.
    add_executable(test_zombie_renderer tests/test_zombie_renderer.cpp)
    target_link_libraries(test_zombie_renderer PRIVATE
        viewer_renderer glfw)
    target_compile_definitions(test_zombie_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_zombie_renderer)
    add_test(NAME viewer_zombie_renderer COMMAND test_zombie_renderer)
    set_tests_properties(viewer_zombie_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_sun_lighting tests/test_sun_lighting.cpp)
    target_link_libraries(test_sun_lighting PRIVATE viewer_sun_lighting viewer_visibility)
    viewer_warnings(test_sun_lighting)
    add_test(NAME viewer_sun_lighting COMMAND test_sun_lighting)

    add_executable(test_flashlight tests/test_flashlight.cpp)
    target_link_libraries(test_flashlight PRIVATE viewer_sun_lighting viewer_camera viewer_visibility)
    viewer_warnings(test_flashlight)
    add_test(NAME viewer_flashlight COMMAND test_flashlight)

    add_executable(test_weather tests/test_weather.cpp)
    target_link_libraries(test_weather PRIVATE viewer_sun_lighting)
    viewer_warnings(test_weather)
    add_test(NAME viewer_weather COMMAND test_weather)

    add_executable(test_day_night tests/test_day_night.cpp)
    target_link_libraries(test_day_night PRIVATE viewer_sun_lighting)
    viewer_warnings(test_day_night)
    add_test(NAME viewer_day_night COMMAND test_day_night)

    add_executable(test_sleep_watch tests/test_sleep_watch.cpp)
    target_link_libraries(test_sleep_watch PRIVATE viewer_sleep_world)
    viewer_warnings(test_sleep_watch)
    add_test(NAME viewer_sleep_watch COMMAND test_sleep_watch)

    add_executable(test_shadow_renderer tests/test_shadow_renderer.cpp)
    target_link_libraries(test_shadow_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_shadow_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_shadow_renderer)
    add_test(NAME viewer_shadow_renderer COMMAND test_shadow_renderer)
    set_tests_properties(viewer_shadow_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_distant_scene_renderer tests/test_distant_scene_renderer.cpp)
    target_link_libraries(test_distant_scene_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_distant_scene_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_distant_scene_renderer)
    add_test(NAME viewer_distant_scene_renderer COMMAND test_distant_scene_renderer)
    set_tests_properties(viewer_distant_scene_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_ground_chunk_renderer tests/test_ground_chunk_renderer.cpp)
    target_link_libraries(test_ground_chunk_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_ground_chunk_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_ground_chunk_renderer)
    add_test(NAME viewer_ground_chunk_renderer COMMAND test_ground_chunk_renderer)
    set_tests_properties(viewer_ground_chunk_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(benchmark_terrain_grass EXCLUDE_FROM_ALL tests/benchmark_terrain_grass.cpp)
    target_link_libraries(benchmark_terrain_grass PRIVATE viewer_renderer glfw)
    target_compile_definitions(benchmark_terrain_grass PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(benchmark_terrain_grass)

    add_executable(benchmark_water_terrain EXCLUDE_FROM_ALL tests/benchmark_water_terrain.cpp)
    target_link_libraries(benchmark_water_terrain PRIVATE viewer_renderer viewer_water glfw)
    target_compile_definitions(benchmark_water_terrain PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES)
    viewer_warnings(benchmark_water_terrain)

    add_executable(test_terrain_grass_renderer tests/test_terrain_grass_renderer.cpp)
    target_link_libraries(test_terrain_grass_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_terrain_grass_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_terrain_grass_renderer)
    add_test(NAME viewer_terrain_grass_renderer COMMAND test_terrain_grass_renderer)
    # Leave CPU time for Mesa's worker threads during the repeated terrain draws.
    set_tests_properties(viewer_terrain_grass_renderer PROPERTIES SKIP_RETURN_CODE 77 PROCESSORS 2)

    add_executable(test_presentation_renderer tests/test_presentation_renderer.cpp)
    target_link_libraries(test_presentation_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_presentation_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_presentation_renderer)
    add_test(NAME viewer_presentation_renderer COMMAND test_presentation_renderer)
    set_tests_properties(viewer_presentation_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_tunnel_vision_renderer tests/test_tunnel_vision_renderer.cpp)
    target_link_libraries(test_tunnel_vision_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_tunnel_vision_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_tunnel_vision_renderer)
    add_test(NAME viewer_tunnel_vision_renderer COMMAND test_tunnel_vision_renderer)
    set_tests_properties(viewer_tunnel_vision_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_actor_eyesight tests/test_actor_eyesight.cpp)
    target_link_libraries(test_actor_eyesight PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_actor_eyesight PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_actor_eyesight)
    add_test(NAME viewer_actor_eyesight COMMAND test_actor_eyesight)
    set_tests_properties(viewer_actor_eyesight PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_bird_eyesight_renderer tests/test_bird_eyesight_renderer.cpp)
    target_link_libraries(test_bird_eyesight_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_bird_eyesight_renderer PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_bird_eyesight_renderer)
    add_test(NAME viewer_bird_eyesight_renderer COMMAND test_bird_eyesight_renderer)
    set_tests_properties(viewer_bird_eyesight_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_atmosphere_renderer tests/test_atmosphere_renderer.cpp)
    target_link_libraries(test_atmosphere_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_atmosphere_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_atmosphere_renderer)
    add_test(NAME viewer_atmosphere_renderer COMMAND test_atmosphere_renderer)
    set_tests_properties(viewer_atmosphere_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_fence_renderer tests/test_fence_renderer.cpp)
    target_link_libraries(test_fence_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_fence_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_fence_renderer)
    add_test(NAME viewer_fence_renderer COMMAND test_fence_renderer)
    set_tests_properties(viewer_fence_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_building_renderer tests/test_building_renderer.cpp)
    target_link_libraries(test_building_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_building_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_building_renderer)
    add_test(NAME viewer_building_renderer COMMAND test_building_renderer)
    set_tests_properties(viewer_building_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_ambient_occlusion tests/test_ambient_occlusion.cpp)
    target_link_libraries(test_ambient_occlusion PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_ambient_occlusion PRIVATE GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_ambient_occlusion)
    add_test(NAME viewer_ambient_occlusion COMMAND test_ambient_occlusion)
    set_tests_properties(viewer_ambient_occlusion PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_sky_renderer tests/test_sky_renderer.cpp)
    target_link_libraries(test_sky_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_sky_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_sky_renderer)
    add_test(NAME viewer_sky_renderer COMMAND test_sky_renderer)
    set_tests_properties(viewer_sky_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_rain_renderer tests/test_rain_renderer.cpp)
    target_link_libraries(test_rain_renderer PRIVATE viewer_renderer glfw)
    target_compile_definitions(test_rain_renderer PRIVATE
        GLFW_INCLUDE_NONE GL_GLEXT_PROTOTYPES
        VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    viewer_warnings(test_rain_renderer)
    add_test(NAME viewer_rain_renderer COMMAND test_rain_renderer)
    set_tests_properties(viewer_rain_renderer PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(test_tree_layer tests/test_tree_layer.cpp)
    target_link_libraries(test_tree_layer PRIVATE viewer_trees OpenSSL::Crypto)
    target_include_directories(test_tree_layer SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    viewer_warnings(test_tree_layer)
    add_test(NAME viewer_tree_layer COMMAND test_tree_layer)

    add_executable(test_tree_visibility tests/test_tree_visibility.cpp)
    target_link_libraries(test_tree_visibility PRIVATE viewer_trees viewer_camera)
    viewer_warnings(test_tree_visibility)
    add_test(NAME viewer_tree_visibility COMMAND test_tree_visibility)

    add_executable(test_model_visibility tests/test_model_visibility.cpp)
    target_link_libraries(test_model_visibility PRIVATE viewer_visibility viewer_camera)
    viewer_warnings(test_model_visibility)
    add_test(NAME viewer_model_visibility COMMAND test_model_visibility)

    add_executable(test_tree_collision tests/test_tree_collision.cpp)
    target_link_libraries(test_tree_collision PRIVATE viewer_fps)
    viewer_warnings(test_tree_collision)
    add_test(NAME viewer_tree_collision COMMAND test_tree_collision)

    # Fake GL entry points exercise delayed query results without a display.
    add_executable(test_gpu_timer tests/test_gpu_timer.cpp src/gpu_timer.cpp)
    target_include_directories(test_gpu_timer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${OPENGL_INCLUDE_DIR}")
    target_compile_definitions(test_gpu_timer PRIVATE GL_GLEXT_PROTOTYPES)
    viewer_warnings(test_gpu_timer)
    add_test(NAME viewer_gpu_timer COMMAND test_gpu_timer)

    add_executable(test_frame_profile tests/test_frame_profile.cpp src/frame_profile.cpp)
    target_include_directories(test_frame_profile PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${OPENGL_INCLUDE_DIR}")
    target_compile_definitions(test_frame_profile PRIVATE GL_GLEXT_PROTOTYPES)
    viewer_warnings(test_frame_profile)
    add_test(NAME viewer_frame_profile COMMAND test_frame_profile)

    add_executable(test_model tests/test_model.cpp)
    target_link_libraries(test_model PRIVATE viewer_model)
    target_include_directories(test_model SYSTEM PRIVATE "${tinygltf_SOURCE_DIR}")
    add_dependencies(test_model viewer_test_asset)
    viewer_warnings(test_model)
    add_test(NAME viewer_model COMMAND test_model "${VIEWER_TEST_ASSET}")

    add_executable(test_camera tests/test_camera.cpp)
    target_link_libraries(test_camera PRIVATE viewer_camera)
    viewer_warnings(test_camera)
    add_test(NAME viewer_camera COMMAND test_camera)

    foreach(suite collision fps camera_rig player_noise player_lean player_vault player_traversal)
        add_executable(test_${suite} tests/test_${suite}.cpp)
        target_link_libraries(test_${suite} PRIVATE viewer_fps)
        viewer_warnings(test_${suite})
        add_test(NAME viewer_${suite} COMMAND test_${suite})
    endforeach()

    add_executable(test_fps_integration tests/test_fps_integration.cpp)
    target_link_libraries(test_fps_integration PRIVATE viewer_fps)
    viewer_warnings(test_fps_integration)
    add_dependencies(test_fps_integration viewer_test_asset)
    add_test(NAME viewer_fps_test_scene COMMAND test_fps_integration "${VIEWER_TEST_ASSET}")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/output/godollo.glb")
        add_test(NAME viewer_fps_godollo COMMAND test_fps_integration
            "${CMAKE_CURRENT_SOURCE_DIR}/output/godollo.glb")
        add_test(NAME viewer_door_walking_godollo COMMAND test_door_walking
            "${CMAKE_CURRENT_SOURCE_DIR}/output/godollo.glb")
    endif()

    # Keep test assertions active even when checking an optimized viewer build.
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(test_model PRIVATE -UNDEBUG)
        target_compile_options(test_model_visibility PRIVATE -UNDEBUG)
        target_compile_options(test_camera PRIVATE -UNDEBUG)
    endif()
endif()

if(GD_MULTIPLAYER)
    add_subdirectory(multiplayer)
endif()

if(GD_THINLTO OR GD_PGO_GENERATE OR GD_PGO_PROFILE)
    gd_enable_release_optimizations("${CMAKE_CURRENT_SOURCE_DIR}")
    if(GD_MULTIPLAYER)
        gd_enable_release_optimizations("${CMAKE_CURRENT_SOURCE_DIR}/multiplayer")
    endif()
endif()
