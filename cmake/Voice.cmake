# Voice codecs are client-only; headless servers relay bounded opaque packets.
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
function(gd_add_opus)
    set(BUILD_TESTING OFF)
    set(BUILD_SHARED_LIBS OFF)
    FetchContent_Declare(opus
        URL https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz
        URL_HASH SHA256=65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1
        DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_archives"
        DOWNLOAD_NAME opus-1.5.2.tar.gz)
    FetchContent_MakeAvailable(opus)
endfunction()
gd_add_opus()
add_library(multiplayer_voice_codec STATIC voice_codec.cpp)
target_include_directories(multiplayer_voice_codec PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(multiplayer_voice_codec PRIVATE Opus::opus)
viewer_warnings(multiplayer_voice_codec)
add_library(multiplayer_voice STATIC client/voice.cpp)
target_link_libraries(multiplayer_voice PUBLIC multiplayer_voice_codec PRIVATE OpenAL::OpenAL)
viewer_warnings(multiplayer_voice)
