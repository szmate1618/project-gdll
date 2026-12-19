if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "GD_THINLTO requires Linux and Clang. Configure a separate build directory with -DCMAKE_CXX_COMPILER=clang++.")
endif()

# Check the actual linker and cache option before fetching any dependencies.
include(CheckCXXSourceCompiles)
include(CMakePushCheckState)
set(gd_thinlto_cache "${CMAKE_BINARY_DIR}/thinlto-cache")
set(gd_thinlto_link_options -fuse-ld=gold "-Wl,-plugin-opt,cache-dir=${gd_thinlto_cache}")
cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_FLAGS "-flto=thin")
set(CMAKE_REQUIRED_LINK_OPTIONS ${gd_thinlto_link_options})
check_cxx_source_compiles("int main() { return 0; }" GD_HAS_CACHED_THINLTO)
cmake_pop_check_state()
if(NOT GD_HAS_CACHED_THINLTO OR NOT CMAKE_CXX_COMPILER_AR OR NOT CMAKE_CXX_COMPILER_RANLIB)
    message(FATAL_ERROR "GD_THINLTO needs GNU gold, the matching Clang LLVMgold plugin, llvm-ar and llvm-ranlib.")
endif()

# Only visit targets declared directly in the project directories. FetchContent
# dependencies have their own directories and retain their native build flags.
function(gd_enable_thinlto directory)
    get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(kind "${target}" TYPE)
        if(kind STREQUAL "STATIC_LIBRARY" OR kind STREQUAL "EXECUTABLE")
            # CMake selects Clang's -flto=thin and its LLVM archive tools.
            set_property(TARGET "${target}" PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
        endif()
        if(kind STREQUAL "EXECUTABLE")
            target_link_options("${target}" PRIVATE "$<$<CONFIG:Release>:${gd_thinlto_link_options}>")
        endif()
    endforeach()
endfunction()
