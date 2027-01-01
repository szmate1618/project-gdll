#include "renderer.hpp"
#include "building_appearance.hpp"
#include "building_vertex_buffer.hpp"
#include "scene_upload_memory.hpp"
#include "door_layer.hpp"
#include "physics_world.hpp"
#include "window_fixture.hpp"
#include "collision_world.hpp"
#include "window_layer.hpp"
#include "window_quads.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int width = 640, height = 480;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void card(viewer::Model& model, glm::vec3 center, glm::vec2 size, int material, float detail = 0) {
    viewer::Primitive primitive;
    primitive.material = material;
    for (const auto corner : std::array<glm::vec2, 4>{{{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}}) {
        viewer::Vertex vertex;
        vertex.position = center + glm::vec3(corner * size * .5f, 0);
        vertex.normal = {0, 0, 1};
        primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0, 1, 2, 0, 2, 3};
    model.draws.push_back({model.primitives.size(), glm::mat4(1), "facade", detail});
    model.primitives.push_back(primitive);
}

glm::vec3 pixel(const viewer::Camera& camera, glm::vec3 point) {
    const auto clip = camera.projection(static_cast<float>(width) / height) * camera.view() * glm::vec4(point, 1);
    const auto ndc = glm::vec3(clip) / clip.w;
    require(std::abs(ndc.x) < .9f && std::abs(ndc.y) < .9f, "Facade sample must be inside the camera frustum");
    std::array<unsigned char, 3> rgb{};
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(static_cast<int>((ndc.x + 1) * width * .5f),
                 static_cast<int>((ndc.y + 1) * height * .5f), 1, 1, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    return {rgb[0], rgb[1], rgb[2]};
}

void check(float distance, int zooms, bool detailVisible, bool culling) {
    viewer::Model model;
    viewer::Material wall, door, window;
    wall.unlit = door.unlit = window.unlit = true; // Isolate alpha/LoD from lighting.
    door.baseColor = {112.0f / 255, 65.0f / 255, 32.0f / 255, 1};
    window.baseColor = {86.0f / 255, 156.0f / 255, 210.0f / 255, .4f};
    window.alphaMode = "BLEND";
    model.materials = {wall, door, window};
    // Separate these stacked LoD cards beyond depth quantization at long range.
    // Flush panels in real openings are checked separately below.
    const float panelZ = -distance + distance * .001f;
    card(model, {0, 3, -distance}, {10, 6}, 0);
    card(model, {2, 3, panelZ}, {1, 2.1f}, 1, 120);
    card(model, {-2, 3, panelZ}, {1.2f, 1.2f}, 2, 120);
    // Outside both scope frustums, but within the scope's detail range.
    card(model, {100, 3, -distance}, {1, 2}, 1, 120);

    viewer::Camera camera;
    camera.setPosition({0, 3, 0});
    camera.look(0, 200); // Default pitch is -20°, normal mode uses .1°/pixel.
    for (int i = 0; i < zooms; ++i) camera.cycleViewMode();
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setFlashlight(false);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setSceneCulling(culling);
    renderer.resize(width, height);
    renderer.render(camera);
    const auto doorPixel = pixel(camera, {2, 3, panelZ});
    const auto windowPixel = pixel(camera, {-2, 3, panelZ});
    // glTF color factors are linear; the shader encodes RGB as sRGB before the
    // existing framebuffer alpha blend. These are independently rounded values.
    const auto expectedDoor = detailVisible ? glm::vec3(177, 138, 99) : glm::vec3(255);
    const auto expectedWindow = detailVisible ? glm::vec3(216, 235, 247) : glm::vec3(255);
    if (glm::length(doorPixel - expectedDoor) >= 3 || glm::length(windowPixel - expectedWindow) >= 3)
        std::cerr << "distance=" << distance << " zoom=" << zooms << " culling=" << culling
                  << " door=" << doorPixel.r << ',' << doorPixel.g << ',' << doorPixel.b
                  << " window=" << windowPixel.r << ',' << windowPixel.g << ',' << windowPixel.b << '\n';
    require(glm::length(doorPixel - expectedDoor) < 3, "Brown door must follow near/scope LoD selection");
    require(glm::length(windowPixel - expectedWindow) < 3, "Window must blend at 40% opacity and follow LoD selection");
    if (culling) require(renderer.sceneStats().visible == (detailVisible ? 3u : 1u),
                         "Scope frustum must still reject the off-screen door");
    GLboolean depthWrite = GL_FALSE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    require(depthWrite == GL_TRUE, "Window pass must restore depth writes");
    viewer::Renderer::checkErrors("building facade regression");
}

void checkOpenings(float distance, int zooms, bool near, bool culling) {
    viewer::Model model;
    viewer::Material wall, door, glass, background;
    wall.unlit = door.unlit = glass.unlit = background.unlit = true;
    door.baseColor = {112.0f / 255, 65.0f / 255, 32.0f / 255, 1};
    glass.baseColor = {86.0f / 255, 156.0f / 255, 210.0f / 255, .4f};
    glass.alphaMode = "BLEND";
    background.baseColor = {0, 1, 0, 1};
    model.materials = {wall, door, glass, background};
    card(model, {0, 3, -distance}, {10, 6}, 0, 120);
    model.draws.back().lowDetail = true;
    // Masonry around two rectangular openings, at exactly the panel plane.
    card(model, {-3.8f, 3, -distance}, {2.4f, 6}, 0, 120);
    card(model, {.05f, 3, -distance}, {2.9f, 6}, 0, 120);
    card(model, {3.75f, 3, -distance}, {2.5f, 6}, 0, 120);
    card(model, {-2, 4.8f, -distance}, {1.2f, 2.4f}, 0, 120);
    card(model, {-2, 1.2f, -distance}, {1.2f, 2.4f}, 0, 120);
    card(model, {2, 5.025f, -distance}, {1, 1.95f}, 0, 120);
    card(model, {2, .975f, -distance}, {1, 1.95f}, 0, 120);
    card(model, {2, 3, -distance}, {1, 2.1f}, 1, 120);
    card(model, {-2, 3, -distance}, {1.2f, 1.2f}, 2, 120);
    for (auto& draw : model.draws) draw.detailGroup = "cutout-building";
    // The green surface must be visible through the real glass opening, never
    // through the opaque door, and hidden by the original wall at lower LoD.
    card(model, {0, 3, -distance - 2}, {10, 6}, 3);
    viewer::Camera camera;
    camera.setPosition({0, 3, 0});
    camera.look(0, 200);
    for (int i = 0; i < zooms; ++i) camera.cycleViewMode();
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setFlashlight(false);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setSceneCulling(culling);
    renderer.resize(width, height);
    renderer.render(camera);
    const auto expectedGlass = near ? glm::vec3(63, 235, 94) : glm::vec3(255);
    const auto expectedDoor = near ? glm::vec3(177, 138, 99) : glm::vec3(255);
    require(glm::length(pixel(camera, {-2, 3, -distance}) - expectedGlass) < 3,
            "Glass must reveal the surface behind its opening, with no low-detail wall behind it");
    require(glm::length(pixel(camera, {2, 3, -distance}) - expectedDoor) < 3,
            "Flush door must replace masonry in its opening and stay opaque");
    require(renderer.sceneStats().visible == (near ? 10u : 2u),
            "Exactly one wall alternative must render, with or without frustum culling");
    viewer::Renderer::checkErrors("cutout building regression");
}

void checkDoubleSidedSurfaces() {
    viewer::Model model;
    viewer::Material door, glass, roof, background;
    for (auto* surface : {&door, &glass, &roof, &background}) {
        surface->unlit = true;
        surface->doubleSided = true;
    }
    door.baseColor = {112.0f / 255, 65.0f / 255, 32.0f / 255, 1};
    glass.baseColor = {86.0f / 255, 156.0f / 255, 210.0f / 255, .4f};
    glass.alphaMode = "BLEND";
    roof.baseColor = {132.0f / 255, 78.0f / 255, 62.0f / 255, 1};
    background.baseColor = {0, 1, 0, 1};
    model.materials = {door, glass, roof, background};
    card(model, {-3, 3, -20}, {2, 2}, 0);
    card(model, {0, 3, -20}, {2, 2}, 1);
    card(model, {3, 3, -20}, {2, 2}, 2);
    card(model, {0, 3, -18}, {12, 6}, 3);
    viewer::Camera camera;
    camera.setPosition({0, 3, -40});
    camera.look(1800, 200); // View the back of the outward-facing cards.
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setFlashlight(false); // Check the material's own sRGB color.
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    renderer.render(camera);
    require(glm::length(pixel(camera, {-3, 3, -20}) - glm::vec3(177, 138, 99)) < 3,
            "Door back face must remain opaque and visible");
    require(glm::length(pixel(camera, {0, 3, -20}) - glm::vec3(63, 235, 94)) < 3,
            "Glass back face must remain visible at 40% opacity");
    require(glm::length(pixel(camera, {3, 3, -20}) - glm::vec3(190, 150, 135)) < 3,
            "Roof back face must remain visible");
    viewer::Renderer::checkErrors("double-sided building surfaces");
}

void checkVertexAlphaCutoff() {
    viewer::Model model;
    viewer::Material wall, mask;
    wall.unlit = mask.unlit = true;
    wall.baseColor = {0, 0, 1, 1};
    mask.baseColor = {1, 0, 0, 1};
    mask.alphaMode = "MASK";
    mask.alphaCutoff = .501f;
    model.materials = {wall, mask};
    card(model, {0, 3, -21}, {12, 6}, 0);
    // Both alpha values round to the same byte but straddle the cutoff.
    viewer::Primitive panels;
    panels.material = 1;
    for (std::uint32_t i = 0; i < 64; ++i) {
        const float x = -4.f + i * .125f;
        const glm::vec4 color(1, 1, 1, x < 0 ? .5002f : .5015f);
        for (float y : {2.f, 4.f})
            for (float edge : {x, x + .125f})
                panels.vertices.push_back({{edge, y, -20}, {0, 0, 1}, {}, color});
        for (auto corner : {0, 1, 2, 1, 3, 2}) panels.indices.push_back(4 * i + corner);
    }
    model.draws.push_back({model.primitives.size(), glm::mat4(1), "panels"});
    model.primitives.push_back(std::move(panels));
    viewer::Camera camera;
    camera.setPosition({0, 3, 0});
    camera.look(0, 200);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    renderer.render(camera);
    require(pixel(camera, {-2, 3, -20}).b > 250 && pixel(camera, {2, 3, -20}).r > 250,
            "Vertex colors must preserve sub-byte differences across a mask cutoff");
    viewer::Renderer::checkErrors("vertex alpha cutoff");
}

void checkMaterialTexturesBetweenFrames() {
    auto texturedCard = [](std::array<std::uint8_t, 4> rgba) {
        viewer::Model model;
        viewer::Material surface;
        surface.unlit = true;
        surface.baseColorTexture = 0;
        model.materials.push_back(surface);
        model.images.push_back({1, 1, {rgba.begin(), rgba.end()}});
        model.textures.push_back({0});
        card(model, {0, 3, -20}, {10, 6}, 0);
        return model;
    };
    const auto red = texturedCard({255, 0, 0, 255});
    const auto green = texturedCard({0, 255, 0, 255});
    viewer::Renderer first(red, VIEWER_SHADER_DIR), second(green, VIEWER_SHADER_DIR);
    for (auto* renderer : {&first, &second}) {
        renderer->setShadows(false);
        renderer->setHaze(false);
        renderer->setGroundFog(false);
        renderer->resize(width, height);
    }
    viewer::Camera camera;
    camera.setPosition({0, 3, 0});
    camera.look(0, 200);
    first.render(camera);
    require(glm::length(pixel(camera, {0, 3, -20}) - glm::vec3(255, 0, 0)) < 3,
            "First renderer must sample its own red texture");
    second.render(camera);
    require(glm::length(pixel(camera, {0, 3, -20}) - glm::vec3(0, 255, 0)) < 3,
            "Second renderer must sample its own green texture");
    // Another renderer may leave a different unit-0 binding between frames.
    first.render(camera);
    require(glm::length(pixel(camera, {0, 3, -20}) - glm::vec3(255, 0, 0)) < 3,
            "Repeating an unchanged material must restore its texture after another renderer");
    viewer::Renderer::checkErrors("material textures between frames");
}

void checkGlassOnlyLighting() {
    viewer::Model model;
    viewer::Material glass;
    glass.baseColor = {.25f, .25f, .25f, .5f};
    glass.alphaMode = "BLEND";
    model.materials.push_back(glass);
    card(model, {0, 3, -20}, {4, 4}, 0);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setFlashlight(false); // Only the specified ambient light should enter the blend.
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    viewer::Camera camera;
    camera.setPosition({0, 3, 0});
    camera.setOrientation(-90, 0);
    // A scene containing only glass must still receive current camera/lighting
    // uniforms, including after changing depth targets and returning to a light.
    for (const auto mode : {viewer::SceneDepthMode::Conventional24,
                            viewer::SceneDepthMode::Conventional32,
                            viewer::SceneDepthMode::Reversed32}) {
        if (mode == viewer::SceneDepthMode::Reversed32 && !renderer.reversedDepthSupported()) continue;
        renderer.setSceneDepthMode(mode);
        for (const float ambient : {1.f, .25f, 1.f}) {
            viewer::SunLighting lighting;
            lighting.color = glm::vec3(0);
            lighting.skyAmbient = lighting.groundAmbient = glm::vec3(ambient);
            renderer.setLighting(lighting);
            renderer.render(camera);
            const auto background = pixel(camera, {8, 3, -20});
            // Independent sRGB values for linear .25 and .0625, followed by
            // the existing half-opacity framebuffer blend against clear color.
            const float encoded = ambient == 1.f ? 137.f : 71.f;
            const auto expected = (glm::vec3(encoded) + background) * .5f;
            require(glm::length(pixel(camera, {0, 3, -20}) - expected) < 3,
                    "Glass-only scene must retain current lighting after program/depth switches");
            require(renderer.sceneStats().visible == 1 && renderer.sceneStats().drawCalls == 1,
                    "Glass-only scene must submit exactly its one transparent surface");
        }
    }
    viewer::Renderer::checkErrors("glass-only lighting");
}

void checkBatchSourceOrdering() {
    viewer::Model model;
    model.materials.resize(2);
    model.materials[0].unlit = model.materials[1].unlit = true;
    model.materials[0].baseColor = {1, 0, 0, 1};
    model.materials[1].baseColor = {0, 1, 0, 1};
    card(model, {0, 0, 0}, {1, 1}, 0);
    card(model, {0, 0, 0}, {1, 1}, 1);
    model.draws.assign(512, {0, glm::translate(glm::mat4(1), {100000, 0, -20}), "filler", 1});
    const auto place = [&](std::size_t id, std::size_t mesh, float x, const char* name) {
        model.draws[id] = {mesh, glm::translate(glm::mat4(1), {x, 3, -20}), name};
    };
    // All red roofs belong to the same material/cell batch. The lowest source
    // is offscreen; the middle source leaves a narrow scope while the final
    // source overlaps an ordinary green surface at precisely equal depth.
    place(0, 0, 100, "building_offscreen_roof");
    place(5, 0, 7, "building_visible_roof");
    place(8, 1, 2, "green_overlay");
    place(511, 0, 2, "building_last_roof");
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    viewer::Camera wide;
    wide.setPosition({2, 3, 0});
    wide.setOrientation(-90, 0);
    auto scoped = wide;
    scoped.cycleViewMode();
    for (int repeat = 0; repeat < 2; ++repeat) {
        for (const bool culling : {true, false}) {
            renderer.setSceneCulling(culling);
            renderer.render(wide);
            require(glm::length(pixel(wide, {2, 3, -20}) - glm::vec3(255, 0, 0)) < 3,
                    "Earliest visible roof must draw its full batch before the coplanar overlay");
            require(renderer.sceneStats().drawCalls == 2,
                    "Several visible roof sources must retain exactly one batch and one overlay draw");
            renderer.render(scoped);
            const auto expected = culling ? glm::vec3(0, 255, 0) : glm::vec3(255, 0, 0);
            require(glm::length(pixel(scoped, {2, 3, -20}) - expected) < 3,
                    "A batch representative must use the earliest selected source, respecting scope/culling changes");
        }
    }
    viewer::Renderer::checkErrors("batched source ordering");
}

viewer::Model orderingFixture(std::size_t population) {
    viewer::Model model;
    model.materials.resize(7);
    const std::array<glm::vec4, 7> colors{{{1,1,1,1}, {1,0,0,1}, {0,1,0,1}, {0,0,1,1},
                                         {.2f,.2f,.2f,1}, {0,0,1,.5f}, {1,0,0,.5f}}};
    for (std::size_t material=0;material<colors.size();++material) {
        model.materials[material].unlit=true;
        model.materials[material].baseColor=colors[material];
        if (material>=5) model.materials[material].alphaMode="BLEND";
        card(model,{0,0,0},{1,1},static_cast<int>(material));
    }
    model.draws.clear();
    // Preserve high source indices without thousands of GPU draws. Existing
    // detail-distance filtering excludes these distant shared-quad instances,
    // including when frustum culling is disabled.
    model.draws.assign(population,{4,glm::translate(glm::mat4(1),{100000,0,-20}),"ordering_filler",1});
    const auto place=[&](std::size_t index,std::size_t primitive,glm::vec3 center,glm::vec2 size) {
        const auto transform=glm::scale(glm::translate(glm::mat4(1),center),glm::vec3(size,1));
        model.draws[index]={primitive,transform,"ordering_surface"};
    };
    place(0,0,{0,3,-24},{20,16});
    for (std::size_t index=1;index<=320;++index)
        place(index,4,{float(index%17)*.02f-.16f,-2,-20},{.015f,.015f});
    // Later coplanar cards have a smaller X center, encouraging the spatial
    // query to return them first. Ascending source IDs must still own depth.
    place(255,1,{-3,3,-20},{2,2});
    place(256,2,{-3.25f,3,-20},{2,2});
    place(population-3,3,{3,3,-20},{2,2});
    place(population-2,2,{2.75f,3,-20},{2,2});
    // Near red precedes far blue in source order; glass must sort by depth.
    place(100,6,{0,3,-18},{2,2});
    place(population-1,5,{0,3,-21},{2,2});
    // Equal-depth glass instead keeps ascending source order: blue then red.
    place(254,5,{0,6,-18},{2,2});
    place(population-4,6,{0,6,-18},{2,2});
    return model;
}

std::vector<unsigned char> colorPixels() {
    std::vector<unsigned char> result(width*height*3);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,result.data());
    return result;
}

