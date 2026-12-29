# Crashpad's CMake port. Pin its nested git modules too for offline builds.
function(gd_crashpad_source name repo revision sha)
    FetchContent_Declare(${name}
        URL "https://codeload.github.com/getsentry/${repo}/tar.gz/${revision}"
        URL_HASH "SHA256=${sha}" DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives"
        DOWNLOAD_NAME "${repo}-${revision}.tar.gz"
        SOURCE_SUBDIR populate_only ${ARGN})
    FetchContent_MakeAvailable(${name})
    set(${name}_SOURCE_DIR "${${name}_SOURCE_DIR}" PARENT_SCOPE)
endfunction()

gd_crashpad_source(gd_crashpad crashpad b4466c079d6031223049b12f481d9d32c467c235
    bf3bf6ca3a9f0b320059ec5ac056605ca83712122d3624f8cf2fbad44d17bc67)
set(cp_vendor "${gd_crashpad_SOURCE_DIR}/third_party")
if(NOT FETCHCONTENT_SOURCE_DIR_GD_CRASHPAD)
    gd_crashpad_source(gd_mini_chromium mini_chromium b63612540f3567dd1109c08e83105c5dbe46c58d
        3b26401d626462ded20ea221a20a68edde0a566c76f37c8f1e90fa8bc7a4c27d
        SOURCE_DIR "${cp_vendor}/mini_chromium/mini_chromium")
    gd_crashpad_source(gd_lss chromium-linux-syscall-support 9719c1e1e676814c456b55f5f070eabad6709d31
        a858367f0de0fd22a22172c562d750c29edb43f586cb6ff94be1941b77656bf3
        SOURCE_DIR "${cp_vendor}/lss/lss")
    gd_crashpad_source(gd_chromium_zlib chromium-zlib fef58692c1d7bec94c4ed3d030a45a1832a9615d
        d49b88d645b17ccbad19406f95cd495527784b104b8fba1347a2475b08346224
        SOURCE_DIR "${cp_vendor}/zlib/zlib")
endif()
add_subdirectory("${gd_crashpad_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/crashpad" EXCLUDE_FROM_ALL)
set_target_properties(crashpad_handler PROPERTIES OUTPUT_NAME GodolloCrashReporter
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
add_dependencies(godollo_client crashpad_handler)

set(crashpad_notices "${CMAKE_CURRENT_BINARY_DIR}/crashpad-notices.txt")
file(WRITE "${crashpad_notices}" "Crashpad (https://github.com/getsentry/crashpad) and dependencies\n")
foreach(component . third_party/mini_chromium/mini_chromium third_party/mini_chromium/mini_chromium/base/third_party/icu
        third_party/lss/lss third_party/mpack third_party/getopt third_party/cpp-httplib/cpp-httplib third_party/zlib/zlib)
    file(READ "${gd_crashpad_SOURCE_DIR}/${component}/LICENSE" license)
    file(APPEND "${crashpad_notices}" "\n${component}\n\n${license}\n")
endforeach()
