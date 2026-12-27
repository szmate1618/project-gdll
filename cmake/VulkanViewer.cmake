# Only the standalone viewer needs these dependencies. OpenGL remains the
# default even in a build that has both renderers.
find_package(Vulkan REQUIRED)
if(NOT Vulkan_GLSLANG_VALIDATOR_EXECUTABLE)
    find_program(Vulkan_GLSLANG_VALIDATOR_EXECUTABLE glslangValidator REQUIRED)
endif()
set(vk_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/shaders/vulkan")
set(vk_sources "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vulkan")
set(vk_binaries)
foreach(shader scene.vert scene.frag shadow.vert shadow.frag receiver.vert sky.vert sky.frag)
    set(source "${shader}")
    set(defines)
    if(shader STREQUAL "shadow.vert")
        set(source scene.vert)
        set(defines -DSHADOW=1)
    endif()
    set(binary "${vk_shader_dir}/${shader}.spv")
    add_custom_command(OUTPUT "${binary}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${vk_shader_dir}"
        COMMAND "${Vulkan_GLSLANG_VALIDATOR_EXECUTABLE}" -V --target-env vulkan1.2
                "-I${vk_sources}" ${defines} "${vk_sources}/${source}" -o "${binary}"
        DEPENDS "${vk_sources}/${source}" "${vk_sources}/frame.glsl"
        VERBATIM)
    list(APPEND vk_binaries "${binary}")
endforeach()
add_library(viewer_vulkan STATIC src/vulkan/renderer.cpp src/vulkan/device.cpp src/vulkan/scene.cpp ${vk_binaries})
target_compile_definitions(viewer_vulkan PRIVATE GLFW_INCLUDE_NONE VIEWER_VK_SHADER_DIR="${vk_shader_dir}"
    VIEWER_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/shaders")
target_link_libraries(viewer_vulkan PUBLIC viewer_forests viewer_camera
    PRIVATE viewer_ground_textures viewer_sun_lighting glfw Vulkan::Vulkan)
viewer_warnings(viewer_vulkan)

target_sources(godollo_viewer PRIVATE src/vulkan/viewer.cpp)
target_compile_definitions(godollo_viewer PRIVATE GD_VULKAN=1)
target_link_libraries(godollo_viewer PRIVATE viewer_vulkan)

if(BUILD_TESTING)
    add_executable(test_vulkan_viewer tests/test_vulkan_viewer.cpp)
    target_compile_definitions(test_vulkan_viewer PRIVATE GLFW_INCLUDE_NONE)
    target_link_libraries(test_vulkan_viewer PRIVATE viewer_vulkan glfw)
    viewer_warnings(test_vulkan_viewer)
    add_test(NAME viewer_vulkan COMMAND test_vulkan_viewer)
    set_tests_properties(viewer_vulkan PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
endif()