void checkBuildingSourcePages() {
    viewer::Model model;
    model.materials.resize(1);
    model.materials.front().unlit = true;
    const auto panel = [&](float x, std::size_t count) {
        card(model, {x, 3, -24}, {3, 5}, 0);
        auto& mesh = model.primitives.back();
        // Put the quad at the end so a truncated local index is visible.
        const auto quad = mesh.vertices;
        mesh.vertices.resize(count, quad.front());
        std::copy(quad.begin(), quad.end(), mesh.vertices.end() - 4);
        for (auto& index : mesh.indices) index += static_cast<std::uint32_t>(count - 4);
    };
    panel(-12, 4);
    panel(-8, 65536); // Last legal 16-bit index.
    panel(-4, 128);   // Base vertex is beyond the 16-bit range.
    panel(0, 65537);  // Needs the standalone 32-bit path.
    panel(4, 65536);  // Starts a second page of byte-color vertices.
    panel(8, 128);
    model.primitives.back().vertices.back().color = {.5f, .3f, .7f, 1}; // Full-float page.
    panel(12, 128);
    const auto capture = [&] {
        viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
        renderer.setShadows(false);
        renderer.setHaze(false);
        renderer.setGroundFog(false);
        renderer.resize(width, height);
        viewer::Camera camera;
        camera.setPosition({0, 3, 0});
        camera.setOrientation(-90, 0);
        renderer.render(camera);
        require(renderer.sceneStats().drawCalls == model.draws.size(), "Building pages split a source draw");
        std::vector<float> depth(width * height);
        glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        return std::make_pair(colorPixels(), std::move(depth));
    };
    const auto standalone = capture();
    for (auto& draw : model.draws) draw.name = "building_" + std::to_string(draw.primitive) + "_detail";
    require(capture() == standalone, "Building page offsets or index width changed color or depth");
    viewer::Renderer::checkErrors("building source page upload, draw and release");
}

