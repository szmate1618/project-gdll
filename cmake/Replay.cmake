# The same reduced FFmpeg build serves both game clients. Headless targets
# don't link or load it. The libraries stay replaceable in the packages.
set(GD_REPLAY_LIBRARIES "" CACHE PATH "Optional prebuilt replay SDK from tools/build_replay_libraries.py")
if(GD_REPLAY_LIBRARIES)
    set(replay_libs "${GD_REPLAY_LIBRARIES}")
else()
    set(replay_libs "${CMAKE_BINARY_DIR}/replay-libs")
endif()
set(GD_REPLAY_RUNTIME_DIR "${replay_libs}" CACHE INTERNAL "Replay directory for application packaging")
set(replay_components avformat-61 avcodec-61 avutil-59)
add_library(replay_av INTERFACE)
target_include_directories(replay_av SYSTEM INTERFACE "${replay_libs}/include")
if(WIN32)
    foreach(component IN LISTS replay_components)
        set(dll "${replay_libs}/bin/${component}.dll")
        if(NOT EXISTS "${dll}")
            message(FATAL_ERROR "Missing ${dll}. Prepare the Windows replay SDK as described in docs/REPLAY.md.")
        endif()
        set(implib "${CMAKE_BINARY_DIR}/${component}.lib")
        execute_process(COMMAND "${CMAKE_AR}" /NOLOGO /MACHINE:X64 "/DEF:${replay_libs}/${component}.def"
            "/NAME:${component}.dll" "/OUT:${implib}" COMMAND_ERROR_IS_FATAL ANY)
        target_link_libraries(replay_av INTERFACE "${implib}")
        list(APPEND replay_dlls "${dll}")
    endforeach()
else()
    # On a clean configure the libraries don't exist yet. Give CMake their
    # SONAMEs so it links the versioned files instead of looking for -lavcodec
    # and other unversioned system development libraries.
    foreach(component IN LISTS replay_components)
        string(REPLACE "-" ".so." soname "${component}")
        set(library "${replay_libs}/lib/lib${soname}")
        list(APPEND replay_shared "${library}")
        add_library(replay_${component} SHARED IMPORTED)
        set_target_properties(replay_${component} PROPERTIES
            IMPORTED_LOCATION "${library}" IMPORTED_SONAME "lib${soname}")
        target_link_libraries(replay_av INTERFACE replay_${component})
    endforeach()
    if(NOT GD_REPLAY_LIBRARIES)
        set(replay_sources "${CMAKE_BINARY_DIR}/replay-sources.zip")
        if(FETCHCONTENT_FULLY_DISCONNECTED)
            set(replay_download_mode --offline)
        endif()
        add_custom_command(OUTPUT ${replay_shared} "${replay_sources}"
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/build_replay_libraries.py"
                --target linux --output "${replay_libs}" --sources "${replay_sources}" ${replay_download_mode}
            DEPENDS "${PROJECT_SOURCE_DIR}/tools/build_replay_libraries.py"
            COMMENT "Building shared FFmpeg replay libraries" VERBATIM)
        add_custom_target(replay_runtime DEPENDS ${replay_shared} "${replay_sources}")
        add_dependencies(replay_av replay_runtime)
    endif()
endif()

function(replay_client target)
    target_link_libraries(${target} PRIVATE viewer_replay)
    if(WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${replay_dlls} "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    else()
        # Prefer the same relative runtime when unpacked outside the build tree.
        set_property(TARGET ${target} APPEND PROPERTY BUILD_RPATH "$ORIGIN/lib;$ORIGIN/../lib")
    endif()
endfunction()
