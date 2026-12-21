# Use the same Zstandard implementation for maps and KTX2 mip levels.
find_package(zstd CONFIG QUIET)
if(TARGET zstd::libzstd_static)
    set(GD_ZSTD zstd::libzstd_static)
else()
    set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
    set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(ZSTD_BUILD_STATIC ON CACHE BOOL "" FORCE)
    FetchContent_Declare(gd_zstd
        URL https://codeload.github.com/facebook/zstd/tar.gz/refs/tags/v1.5.7
        URL_HASH SHA256=37d7284556b20954e56e1ca85b80226768902e2edabd3b649e9e72c0c9012ee3
        DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives" DOWNLOAD_NAME zstd-1.5.7.tar.gz
        SOURCE_SUBDIR build/cmake)
    FetchContent_MakeAvailable(gd_zstd)
    set(GD_ZSTD libzstd_static)
endif()

if(NOT GD_VIEWER)
    return()
endif()

FetchContent_Declare(gd_ktx
    URL https://codeload.github.com/KhronosGroup/KTX-Software/tar.gz/refs/tags/v4.4.2
    URL_HASH SHA256=9412cb45045a503005acd47d98f9e8b47154634a50b4df21e17a1dfa8971d323
    DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives" DOWNLOAD_NAME ktx-4.4.2.tar.gz
    SOURCE_SUBDIR no-auto-build)
FetchContent_Declare(gd_stb
    URL https://codeload.github.com/nothings/stb/tar.gz/21866938dc8288aec83f31bb02e655a0d3847cd7
    URL_HASH SHA256=53acae7521c3456309e5ca44a738819040e2c458b1a8e808d2950abbea5e146c
    DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives" DOWNLOAD_NAME stb-21866938.tar.gz)
FetchContent_MakeAvailable(gd_ktx gd_stb)
function(add_ktx_libraries)
    set(BUILD_SHARED_LIBS OFF)
    # This is a release archive. Do not have the KTX writer infer its
    # version from tags in the surrounding game checkout.
    set(KTX_GIT_VERSION_FULL v4.4.2)
    foreach(feature TESTS TOOLS VK_UPLOAD GL_UPLOAD ETC_UNPACK)
        set(KTX_FEATURE_${feature} OFF CACHE BOOL "" FORCE)
    endforeach()
    add_subdirectory("${gd_ktx_SOURCE_DIR}" "${gd_ktx_BINARY_DIR}" EXCLUDE_FROM_ALL)
    foreach(lib ktx_read ktx)
        get_target_property(files ${lib} SOURCES)
        list(FILTER files EXCLUDE REGEX "basisu/zstd/zstd[.]c$")
        set_property(TARGET ${lib} PROPERTY SOURCES "${files}")
        target_link_libraries(${lib} PRIVATE ${GD_ZSTD})
    endforeach()
endfunction()
add_ktx_libraries()