void checkNormalTableLimit() {
    // The second page needs two more normals but only one slot is left.
    viewer::BuildingNormalTable table(2);
    const bool supported = viewer::BuildingNormalTable::supportedEntries() > 0;
    GLuint vaos[2], buffers[2];
    glGenVertexArrays(2, vaos);
    glGenBuffers(2, buffers);
    std::vector<viewer::SolidBuildingVertex> vertices(3);
    for (auto& vertex : vertices) {
        vertex.position = glm::vec3(1);
        vertex.color = glm::u8vec4(255);
        vertex.normal = {.125f,-.5f,-0.f};
    }
    const auto first = vertices[0].normal;
    for (int page = 0; page < 2; ++page) {
        glBindVertexArray(vaos[page]);
        glBindBuffer(GL_ARRAY_BUFFER, buffers[page]);
        if (page) {
            vertices[1].normal = {1,0,0};
            vertices[2].normal = {0,1,0};
        }
        table.upload(vertices);
        GLint stride = 0, components = 0;
        glGetVertexAttribiv(1, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
        glGetVertexAttribiv(2, GL_VERTEX_ATTRIB_ARRAY_SIZE, &components);
        const bool indexed = !page && supported;
        require(stride == (indexed ? 20 : 28) && components == (indexed ? 4 : 2),
                "A full normal table must fall back for the entire page");
    }
    viewer::SolidBuildingVertex fallback[3];
    glGetBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(fallback), fallback);
    for (int i = 0; i < 3; ++i)
        require(fallback[i].normal == vertices[i].normal, "A fallback page lost an inline normal");
    table.finish();
    if (supported) {
        glBindBuffer(GL_COPY_READ_BUFFER, table.buffer());
        GLint bytes = 0;
        glGetBufferParameteriv(GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &bytes);
        glm::vec3 stored;
        glGetBufferSubData(GL_COPY_READ_BUFFER, 0, sizeof(stored), &stored);
        require(bytes == 12 && glm::floatBitsToUint(stored) == glm::floatBitsToUint(first),
                "Overflow changed an earlier normal or kept unused entries");
        glBindBuffer(GL_COPY_READ_BUFFER, 0);
    } else {
        require(!table.buffer(), "Unsupported texture format allocated a normal table");
    }
    glDeleteVertexArrays(2, vaos);
    glDeleteBuffers(2, buffers);
    viewer::Renderer::checkErrors("building normal table limit");
}

