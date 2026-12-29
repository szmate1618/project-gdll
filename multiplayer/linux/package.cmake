cmake_minimum_required(VERSION 3.20)
if(NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Package the Linux client on Linux")
endif()
get_filename_component(source_root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
if(NOT DEFINED BUILD_DIR)
    set(BUILD_DIR "${source_root}/build")
endif()
get_filename_component(BUILD_DIR "${BUILD_DIR}" ABSOLUTE)
set(client "${BUILD_DIR}/multiplayer/godollo_client")
set(handler "${BUILD_DIR}/multiplayer/GodolloCrashReporter")
if(NOT EXISTS "${client}")
    message(FATAL_ERROR "Build godollo_client and viewer_test_asset first")
endif()

# Resolve the pinned replay libraries explicitly. The host can have a much
# larger FFmpeg build installed with identical sonames.
load_cache("${BUILD_DIR}" READ_WITH_PREFIX dependency_ GD_REPLAY_RUNTIME_DIR)
set(replay "${dependency_GD_REPLAY_RUNTIME_DIR}")
set(replay_files "${replay}/lib/libavformat.so.61" "${replay}/lib/libavcodec.so.61" "${replay}/lib/libavutil.so.59")
file(GET_RUNTIME_DEPENDENCIES EXECUTABLES "${client}" "${handler}" LIBRARIES ${replay_files}
    RESOLVED_DEPENDENCIES_VAR libraries UNRESOLVED_DEPENDENCIES_VAR missing
    PRE_EXCLUDE_REGEXES "^libav(codec|util|format)\\.so" "^ld-linux" "^lib(c|m|dl|rt|pthread|resolv|util|anl)\\.so"
        "^lib(stdc\\+\\+|gcc_s)\\.so"
        "^lib(GL|GLX|GLdispatch|OpenGL|EGL|GLESv[12])\\.so")
if(missing)
    message(FATAL_ERROR "Unresolved client libraries: ${missing}")
endif()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef suffix)
set(staging "${BUILD_DIR}/linux-client-${suffix}")
set(package "${staging}/godollo-client-linux-x86_64")
file(MAKE_DIRECTORY "${package}/assets" "${package}/multiplayer/client" "${package}/lib" "${package}/licenses")
file(COPY "${client}" "${handler}" DESTINATION "${package}")
file(COPY "${BUILD_DIR}/multiplayer/crashpad-notices.txt" DESTINATION "${package}/licenses")
file(COPY ${replay_files} DESTINATION "${package}/lib")
file(COPY "${replay}/licenses/" DESTINATION "${package}/licenses")
file(COPY "${source_root}/shaders" "${source_root}/ui" "${source_root}/storage" "${source_root}/vehicles" "${source_root}/credits" DESTINATION "${package}")
configure_file("${source_root}/credits/assets/IBM_PLEX_OFL.txt" "${package}/licenses/IBM-Plex.txt" COPYONLY)
file(COPY "${source_root}/inventory.toml" "${source_root}/doors.toml" "${source_root}/skills.toml" "${source_root}/skills" DESTINATION "${package}")
if(NOT EXISTS "${source_root}/data/assets/game-icons/hud/health.png" OR
   NOT EXISTS "${source_root}/data/assets/game-icons/hud/dead-head.png" OR
   NOT EXISTS "${source_root}/data/assets/game-icons/character-faces/clown.png")
    message(FATAL_ERROR "Run tools/prepare_hud_icons.py before packaging icons and character faces")
endif()
file(COPY "${source_root}/data/assets/game-icons/hud" "${source_root}/data/assets/game-icons/character-faces" "${source_root}/data/assets/game-icons/license.txt"
    DESTINATION "${package}/data/assets/game-icons")
file(COPY "${source_root}/gui/hud-icons.json" "${source_root}/gui/character-faces.json" "${source_root}/gui/README.md" DESTINATION "${package}/gui")
file(COPY "${source_root}/scenarios/campaign/mariabesnyo/scenario.toml"
    DESTINATION "${package}/scenarios/campaign/mariabesnyo")
file(COPY "${source_root}/scenarios/campaign/mariabesnyo/density"
    DESTINATION "${package}/scenarios/campaign/mariabesnyo" FILES_MATCHING PATTERN "*.png")
file(COPY "${source_root}/assets/test.glb" "${source_root}/assets/test.navmesh"
    DESTINATION "${package}/assets")
foreach(weapon pistol submachine_gun shotgun sniper he_grenade molotov stake)
    file(COPY "${BUILD_DIR}/assets/weapons/${weapon}.glb" DESTINATION "${package}/assets/weapons")
endforeach()
file(COPY "${source_root}/assets/weapons/README.md" DESTINATION "${package}/assets/weapons")
file(COPY "${BUILD_DIR}/assets/crafting/grip_hand.glb" DESTINATION "${package}/assets/crafting")
file(COPY "${source_root}/assets/crafting/grip_hand/README.md" "${source_root}/assets/crafting/grip_hand/LICENSE.txt"
    DESTINATION "${package}/assets/crafting/grip_hand")
file(COPY "${source_root}/assets/pigeon/flock.json" DESTINATION "${package}/assets/pigeon")
file(COPY "${source_root}/assets/player/locomotion.json" "${source_root}/assets/player/seats.json"
    "${source_root}/assets/player/README.md" DESTINATION "${package}/assets/player")
file(COPY "${source_root}/assets/terrain" DESTINATION "${package}/assets")
file(COPY "${BUILD_DIR}/audio/" DESTINATION "${package}/assets/audio")
file(COPY "${source_root}/multiplayer/client/players.vert" "${source_root}/multiplayer/client/players.frag"
    "${source_root}/multiplayer/client/character_fabric.glsl"
    "${source_root}/multiplayer/client/character_creation.vert" "${source_root}/multiplayer/client/character_creation.frag"
    DESTINATION "${package}/multiplayer/client")
file(COPY "${CMAKE_CURRENT_LIST_DIR}/run-client.sh" DESTINATION "${package}"
    FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
configure_file("${CMAKE_CURRENT_LIST_DIR}/README.md" "${package}/README.md" COPYONLY)
configure_file("${source_root}/docs/REPLAY.md" "${package}/REPLAY.md" COPYONLY)

foreach(library IN LISTS libraries)
    file(COPY "${library}" DESTINATION "${package}/lib" FOLLOW_SYMLINK_CHAIN)
    get_filename_component(real_library "${library}" REALPATH)
    if(real_library MATCHES "/libopenal[.]")
        # This is the pinned build-tree OpenAL, not a Debian-owned library.
        continue()
    endif()
    execute_process(COMMAND dpkg-query -S "${real_library}" RESULT_VARIABLE result
        OUTPUT_VARIABLE owner ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT result EQUAL 0)
        execute_process(COMMAND dpkg-query -S "${library}" RESULT_VARIABLE result
            OUTPUT_VARIABLE owner ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Cannot locate Debian copyright for ${library}")
    endif()
    string(REGEX MATCH "^[^:\n]+" owner "${owner}")
    configure_file("/usr/share/doc/${owner}/copyright" "${package}/licenses/${owner}.txt" COPYONLY)
endforeach()

file(COPY "${source_root}/credits/software/nlohmann-json.txt" "${source_root}/credits/software/stb.txt"
    "${source_root}/credits/software/pl_mpeg.txt"
    "${source_root}/credits/software/zstd.txt"
    "${source_root}/credits/software/recastnavigation.txt"
    DESTINATION "${package}/licenses")
load_cache("${BUILD_DIR}" READ_WITH_PREFIX dependency_ KTX-Software_SOURCE_DIR)
file(COPY "${dependency_KTX-Software_SOURCE_DIR}/LICENSE.md" "${dependency_KTX-Software_SOURCE_DIR}/LICENSES"
    DESTINATION "${package}/licenses/KTX-Software")

set(projects GameNetworkingSockets GLFW glm box3d tinygltf tomlplusplus OpenAL RmlUi Opus)
set(license_names LICENSE LICENSE.md copying.txt LICENSE LICENSE LICENSE COPYING LICENSE.txt COPYING)
foreach(project IN LISTS projects)
    load_cache("${BUILD_DIR}" READ_WITH_PREFIX dependency_ "${project}_SOURCE_DIR")
endforeach()
configure_file("${dependency_OpenAL_SOURCE_DIR}/LICENSE-pffft" "${package}/licenses/OpenAL-pffft.txt" COPYONLY)
configure_file("${dependency_OpenAL_SOURCE_DIR}/fmt-11.1.1/LICENSE" "${package}/licenses/OpenAL-fmt.txt" COPYONLY)
foreach(project license IN ZIP_LISTS projects license_names)
    configure_file("${dependency_${project}_SOURCE_DIR}/${license}" "${package}/licenses/${project}.txt" COPYONLY)
endforeach()
configure_file("${dependency_RmlUi_SOURCE_DIR}/Include/RmlUi/Core/Containers/LICENSE.txt"
    "${package}/licenses/RmlUi-containers.txt" COPYONLY)
load_cache("${BUILD_DIR}" READ_WITH_PREFIX dependency_ freetype_SOURCE_DIR)
if(dependency_freetype_SOURCE_DIR)
    configure_file("${dependency_freetype_SOURCE_DIR}/docs/FTL.TXT" "${package}/licenses/FreeType.txt" COPYONLY)
    configure_file("${dependency_freetype_SOURCE_DIR}/LICENSE.TXT" "${package}/licenses/FreeType-licenses.txt" COPYONLY)
endif()
if(NOT DEFINED PROTOBUF_LICENSE)
    set(PROTOBUF_LICENSE "/usr/share/doc/libprotobuf-dev/copyright")
endif()
configure_file("${PROTOBUF_LICENSE}" "${package}/licenses/Protobuf.txt" COPYONLY)

set(archive "${BUILD_DIR}/godollo-client-linux-x86_64.tar.gz")
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar czf "${staging}/client.tar.gz" --format=gnutar
    godollo-client-linux-x86_64 WORKING_DIRECTORY "${staging}" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Cannot create Linux client archive; staging is in ${staging}")
endif()
file(RENAME "${staging}/client.tar.gz" "${archive}")
file(REMOVE_RECURSE "${staging}")
message(STATUS "Linux client package: ${archive}")