void checkBuildingAppearance() {
    viewer::Model model;
    model.materials.resize(3);
    model.materials[1].alphaMode = "BLEND";
    model.materials[1].baseColor = {.34f, .61f, .82f, .4f};
    model.materials[2].baseColor = {0, 1, 0, 1};
    const auto building = [&](const std::string& id, float offset) {
        const auto first = model.draws.size();
        card(model, {0, 2, -6}, {6, 4}, 0, 10);
        model.draws.back().name = id + "_walls";
        model.draws.back().lowDetail = true;
        model.draws.back().buildingFloor = .35f;
        card(model, {-1.5f, 2, -6}, {3, 4}, 0, 10);
        model.draws.back().name = id + "_detailed_walls";
        card(model, {1, 2, -6}, {1.2f, 1.2f}, 1, 10);
        model.draws.back().name = id + "_windows";
        card(model, {0, 4.1f, -6}, {6, .2f}, 0);
        model.draws.back().name = id + "_roof";
        for (auto i = first; i < model.draws.size(); ++i) {
            auto& draw = model.draws[i];
            draw.transform = glm::translate(glm::mat4(1), {offset, 0, 0});
            if (draw.detailDistance) draw.detailGroup = id;
        }
    };
    building("building_a", 0);
    building("building_b", 30);
    building("building_custom", 60);
    model.authoredFloorplans.emplace("building_custom", nullptr);
    const auto panels = model.draws.size();
    building("building_panels", 90);
    model.buildingUses["building_panels"].type = "apartments";
    for (auto i = panels; i < model.draws.size(); ++i)
        model.draws[i].transform = glm::scale(model.draws[i].transform, {2.2f, 1, 1});
    card(model, {1, 2, -7}, {3, 3}, 2); // Visible through the clear part of the window.
    // The simple exterior shares its lower vertices with the buried cap.
    // Simulate the averaged normals produced when the GLB lacks normals.
    auto& shell = model.primitives[0];
    shell.vertices[0].normal = shell.vertices[1].normal = {0, -.8f, .6f};
    shell.vertices.push_back({{0, 0, -8}, {0, -1, 0}});
    shell.indices.insert(shell.indices.end(), {0, 4, 1});
    const auto glass = model.primitives[2];
    auto other = model;
    std::reverse(other.draws.begin(), other.draws.end());
    viewer::prepareBuildingAppearance(model);
    viewer::prepareBuildingAppearance(other);
    const auto color = [&](int index) { return model.primitives[index].vertices[0].color; };
    require(color(0) == color(1) && color(0) != color(4) && color(0) != glm::vec4(1),
            "Near and far walls must share the same per-building palette");
    require(color(8) == glm::vec4(1) && model.primitives[10].material == 1,
            "Authored buildings must retain their original materials");
    const auto& paneMesh = model.primitives[2];
    require(paneMesh.vertices.size() == glass.vertices.size() && paneMesh.indices == glass.indices,
            "Wall preparation must preserve the window mesh");
    for (std::size_t i = 0; i < glass.vertices.size(); ++i)
        require(paneMesh.vertices[i].position == glass.vertices[i].position, "Glass must stay in the wall plane");
    for (std::size_t i = 0; i < model.primitives.size(); ++i) {
        const auto& a = model.primitives[i];
        const auto& b = other.primitives[i];
        require(a.material == b.material && a.indices == b.indices, "Finishes must be independent of draw order");
        for (std::size_t j = 0; j < a.vertices.size(); ++j)
            require(a.vertices[j].uv == b.vertices[j].uv && a.vertices[j].color == b.vertices[j].color,
                    "Reordering buildings changed their paint or window mapping");
    }
    const auto textures = model.textures.size();
    viewer::prepareBuildingAppearance(model);
    require(textures == 3 && model.textures.size() == textures, "Facade textures must be shared and reusable");

    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setFlashlight(false); // Compare the same paint from two distances.
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    viewer::SunLighting lighting;
    lighting.color = glm::vec3(0);
    lighting.skyAmbient = lighting.groundAmbient = glm::vec3(1);
    renderer.setLighting(lighting);
    renderer.resize(width, height);
    viewer::Camera camera;
    camera.setPosition({0, 2, 0});
    camera.setOrientation(-90, 0);
    renderer.render(camera);
    const auto wall = pixel(camera, {-1, 2, -6});
    const auto nearPixels = colorPixels();
    // Sample the plain middle of the front-facing plaster, away from trim,
    // openings and shadows. It should have visible but subtle grain.
    int lo = 255, hi = 0;
    for (int y = height/2 - 25; y < height/2 + 25; ++y)
        for (int x = width/2 - 150; x < width/2 - 30; ++x) {
            const int red = nearPixels[(y * width + x) * 3];
            lo = std::min(lo, red);
            hi = std::max(hi, red);
        }
    require(hi - lo >= 5 && hi - lo < 60, "Flat plaster should show fine surface variation");
    require(pixel(camera, {-1, .6f, -6}).r < wall.r - 40 && pixel(camera, {-1, 3.9f, -6}).r < wall.r - 25,
            "The main floor must anchor the foundation band and the roof must shade the upper wall");
    const auto pane = pixel(camera, {.7f, 2, -6});
    const auto bar = pixel(camera, {1, 2, -6});
    require(pane.g > pane.r + 100 && bar.g > bar.r + 100,
            "Single window must reveal the background across its full width");
    camera.setPosition({0, 2, 6});
    renderer.render(camera);
    require(glm::length(pixel(camera, {1, 2, -6}) - wall) < 3,
            "The distant shell must replace glass with matching plaster");
    auto directional = lighting;
    directional.groundAmbient = glm::vec3(.05f);
    renderer.setLighting(directional);
    renderer.render(camera);
    const auto top = pixel(camera, {0, 3.5f, -6});
    require(top.r > 20 && glm::length(top - pixel(camera, {0, .5f, -6})) < 2,
            "The underside darkened a vertical wall");
    const auto packed = colorPixels();
    const auto sizes = renderer.sceneBufferSizes();
    require(bool(sizes.buildingNormalBytes) == bool(viewer::BuildingNormalTable::supportedEntries()) &&
            sizes.buildingBatchBytes, "Unexpected packed building buffers");
    // A renderer without buildings clears the normal table binding. The
    // previous renderer must restore its own table for both draw paths.
    {
        viewer::Renderer empty({}, VIEWER_SHADER_DIR);
        empty.resize(width, height);
        empty.render(camera);
        require(!empty.sceneBufferSizes().buildingNormalBytes, "Empty scene retained building normals");
        renderer.render(camera);
        require(colorPixels() == packed, "Another renderer changed the building normal table");
    }
    renderer.setRoofBatching(false);
    renderer.setWallBatching(false);
    renderer.render(camera);
    require(colorPixels() == packed, "Packing must preserve the painted wall and roof colors");
    renderer.setLighting(lighting);
    // The 6.6 m detailed wall fits two equal panels, independent of world origin.
    camera.setPosition({86.7f, 2, 0});
    renderer.render(camera);
    const auto joint = pixel(camera, {86.7f, 2, -6});
    require(joint.r + 12 < std::min(pixel(camera, {86.4f, 2, -6}).r, pixel(camera, {87, 2, -6}).r),
            "The joint must fall between window columns on a scaled facade");
    camera.setPosition({0, 2, 0});
    renderer.render(camera);
    require(colorPixels() == nearPixels, "Returning from concrete panels changed the plaster or glass");
    const auto depth = [] {
        std::vector<float> result(width * height);
        glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, result.data());
        return result;
    };
    const auto referenceDepth = depth();
    viewer::Renderer cached(model, VIEWER_SHADER_DIR);
    cached.setFlashlight(false);
    cached.resize(width, height);
    cached.setShadows(false);
    cached.setHaze(false);
    cached.setGroundFog(false);
    cached.setLighting(lighting);
    cached.warmMaterials(camera, model);
    require(!cached.worldShadingCacheEnabled(), "Loading left the hidden wall view active");
    cached.setWorldShadingCache(true, model);
    cached.render(camera);
    require(cached.sceneStats().world.filledWall && cached.sceneStats().world.wallPages == 1,
            "The prominent plaster face should receive one material page");
    const auto painted = colorPixels();
    require(depth() == referenceDepth && glm::length(pixel(camera, {-1, 2, -6}) - wall) < 15 &&
            pixel(camera, {.7f, 2, -6}) == pane, "Wall page changed depth, paint or window coverage");
    // With no distant scenery, the atlas setting keeps the same live draws
    // but bypasses early wall depth. Only the close, open facade qualifies.
    const auto depthCalls = cached.sceneStats().drawCalls;
    cached.setSceneryAtlas(true);
    cached.render(camera);
    require(cached.sceneStats().drawCalls + 1 == depthCalls &&
            colorPixels() == painted && depth() == referenceDepth,
            "Early wall depth must preserve the window opening, paint and exact camera depth");
    cached.setSceneryAtlas(false);
    camera.setOrientation(90, 0);
    cached.render(camera);
    require(!cached.sceneStats().world.wallPages, "An offscreen facade stayed active");
    camera.setOrientation(-90, 0);
    camera.setPosition({86.7f, 2, 0});
    cached.render(camera);
    require(cached.sceneStats().world.filledWall &&
            pixel(camera, {86.7f, 2, -6}).r + 12 < pixel(camera, {87, 2, -6}).r,
            "Cached concrete lost its live panel seam");
    camera.setPosition({0, 2, 0});
    cached.render(camera);
    require(!cached.sceneStats().world.filledWall && cached.sceneStats().world.wallPages == 1 &&
            colorPixels() == painted, "Camera travel invalidated a resident facade");
    cached.setWorldShadingCache(false, model);
    cached.render(camera);
    require(!cached.worldShadingCacheEnabled() && !cached.sceneStats().world.candidates &&
            !cached.sceneStats().world.wallPages && colorPixels() == nearPixels && depth() == referenceDepth,
            "Disabling the cache must immediately restore direct wall shading");
    cached.setCosmeticDetail(viewer::CosmeticDetail::Off, model);
    cached.render(camera);
    const auto bare = colorPixels();
    require(bare != nearPixels && depth() == referenceDepth && pixel(camera, {.7f, 2, -6}) == pane,
            "Off must remove plaster detail without changing openings or depth");
    cached.setCosmeticDetail(viewer::CosmeticDetail::Low, model);
    cached.render(camera);
    const auto simple = colorPixels();
    require(simple != bare && simple != nearPixels && depth() == referenceDepth && pixel(camera, {.7f, 2, -6}) == pane,
            "Low must use a distinct wall finish without changing openings or depth");
    viewer::releaseSceneUploadMemory(model);
    require(model.primitives[1].buildingGeometry && model.primitives[2].buildingGeometry,
            "The uploaded wall and window must use compact CPU geometry");
    cached.setWorldShadingCache(true, model);
    cached.render(camera);
    require(cached.sceneStats().world.filledWall && colorPixels() == painted && depth() == referenceDepth,
            "Re-enabling the cache must rebuild the wall page without changing coverage");
    cached.setNight(true);
    renderer.setNight(true);
    renderer.render(camera);
    const auto night = colorPixels();
    cached.render(camera);
    require(!cached.sceneStats().world.wallPages && colorPixels() == night, "Night reused daylight wall shading");
    viewer::Renderer::checkErrors("building finishes");
}

void checkFoundationSlope(float wear) {
    viewer::Model model;
    model.materials.resize(2);
    card(model, {0, 2, -6}, {6, 4}, 0, 10);
    model.draws.back().name = "building_slope_walls";
    model.draws.back().detailGroup = "building_slope";
    model.draws.back().lowDetail = true;
    model.draws.back().buildingFloor = 0.f;
    card(model, {0, 2, -6}, {6, 4}, 0, 10);
    model.draws.back().name = "building_slope_detailed_walls";
    model.draws.back().detailGroup = "building_slope";
    card(model, {0, 4.1f, -6}, {6, .2f}, 0);
    model.draws.back().name = "building_slope_roof";
    // The same band of plaster is near the ground on the right and well
    // above it on the left. Neither side touches the generated floor.
    card(model, {0, 0, 0}, {12, 14}, 1);
    model.draws.back().name = "terrain";
    for (auto& vertex : model.primitives.back().vertices) {
        const auto p = vertex.position;
        vertex.position = {p.x, 1.15f + .34f*p.x, -6.f - p.y};
        vertex.normal = glm::normalize(glm::vec3(-.34f,1,0));
    }
    viewer::prepareBuildingAppearance(model);
    // Hold the geometry, palette and sun fixed while varying the same wear
    // channel that the appearance pass writes on the detailed facade.
    for (auto& vertex : model.primitives[1].vertices) vertex.color.a = wear;
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setFlashlight(false);
    renderer.setShadows(false);
    viewer::Camera camera;
    camera.setPosition({0,2,0});
    camera.setOrientation(-90,0);
    for (bool cache : {false,true}) {
        renderer.setWorldShadingCache(cache,model);
        const auto sample = [&](bool detail) {
            renderer.setTerrainGrass(detail);
            renderer.render(camera);
            if (cache) require(renderer.sceneStats().world.wallPages == 1, "Missing cached slope facade");
            std::array<glm::vec3,3> result{};
            for (int i=0; i<12; ++i) {
                const float x = 2.1f + .02f*i;
                result[0] += pixel(camera, { x,2.f,-6});
                result[1] += pixel(camera, {-x,2.f,-6});
                result[2] += pixel(camera, {-x,.5f,-6});
            }
            return result;
        };
        const auto plain = sample(false), damp = sample(true);
        if (wear < .2f) require(plain == damp, "A pristine wall acquired contact grime");
        else require(glm::length(plain[0]-damp[0]) > 120 && glm::length(plain[2]-damp[2]) > 120,
                     "Weathering should follow both ends of a worn sloping foundation");
        require(plain[1] == damp[1], "Soil reached the exposed upper plaster");
        require(sample(false) == plain, "Disabling detail left stale contact weathering");
    }
    viewer::Renderer::checkErrors("foundation on sloping terrain");
}

void checkRailingMask() {
    viewer::Model model;
    viewer::Material railing;
    railing.alphaMode = "MASK";
    railing.baseColorTexture = 0;
    railing.doubleSided = railing.unlit = true;
    railing.baseColor = {1, 0, 0, 1};
    model.materials.push_back(railing);
    model.textures.push_back({0});
    // Narrow vertical bars and a top rail. Distant mips average the gaps
    // into the bars, but the same card must reappear in the rifle scope.
    viewer::ImageData mask{128, 256, {}};
    for (int y = 0; y < mask.height; ++y)
        for (int x = 0; x < mask.width; ++x)
            mask.rgba.insert(mask.rgba.end(), {255,255,255,
                static_cast<unsigned char>(x < 6 || x >= 122 || y < 10 ? 255 : 0)});
    model.images.push_back(std::move(mask));
    card(model, {0,3,-5}, {1.6f,1}, 0);
    model.draws.back().name = "building_test_balcony_railings";
    for (auto& vertex : model.primitives.front().vertices)
        vertex.uv = {(vertex.position.x + .8f) * 5, vertex.position.y - 2.5f};
    viewer::Camera camera;
    camera.setOrientation(-90, 0);
    const auto compare = [&](viewer::Renderer& renderer, float z, std::size_t calls, bool visible) {
        camera.setPosition({0,3,z});
        renderer.resize(width,height);
        renderer.setHaze(false);
        renderer.setGroundFog(false);
        renderer.setShadows(false);
        const auto capture = [&](bool batched) {
            renderer.setRoofBatching(batched);
            renderer.render(camera);
            std::vector<float> depth(width*height);
            glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
            return std::make_pair(colorPixels(),std::move(depth));
        };
        const auto expected = capture(false);
        require(renderer.sceneStats().drawCalls == 1, "Reference railing missed the camera");
        bool red = false;
        for (std::size_t i = 0; i < expected.first.size(); i += 3)
            red |= expected.first[i] > 220 && expected.first[i+1] < 20;
        require(red == visible, "Railing fixture did not cross the texture visibility boundary");
        require(capture(true) == expected && renderer.sceneStats().drawCalls == calls,
                "Railing mip selection changed color, depth or draw count");
    };
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    compare(renderer, -2, 1, true);
    // At 300 m the card still covers pixel centres even without a scope.
    compare(renderer, 295, 0, false);
    camera.cycleViewMode();
    camera.cycleViewMode();
    compare(renderer, 295, 1, true);
    camera.cycleViewMode();
    compare(renderer, 295, 0, false);
    // With no mip sampling, distance cannot prove the mask is invisible.
    model.textures[0].minFilter = GL_NEAREST;
    for (auto& v : model.primitives[0].vertices) v.uv = {.01f,.01f};
    viewer::Renderer unfiltered(model, VIEWER_SHADER_DIR);
    compare(unfiltered, 295, 1, true);
    viewer::Renderer::checkErrors("balcony railing masks");
}

void checkCrossCellDraws() {
    viewer::Model model;
    model.materials.resize(4);
    for (auto& material : model.materials) material.unlit = true;
    model.materials[0].baseColor = {.5f, 0, 0, .25f};
    model.materials[0].doubleSided = true;
    model.materials[1].baseColor = {0, .5f, 0, 1};
    model.materials[2].baseColor = {0, 0, .5f, 1};
    model.materials[3].baseColor = {.5f, .75f, .25f, 1};
    const auto place = [&](float x, int material, const char* name) {
        card(model, {x, 3, -32}, {3, 3}, material);
        model.draws.back().name = name;
    };
    // The first and third cards straddle the x=0 cell boundary. The wall
    // between them is single-sided but can still share their GPU state.
    place(-7, 0, "building_a_roof");
    place(-2, 1, "building_b_walls");
    place(3, 0, "building_c_entrances");
    place(8, 1, "green_overlay");
    place(8, 2, "building_d_roof");
    place(13, 3, "building_e_roof");
    model.primitives.back().vertices[0].color = {.1f, .5f, 1, 1};
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    viewer::Camera camera;
    camera.setPosition({0, 3, 0});
    camera.setOrientation(-90, 0);
    renderer.setRoofBatching(false);
    renderer.setWallBatching(false);
    renderer.render(camera);
    const auto original = colorPixels();
    require(renderer.sceneStats().drawCalls == 6, "Reference scene must draw six individual cards");
    renderer.setRoofBatching(true);
    renderer.setWallBatching(true);
    renderer.render(camera);
    require(renderer.sceneStats().visible == 6 && renderer.sceneStats().drawCalls == 4,
            "Three compatible cell ranges must share one call before the overlay");
    require(colorPixels() == original, "Multi-draw must preserve solid colors, the coplanar overlay and the gradient");
    camera.setPosition({0, 3, -64});
    camera.setOrientation(90, 0);
    renderer.render(camera);
    const auto back = colorPixels();
    require(pixel(camera, {-7, 3, -32}).r > 180, "A double-sided roof must keep its opaque back face");
    renderer.setRoofBatching(false);
    renderer.setWallBatching(false);
    renderer.render(camera);
    require(colorPixels() == back, "Packed solids must still cull the back of a one-sided wall");
    viewer::Renderer::checkErrors("cross-cell building draws");
}

void checkSceneOrdering() {
    viewer::Camera camera;
    camera.setPosition({0,3,0});
    camera.setOrientation(-90,0);
    auto scoped=camera;
    scoped.cycleViewMode();
    // Cover bitset and sparse radix ordering with the same coplanar cards,
    // including source ID boundaries at 255/256 and 65535/65536.
    for (const std::size_t population:{512u,65538u,100003u}) {
        viewer::Renderer renderer(orderingFixture(population),VIEWER_SHADER_DIR);
        renderer.setShadows(false);
        renderer.setHaze(false);
        renderer.setGroundFog(false);
        renderer.resize(width,height);
        renderer.setSceneCulling(true);
        renderer.render(scoped);
        require(renderer.sceneStats().visible<256,"Scoped ordering fixture must exercise a small visible list");
        const auto small=colorPixels();
        renderer.render(camera);
        require(renderer.sceneStats().visible==325,"Ordering fixture must retain all 325 eligible sources");
        require(glm::length(pixel(camera,{-3,3,-20})-glm::vec3(255,0,0))<3,
                "Lower source ID must retain the red coplanar surface across 255/256");
        require(glm::length(pixel(camera,{3,3,-20})-glm::vec3(0,0,255))<3,
                "Lower high source ID must retain the blue coplanar surface");
        // White, then half-opacity blue, then half-opacity red gives this
        // independently rounded sRGB framebuffer blend in both glass cases.
        for (const auto point:{glm::vec3(0,3,-18),glm::vec3(0,6,-18)})
            require(glm::length(pixel(camera,point)-glm::vec3(191,64,128))<3,
                    "Glass depth ordering and equal-depth source ties must remain unchanged");
        const auto large=colorPixels();
        renderer.setSceneCulling(false);
        renderer.render(camera);
        require(renderer.sceneStats().visible==325 && colorPixels()==large,
                "Unculled source order must match spatial-query rendering exactly");
        renderer.render(scoped);
        require(colorPixels()==small,"Unculled scoped rendering must preserve opaque and glass pixels");
        renderer.setSceneCulling(true);
        renderer.render(scoped);
        require(colorPixels()==small,"A small query after a large query must discard old ordering entries");
        renderer.render(camera);
        require(colorPixels()==large,"Repeated large queries must preserve source order after scratch reuse");
        viewer::Renderer::checkErrors("opaque and glass source ordering");
    }
}

void checkWindowQuads() {
    viewer::Model model;
    viewer::Material glass;
    glass.alphaMode = "BLEND";
    glass.doubleSided = true;
    glass.baseColorTexture = 0;
    model.materials.push_back(glass);
    model.textures.push_back({0});
    model.images.push_back({2, 2, {225,40,55,120, 25,50,175,170, 170,255,170,80, 110,70,50,220}});
    for (int i = 0; i < 3; ++i) {
        card(model, {float(i-1),3,float(i-9)}, {3,3}, 0);
        model.draws.back().name = "building_" + std::to_string(i) + "_windows";
        auto& mesh = model.primitives.back();
        mesh.vertices[1].uv = {1,0};
        mesh.vertices[2].uv = {1,1};
        mesh.vertices[3].uv = {0,1};
    }
    // Alternate diagonal, two instances and a reflected node. The second
    // building must switch back to ordinary glass between procedural draws.
    auto& pair = model.primitives.front();
    auto second = pair.vertices;
    for (auto v : second) {
        v.position.x -= 3;
        pair.vertices.push_back(v);
    }
    pair.indices.insert(pair.indices.end(), {7,6,5, 5,4,7});
    model.draws.front().transform[0][0] = -1;
    model.primitives[1].vertices.back().uv.y = .75f;
    // Z-up source, diagonal wall, tilted into runtime coordinates by the node.
    for (auto& v : model.primitives.back().vertices) {
        v.position = {v.position.x, -v.position.z + .2f*v.position.x, v.position.y};
        v.normal = glm::normalize(glm::vec3(.2f,-1,0));
    }
    model.draws.back().transform = glm::rotate(glm::mat4(1), glm::radians(-90.f), glm::vec3(1,0,0));

    std::vector<viewer::WindowQuad> records;
    require(viewer::appendWindowQuads(pair, records) && records.size() == 2, "Two window records expected");
    const auto reject = [&](const viewer::Primitive& input) {
        require(!viewer::appendWindowQuads(input, records) && records.size() == 2,
                "Unsupported second panel must roll back only this draw");
    };
    auto invalid = pair;
    invalid.vertices.back().color.r = .9f;
    reject(invalid);
    invalid = pair;
    invalid.vertices.back().position.x += .25f;
    reject(invalid);
    invalid = pair;
    invalid.vertices.back().normal = {1,0,0};
    reject(invalid);
    invalid = pair;
    invalid.indices.back() = 99;
    reject(invalid);
    invalid.indices.pop_back();
    reject(invalid);

    viewer::Renderer original(model, VIEWER_SHADER_DIR, nullptr, nullptr, nullptr, nullptr,
                              false, viewer::WindowGeometry::Mesh);
    viewer::Renderer procedural(model, VIEWER_SHADER_DIR);
    const auto before = original.sceneBufferSizes(), after = procedural.sceneBufferSizes();
    require(before.windowQuadBytes == 0 && after.windowQuadBytes == 3*36 &&
            before.meshBytes - after.meshBytes == 12*sizeof(viewer::Vertex) + 18*sizeof(std::uint16_t),
            "Procedural glass must replace its vertex and index ranges, keeping only the fallback");
    viewer::Camera camera;
    camera.setPosition({0,3,0});
    camera.setOrientation(-90,0);
    const auto image = [&](viewer::Renderer& renderer, bool night) {
        renderer.setNight(night);
        renderer.resize(width,height);
        renderer.render(camera);
        require(renderer.sceneStats().drawCalls == 3, "Window draw order fixture was culled or split");
        return colorPixels();
    };
    for (bool night : {false,true,false})
        require(image(original,night) == image(procedural,night),
                "Window instancing changed the blended frame, orientation, UVs or lighting");
    viewer::Renderer::checkErrors("procedural glass");
}

void checkWindowLeaves(const std::filesystem::path& capture) {
    auto model=window_fixture::house();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model),std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld world(model,{},&doors);
    world.enableWindows(model);
    viewer::prepareBuildingAppearance(model);
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    require(renderer.sceneBufferSizes().windowQuadBytes == 4*36, "Intact windows must use the compact buffer");
    renderer.setShadows(false);
    renderer.setGroundFog(false);
    renderer.setHaze(false);
    renderer.resize(width,height);
    viewer::Camera camera;
    camera.setPosition({2.6f,1.56f,8.2f});
    camera.setOrientation(-90,-8);
    auto& glass=*world.windows();
    glass.setObservers({{camera.position()}});
    const auto left=glass.leaf(4).center, right=glass.leaf(5).center;
    const auto draw=[&](double time) {
        renderer.updateWindows(world,time);
        renderer.render(camera);
        viewer::Renderer::checkErrors("window rendering");
    };
    draw(0);
    const auto a=pixel(camera,left), b=pixel(camera,right);
    const auto middle=glass.opening(4).center;
    const auto seam=pixel(camera,middle);
    require(glm::length(seam-a)>10,"Missing meeting edges on closed double window");
    if (!capture.empty()) renderer.writeScreenshot(capture.string()+".closed.ppm");
    require(world.shootWindow(camera.position(),left-camera.position(),1.732f,60),"shoot rendered pane");
    draw(1.15);
    if (!capture.empty()) renderer.writeScreenshot(capture.string()+".breaking.ppm");
    draw(5);
    require(glm::length(pixel(camera,left)-a)>10 && glm::length(pixel(camera,right)-b)<4,
            "shattered pane must reveal room without changing neighboring glass");
    const auto broken=pixel(camera,left);
    glass.setAngle(5,75);
    draw(6);
    require(glm::length(pixel(camera,right)-b)>10 && glm::length(pixel(camera,left)-broken)<4,
            "swing other pane independently");
    if (!capture.empty()) {
        // Look past the latch edge. The right jamb hides an inward swing
        // when viewed from the hinge side outside.
        camera.setPosition({1.3f,1.8f,8.35f});
        camera.setOrientation(-61,-18);
        draw(6);
        renderer.writeScreenshot(capture.string()+".windows.ppm");
        camera.setPosition({1.45f,1.8f,4.35f});
        camera.setOrientation(55,-16);
        draw(6);
        renderer.writeScreenshot(capture.string()+".inside.ppm");
        camera.setPosition({2.6f,1.56f,8.2f});
        camera.setOrientation(-90,-8);
    }
    glass.setAngle(5,0);
    require(world.shootWindow(camera.position(),right-camera.position(),1.732f,360),"shoot second closed pane");
    draw(10);
    const auto brokenCenter=pixel(camera,middle);
    if (!capture.empty()) renderer.writeScreenshot(capture.string()+".broken-pair.ppm");
    glass.reset();
    draw(11);
    require(pixel(camera,left)==a && pixel(camera,right)==b,"reset must discard dynamic window mesh");
    glass.setAngle(4,90);
    glass.setAngle(5,90);
    draw(12);
    const auto clear=pixel(camera,middle);
    require(glm::length(clear-seam)>10 && glm::length(clear-pixel(camera,middle+glm::vec3(.08f,0,0)))<4,
            "Open leaves left a visible strip in the middle");
    require(glm::length(clear-brokenCenter)<4,"Broken leaves left a visible strip in the middle");
    if (!capture.empty()) {
        renderer.writeScreenshot(capture.string()+".open-pair.ppm");
        camera.setPosition({2.6f,1.56f,4.1f});
        camera.setOrientation(90,-5);
        draw(12);
        renderer.writeScreenshot(capture.string()+".open-inside.ppm");
    }
}
void checkHingedDoor(const std::filesystem::path& capture = {}) {
    viewer::Model model;
    viewer::Material door, background;
    door.unlit = background.unlit = true;
    door.doubleSided = true;
    door.baseColor = {112.0f / 255, 65.0f / 255, 32.0f / 255, 1};
    background.baseColor = {0, 1, 0, 1};
    model.materials = {door, background};
    card(model, {2, 3, -20}, {1, 2.1f}, 0, 120);
    model.draws.back().name = "building_42_doors";
    model.draws.back().detailGroup = "building_42";
    card(model, {0, 3, -22}, {10, 6}, 1);
    auto panels = viewer::prepareDoorPanels(model);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(panels, physics);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setFlashlight(false); // Check the closed and moving door's material color.
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    viewer::Camera camera;
    camera.setPosition({0, 3, 0});
    camera.look(0, 200);
    renderer.render(camera);
    require(glm::length(pixel(camera, {2, 3, -20}) - glm::vec3(177, 138, 99)) < 3,
            "An inactive hinge must preserve the closed brown door");
    const glm::vec3 freeEdge(2.45f, 3, -20);
    for (int i = 0; i < 180; ++i) {
        const auto point = glm::vec3(doors.transform(0) * glm::vec4(freeEdge, 1));
        doors.applyForce(0, glm::cross(glm::vec3(0, -1, 0), point - panels[0].hinge) * 100.0f, point);
        physics->step(1.0f / 60);
    }
    renderer.updateDoors(doors);
    renderer.render(camera);
    require(glm::length(pixel(camera, {2, 3, -20}) - glm::vec3(0, 255, 0)) < 3,
            "Opening a physical door must visibly uncover its original opening");
    const auto moved = glm::vec3(doors.transform(0) * glm::vec4(2, 3, -20, 1));
    require(glm::length(pixel(camera, moved) - glm::vec3(177, 138, 99)) < 3,
            "The moved panel's back face must remain rendered and brown");
    if (!capture.empty()) renderer.writeScreenshot(capture);
    viewer::Renderer::checkErrors("hinged door rendering");
}
} // namespace

int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "facade regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    glEnable(GL_DEPTH_TEST);
    int result = 0;
    try {
        std::cout << "OpenGL renderer: " << glGetString(GL_RENDERER) << '\n';
        checkDoubleSidedSurfaces();
        checkVertexAlphaCutoff();
        checkMaterialTexturesBetweenFrames();
        checkGlassOnlyLighting();
        checkBatchSourceOrdering();
        checkCrossCellDraws();
        checkRailingMask();
        checkBuildingSourcePages();
        checkNormalTableLimit();
        checkBuildingAppearance();
        checkFoundationSlope(.1f);
        checkFoundationSlope(.9f);
        checkWindowQuads();
        checkSceneOrdering();
        checkWindowLeaves(argc >= 2 ? std::filesystem::path(argv[argc-1]) : std::filesystem::path{});
        checkHingedDoor(argc == 3 ? std::filesystem::path(std::string(argv[2]) + ".hinge.ppm") : std::filesystem::path{});
        for (const bool culling : {true, false}) {
            check(20, 0, true, culling);
            check(1000, 0, false, culling);
            check(500, 1, true, culling);
            check(750, 1, true, culling);
            check(4000, 2, true, culling);
            check(7500, 2, true, culling);
            checkOpenings(20, 0, true, culling);
            checkOpenings(1000, 0, false, culling);
            checkOpenings(500, 1, true, culling);
            checkOpenings(7500, 2, true, culling);
        }
        // Optional generated fixture and capture path for visual QA, using a
        // deliberate front-facing view instead of the viewer's overview camera.
        if (argc == 3) {
            auto model = viewer::loadModel(argv[1]);
            auto physics = std::make_shared<viewer::PhysicsWorld>();
            const auto panels = viewer::prepareDoorPanels(model);
            viewer::DoorLayer doors(panels, physics);
            viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
            viewer::releaseSceneUploadMemory(model);
            renderer.setShadows(false);
            renderer.setHaze(false);
            renderer.setGroundFog(false);
            renderer.resize(width, height);
            viewer::Camera camera;
            camera.setPosition({6, 3, 18});
            camera.look(0, 200);
            renderer.render(camera);
            renderer.writeScreenshot(argv[2]);
            for (int frame = 0; frame < 180; ++frame) {
                for (std::size_t i = 0; i < panels.size(); ++i) {
                    const auto& p = panels[i];
                    if (glm::distance(p.center, camera.position()) > 100) continue;
                    const auto right = glm::cross(glm::vec3(0, 1, 0), p.outward);
                    const auto point = glm::vec3(doors.transform(i) * glm::inverse(p.closedTransform) *
                        glm::vec4(p.center + right * (p.halfExtents.x * .9f), 1));
                    doors.applyForce(i, glm::cross(glm::vec3(0, -1, 0), point - p.hinge) * 100.0f, point);
                }
                physics->step(1.0f / 60);
            }
            renderer.updateDoors(doors);
            renderer.render(camera);
            renderer.writeScreenshot(std::string(argv[2]) + ".open.ppm");
            camera.setPosition({6, 3, 500});
            camera.cycleViewMode();
            camera.cycleViewMode();
            renderer.render(camera);
            renderer.writeScreenshot(std::string(argv[2]) + ".scope.ppm");
            viewer::Renderer::checkErrors("generated facade fixture");
        }
        std::cout << "Building renderer tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
