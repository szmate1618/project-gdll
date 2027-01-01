#include "zombie_shooting_fixture.hpp"
#include "renderer.hpp"
#include "scene_upload_memory.hpp"
#include "zombie_animation.hpp"
#include "zombie_animation_blend.hpp"
#include "combat_camera_feedback.hpp"
#include "zombie_lod.hpp"
#include "box_layer.hpp"
#include "physics_world.hpp"
#include "collision_world.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr int width = 640, height = 480;
constexpr std::size_t population = 24;
const std::array<glm::vec3, 4> colors{{{1, 0, 0}, {0, 0, 1}, {0, 1, 0}, {1, 1, 0}}};

glm::vec3 markerCenter(std::size_t primitive, std::size_t marker) {
    return {marker == 0 ? -0.38f : 0.38f, 0.8f * static_cast<float>(primitive), 0};
}

// A marker is a square rigidly attached to one bone. Two independently moving
// markers make a shifted palette visibly different from the intended pose.
viewer::AnimatedModel makeAsset(std::size_t primitiveCount, std::size_t boneCount) {
    viewer::AnimatedModel asset;
    asset.frameCount = 2;
    asset.duration = 1;
    asset.skeleton.resize(boneCount);
    viewer::Material material;
    material.unlit = true;
    material.doubleSided = true;
    asset.model.materials.push_back(material);
    for (std::size_t p = 0; p < primitiveCount; ++p) {
        viewer::Primitive primitive;
        viewer::AnimatedPrimitive animation;
        primitive.material = 0;
        for (std::size_t marker = 0; marker < 2; ++marker) {
            const auto base = static_cast<std::uint32_t>(primitive.vertices.size());
            for (const glm::vec2 corner : {glm::vec2(-1, -1), glm::vec2(1, -1),
                                          glm::vec2(1, 1), glm::vec2(-1, 1)}) {
                viewer::Vertex vertex;
                vertex.position = markerCenter(p, marker) + glm::vec3(corner * 0.12f, 0);
                vertex.normal = {0, 0, 1};
                vertex.color = glm::vec4(colors[p * 2 + marker], 1);
                primitive.vertices.push_back(vertex);
                viewer::SkinningVertex skin;
                // Exercise both groups of four joint/weight attributes.
                const std::size_t influence = marker == 0 ? 0 : 4;
                skin.joints[influence] = static_cast<std::uint32_t>(marker == 0 ? 0 : boneCount - 1);
                skin.weights[influence] = 1;
                animation.skinning.push_back(skin);
            }
            for (const auto index : {0u, 1u, 2u, 0u, 2u, 3u})
                primitive.indices.push_back(base + index);
        }
        for (std::size_t frame = 0; frame < 2; ++frame) {
            for (const auto& vertex : primitive.vertices) {
                animation.frames.push_back({
                    glm::vec4(vertex.position + glm::vec3(0, frame == 0 ? 0.75f : 1.1f, 0), 1),
                    glm::vec4(vertex.normal, 0)});
            }
        }
        asset.model.primitives.push_back(std::move(primitive));
        asset.animation.push_back(std::move(animation));
    }
    asset.walkClip = viewer::BakedAnimationClip{"walk", 1.5f, 3, 2, {}};
    asset.runClip = viewer::BakedAnimationClip{"running", 2, 2, 5, {}};
    for (std::size_t p = 0; p < primitiveCount; ++p)
        for (const float height : {0.2f, 0.6f, 1.0f, -0.4f, 0.3f})
            for (const auto& vertex : asset.model.primitives[p].vertices)
                asset.animation[p].frames.push_back({glm::vec4(vertex.position + glm::vec3(0, height, 0), 1),
                                                     glm::vec4(vertex.normal, 0)});
    return asset;
}

glm::vec3 instancePosition(std::size_t index) {
    return {-6.25f + 2.5f * static_cast<float>(index % 6),
            -4.5f + 3.0f * static_cast<float>(index / 6), 0};
}

float boneHeight(std::size_t index, std::size_t marker, int pose) {
    const float variation = static_cast<float>(index / 3);
    return marker == 0 ? 0.22f + 0.035f * variation + 0.20f * static_cast<float>(pose)
                       : -0.27f - 0.025f * variation - 0.17f * static_cast<float>(pose);
}

void checkMarkers(const viewer::Camera& camera, const viewer::ZombieLayer& layer,
                  std::size_t primitiveCount, std::size_t activated, int pose) {
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width * height * 3));
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    viewer::Renderer::checkErrors("zombie regression readback");
    const auto projectionView = camera.projection(static_cast<float>(width) / height) * camera.view();
    for (std::size_t index = 0; index < population; ++index) {
        for (std::size_t p = 0; p < primitiveCount; ++p) {
            for (std::size_t marker = 0; marker < 2; ++marker) {
                // Compute the expected geometry directly, independently of GPU
                // palette packing, asset batch order, and attribute layouts.
                auto center = markerCenter(p, marker);
                if (index >= activated) center.y += layer.instances[index].phase == 0 ? 0.75f : 1.1f;
                else if ((index / 3) % 3 == 0) center.y += boneHeight(index, marker, pose);
                // The first pose interpolates each clip's last frame back to
                // its own first frame; the second interpolates inside the clip.
                else if ((index / 3) % 3 == 1) center.y += pose == 0 ? 0.4f : 0.7f;
                else center.y += pose == 0 ? -0.225f : -0.05f;
                center = glm::vec3(layer.instances[index].transform * glm::vec4(center, 1));
                const glm::vec4 clip = projectionView * glm::vec4(center, 1);
                const glm::vec2 screen = (glm::vec2(clip) / clip.w * 0.5f + 0.5f) *
                                         glm::vec2(width, height);
                const int x = static_cast<int>(std::floor(screen.x));
                const int y = static_cast<int>(std::floor(screen.y));
                if (x < 1 || x >= width - 1 || y < 1 || y >= height - 1)
                    throw std::runtime_error("Test marker is outside the camera view");
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const auto offset = static_cast<std::size_t>(((y + dy) * width + x + dx) * 3);
                        for (std::size_t channel = 0; channel < 3; ++channel) {
                            const int expected = colors[p * 2 + marker][static_cast<int>(channel)] > 0 ? 255 : 0;
                            if (std::abs(static_cast<int>(pixels[offset + channel]) - expected) > 2)
                                throw std::runtime_error("Wrong rendered marker: primitives=" +
                                    std::to_string(primitiveCount) + ", activated=" + std::to_string(activated) +
                                    ", pose=" + std::to_string(pose) + ", instance=" + std::to_string(index) +
                                    ", primitive=" + std::to_string(p) + ", bone marker=" + std::to_string(marker));
                        }
                    }
                }
            }
        }
    }
}

void renderDormantSlots(const std::filesystem::path& screenshot) {
    viewer::ZombieLayer layer; layer.assets.push_back(makeAsset(1, 2));
    for (std::size_t id = 0; id < population; ++id) {
        viewer::ZombieInstance actor;
        actor.transform = actor.restTransform = actor.restRoot = glm::translate(glm::mat4(1), instancePosition(id));
        actor.removed = id < population / 2;
        layer.instances.push_back(actor);
    }
    layer.rebuildSpatialIndex();
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    layer.releaseAnimationVertices(); // New activations must work after CPU frame data is freed.
    renderer.resize(width, height); renderer.setHaze(false); renderer.setGroundFog(false);
    renderer.setZombieDistanceDetail(false);
    viewer::Camera camera; camera.setPosition({0, .5f, 14}); camera.look(0, 200);
    renderer.render(camera, 0);
    if (renderer.zombieVisibleCount() != population / 2) throw std::runtime_error("Dormant slots must be invisible");
    for (std::size_t id = 0; id < population / 2; ++id)
        layer.activateInteriorZombie(id, glm::translate(glm::mat4(1), instancePosition(id)));
    renderer.updateZombies(layer); renderer.render(camera, 0);
    if (renderer.zombieVisibleCount() != population) throw std::runtime_error("Activated reserved actors must become visible");
    checkMarkers(camera, layer, 1, 0, 0);
    layer.setInteriorSleeping(0, true);
    renderer.updateZombies(layer); renderer.render(camera, 0);
    if (renderer.zombieVisibleCount() != population - 1) throw std::runtime_error("Evicted interior actors must disappear");
    layer.setInteriorSleeping(0, false);
    renderer.updateZombies(layer); renderer.render(camera, 0);
    checkMarkers(camera, layer, 1, 0, 0);
    viewer::Renderer::checkErrors("reserved interior zombie activation");
    if (!screenshot.empty()) renderer.writeScreenshot(screenshot);
}

void renderCrowd(std::size_t primitiveCount, const std::filesystem::path& screenshot) {
    viewer::ZombieLayer layer;
    for (std::size_t bones : {2u, 3u, 4u}) layer.assets.push_back(makeAsset(primitiveCount, bones));
    for (std::size_t index = 0; index < population; ++index) {
        viewer::ZombieInstance instance;
        instance.asset = index % layer.assets.size();
        instance.transform = glm::translate(glm::mat4(1), instancePosition(index));
        instance.phase = index % 2 == 0 ? 0 : 0.5f;
        layer.instances.push_back(instance);
    }
    viewer::Camera camera;
    camera.setPosition({0, 0.5f, 14});
    camera.look(0, 200); // Default pitch is -20 degrees; look straight at the markers.
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.setZombieDistanceDetail(false);
    renderer.setHaze(false); // Marker colors test geometry and palette lookups.
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    // Mix authored walk/run clips and ragdoll palettes with idle; cross the palette
    // boundary for every asset, then exceed the reported dozen activations.
    // Moving each pose twice detects retained palettes and stale transforms.
    for (std::size_t activated = 0; activated <= 18; ++activated) {
        for (int pose = 0; pose < 2; ++pose) {
            for (std::size_t index = 0; index < activated; ++index) {
                auto& instance = layer.instances[index];
                instance.ragdoll = (index / 3) % 3 == 0;
                instance.walking = !instance.ragdoll;
                instance.running = (index / 3) % 3 == 2;
                instance.phase = 0;
                layer.markRenderChanged(index);
                instance.walkSeconds = instance.running ? (pose == 0 ? 1.75 : 0.5) : (pose == 0 ? 1.375 : 0.625);
                instance.transform = glm::translate(glm::mat4(1), instancePosition(index) +
                    glm::vec3(0.08f * static_cast<float>(pose), 0, 0));
                if (instance.ragdoll) {
                    std::vector<glm::mat4> palette(layer.assets[instance.asset].skeleton.size(), glm::mat4(1));
                    palette.front() = glm::translate(glm::mat4(1), {0, boneHeight(index, 0, pose), 0});
                    palette.back() = glm::translate(glm::mat4(1), {0, boneHeight(index, 1, pose), 0});
                    layer.setRagdollPalette(index, std::move(palette));
                }
            }
            renderer.updateZombies(layer);
            renderer.render(camera, 0);
            viewer::Renderer::checkErrors("zombie regression render");
            checkMarkers(camera, layer, primitiveCount, activated, pose);
            renderer.updateZombies(layer);
            renderer.render(camera, 0);
            if (renderer.zombiePaletteStats().uploaded != 0)
                throw std::runtime_error("Unchanged palettes must remain on the GPU across both passes");
            checkMarkers(camera, layer, primitiveCount, activated, pose);
            if (renderer.zombieCount() != population || renderer.zombieDrawCalls() != 3 * primitiveCount)
                throw std::runtime_error("Zombie rendering must remain batched by asset and primitive");
        }
    }
    if (!screenshot.empty()) renderer.writeScreenshot(screenshot);
}

std::vector<unsigned char> colorPixels() {
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width * height * 3));
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    viewer::Renderer::checkErrors("frustum culling comparison readback");
    return pixels;
}

void renderSharedTextures() {
    viewer::ZombieLayer layer;
    auto base = makeAsset(1, 2);
    for (auto& vertex : base.model.primitives.front().vertices) vertex.color = glm::vec4(1);
    base.model.images.push_back({2, 1, {255,0,0,255, 255,0,0,255}});
    base.model.textures.push_back({0});
    base.model.materials.front().baseColorTexture = 0;
    layer.assets.assign(3, base);
    // Index 1 on the second model is the same red texture. Index 0 on the
    // third model is green. Neither local index nor dimensions identify it.
    auto& second = layer.assets[1].model;
    second.images.push_back(base.model.images.front());
    second.textures.front().image = 1;
    layer.assets[2].model.images.front().rgba = {0,255,0,255, 0,255,0,255};
    layer.lodAssets.resize(3);
    layer.lodAssets[0].assign(3, base);
    layer.lodAssets[0][1].model.textures[0].wrapT = GL_CLAMP_TO_EDGE;
    layer.lodAssets[0][2].model.textures[0].minFilter = GL_NEAREST;
    layer.dismembermentAssets.resize(3);
    auto& cuts = layer.dismembermentAssets[0].meshes;
    cuts.assign(3, base);
    std::swap(cuts[1].model.images[0].width, cuts[1].model.images[0].height);
    cuts[2].model.images[0].rgba.back() = 0;
    for (std::size_t i = 0; i < layer.assets.size(); ++i) {
        auto& actor = layer.instances.emplace_back();
        actor.asset = i;
        actor.restRoot = actor.restTransform = actor.transform =
            glm::translate(glm::mat4(1), {1.6f * (float(i) - 1), 0, 0});
    }
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    if (renderer.zombieTextureCount() != 6)
        throw std::runtime_error("Expected two palettes and four distinct sampler, size or alpha variants");
    for (auto& asset : layer.assets) asset.model.images.clear();
    renderer.resize(width, height);
    renderer.setZombieDistanceDetail(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    viewer::Camera camera;
    camera.setPosition({0, .75f, 4});
    camera.setOrientation(-90, 0);
    renderer.render(camera, 0);
    const auto pixels = colorPixels();
    for (std::size_t i = 0; i < layer.instances.size(); ++i) {
        const auto clip = camera.projection(float(width)/height) * camera.view() *
            layer.instances[i].transform * glm::vec4(-.38f, .75f, 0, 1);
        const auto x = int((clip.x / clip.w + 1) * width / 2);
        const auto offset = (height/2 * width + x) * 3;
        if (pixels.at(offset) != (i == 2 ? 0 : 255) || pixels.at(offset + 1) != (i == 2 ? 255 : 0))
            throw std::runtime_error("Shared zombie texture changed an actor's material");
    }
}

template<class Draw>
GLuint countPrimitives(Draw draw) {
    GLuint query = 0, primitives = 0;
    glGenQueries(1, &query);
    glBeginQuery(GL_PRIMITIVES_GENERATED, query);
    draw();
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glGetQueryObjectuiv(query, GL_QUERY_RESULT, &primitives);
    glDeleteQueries(1, &query);
    return primitives;
}

void renderCombatStartup() {
    // Installing eyesight after resize gives the same camera without the
    // loading draws. Compare both the first clear and the first real impact.
    struct Startup {
        std::vector<unsigned char> clean, hit;
        GLuint primitives;
    };
    const auto render = [](bool prepare, viewer::CrowdShading shading) {
        viewer::ZombieLayer layer;
        layer.assets.push_back(makeAsset(1, 2));
        layer.dismembermentAssets.resize(1);
        layer.dismembermentAssets[0].meshes.push_back(layer.assets.front());
        layer.instances.emplace_back();
        const viewer::Model model{};
        viewer::Renderer renderer(model, VIEWER_SHADER_DIR, nullptr, &layer);
        renderer.setEarlyCrowd(true);
        renderer.setCrowdShading(shading);
        if (prepare) renderer.setPlayerAttributes(viewer::PlayerAttributes{});
        glViewport(2, 3, 41, 47);
        glFrontFace(GL_CW);
        glEnable(GL_BLEND);
        glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        auto primitives = countPrimitives([&] { renderer.resize(width - 1, height); });
        if ((primitives != 0) != prepare || countPrimitives([&] { renderer.resize(width, height); }) != 0)
            throw std::runtime_error("Combat draws must run once on the first player target");
        std::array<GLint, 4> viewport{};
        std::array<GLboolean, 4> color{};
        GLint winding = 0, alignment = 0;
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        glGetBooleanv(GL_COLOR_WRITEMASK, color.data());
        glGetIntegerv(GL_FRONT_FACE, &winding);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        if (viewport != std::array<GLint, 4>{2, 3, 41, 47} || winding != GL_CW || alignment != 4 ||
            !glIsEnabled(GL_BLEND) || color != std::array<GLboolean, 4>{GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE})
            throw std::runtime_error("Combat setup leaked draw state");
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glFrontFace(GL_CCW);
        glDisable(GL_BLEND);
        if (!prepare) renderer.setPlayerAttributes(viewer::PlayerAttributes{});
        if (renderer.zombieDrawCalls() || renderer.zombieVisibleCount() || !layer.woundContents().empty() ||
            !layer.bloodMist().sample(0).empty())
            throw std::runtime_error("Combat setup published a synthetic actor or effect");
        viewer::Camera camera;
        camera.setPosition({0, .75f, 2});
        camera.setOrientation(-90, 0);
        // Include material loading in the count. Looking away from the actor
        // keeps normal visibility from introducing a second depth pass.
        if (prepare) primitives += countPrimitives([&] {
            renderer.warmMaterials(camera.aimed({0, 0, 1}), model);
        });
        renderer.render(camera, 0);
        const auto clean = colorPixels();
        layer.setReplicatedWoundContents({{viewer::ZombieContentPose::key(0, 0), {0, .75f, .4f}}});
        layer.setReplicatedBloodMist({{1, {0, .75f, .6f}}}, 0);
        renderer.render(camera, 0);
        const auto hit = colorPixels();
        if (clean == hit || renderer.zombieVisibleCount() != 1 || renderer.zombieDrawCalls() != 1)
            throw std::runtime_error("First combat effect or actor batch missing");
        return Startup{clean, hit, primitives};
    };
    const auto check = [&](viewer::CrowdShading shading) {
        const auto reference = render(false, shading);
        const auto prepared = render(true, shading);
        if (prepared.clean != reference.clean || prepared.hit != reference.hit)
            throw std::runtime_error("Combat setup changed camera pixels");
        return prepared.primitives;
    };
    const auto standard = check(viewer::CrowdShading::Standard);
    // makeAsset's one mesh contains two quads, four triangles in total.
    if (check(viewer::CrowdShading::OpaqueForward) != standard + 8)
        throw std::runtime_error("Expected one depth and one color draw for nearby crowd startup");
}

void renderFlashlightStartup() {
    // As on a client waiting for its first snapshot, there is a slot but
    // nobody to draw. The first asset has no instance buffer capacity.
    viewer::ZombieLayer layer;
    layer.assets = {makeAsset(2, 2), makeAsset(1, 2)};
    auto& actor = layer.instances.emplace_back();
    actor.asset = 1;
    actor.removed = true;
    layer.rebuildSpatialIndex();
    const viewer::Model model{};
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.resize(128, 72);
    viewer::Camera camera;
    camera.setPosition({0, .75f, 4});
    camera.setOrientation(-90, 0);
    const auto warm = [&](viewer::CosmeticDetail detail) {
        return countPrimitives([&] { renderer.warmMaterials(camera, model, nullptr, detail); });
    };
    renderer.setShadowCasters(viewer::ShadowCasters::Trees);
    const auto empty = warm(viewer::CosmeticDetail::Cached);
    renderer.setShadowCasters(viewer::ShadowCasters::Npcs);
    for (auto detail : {viewer::CosmeticDetail::Off, viewer::CosmeticDetail::Cached}) {
        if (warm(detail) != empty + 4)
            throw std::runtime_error("Expected one four-triangle flashlight caster during loading");
    }
    renderer.render(camera);
    if (!actor.removed || renderer.zombieVisibleCount() || renderer.zombieRenderStats().shadowTriangles ||
        renderer.zombieRenderStats().flashlightTriangles)
        throw std::runtime_error("Loading left a synthetic caster in the live scene");

    layer.activateInteriorZombie(0, glm::mat4(1));
    renderer.updateZombies(layer);
    // A real caster already fills the one available slot during loading.
    warm(viewer::CosmeticDetail::Cached);
    bool checked = false;
    renderer.render(camera, 0., {}, 0., [&](const glm::mat4&) {
        GLint program = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        const auto location = glGetUniformLocation(program, "uAnimationLayout");
        std::array<GLint, 3> layout{};
        if (location < 0) throw std::runtime_error("Expected the shared shadow shader");
        glGetUniformiv(program, location, layout.data());
        if (layout != std::array<GLint, 3>{})
            throw std::runtime_error("Animated shadow state leaked into rigid draws");
        checked = true;
    });
    if (!checked || renderer.zombieVisibleCount() != 1 || renderer.zombieRenderStats().shadowTriangles != 4 ||
        renderer.zombieRenderStats().flashlightTriangles != 4)
        throw std::runtime_error("First live zombie must cast both shadows after loading");
    viewer::Renderer::checkErrors("flashlight shadow startup");
}

void renderBodyStains() {
    viewer::ZombieLayer layer;
    auto& asset = layer.assets.emplace_back(makeAsset(1,2));
    asset.ragdollBones[std::size_t(viewer::RagdollPart::upperArmRight)] = 1;
    auto& actor = layer.instances.emplace_back();
    viewer::Camera camera; camera.setPosition({0,.75f,2}); camera.setOrientation(-90,0);
    viewer::Renderer renderer(viewer::Model{},VIEWER_SHADER_DIR,nullptr,&layer);
    renderer.resize(width,height); renderer.setHaze(false); renderer.setGroundFog(false);
    renderer.setShadows(false); renderer.setFlashlight(false);
    const auto frame = [&] {
        layer.markRenderChanged(0,false);
        renderer.updateZombies(layer); renderer.render(camera,0);
        return colorPixels();
    };
    const auto clean = frame();
    actor.bodyStains = 15u << 12; // Right arm, weighted by the second set of joint attributes.
    const auto stained = frame();
    std::size_t left = 0, right = 0;
    for (std::size_t i=0; i<clean.size(); ++i)
        if (stained[i] != clean[i]) ++((i/3)%width < width/2 ? left : right);
    if (left || right < 100 || layer.wounds().find(0))
        throw std::runtime_error("Regional staining tinted the wrong limb or opened geometry");
    layer.setRagdollPalette(0,std::vector<glm::mat4>(2, glm::translate(glm::mat4(1),{0,.75f,0})));
    if (frame() != stained) throw std::runtime_error("Body stain changed at a matching physical pose");
    actor.bodyStains = 0;
    if (frame() != clean) throw std::runtime_error("Clearing a regional stain left stale GPU colors");
}

void renderHealthyAndWoundedBatches() {
    auto asset = makeAsset(2, 2);
    // Supply reference vertices for replicated masks without anatomical caps
    // on these deliberately planar marker squares.
    asset.ragdollBones[std::size_t(viewer::RagdollPart::torso)] = 0;
    asset.model.materials[0].unlit = false;
    asset.model.materials[0].baseColor = {.8f, .9f, .7f, 1};
    viewer::ZombieLayer layer;
    layer.assets.push_back(asset);
    for (const float x : {-2.f, 0.f, 2.f}) {
        viewer::ZombieInstance instance;
        instance.transform = glm::translate(glm::mat4(1), {x, 0, 0});
        layer.instances.push_back(instance);
    }
    layer.setRagdollPalette(2, std::vector<glm::mat4>(2, glm::translate(glm::mat4(1), {0, .75f, 0})));

    viewer::ZombieLayer reference;
    reference.assets.push_back(asset);
    // Independent pixel oracle: physically omit the red square's two index
    // triangles for the middle actor, with no wound mask or wound shader.
    auto missingSquare = asset;
    auto& indices = missingSquare.model.primitives[0].indices;
    indices.erase(indices.begin(), indices.begin()+6);
    reference.assets.push_back(std::move(missingSquare));
    reference.instances = layer.instances;
    reference.instances[1].asset = 1;

    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(physics);
    boxes.add({3.3f, .8f, .4f}, {.8f, .8f, .6f});
    viewer::Camera camera;
    camera.setPosition({0, .8f, 10});
    camera.setOrientation(-90, 0);
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    viewer::Renderer oracle(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &reference);
    for (auto* current : {&renderer, &oracle}) {
        current->resize(width, height);
        current->setZombieDistanceDetail(false);
        current->setHaze(false);
        current->setGroundFog(false);
        current->setShadows(false);
        current->setFlashlight(false);
        // Boxes draw after zombies, exercising the restored program/material
        // state as well as the lit marker materials in both zombie groups.
        current->updateBoxes(boxes);
    }
    const auto requirePixels = [](const std::vector<unsigned char>& actual,
                                  const std::vector<unsigned char>& expected) {
        if (actual.size() != expected.size()) throw std::runtime_error("Pixel comparison size mismatch");
        for (std::size_t i=0; i<actual.size(); ++i)
            if (std::abs(int(actual[i])-int(expected[i])) > 2)
                throw std::runtime_error("Healthy/wounded grouping changed marker holes, lighting or the following prop");
    };
    const std::vector<std::uint8_t> intactMask(2, 0), removedSquare{0x0f, 0};
    std::vector<unsigned char> previousLighting;
    for (const bool night : {false, true, false}) {
        renderer.setNight(night);
        oracle.setNight(night);
        layer.setWoundMask(1, {});
        layer.instances[1].transform = glm::mat4(1);
        layer.markRenderChanged(1);
        reference.instances[1].transform = glm::mat4(1);
        reference.markRenderChanged(1);
        renderer.updateZombies(layer);
        renderer.render(camera, 0);
        const auto healthy = colorPixels();
        if (renderer.zombieDrawCalls() != 2 || renderer.zombieVisibleCount() != 3 ||
            renderer.zombieRenderStats().cameraLevels[0] != 3)
            throw std::runtime_error("Intact living actors and a live-skinned ragdoll must share one batch per primitive");
        if (!previousLighting.empty() && healthy == previousLighting)
            throw std::runtime_error("Lit marker and prop fixture must respond to day/night changes");
        previousLighting = healthy;

        layer.setWoundMask(1, intactMask);
        renderer.updateZombies(layer);
        renderer.render(camera, 0);
        requirePixels(colorPixels(), healthy);
        if (renderer.zombieDrawCalls() != 4 || renderer.zombieVisibleCount() != 3)
            throw std::runtime_error("One wounded actor must split its two primitives from same-asset healthy actors");

        layer.setWoundMask(1, removedSquare);
        renderer.updateZombies(layer);
        oracle.updateZombies(reference);
        oracle.render(camera, 0);
        const auto expectedHole = colorPixels();
        if (expectedHole == healthy) throw std::runtime_error("Missing-square oracle must visibly remove a marker");
        for (int repeat=0; repeat<2; ++repeat) {
            renderer.render(camera, 0);
            requirePixels(colorPixels(), expectedHole);
            if (renderer.zombieDrawCalls() != 4 || renderer.zombieVisibleCount() != 3)
                throw std::runtime_error("Repeated mixed draws must retain both shader groups and every visible actor");
        }

        layer.instances[1].transform = glm::translate(glm::mat4(1), {1000, 0, 0});
        reference.instances[1].transform = layer.instances[1].transform;
        layer.markRenderChanged(1);
        reference.markRenderChanged(1);
        renderer.updateZombies(layer);
        oracle.updateZombies(reference);
        oracle.render(camera, 0);
        const auto offscreen = colorPixels();
        renderer.render(camera, 0);
        requirePixels(colorPixels(), offscreen);
        if (renderer.zombieDrawCalls() != 2 || renderer.zombieVisibleCount() != 2)
            throw std::runtime_error("An offscreen wound must leave the visible healthy batch unsplit");

        layer.setWoundMask(1, {});
        layer.instances[1].transform = glm::mat4(1);
        layer.markRenderChanged(1);
        renderer.updateZombies(layer);
        renderer.render(camera, 0);
        requirePixels(colorPixels(), healthy);
        if (renderer.zombieDrawCalls() != 2)
            throw std::runtime_error("Removing the wound must merge the camera draw batches again");
    }
    viewer::Renderer::checkErrors("healthy and wounded shader grouping");
}

void renderFrustumCulling() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(2, 3));
    const std::array<glm::vec3, 11> positions{{
        {100, 0, 0}, {0, 0, 0}, {100, 0, 0}, {-2, 0, 0}, {0, 0, 30},
        {2, 0, 0}, {11.3f, 0, 0}, {12, 0, 0}, {0, 0, -20000}, {0, 100, 0}, {0, -9.2f, 0}
    }};
    for (std::size_t i = 0; i < positions.size(); ++i) {
        viewer::ZombieInstance instance;
        instance.transform = glm::translate(glm::mat4(1), positions[i]);
        instance.ragdoll = i == 0 || i == 1 || i == 7;
        instance.walking = i == 2 || i == 3 || i == 4 || i == 5;
        instance.running = i == 4 || i == 5;
        instance.walkSeconds = 0.625;
        if (i == 10) instance.phase = 0.25f; // Idle frame one extends above the bind bounds.
        if (instance.ragdoll)
            instance.ragdollBones.assign(3, glm::translate(glm::mat4(1), {i == 7 ? -3.0f : 0.0f, 0.2f, 0}));
        if (i == 6) instance.transform = glm::scale(instance.transform, {2, 1, 1});
        layer.instances.push_back(instance);
    }
    viewer::Camera camera;
    camera.setPosition({0, 0.5f, 14});
    camera.look(0, 200);
    const viewer::Frustum frustum(camera.projection(static_cast<float>(width) / height) * camera.view());
    if (frustum.intersects(positions[6], positions[6]) || frustum.intersects(positions[7], positions[7]))
        throw std::runtime_error("Edge and ragdoll fixture origins must be outside the frustum");
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.setZombieDistanceDetail(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    renderer.updateZombies(layer);
    // A culled ragdoll precedes a visible one in the palette. Compaction must
    // retain palette offsets, clip metadata, and every primitive's attributes.
    for (const bool shadows : {true, false}) {
        renderer.setShadows(shadows);
        renderer.setZombieCulling(false);
        renderer.render(camera, 0.25);
        const auto reference = colorPixels();
        if (renderer.zombieVisibleCount() != positions.size())
            throw std::runtime_error("Disabling culling must submit the entire crowd");
        renderer.setZombieCulling(true);
        renderer.render(camera, 0.25);
        if (renderer.zombieCount() != positions.size() || renderer.zombieVisibleCount() != 6 ||
            renderer.zombieDrawCalls() != 2)
            throw std::runtime_error("Cull offscreen zombies while retaining crossing bounds and live ragdoll bones");
        if (colorPixels() != reference)
            throw std::runtime_error("Frustum culling changed visible animation or skinning");
    }
    layer.instances[2].transform = glm::translate(glm::mat4(1), {4, 0, 0});
    layer.markRenderChanged(2);
    renderer.updateZombies(layer);
    renderer.render(camera, 0.25);
    if (renderer.zombieVisibleCount() != 7)
        throw std::runtime_error("A moving zombie must reenter the camera batch");
    // Move the camera so every batch is empty, without changing the population.
    camera.setPosition({0, 0, 50});
    camera.look(1800, 0);
    renderer.render(camera, 0.25);
    if (renderer.zombieVisibleCount() != 0 || renderer.zombieDrawCalls() != 0)
        throw std::runtime_error("Empty camera batches must submit no draws and reset visible statistics");
    renderer.setZombieCulling(false);
    renderer.render(camera, 0.25);
    if (renderer.zombieVisibleCount() != positions.size() || renderer.zombieDrawCalls() != 2)
        throw std::runtime_error("Culling toggle must restore full batches after an empty view");
}

void paletteVisibilityAndDeferredChanges() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    for (const auto position : {glm::vec3(0), glm::vec3(0, 0, 30), glm::vec3(10000, 0, 0)}) {
        viewer::ZombieInstance instance;
        instance.transform = glm::translate(glm::mat4(1), position);
        layer.instances.push_back(instance);
        layer.setRagdollPalette(layer.instances.size() - 1, std::vector<glm::mat4>(2, glm::mat4(1)));
    }
    viewer::Camera camera;
    camera.setPosition({0, 0.5f, 14});
    camera.look(0, 200);
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.setZombieDistanceDetail(false);
    renderer.resize(width, height);
    renderer.render(camera);
    auto stats = renderer.zombiePaletteStats();
    if (renderer.zombieVisibleCount() != 1 || stats.needed != 2 || stats.uploaded != 2 || stats.resident != 2 ||
        stats.uploadCalls != 1 || stats.uploadBytes != 4 * sizeof(glm::mat4))
        throw std::runtime_error("Camera/shadow union must upload offscreen casters once, and exclude distant corpses");
    renderer.render(camera);
    if (renderer.zombiePaletteStats().uploaded != 0)
        throw std::runtime_error("Settled camera and shadow palettes must remain resident");
    renderer.setShadows(false);
    layer.setRagdollPalette(1, std::vector<glm::mat4>(2, glm::translate(glm::mat4(1), {0, 0.25f, 0})));
    renderer.updateZombies(layer);
    renderer.render(camera);
    if (renderer.zombiePaletteStats().needed != 1 || renderer.zombiePaletteStats().uploaded != 0)
        throw std::runtime_error("A changed offscreen non-caster must defer its palette upload");
    renderer.setNight(true);
    renderer.setShadows(true);
    renderer.render(camera);
    if (renderer.zombiePaletteStats().uploaded != 0 || renderer.zombiePaletteStats().needed != 1)
        throw std::runtime_error("Night must not request unused sunlight caster palettes");
    renderer.setNight(false);
    renderer.render(camera);
    if (renderer.zombiePaletteStats().uploaded != 1 || renderer.zombiePaletteStats().needed != 2)
        throw std::runtime_error("Reenabled shadows must upload only the deferred caster change");
    renderer.setZombieCulling(false);
    renderer.render(camera);
    if (renderer.zombiePaletteStats().uploaded != 1 || renderer.zombiePaletteStats().resident != 3)
        throw std::runtime_error("Disabling camera culling must request the previously unneeded corpse");
    layer.removeRagdoll(0);
    renderer.updateZombies(layer);
    renderer.render(camera);
    if (renderer.zombieCount() != 2 || renderer.zombieVisibleCount() != 2 ||
        renderer.zombiePaletteStats().resident != 2 || renderer.zombiePaletteStats().uploaded != 0)
        throw std::runtime_error("Removal must release its palette slot and exclude its stable source ID");
}

void renderGroupMovementAndPoseChanges() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 3));
    layer.assets.push_back(makeAsset(1, 2));
    for (std::size_t i = 0; i < 40; ++i) {
        viewer::ZombieInstance instance;
        instance.asset = i % 2;
        instance.transform = glm::translate(glm::mat4(1), {100 + float(i % 5) * 0.2f, 0, 0});
        layer.instances.push_back(instance);
    }
    viewer::Camera camera;
    camera.setPosition({0, 0.5f, 14});
    camera.look(0, 200);
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.setZombieDistanceDetail(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setShadows(false);
    renderer.resize(width, height);
    renderer.render(camera, 0.25);
    if (!renderer.zombieUpdateStats().full || renderer.zombieUpdateStats().instances != 40)
        throw std::runtime_error("Initial upload must initialize the entire population once");
    auto stats = renderer.zombieVisibilityStats();
    if (stats.groups != 1 || stats.blocks != 1 || stats.cameraBlockTests != 1 ||
        stats.visitedGroups != 0 || stats.cameraGroupTests != 0 || stats.cameraInstanceTests != 0 ||
        renderer.zombieVisibleCount() != 0)
        throw std::runtime_error("An offscreen block must reject all asset variants before visiting its groups");
    layer.instances[1].transform = glm::translate(glm::mat4(1), {1, 0, 0});
    layer.markTransformChanged(1);
    layer.instances[2].transform = glm::translate(glm::mat4(1), {2, 0, 0});
    layer.markRenderChanged(2);
    renderer.updateZombies(layer);
    if (renderer.zombieUpdateStats().instances != 2 || renderer.zombieUpdateStats().bounds != 2 ||
        renderer.zombieUpdateStats().transformOnly != 1 || renderer.zombieUpdateStats().full)
        throw std::runtime_error("Moving two instances must prepare only those IDs and bounds");
    renderer.render(camera, 0.25);
    stats = renderer.zombieVisibilityStats();
    if (stats.groups != 2 || stats.refittedGroups != 2 || stats.cameraInstanceTests != 0 ||
        renderer.zombieVisibleCount() != 2)
        throw std::runtime_error("Cell crossings must refit both groups and accept fully visible groups without member tests");
    layer.instances[3].transform = glm::translate(glm::mat4(1), {12, 0, 0});
    layer.markRenderChanged(3);
    renderer.updateZombies(layer);
    renderer.render(camera, 0.25);
    if (renderer.zombieVisibleCount() != 2 || renderer.zombieVisibilityStats().cameraInstanceTests != 3)
        throw std::runtime_error("Boundary groups must retain original per-instance culling");
    layer.setRagdollPalette(3, std::vector<glm::mat4>(2, glm::translate(glm::mat4(1), {-3, 0, 0})));
    renderer.updateZombies(layer);
    renderer.render(camera, 0.25);
    if (renderer.zombieVisibleCount() != 3 || renderer.zombieVisibilityStats().refittedGroups != 1)
        throw std::runtime_error("Ragdoll geometry entering view without changing cells must refit the group");
    const auto grouped = colorPixels();
    renderer.setZombieCulling(false);
    renderer.render(camera, 0.25);
    if (colorPixels() != grouped)
        throw std::runtime_error("Group culling changed rendered animation, palettes, or stable asset ordering");
    renderer.setZombieCulling(true);
    renderer.updateZombies(layer);
    renderer.render(camera, 0.25);
    if (renderer.zombieVisibilityStats().refittedGroups != 0 || renderer.zombiePaletteStats().uploaded != 0)
        throw std::runtime_error("Unchanged settled poses must retain group bounds and GPU palettes");
    if (renderer.zombieUpdateStats().instances != 0 || renderer.zombieUpdateStats().bounds != 0)
        throw std::runtime_error("Unchanged instances must skip render preparation entirely");
    // An externally driven pose change exercises the same revision publication
    // used by physics wake-up, expanding the bounds and moving their center.
    layer.setRagdollPalette(3, std::vector<glm::mat4>(2, glm::translate(glm::mat4(1), {50, 0, 0})));
    renderer.updateZombies(layer);
    renderer.render(camera, 0.25);
    if (renderer.zombieVisibleCount() != 2)
        throw std::runtime_error("Changed corpse pose must update membership and stop drawing its old geometry");
    layer.removeRagdoll(3);
    for (const std::size_t id : {1u, 2u}) {
        layer.instances[id].transform = glm::translate(glm::mat4(1), {102, 0, 0});
        layer.markRenderChanged(id);
    }
    renderer.updateZombies(layer);
    renderer.render(camera, 0.25);
    if (renderer.zombieVisibleCount() != 0 || renderer.zombieCount() != 39 ||
        renderer.zombieVisibilityStats().groups != 1 || renderer.zombieVisibilityStats().cameraInstanceTests != 0)
        throw std::runtime_error("Removal and movement must release empty groups and repair swapped membership");
    viewer::Renderer::checkErrors("grouped zombie rendering regression");
}

void renderIncrementalAndFullRefresh() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    layer.instances.resize(2);
    layer.instances[1].transform = glm::translate(glm::mat4(1), {2, 0, 0});
    viewer::Camera camera;
    camera.setPosition({0, .8f, 10});
    camera.look(0, 200);
    viewer::Renderer first(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    viewer::Renderer second(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    for (auto* renderer : {&first, &second}) {
        renderer->resize(width, height);
        renderer->setHaze(false);
        renderer->setGroundFog(false);
        renderer->setShadows(false);
    }
    first.updateZombies(layer);
    first.render(camera, 0);
    const auto idle = colorPixels();
    first.render(camera, .5);
    if (colorPixels() == idle || first.zombieUpdateStats().instances != 0)
        throw std::runtime_error("Idle animation must advance with zero instance preparation");
    layer.instances[0].walking = true;
    layer.instances[0].walkSeconds = .625;
    layer.markRenderChanged(0, false);
    first.updateZombies(layer);
    if (first.zombieUpdateStats().instances != 1 || first.zombieUpdateStats().bounds != 0)
        throw std::runtime_error("Animation state must update staging without recomputing conservative bounds");
    first.render(camera, .25);
    const auto incremental = colorPixels();
    second.updateZombies(layer);
    if (!second.zombieUpdateStats().full) throw std::runtime_error("A consumer that missed changes must refresh");
    second.render(camera, .25);
    if (colorPixels() != incremental) throw std::runtime_error("Incremental and full preparation must produce identical poses");
    first.updateZombies(layer);
    if (first.zombieUpdateStats().instances != 0) throw std::runtime_error("Other consumers must not create false updates");
    layer.instances[0].walkSeconds = .25;
    layer.markAnimationClockChanged(0);
    layer.instances[0].walkSeconds = .5;
    layer.markAnimationClockChanged(0);
    first.updateZombies(layer);
    const auto& updates = first.zombieUpdateStats();
    if (updates.instances != 1 || updates.clockOnly != 1 || updates.bounds || updates.full)
        throw std::runtime_error("Repeated clock updates must preserve staging and deduplicate");
    first.render(camera, .25);
    const auto clockPose = colorPixels();
    if (layer.instances[0].displayedAnimationFrame != 1 || clockPose == incremental)
        throw std::runtime_error("Clock update failed to advance the on-screen walker");
    second.updateZombies(layer);
    second.render(camera, .25);
    if (!second.zombieUpdateStats().full || second.zombieUpdateStats().clockOnly || colorPixels() != clockPose)
        throw std::runtime_error("A missed clock update must match full preparation");
    layer.instances[0].phase = .4f;
    layer.instances[0].running = true;
    layer.instances[0].walkSeconds = 1.75;
    layer.instances[0].transform = glm::translate(glm::mat4(1), {-2, 0, 0});
    layer.markRenderChanged(0, false);
    layer.markTransformChanged(0);
    layer.markAnimationClockChanged(0);
    first.updateZombies(layer);
    if (first.zombieUpdateStats().clockOnly || first.zombieUpdateStats().transformOnly || first.zombieUpdateStats().bounds != 1)
        throw std::runtime_error("Clock update suppressed a changed transform");
    first.render(camera, .25);
    const auto moved = colorPixels();
    layer.invalidateRenderData();
    first.updateZombies(layer);
    first.render(camera, .25);
    if (colorPixels() != moved || first.zombieUpdateStats().instances != 2)
        throw std::runtime_error("Bulk invalidation must match incremental transform and clip changes");
    // Keep the same slot while changing time, orientation, scale and shear.
    auto& runner = layer.instances[0];
    runner.walkSeconds = .25;
    layer.markAnimationClockChanged(0);
    runner.transform = glm::rotate(runner.transform, .7f, glm::vec3(0, 1, 0));
    runner.transform[1].x = .25f;
    runner.transform[0] *= -1.5f;
    layer.markTransformChanged(0);
    first.updateZombies(layer);
    first.render(camera, .25);
    const auto turned = colorPixels();
    const auto& run = *layer.assets[0].runClip;
    const float expected = viewer::animatedFrame(run.duration, run.frameCount, runner.walkSeconds, runner.phase);
    if (turned == moved || first.zombieUpdateStats().transformOnly != 1 || runner.displayedAnimationFrame != expected)
        throw std::runtime_error("Moving a runner must update the camera record and clock together");
    second.updateZombies(layer);
    second.render(camera, .25);
    if (!second.zombieUpdateStats().full || colorPixels() != turned)
        throw std::runtime_error("Moved camera record differs from a full rebuild");
    // Replace the borrowed layer at the same address, preserving GPU topology.
    viewer::ZombieLayer replacement;
    replacement.assets.push_back(makeAsset(1, 2));
    replacement.instances.resize(2);
    replacement.instances[0].transform = glm::translate(glm::mat4(1), {100, 0, 0});
    replacement.instances[1].transform = glm::translate(glm::mat4(1), {-1, 0, 0});
    replacement.instances[1].walking = replacement.instances[1].running = true;
    replacement.instances[1].phase = .125f;
    replacement.instances[1].walkSeconds = 1;
    layer = std::move(replacement);
    first.updateZombies(layer);
    first.render(camera, .25);
    if (!first.zombieUpdateStats().full || first.zombieVisibleCount() != 1)
        throw std::runtime_error("Layer replacement must discard cached placements at the same address");
    if (layer.instances[1].displayedAnimationFrame != 1.25f || layer.instances[1].displayedAnimationClip != 2)
        throw std::runtime_error("Layer replacement must also replace cached clip, clock and phase at the same address");
    viewer::Renderer::checkErrors("incremental zombie render updates");
}

void renderHiddenLocomotionChanges() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    layer.instances.emplace_back();
    auto& instance = layer.instances.front();
    instance.walking = true;
    instance.walkSeconds = 1.375;
    viewer::Camera camera;
    camera.setPosition({0, .8f, 10});
    camera.setOrientation(-90, 0);
    const viewer::Model scene;
    viewer::Renderer renderer(scene, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.resize(width, height);
    renderer.setZombieDistanceDetail(false);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.render(camera, .125);
    const auto walking = colorPixels();
    if (instance.displayedAnimationFrame != 2.75f || instance.displayedAnimationClip != 1)
        throw std::runtime_error("Displayed walk pose must use locomotion time, independently of idle time");
    // With no live palettes, the last walk sample must blend back to walk frame
    // zero (height .2), not into the adjacent idle or run clips in the buffer.
    const auto marker = glm::project(markerCenter(0, 0) + glm::vec3(0, .4f, 0), camera.view(),
                                    camera.projection(float(width) / height), glm::vec4(0, 0, width, height));
    const auto pixel = 3 * (int(marker.y) * width + int(marker.x));
    if (walking.at(pixel) < 250 || walking.at(pixel + 1) > 2 || walking.at(pixel + 2) > 2)
        throw std::runtime_error("Baked walk failed to interpolate across the clip boundary");
    instance.transform = glm::translate(glm::mat4(1), {100, 0, 0});
    layer.markRenderChanged(0);
    renderer.updateZombies(layer);
    renderer.render(camera, .125);
    if (renderer.zombieVisibleCount() != 0 || instance.displayedAnimationFrame >= 0 || instance.displayedAnimationClip != 1 ||
        renderer.zombieRenderStats().poseRetirements != 1 || renderer.zombieRenderStats().posePublications != 0)
        throw std::runtime_error("Hiding a walker must retire its previously displayed pose");
    instance.running = true;
    instance.walkSeconds = .25;
    layer.markRenderChanged(0, false);
    renderer.updateZombies(layer);
    instance.walkSeconds = 1.75;
    layer.markAnimationClockChanged(0);
    renderer.updateZombies(layer);
    if (renderer.zombieUpdateStats().clockOnly != 1)
        throw std::runtime_error("A hidden actor's clock update rebuilt its instance");
    renderer.render(camera, .125);
    if (renderer.zombieVisibleCount() != 0 || instance.displayedAnimationFrame >= 0 || instance.displayedAnimationClip != 1 ||
        renderer.zombieRenderStats().poseRetirements != 0 || renderer.zombieRenderStats().posePublications != 0)
        throw std::runtime_error("Hidden locomotion changes must not publish an undrawn camera pose");
    // Reveal through camera movement alone: an instance update on reentry
    // would mask a stale animation cache left by the bounds=false notification.
    camera.setPosition({100, .8f, 10});
    renderer.render(camera, .125);
    if (renderer.zombieVisibleCount() != 1 || instance.displayedAnimationFrame != 1.75f ||
        instance.displayedAnimationClip != 2 || colorPixels() == walking)
        throw std::runtime_error("Camera-only reentry must retain a hidden actor's latest clip and clock");
    camera.setPosition({0, .8f, 10});
    renderer.render(camera, .125);
    if (renderer.zombieVisibleCount() != 0 || instance.displayedAnimationFrame >= 0 || instance.displayedAnimationClip != 2)
        throw std::runtime_error("Hiding the revealed actor must retire its newly published pose");
    instance.transform = glm::mat4(1);
    layer.markRenderChanged(0);
    renderer.updateZombies(layer);
    renderer.render(camera, .125);
    const auto running = colorPixels();
    if (renderer.zombieVisibleCount() != 1 || instance.displayedAnimationFrame != 1.75f ||
        instance.displayedAnimationClip != 2 || running == walking)
        throw std::runtime_error("A revealed walker must display and publish its latest run pose");
    renderer.render(camera, 1.125);
    if (colorPixels() != running || instance.displayedAnimationFrame != 1.75f)
        throw std::runtime_error("Idle time must not advance a stopped locomotion clip");
    const auto refreshAnimation = [&] {
        layer.markRenderChanged(0, false);
        renderer.updateZombies(layer);
        if (renderer.zombieUpdateStats().instances != 1 || renderer.zombieUpdateStats().bounds != 0 ||
            renderer.zombieUpdateStats().full)
            throw std::runtime_error("Animation-only notifications must refresh state without touching bounds");
    };
    const auto requireFrame = [&](double idleSeconds, float frame, int clip) {
        renderer.render(camera, idleSeconds);
        if (instance.displayedAnimationFrame != frame || instance.displayedAnimationClip != clip ||
            renderer.zombieVisibilityStats().refittedGroups != 0)
            throw std::runtime_error("Cached animation fields must update independently of spatial bounds");
    };
    instance.walkSeconds = .5;
    instance.phase = .25f;
    refreshAnimation();
    requireFrame(50, 1, 2);
    if (colorPixels() == running) throw std::runtime_error("Changed run clock and phase must move the rendered pose");
    instance.walking = false; // A retained running flag must not select locomotion.
    refreshAnimation();
    requireFrame(.125, .75f, 0);
    const auto idle = colorPixels();
    renderer.updateZombies(layer);
    if (renderer.zombieUpdateStats().instances != 0)
        throw std::runtime_error("Unchanged cached animation state must skip preparation");
    requireFrame(.5, 1.5f, 0);
    if (colorPixels() == idle) throw std::runtime_error("Idle rendering must advance without a source-state notification");
    instance.walking = true;
    instance.running = false;
    instance.walkSeconds = .375;
    instance.phase = .5f;
    refreshAnimation();
    requireFrame(100, 2.25f, 1);
    instance.walkSeconds = .875;
    refreshAnimation();
    requireFrame(200, .25f, 1);
    viewer::Renderer::checkErrors("hidden locomotion pose changes");
}

void renderExplicitIdleClock() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    auto& asset = layer.assets.front();
    for (const float height : {.75f, 1.1f})
        for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
            asset.boneFrames.push_back(glm::translate(glm::mat4(1), {0, height, 0}));
    for (const float height : {.2f, .6f, 1.f})
        for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
            asset.walkClip->boneFrames.push_back(glm::translate(glm::mat4(1), {0, height, 0}));
    layer.instances.emplace_back();
    auto& instance = layer.instances.front();
    instance.idleSeconds = .25;
    if (std::abs(viewer::sampleZombiePose(asset, instance, 0)[0][3].y - .925f) > .0001f)
        throw std::runtime_error("CPU idle sampling must honor an actor's explicit clock before its first draw");
    viewer::Camera camera;
    camera.setPosition({0, .8f, 10}); camera.setOrientation(-90, 0);
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.resize(width, height); renderer.setZombieDistanceDetail(false);
    renderer.setShadows(false); renderer.setHaze(false); renderer.setGroundFog(false);
    renderer.render(camera, 0);
    const auto predictedIdle = colorPixels();
    if (instance.displayedAnimationFrame != .5f || instance.displayedAnimationClip != 0 ||
        std::abs(viewer::sampleZombiePose(asset, instance, 0)[0][3].y - .925f) > .0001f)
        throw std::runtime_error("GPU and CPU idle poses must agree on the actor's explicit clock");
    renderer.render(camera, .75);
    if (colorPixels() != predictedIdle || instance.displayedAnimationFrame != .5f)
        throw std::runtime_error("The shared world clock must not advance an explicitly timed idle pose");
    instance.idleSeconds = .5;
    layer.markAnimationClockChanged(0); renderer.updateZombies(layer);
    renderer.render(camera, .75);
    if (instance.displayedAnimationFrame != 1 || colorPixels() == predictedIdle)
        throw std::runtime_error("An idle-clock update must refresh the rendered pose without changing bounds");
    instance.idleSeconds = -1;
    layer.markAnimationClockChanged(0); renderer.updateZombies(layer);
    renderer.render(camera, .25);
    if (colorPixels() != predictedIdle || instance.displayedAnimationFrame != .5f)
        throw std::runtime_error("Removing an explicit idle clock must restore the shared animation clock");
    instance.walking = true; instance.walkSeconds = .375; instance.idleSeconds = .9;
    layer.markAnimationClockChanged(0);
    instance.displayedAnimationFrame = -1;
    if (std::abs(viewer::sampleZombiePose(asset, instance, 0)[0][3].y - .5f) > .0001f)
        throw std::runtime_error("An explicit idle clock must not change CPU locomotion sampling");
    layer.markRenderChanged(0, false); renderer.updateZombies(layer);
    renderer.render(camera, 0);
    const auto walking = colorPixels();
    if (instance.displayedAnimationFrame != .75f || instance.displayedAnimationClip != 1 || renderer.zombieUpdateStats().clockOnly)
        throw std::runtime_error("An explicit idle clock must not change the displayed locomotion pose");
    instance.idleSeconds = 0;
    layer.markAnimationClockChanged(0); renderer.updateZombies(layer);
    renderer.render(camera, .75);
    if (colorPixels() != walking)
        throw std::runtime_error("Changing either idle clock must leave a stopped locomotion clock unchanged");
    viewer::Renderer::checkErrors("explicit zombie idle clocks");
}

void renderAnimationTransitions() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    auto& asset = layer.assets.front();
    const auto addPose = [&](viewer::BoneFrames& poses, float height) {
        for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
            poses.push_back(glm::translate(glm::mat4(1), {0, height, 0}));
    };
    for (const float y : {.75f, 1.1f}) addPose(asset.boneFrames, y);
    for (const float y : {.2f, .6f, 1.f}) addPose(asset.walkClip->boneFrames, y);
    for (const float y : {-.4f, .3f}) addPose(asset.runClip->boneFrames, y);
    layer.instances.emplace_back();
    auto& instance = layer.instances[0]; instance.walking = true; instance.idleSeconds = 0;
    layer.capsuleAssets.resize(1);
    viewer::ZombieBoneCapsule capsule;
    capsule.bone = 0; capsule.a = capsule.b = markerCenter(0, 0); capsule.radius = .12f;
    layer.capsuleAssets[0].capsules.push_back(capsule);
    viewer::Camera camera; camera.setPosition({0, .5f, 6}); camera.setOrientation(-90, 0);
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    layer.releaseAnimationVertices();
    renderer.resize(width, height); renderer.setZombieDistanceDetail(false); renderer.setShadows(false);
    renderer.setHaze(false); renderer.setGroundFog(false);
    const auto draw = [&](double seconds, bool clockOnly = false) {
        if (clockOnly) layer.markAnimationClockChanged(0);
        else layer.markRenderChanged(0, false);
        renderer.updateZombies(layer); renderer.render(camera, seconds);
        double sum = 0; std::size_t count = 0;
        const auto pixels = colorPixels();
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            const auto p = std::size_t((y * width + x) * 3);
            if (pixels[p] > 200 && pixels[p + 1] < 20 && pixels[p + 2] < 20) { sum += y; ++count; }
        }
        if (!count) throw std::runtime_error("Transition marker disappeared");
        return sum / count;
    };
    const double before = draw(1);
    instance.walking = false;
    if (std::abs(draw(1) - before) > 1 || !instance.displayedAnimationBlend)
        throw std::runtime_error("Stopping locomotion must begin at the last rendered pose");
    const double middle = draw(1.09, true);
    const auto pose = viewer::sampleZombiePose(asset, instance, 1.09);
    if (std::abs(pose[0][3].y - .475f) > .0001f || middle <= before + 5)
        throw std::runtime_error("The transition did not interpolate its visible geometry");
    const viewer::CollisionWorld empty(viewer::Model{});
    const auto blendedHit = renderer.traceZombieShot({-.38f, .475f, 6}, {0, 0, -1}, empty);
    const auto idleHit = renderer.traceZombieShot({-.38f, .75f, 6}, {0, 0, -1}, empty);
    if (!blendedHit || idleHit)
        throw std::runtime_error("Hit queries must follow the displayed blend instead of the target idle pose: blend=" +
            std::to_string(bool(blendedHit)) + " idle=" + std::to_string(bool(idleHit)));
    instance.walking = instance.running = true;
    if (std::abs(draw(1.10) - middle) > 1)
        throw std::runtime_error("An interrupted blend must retain its currently displayed pose");
    draw(1.30);
    if (instance.displayedAnimationBlend || renderer.zombiePaletteStats().resident != 0 ||
        std::abs(viewer::sampleZombiePose(asset, instance, 0)[0][3].y + .4f) > .0001f)
        throw std::runtime_error("A completed transition must release its temporary skinning palette");

    instance.activeRagdoll = true; instance.attackClip = 0;
    instance.ragdollBones.assign(2, glm::translate(glm::mat4(1), {0, 1.4f, 0}));
    const double physical = draw(2);
    instance.activeRagdoll = false; instance.walking = instance.running = false; instance.ragdollBones.clear();
    if (std::abs(draw(2.01) - physical) > 1)
        throw std::runtime_error("An ending physical attack must blend from its last solved pose");
    draw(2.3);
    instance.walking = true; draw(2.31); draw(2.32);
    instance.activeRagdoll = true; instance.ragdollPoseVersion = 2;
    instance.ragdollBones.assign(2, glm::translate(glm::mat4(1), {0, 1.4f, 0}));
    if (std::abs(draw(2.33) - physical) > 1 || renderer.zombiePaletteStats().uploaded != 1)
        throw std::runtime_error("An attack interrupting a blend must replace its independently versioned palette");
    instance.activeRagdoll = instance.walking = false; instance.ragdollBones.clear();
    draw(2.34); draw(2.6);
    camera.setPosition({0, .5f, 25});
    draw(3);
    instance.walking = true;
    draw(3.01);
    if (instance.displayedAnimationBlend || renderer.zombiePaletteStats().needed != 0)
        throw std::runtime_error("Distant crowds must retain shared baked animation without CPU blends");
    viewer::Renderer::checkErrors("zombie animation transitions");
}

void traceLastRenderedZombiePose() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    auto& asset = layer.assets.front();
    for (const float height : {.75f, 1.1f})
        for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
            asset.boneFrames.push_back(glm::translate(glm::mat4(1), {0, height, 0}));
    for (const float height : {.2f, .6f, 1.f})
        for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
            asset.walkClip->boneFrames.push_back(glm::translate(glm::mat4(1), {0, height, 0}));
    layer.capsuleAssets.resize(1);
    viewer::ZombieBoneCapsule capsule;
    capsule.bone = 0; capsule.a = capsule.b = markerCenter(0, 0); capsule.radius = .12f;
    layer.capsuleAssets[0].capsules.push_back(capsule);
    layer.instances.resize(3);
    layer.instances[0].transform = layer.instances[0].restTransform = layer.instances[0].restRoot =
        glm::translate(glm::mat4(1), {0, 0, -3});
    layer.instances[2].transform = layer.instances[2].restTransform = layer.instances[2].restRoot =
        glm::translate(glm::mat4(1), {1000, 0, 0});
    viewer::Camera camera;
    camera.setPosition({0, .925f, 10}); camera.setOrientation(-90, 0);
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.resize(width, height); renderer.setZombieDistanceDetail(false); renderer.setShadows(false);
    renderer.setHaze(false); renderer.setGroundFog(false);
    const viewer::CollisionWorld empty(viewer::Model{});
    const glm::vec3 origin(-.38f, .925f, 10), direction(0, 0, -1);
    if (renderer.traceZombieShot(origin, direction, empty))
        throw std::runtime_error("A zombie cannot be claimed before its first camera draw");
    renderer.render(camera, .25);
    auto hit = renderer.traceZombieShot(origin, direction * 3.f, empty);
    if (!hit || hit->claim.zombie != 1 || std::abs(hit->distance - 9.88f) > .001f)
        throw std::runtime_error("Displayed hit query must select the nearest actor rather than the lowest stable ID");
    // Snapshot playback can replace the source before this renderer is updated.
    // Both cached placement and the exact displayed frame must survive that gap.
    auto& moved = layer.instances[1];
    moved.transform = moved.restTransform = moved.restRoot = glm::translate(glm::mat4(1), {100, 0, 0});
    moved.walking = true; moved.walkSeconds = .375; moved.displayedAnimationFrame = -1;
    hit = renderer.traceZombieShot(origin, direction, empty);
    if (!hit || hit->claim.zombie != 1 || std::abs(hit->claim.point.y) > .001f ||
        std::abs(hit->distance - 9.88f) > .001f || moved.displayedAnimationFrame != -1 ||
        layer.damage().injury(1))
        throw std::runtime_error("Read-only hit query must use the last rendered pose after source playback advances");
    viewer::Model wall;
    wall.materials.emplace_back();
    auto& primitive = wall.primitives.emplace_back();
    for (const auto position : {glm::vec3(-2, -1, 5), glm::vec3(2, -1, 5),
                                glm::vec3(2, 3, 5), glm::vec3(-2, 3, 5)}) {
        viewer::Vertex vertex; vertex.position = position; primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0, 1, 2, 0, 2, 3};
    wall.draws.push_back({0, glm::mat4(1), "wall"});
    const viewer::CollisionWorld blocked(wall);
    if (renderer.traceZombieShot(origin, direction, blocked))
        throw std::runtime_error("Client hit query must reject a displayed zombie behind scene geometry");
    if (renderer.traceZombieShot({999.62f, .925f, 10}, direction, empty))
        throw std::runtime_error("Actors outside the last camera draw must not receive client hit claims");
    camera.setOrientation(90, 0);
    renderer.render(camera, .25);
    if (renderer.traceZombieShot(origin, direction, empty))
        throw std::runtime_error("An actor leaving the camera draw must retire its cached hit pose");
    viewer::Renderer::checkErrors("last-rendered zombie hit queries");
}

void traceLastRenderedPhysicalAttack() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    auto& asset = layer.assets[0];
    for (int frame = 0; frame < 2; ++frame)
        for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
            asset.boneFrames.push_back(glm::translate(glm::mat4(1), {0, .75f, 0}));
    layer.capsuleAssets.resize(1);
    viewer::ZombieBoneCapsule capsule;
    capsule.bone = 0; capsule.a = capsule.b = markerCenter(0, 0); capsule.radius = .12f;
    layer.capsuleAssets[0].capsules.push_back(capsule);
    layer.instances.emplace_back();
    layer.setRagdollPalette(0, std::vector<glm::mat4>(2, glm::translate(glm::mat4(1), {0, .75f, 0})), true);
    viewer::Camera camera;
    camera.setPosition({0, .75f, 10}); camera.setOrientation(-90, 0);
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.resize(width, height); renderer.setZombieDistanceDetail(false); renderer.setShadows(false);
    renderer.setHaze(false); renderer.setGroundFog(false);
    layer.releaseAnimationVertices();
    const viewer::CollisionWorld empty(viewer::Model{});
    const glm::vec3 origin(-.38f, .75f, 10), direction(0, 0, -1);
    renderer.render(camera, 0);
    if (!renderer.traceZombieShot(origin, direction, empty))
        throw std::runtime_error("A displayed physical attacker must remain shootable");
    layer.setRagdollPalette(0, std::vector<glm::mat4>(2, glm::translate(glm::mat4(1), {3, .75f, 0})), true);
    if (!renderer.traceZombieShot(origin, direction, empty))
        throw std::runtime_error("A newer physical source pose replaced the last displayed hit palette");
    renderer.updateZombies(layer); renderer.render(camera, 0);
    if (renderer.traceZombieShot(origin, direction, empty) ||
        !renderer.traceZombieShot(origin + glm::vec3(3, 0, 0), direction, empty))
        throw std::runtime_error("Physical attacker hit queries failed to follow the rendered palette");
    camera.setOrientation(90, 0); renderer.render(camera, 0);
    if (renderer.traceZombieShot(origin + glm::vec3(3, 0, 0), direction, empty))
        throw std::runtime_error("Hidden physical attacker retained its displayed hit palette");
    viewer::Renderer::checkErrors("last-rendered active attack hit queries");
}

void traceLastRenderedWoundMask(bool head) {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    auto& asset = layer.assets.front();
    asset.ragdollBones[std::size_t(head ? viewer::RagdollPart::head : viewer::RagdollPart::torso)] = 0;
    asset.skeleton[0].name = head ? "head" : "torso";
    for (const float height : {.75f, 1.1f})
        for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
            asset.boneFrames.push_back(glm::translate(glm::mat4(1), {0, height, 0}));
    // Closure buffers must include both attacks with the exterior's offsets.
    const auto frames = asset.animation[0].frames;
    for (auto* clip : {&asset.attackLeftClip, &asset.attackRightClip}) {
        *clip = viewer::BakedAnimationClip{"attack", 1, 2, asset.totalFrameCount(), asset.boneFrames, false};
        asset.animation[0].frames.insert(asset.animation[0].frames.end(), frames.begin(),
                                         frames.begin() + 2 * asset.model.primitives[0].vertices.size());
    }
    layer.capsuleAssets.resize(1);
    viewer::ZombieBoneCapsule capsule;
    capsule.bone = 0; capsule.a = capsule.b = markerCenter(0, 0); capsule.radius = .12f;
    capsule.headshot = head;
    layer.capsuleAssets[0].capsules.push_back(capsule);
    layer.instances.emplace_back();
    viewer::Camera camera;
    camera.setPosition({0, .925f, 10}); camera.setOrientation(-90, 0);
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    layer.releaseAnimationVertices();
    if (asset.animation[0].frames.capacity() != 0)
        throw std::runtime_error("Wound rendering regression must run without CPU vertex frames");
    renderer.resize(width, height); renderer.setZombieDistanceDetail(false); renderer.setShadows(false);
    renderer.setHaze(false); renderer.setGroundFog(false);
    const viewer::CollisionWorld empty(viewer::Model{});
    const glm::vec3 origin(-.38f, .925f, 10), direction(0, 0, -1);
    const auto hits = [&] { return renderer.traceZombieShot(origin, direction, empty).has_value(); };
    const auto draw = [&] { renderer.updateZombies(layer); renderer.render(camera, .25); };
    draw();
    const auto intactPixels = colorPixels();
    if (!hits()) throw std::runtime_error("Intact displayed torso must accept its surface hit");
    layer.setWoundMask(0, {0x0f});
    if (!hits()) throw std::runtime_error("An unrendered new wound must not remove the previously displayed surface");
    draw();
    if (hits()) throw std::runtime_error("A displayed wound must remove its hit surface");
    if (colorPixels() == intactPixels) throw std::runtime_error("A new wound must change the rendered surface after CPU release");
    layer.setWoundMask(0, {0});
    if (hits()) throw std::runtime_error("An unrendered wound revision must not replace the cached displayed hole");
    draw();
    if (!hits()) throw std::runtime_error("Updating an existing sparse wound row must restore its displayed surface");
    layer.setWoundMask(0, {0x0f});
    if (!hits()) throw std::runtime_error("A sparse displayed mask must retain its own values after source mutation");
    draw();
    layer.setWoundMask(0, {});
    if (hits()) throw std::runtime_error("Removing the source wound must retain the displayed hole until its next draw");
    draw();
    if (!hits()) throw std::runtime_error("Retiring the sparse wound row must restore intact hit geometry");
    viewer::Renderer::checkErrors("last-rendered zombie wound masks");
}

void renderMappedCameraRecords() {
    // Two batches with different offsets. Multiple primitives share each
    // instance list and reuse their VAOs for shadows and early camera draws.
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(2,2));
    layer.assets.push_back(makeAsset(1,3));
    for (std::size_t id = 0; id < 5; ++id) {
        auto& actor = layer.instances.emplace_back();
        actor.asset = id % 2;
        actor.transform = glm::translate(glm::mat4(1),{float(id)*2.f-4.f,0,0});
        actor.phase = .07f*float(id);
    }
    viewer::Renderer renderer(viewer::Model{},VIEWER_SHADER_DIR,nullptr,&layer);
    renderer.resize(width,height);
    renderer.setPlayerAttributes(viewer::PlayerAttributes{});
    viewer::Camera camera;
    camera.setPosition({0,1,10});
    camera.setOrientation(-90,0);
    std::vector<std::vector<unsigned char>> reference;
    for (bool mapped : {false,true}) {
        if (!renderer.setPersistentZombieInstances(mapped)) return; // Optional on GL 3.3.
        for (int frame = 0; frame < 20; ++frame) {
            if (frame == 0 || frame == 5 || frame == 10) {
                layer.instances[0].transform[3].x = frame == 5 ? -1000.f : -4.f;
                layer.markTransformChanged(0);
                layer.instances[1].transform[3].y = frame == 0 ? 0.f : .5f;
                layer.markTransformChanged(1);
            }
            const bool early = frame == 14;
            renderer.setEarlyCrowd(early);
            renderer.updateZombies(layer);
            renderer.render(camera, frame/30.);
            const auto count = frame >= 5 && frame < 10 ? 4u : 5u;
            if (renderer.zombieVisibleCount() != count ||
                renderer.zombieRenderStats().mappedInstances != (mapped && !early ? count : 0))
                throw std::runtime_error("Incorrect persistent zombie camera list");
            // Readback completes the preceding draw before we recycle a ring segment.
            if (!mapped) reference.push_back(colorPixels());
            else if (colorPixels() != reference[frame])
                throw std::runtime_error("Mapped camera records differ from normal zombie uploads");
        }
    }
    renderer.setPersistentZombieInstances(false);
    renderer.render(camera,19/30.);
    if (renderer.zombieRenderStats().mappedInstances || colorPixels() != reference.back())
        throw std::runtime_error("Disabling mapped instances left a stale VAO binding");
    viewer::Renderer::checkErrors("persistent zombie camera instances");
}

void renderCameraRecordReuse() {
    viewer::ZombieLayer layer;
    // Sharing one mesh across all distances also exercises turning stepped
    // animation on and off without changing the actor's slot.
    layer.assets.push_back(makeAsset(1,2));
    for (float x : {-3.f,0.f,3.f}) {
        auto& actor = layer.instances.emplace_back();
        actor.transform = glm::translate(glm::mat4(1),{x,0,0});
        actor.phase = .3f + .1f*x;
    }
    viewer::Renderer renderer(viewer::Model{},VIEWER_SHADER_DIR,nullptr,&layer);
    renderer.resize(width,height);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setShadows(false);
    viewer::Camera camera;
    camera.setOrientation(-90,0);
    const auto draw = [&](float distance, double seconds) {
        camera.setPosition({0,.8f,distance});
        renderer.updateZombies(layer);
        renderer.render(camera,seconds);
    };
    const auto check = [&](float distance, double seconds, float hz) {
        draw(distance,seconds);
        if (renderer.zombieVisibleCount()!=3) throw std::runtime_error("Partial camera list after slot reuse");
        const auto image = colorPixels();
        for (const auto& actor : layer.instances) {
            const auto frame = viewer::animatedFrame(1,2,seconds,actor.phase);
            const auto expected = hz ? std::floor(std::floor(frame / 2 * hz) / hz * 2) : frame;
            if (actor.displayedAnimationFrame!=expected || actor.displayedAnimationClip!=0)
                throw std::runtime_error("Reused camera slot published a stale or incorrectly wrapped idle pose");
        }
        layer.invalidateRenderData();
        draw(distance,seconds);
        if (colorPixels()!=image) throw std::runtime_error("Reused camera records differ from a fresh upload");
    };
    draw(10,.25);
    check(100,.27,5);
    check(60,.57,10);
    check(10,std::nextafter(1.,0.),0);
    // Drop the first ID so both remaining actors change slots, then restore it.
    layer.instances[0].transform[3].x = -1000;
    layer.markTransformChanged(0);
    draw(10,.38);
    if (renderer.zombieVisibleCount()!=2 || layer.instances[0].displayedAnimationFrame!=-1)
        throw std::runtime_error("Camera list shrink retained a departed actor");
    layer.instances[0].transform[3].x = -3;
    layer.markTransformChanged(0);
    check(10,.38,0);
    layer.instances[1].transform[3].y = 1;
    layer.instances[2].phase = 2.25f;
    layer.markRenderChanged(1);
    layer.markRenderChanged(2,false);
    check(10,.25,0);
    renderer.setPlayerAttributes(viewer::PlayerAttributes{});
    renderer.setEarlyCrowd(true);
    draw(10,.44);
    layer.instances[1].transform[3].x += .4f;
    layer.markTransformChanged(1);
    check(10,.46,0);
    // Camera-only culling must retire the slot even without an actor update.
    camera.setOrientation(90,0);
    draw(10,.48);
    if (renderer.zombieVisibleCount()!=0 || layer.instances[1].displayedAnimationFrame!=-1)
        throw std::runtime_error("Turning away retained a visible zombie");
    camera.setOrientation(-90,0);
    check(10,.50,0);
    renderer.setEarlyCrowd(false);
    check(10,.52,0);
    viewer::Renderer::checkErrors("camera record reuse");
}

void renderPosePublicationChanges() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1,2));
    layer.lodAssets.resize(1);
    for (int level=0;level<3;++level) layer.lodAssets[0].push_back(layer.assets[0]);
    for (std::size_t id=0;id<4;++id) {
        viewer::ZombieInstance instance;
        instance.phase=float(id)*.25f;
        instance.transform=glm::translate(glm::mat4(1),{id==3 ? 1000.f : -3.f+3.f*float(id),0,0});
        layer.instances.push_back(instance);
    }
    viewer::Camera camera;
    camera.setPosition({0,.8f,100});camera.setOrientation(-90,0);
    const auto configure=[](viewer::Renderer& renderer) {
        renderer.resize(width,height);renderer.setShadows(false);
        renderer.setHaze(false);renderer.setGroundFog(false);
    };
    const auto requireCounts=[](const viewer::Renderer& renderer,std::size_t publications,std::size_t retirements) {
        const auto& stats=renderer.zombieRenderStats();
        if (stats.posePublications!=publications || stats.poseRetirements!=retirements)
            throw std::runtime_error("Pose publication must count only actors whose authoritative fields changed");
    };
    viewer::Renderer first(viewer::Model{},VIEWER_SHADER_DIR,nullptr,&layer);
    configure(first);first.render(camera,0);
    if (first.zombieVisibleCount()!=3 || first.zombieRenderStats().cameraLevels[3]!=3 ||
        layer.instances[0].displayedAnimationFrame!=0 || layer.instances[1].displayedAnimationFrame!=0 ||
        layer.instances[2].displayedAnimationFrame!=0 || layer.instances[3].displayedAnimationFrame!=-1)
        throw std::runtime_error("Publication fixture must show three independently phased actors at far LOD");
    requireCounts(first,3,0);
    const auto initial=colorPixels();
    first.render(camera,0);requireCounts(first,0,0);
    if (colorPixels()!=initial) throw std::runtime_error("Skipping unchanged publication must preserve rendered poses");
    // At 5 Hz with this two-frame idle clip, only the phase-.5 actor enters
    // the second baked frame. Advancing inside that same step changes none.
    first.render(camera,.11);requireCounts(first,1,0);
    if (layer.instances[0].displayedAnimationFrame!=0 || layer.instances[1].displayedAnimationFrame!=0 ||
        layer.instances[2].displayedAnimationFrame!=1)
        throw std::runtime_error("Far animation must publish only the actor whose stepped pose advanced");
    first.render(camera,.12);requireCounts(first,0,0);
    layer.instances[0].transform=glm::translate(glm::mat4(1),{1000,0,0});
    layer.instances[3].transform=glm::translate(glm::mat4(1),{-3,0,0});
    layer.markRenderChanged(0);layer.markRenderChanged(3);first.updateZombies(layer);
    if (layer.instances[0].displayedAnimationFrame!=0 || layer.instances[3].displayedAnimationFrame!=-1)
        throw std::runtime_error("Renderer preparation must preserve the last displayed pose until rendering");
    first.render(camera,.12);requireCounts(first,1,1);
    if (layer.instances[0].displayedAnimationFrame!=-1 || layer.instances[3].displayedAnimationFrame!=1)
        throw std::runtime_error("Partial camera exit and entry must retire and publish only their own source IDs");
    const auto crossed=colorPixels();
    first.setZombieCulling(false);first.render(camera,.12);requireCounts(first,0,0);
    if (colorPixels()!=crossed) throw std::runtime_error("Incremental publication must preserve exact culled/unculled pixels");
    first.setZombieCulling(true);

    viewer::Renderer second(viewer::Model{},VIEWER_SHADER_DIR,nullptr,&layer);
    configure(second);
    auto otherCamera=camera;otherCamera.setPosition({78,.8f,100});
    second.render(otherCamera,.81);requireCounts(second,1,0);
    if (second.zombieVisibleCount()!=1 || layer.instances[2].displayedAnimationFrame!=0)
        throw std::runtime_error("Second renderer must publish its different time for the one overlapping actor");
    second.render(otherCamera,.81);requireCounts(second,0,0);
    first.render(camera,.12);requireCounts(first,1,0);
    if (layer.instances[2].displayedAnimationFrame!=1)
        throw std::runtime_error("A renderer must restore the actual pose changed by another renderer");
    otherCamera.setPosition({-78,.8f,100});
    second.render(otherCamera,.81);requireCounts(second,1,1);
    if (second.zombieVisibleCount()!=1 || layer.instances[2].displayedAnimationFrame!=-1 ||
        layer.instances[3].displayedAnimationFrame!=0)
        throw std::runtime_error("A second camera must merge its own entry/exit IDs without stale pose caching");
    first.render(camera,.12);requireCounts(first,2,0);
    if (layer.instances[2].displayedAnimationFrame!=1 || layer.instances[3].displayedAnimationFrame!=1)
        throw std::runtime_error("Last writer must restore both a retired pose and another renderer's changed pose");
    viewer::Renderer::checkErrors("incremental displayed zombie pose publication");
}

void paletteGrowthAndReuse() {
    viewer::ZombiePaletteCache cache(20, 2, 160);
    std::vector<glm::mat4> original(2, glm::translate(glm::mat4(1), {1, 2, 3}));
    cache.beginFrame();
    const auto first = cache.request(0, 1, original);
    cache.flush();
    const auto initialBytes = cache.stats().storageBytes;
    cache.beginFrame();
    std::vector<glm::mat4> changed(2, glm::translate(glm::mat4(1), {7, 8, 9}));
    // The first palette is hidden while enough others arrive to grow storage.
    for (std::size_t i = 1; i <= 9; ++i) cache.request(i, 1, changed);
    cache.flush();
    if (cache.stats().storageBytes <= initialBytes || cache.stats().uploaded != 9 || cache.stats().uploadCalls != 1)
        throw std::runtime_error("Adjacent dirty slots must share one upload during GPU storage growth");
    cache.beginFrame();
    cache.request(0, 1, original);
    cache.flush();
    if (cache.stats().uploaded != 0) throw std::runtime_error("Growing must preserve a hidden settled palette");
    const auto read = [&](float offset) {
        glBindTexture(GL_TEXTURE_BUFFER, cache.texture());
        GLint buffer = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_BUFFER, 0, GL_TEXTURE_BUFFER_DATA_STORE_BINDING, &buffer);
        glBindBuffer(GL_TEXTURE_BUFFER, static_cast<GLuint>(buffer));
        std::vector<glm::mat4> palette(2);
        glGetBufferSubData(GL_TEXTURE_BUFFER, static_cast<GLintptr>(offset * sizeof(glm::mat4)),
                          static_cast<GLsizeiptr>(palette.size() * sizeof(glm::mat4)), palette.data());
        glBindBuffer(GL_TEXTURE_BUFFER, 0);
        glBindTexture(GL_TEXTURE_BUFFER, 0);
        viewer::Renderer::checkErrors("resident palette readback");
        return palette;
    };
    if (read(first) != original) throw std::runtime_error("GPU copy must preserve actual hidden palette contents");
    cache.release(0);
    cache.beginFrame();
    const auto reused = cache.request(10, 1, changed); // Same revision, different owner.
    cache.flush();
    if (reused != first || cache.stats().uploaded != 1 || read(reused) != changed)
        throw std::runtime_error("Reused slots must overwrite the previous corpse regardless of revision equality");
    cache.beginFrame();
    cache.request(1, 2, original);
    cache.request(2, 2, original);
    cache.request(4, 2, original);
    cache.flush();
    if (cache.stats().uploaded != 3 || cache.stats().uploadCalls != 2)
        throw std::runtime_error("Merge only adjacent changed slots, retaining gaps in GPU storage");
    viewer::ZombiePaletteCache limited(2, 2, 8); // Only one palette fits.
    limited.beginFrame();
    limited.request(0, 1, original);
    limited.flush();
    limited.beginFrame();
    bool rejected = false;
    try { limited.request(1, 1, changed); } catch (const std::runtime_error&) { rejected = true; }
    if (!rejected) throw std::runtime_error("Slots must respect the hardware texture-buffer capacity");
    limited.release(0);
    limited.request(1, 1, changed);
    limited.flush();
}

void renderDistantHeadSurfaces() {
    viewer::ZombieLayer layer;
    auto asset = makeAsset(1, 2);
    asset.walkClip.reset();
    asset.runClip.reset();
    auto& primitive = asset.model.primitives[0];
    // Emulate a face overlay 3 mm in front of a skull at sniper distance.
    // Equal quantized depths must not merge the two surfaces.
    for (std::size_t v = 0; v < primitive.vertices.size(); ++v) {
        auto& vertex = primitive.vertices[v];
        vertex.position -= markerCenter(0, v / 4);
        vertex.position.y += 1.7f;
        vertex.position.z = v < 4 ? 0.003f : 0;
    }
    auto& animation = asset.animation[0];
    animation.skinning.clear();
    animation.frames.clear();
    for (int frame = 0; frame < 2; ++frame)
        for (const auto& vertex : primitive.vertices)
            animation.frames.push_back({glm::vec4(vertex.position, 1), glm::vec4(vertex.normal, 0)});
    // Draw the skull first, then the face. The face must pass the depth test.
    std::rotate(primitive.indices.begin(), primitive.indices.begin() + 6, primitive.indices.end());
    layer.assets.push_back(std::move(asset));
    layer.instances.emplace_back();
    viewer::Camera camera;
    camera.look(0, 200);
    camera.cycleViewMode();
    camera.cycleViewMode();
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.setZombieDistanceDetail(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    for (const float x : {-0.05f, 0.0f, 0.05f}) {
        camera.setPosition({x, 1.7f, 300});
        renderer.render(camera, 0);
        std::array<unsigned char, 3 * 3 * 3> pixels{};
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(width / 2 - 1, height / 2 - 1, 3, 3, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        viewer::Renderer::checkErrors("distant head surface readback");
        for (std::size_t pixel = 0; pixel < 9; ++pixel)
            if (pixels[pixel * 3] != 255 || pixels[pixel * 3 + 1] != 0 || pixels[pixel * 3 + 2] != 0)
                throw std::runtime_error("Zoomed sight must resolve the face ahead of the skull at 300 m");
    }
}

void renderDistanceLods() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    auto& base = layer.assets[0];
    // Match the shipped rigs: bind vertices in centimeters, baked frames in
    // meters. A raw bind box must never contaminate living visibility/LOD.
    for (auto& vertex : base.model.primitives[0].vertices) vertex.position *= 100;
    base.boneFrames.assign(4, glm::scale(glm::mat4(1), glm::vec3(.01f)));
    for (std::size_t bone = 0; bone < 2; ++bone) {
        base.boneFrames[bone][3].y = .75f;
        base.boneFrames[2 + bone][3].y = 1.1f;
    }
    layer.lodAssets.resize(1);
    for (int level = 1; level <= 3; ++level) {
        auto lod = base;
        auto& indices = lod.model.primitives[0].indices;
        if (level == 2) indices.erase(indices.begin(), indices.begin() + 6); // Blue marker only.
        else indices.resize(level == 3 ? 3 : 6); // Red marker only.
        layer.lodAssets[0].push_back(std::move(lod));
    }
    layer.instances.resize(1);
    viewer::Camera camera;
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.resize(width, height);
    renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    const auto renderAt = [&](float distance) {
        camera.setPosition(glm::vec3(0, 1, 0) - camera.direction() * distance);
        renderer.updateZombies(layer);
        renderer.render(camera, .25);
    };
    const auto markerPixels = [&](std::size_t channel) {
        std::vector<unsigned char> pixels(width * height * 3);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        std::size_t count = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 3)
            if (pixels[i + channel] == 255 && pixels[i + (channel + 1) % 3] == 0 &&
                pixels[i + (channel + 2) % 3] == 0) ++count;
        return count;
    };
    renderer.setSkipHighestDetail(true);
    renderAt(5);
    if (renderer.zombieRenderStats().cameraLevels[0] != 0 || renderer.zombieRenderStats().cameraLevels[1] != 1 ||
        markerPixels(0) == 0 || markerPixels(2) != 0)
        throw std::runtime_error("Highest-detail restriction must use the LOD1 mesh even at close range");
    renderer.setSkipHighestDetail(false);
    renderAt(5);
    if (renderer.zombieRenderStats().cameraLevels[0] != 1 || markerPixels(2) == 0)
        throw std::runtime_error("Disabling the detail restriction must restore the original mesh");
    renderAt(20);
    if (renderer.zombieRenderStats().cameraLevels[1] != 1 || markerPixels(0) == 0 || markerPixels(2) != 0)
        throw std::runtime_error("LOD1 must draw its red marker mesh");
    if (layer.instances[0].displayedAnimationFrame != .5f ||
        std::abs(viewer::sampleZombiePose(base, layer.instances[0], .25)[0][3].y - .925f) > .0001f)
        throw std::runtime_error("Smooth LOD1 must publish the interpolated hit/ragdoll pose");
    renderer.render(camera, .26);
    if (std::abs(layer.instances[0].displayedAnimationFrame - .52f) > .0001f)
        throw std::runtime_error("Smooth LOD1 animation must advance on consecutive render frames");
    renderAt(60);
    if (renderer.zombieRenderStats().cameraLevels[2] != 1 || markerPixels(2) == 0 || markerPixels(0) != 0)
        throw std::runtime_error("LOD2 must draw its blue marker mesh");
    if (layer.instances[0].displayedAnimationFrame != 0)
        throw std::runtime_error("Smooth LOD1 must preserve stepped LOD2 animation");
    renderAt(120);
    if (renderer.zombieRenderStats().cameraLevels[3] != 1 || renderer.zombieRenderStats().cameraTriangles != 1)
        throw std::runtime_error("Far camera must draw the lowest mesh");
    if (layer.instances[0].displayedAnimationFrame != 0)
        throw std::runtime_error("Smooth LOD1 must preserve stepped LOD3 animation");
    renderAt(220);
    if (renderer.zombieVisibleCount() != 0 || renderer.zombieVisibilityStats().cameraRegionRejectedGroups != 1 ||
        renderer.zombieVisibilityStats().cameraGroupTests != 0)
        throw std::runtime_error("Far camera must reject the group before camera frustum work");
    camera.cycleViewMode();
    renderAt(220);
    if (renderer.zombieVisibleCount()!=1)
        throw std::runtime_error("Scope projection must extend the early camera range");
    camera.cycleViewMode();camera.cycleViewMode();
    // A cut-off ragdoll remains a caster, sharing one palette across mesh LODs.
    auto& corpse = layer.instances[0];
    corpse.ragdoll = true;
    corpse.ragdollBones.assign(2, glm::scale(glm::mat4(1), glm::vec3(.01f)));
    corpse.ragdollPoseVersion = 1;
    layer.markRenderChanged(0);
    renderer.setShadows(true); renderer.setZombieDrawDistance(1);
    renderAt(20);
    if (renderer.zombieVisibleCount() != 0 || renderer.zombieRenderStats().shadowLevels[3] != 1 ||
        renderer.zombiePaletteStats().uploaded != 1)
        throw std::runtime_error("Distance-culled corpse must retain its LOD3 shadow and initial palette");
    renderer.render(camera, .25);
    if (renderer.zombiePaletteStats().uploaded != 0)
        throw std::runtime_error("LOD shadow must reuse a settled palette");
    renderer.setZombieDrawDistance(0);
    renderAt(20);
    if (renderer.zombieRenderStats().cameraLevels[1] != 1 || renderer.zombiePaletteStats().needed != 1 ||
        renderer.zombiePaletteStats().uploaded != 0)
        throw std::runtime_error("Camera/shadow LODs must share one persistent palette");
    viewer::Renderer::checkErrors("distance LOD rendering");
}

void renderOutlyingLodBounds() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1, 2));
    auto& base = layer.assets.front();
    // As in authored assets, bind vertices use centimeters and VAT uses meters.
    for (auto& vertex : base.model.primitives[0].vertices) vertex.position *= 100;
    layer.lodAssets.resize(1);
    layer.lodAssets[0] = {base, base, base};
    auto& lod = layer.lodAssets[0].back();
    auto& primitive = lod.model.primitives[0];
    for (std::size_t frameVertex = 0; frameVertex < lod.animation[0].frames.size(); ++frameVertex) {
        const auto vertex = frameVertex % primitive.vertices.size();
        // Enlarge the markers so the far-LOD capture resolves them clearly.
        const auto offset = primitive.vertices[vertex].position * .04f + glm::vec3(-100, 0, 0);
        lod.animation[0].frames[frameVertex].position += glm::vec4(offset, 0);
    }
    for (auto& vertex : primitive.vertices)
        vertex.position = vertex.position * 5.f + glm::vec3(-10000, 0, 0);
    layer.instances.emplace_back();
    layer.instances[0].transform = glm::translate(glm::mat4(1), {100, 0, 0});
    viewer::Camera camera;
    camera.setPosition({0, .75f, 100});
    camera.setOrientation(-90, 0);
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.resize(width, height);
    renderer.setZombieDrawDistance(0);
    renderer.setShadows(false); renderer.setHaze(false); renderer.setGroundFog(false);
    const auto checkVisible = [&] {
        renderer.render(camera, 0);
        if (renderer.zombieVisibleCount() != 1 || renderer.zombieRenderStats().cameraLevels[3] != 1)
            throw std::runtime_error("An outlying LOD must remain visible when the original mesh is outside the frustum");
        const auto pixels = colorPixels();
        std::size_t red = 0, blue = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 3) {
            red += pixels[i] == 255 && pixels[i + 1] == 0 && pixels[i + 2] == 0;
            blue += pixels[i] == 0 && pixels[i + 1] == 0 && pixels[i + 2] == 255;
        }
        if (red < 4 || blue < 4)
            throw std::runtime_error("Outlying LOD markers must actually reach the capture");
        renderer.setZombieCulling(false);
        renderer.render(camera, 0);
        if (colorPixels() != pixels)
            throw std::runtime_error("LOD bounds culling must match drawing without culling");
        renderer.setZombieCulling(true);
    };
    checkVisible();

    // Now both original and LOD baked bounds are outside the view. Only the
    // live palette applied to the outlying LOD bind vertices brings it back.
    auto& instance = layer.instances[0];
    instance.transform = glm::translate(glm::mat4(1), {300, 0, 0});
    auto bone = glm::scale(glm::mat4(1), glm::vec3(.01f));
    bone[3] = {-200, .75f, 0, 1};
    layer.setRagdollPalette(0, std::vector<glm::mat4>(base.skeleton.size(), bone));
    renderer.updateZombies(layer);
    checkVisible();
    viewer::Renderer::checkErrors("outlying zombie LOD bounds");
}

void renderHalfRoundedAnimationBounds() {
    auto base=makeAsset(1,2);
    const auto vertices=base.model.primitives[0].vertices.size();
    for (std::size_t index=0;index<base.animation[0].frames.size();++index) {
        const auto corner=index%4, marker=(index%vertices)/4, frame=index/vertices;
        base.animation[0].frames[index].position={32, (corner<2 ? -1.f : 1.f)+float(marker)*3+float(frame%2)*.5f,0,1};
    }
    auto rounded=base;
    for (std::size_t index=0;index<rounded.animation[0].frames.size();++index)
        rounded.animation[0].frames[index].position.x=index%4==0 || index%4==3 ? 32.01f : 32.02f;
    // Amplify half rounding: original world X ends at 20, stored half X at
    // 31.25. The camera's left face lies near 25, leaving a visible clipped strip.
    const auto transform=glm::scale(glm::translate(glm::mat4(1),{-32000,0,0}),{1000,1,1});
    viewer::Camera camera;
    camera.setPosition({102,1,100});camera.setOrientation(-90,0);
    const viewer::VisibilityBounds original{{0,-1,0},{20.01f,4.5f,0}}, stored{{0,-1,0},{31.25f,4.5f,0}};
    const viewer::Frustum frustum(camera.projection(float(width)/height)*camera.view());
    if (frustum.intersects(original.minimum,original.maximum) || !frustum.intersects(stored.minimum,stored.maximum))
        throw std::runtime_error("Half-bounds fixture must cross the camera face only after rounding");
    for (const bool lodOnly:{true,false}) {
        viewer::ZombieLayer layer;
        layer.assets.push_back(lodOnly ? base : rounded);
        if (lodOnly) layer.lodAssets={{base,base,rounded}};
        layer.instances.emplace_back();layer.instances[0].transform=transform;
        viewer::Renderer renderer(viewer::Model{},VIEWER_SHADER_DIR,nullptr,&layer);
        renderer.resize(width,height);renderer.setZombieDrawDistance(0);renderer.setZombieDistanceDetail(lodOnly);
        renderer.setShadows(false);renderer.setHaze(false);renderer.setGroundFog(false);
        // LOD3 tests its independently expanded bounds. Full-detail playback
        // additionally tests both frame endpoints and their interpolated pose.
        for (const double seconds:{0.,.25,.5,.75}) {
            renderer.render(camera,seconds);
            if (renderer.zombieVisibleCount()!=1 || renderer.zombieRenderStats().cameraLevels[lodOnly ? 3 : 0]!=1)
                throw std::runtime_error("Decoded half positions must expand original and LOD rendering bounds");
            const auto pixels=colorPixels();
            std::size_t red=0,blue=0;
            for (std::size_t index=0;index<pixels.size();index+=3) {
                red+=pixels[index]==255 && pixels[index+1]==0 && pixels[index+2]==0;
                blue+=pixels[index]==0 && pixels[index+1]==0 && pixels[index+2]==255;
            }
            if (red<4 || blue<4) throw std::runtime_error("Half-rounded geometry must actually reach the camera capture");
            renderer.setZombieCulling(false);renderer.render(camera,seconds);
            if (colorPixels()!=pixels) throw std::runtime_error("Half bounds culling changed decoded camera geometry");
            renderer.setZombieCulling(true);
        }
        if (lodOnly) {
            viewer::SunLighting sunlight;sunlight.direction={0,1,1};
            auto shadowCamera=camera;
            shadowCamera.setPosition({147,1,50});shadowCamera.setOrientation(90,0);
            const viewer::Frustum light(viewer::sunShadowView(shadowCamera.position(),sunlight.direction).projectionView());
            if (light.intersects(original.minimum,original.maximum) || !light.intersects(stored.minimum,stored.maximum))
                throw std::runtime_error("Half-bounds fixture must cross the independent light face only after rounding");
            renderer.setLighting(sunlight);renderer.setShadows(true);renderer.render(shadowCamera,0);
            if (renderer.zombieVisibleCount()!=0 || renderer.zombieRenderStats().shadowLevels[3]!=1)
                throw std::runtime_error("Rounded LOD bounds must retain an offscreen sunlight caster");
        }
        viewer::Renderer::checkErrors("half-rounded zombie animation bounds");
    }
}

void renderSharedAnimationPositions() {
    auto asset = makeAsset(1, 2);
    asset.model.materials.front().unlit = false;
    for (auto& skin : asset.animation[0].skinning) {
        skin = {};
        skin.joints[1] = 1;
        skin.weights[1] = 1;
    }
    viewer::ZombieLayer reference, indexed;
    reference.assets.push_back(asset);
    reference.instances.emplace_back();
    // Split a corner to force a shared position and an odd frame stride.
    // Use the duplicate in the second triangle, and shift every later vertex.
    auto& mesh = asset.model.primitives[0];
    auto& animation = asset.animation[0];
    const auto vertex = mesh.vertices.front();
    const auto skin = animation.skinning.front();
    mesh.vertices.insert(mesh.vertices.begin() + 1, vertex);
    animation.skinning.insert(animation.skinning.begin() + 1, skin);
    for (auto& i : mesh.indices) if (i) ++i;
    mesh.indices[3] = 1;
    for (auto f = asset.totalFrameCount(); f-- > 0;) {
        const auto start = f * (mesh.vertices.size() - 1);
        const auto sample = animation.frames[start];
        animation.frames.insert(animation.frames.begin() + start + 1, sample);
    }
    indexed.assets.push_back(std::move(asset));
    indexed.instances.emplace_back();
    viewer::Model scene;
    viewer::Renderer a(scene, VIEWER_SHADER_DIR, nullptr, &reference);
    viewer::Renderer b(scene, VIEWER_SHADER_DIR, nullptr, &indexed);
    for (auto* renderer : {&a, &b}) {
        renderer->resize(width, height);
        renderer->setShadows(false);
        renderer->setHaze(false);
        renderer->setGroundFog(false);
    }
    viewer::Camera camera;
    camera.setPosition({0,.8f,5});
    camera.setOrientation(-90,0);
    const auto compare = [&](double seconds) {
        a.render(camera, seconds);
        const auto expected = colorPixels();
        b.render(camera, seconds);
        if (b.zombieVisibleCount() != 1 || colorPixels() != expected)
            throw std::runtime_error("Indexed animation changed a marker or its live second-joint influence");
        return expected;
    };
    const auto idle = compare(0);
    if (compare(.75) == idle) throw std::runtime_error("Shared animation test needs a moving marker");
    const std::vector<glm::mat4> pose{glm::mat4(1), glm::translate(glm::mat4(1), {0,.5f,0})};
    reference.setRagdollPalette(0, pose);
    indexed.setRagdollPalette(0, pose);
    a.updateZombies(reference);
    b.updateZombies(indexed);
    if (compare(1) == idle) throw std::runtime_error("Live second-joint pose did not animate the markers");
    viewer::Renderer::checkErrors("shared animation positions");
}

void renderAnimationFloatFallbackAndLivePalette() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(makeAsset(1,2));
    for (auto& sample:layer.assets[0].animation[0].frames) sample.position.x+=70000;
    layer.instances.emplace_back();
    layer.instances[0].transform=glm::translate(glm::mat4(1),{-70000,0,0});
    viewer::Camera camera;camera.setPosition({0,.8f,10});camera.setOrientation(-90,0);
    viewer::Renderer renderer(viewer::Model{},VIEWER_SHADER_DIR,nullptr,&layer);
    renderer.resize(width,height);renderer.setZombieDistanceDetail(false);renderer.setShadows(false);
    renderer.setHaze(false);renderer.setGroundFog(false);renderer.render(camera,0);
    const auto baked=colorPixels();
    std::size_t red=0,blue=0;
    for (std::size_t index=0;index<baked.size();index+=3) {
        red+=baked[index]==255 && baked[index+1]==0 && baked[index+2]==0;
        blue+=baked[index]==0 && baked[index+1]==0 && baked[index+2]==255;
    }
    if (renderer.zombieVisibleCount()!=1 || red<4 || blue<4)
        throw std::runtime_error("Finite animation outside half range must retain visible float32 geometry");
    layer.setRagdollPalette(0,std::vector<glm::mat4>(2,glm::translate(glm::mat4(1),{70000,.75f,0})));
    renderer.updateZombies(layer);renderer.render(camera,0);
    if (colorPixels()!=baked || renderer.zombiePaletteStats().uploadBytes!=2*sizeof(glm::mat4))
        throw std::runtime_error("Live bone palettes must retain full float32 coordinates and matrix storage");
    renderer.render(camera,0);
    if (renderer.zombiePaletteStats().uploaded!=0 || colorPixels()!=baked)
        throw std::runtime_error("Unchanged full-precision palettes must remain resident");
    viewer::Renderer::checkErrors("float32 animation fallback and live palettes");
}

void checkPreparedPaint(const viewer::AnimatedModel& original, const viewer::ZombieLayer& runtime) {
    const auto& base = runtime.assets.at(0).model;
    const auto& wear = base.images.at(0).rgba;
    if (wear == original.model.images.at(0).rgba)
        throw std::runtime_error("Prepared zombie still uses its embedded colour grid");
    const auto checkExterior = [&](const viewer::Model& model) {
        const auto& body = model.primitives.at(0);
        const auto texture = model.materials.at(body.material).baseColorTexture;
        if (texture < 0 || model.images.at(model.textures.at(texture).image).rgba != wear)
            throw std::runtime_error("Zombie exterior lost its shared wear texture");
        for (const auto& vertex : body.vertices)
            if (vertex.color.a != 1 || glm::vec3(vertex.color) == glm::vec3(1))
                throw std::runtime_error("Missing or transparent zombie colour");
    };
    checkExterior(base);
    for (const auto& lod : runtime.lodAssets.at(0)) {
        const auto& body = lod.model.primitives.at(0);
        if (lod.model.materials.at(body.material).baseColorTexture >= 0) checkExterior(lod.model);
        else for (const auto& vertex : body.vertices)
            if (vertex.color.a != 1 || glm::length(glm::vec3(vertex.color)) == 0)
                throw std::runtime_error("Invalid distant zombie colour");
    }
    for (const auto& part : runtime.dismembermentAssets.at(0).meshes) {
        checkExterior(part.model);
        const auto& cut = part.model.primitives.at(1);
        if (part.model.materials.at(cut.material).baseColorTexture >= 0)
            throw std::runtime_error("Exterior paint replaced the severed cap material");
    }
}

void renderAuthoredAssets(const std::filesystem::path& directory, const std::filesystem::path& screenshot,
                          bool prepared) {
    viewer::ZombieLayer layer;
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(directory))
        if (entry.path().extension() == ".glb") paths.push_back(entry.path());
    std::sort(paths.begin(), paths.end());
    if (paths.empty()) throw std::runtime_error("No authored assets found");
    for (const auto& path : paths) {
        auto asset = viewer::loadZombieModel(path);
        if (!asset.walkClip || !asset.runClip) throw std::runtime_error("Expected authored walk and run clips in " + path.string());
        const auto low = asset.model.boundsMin, high = asset.model.boundsMax;
        const auto normalization = glm::scale(glm::mat4(1), glm::vec3(1.8f / (high.y - low.y))) *
            glm::translate(glm::mat4(1), -glm::vec3((low.x + high.x) * 0.5f, low.y, (low.z + high.z) * 0.5f));
        const auto index = layer.assets.size();
        for (int state = 0; state < 3; ++state) {
            viewer::ZombieInstance instance;
            instance.asset = index;
            instance.restRoot = glm::translate(glm::mat4(1),
                {2.5f * (static_cast<float>(index) - static_cast<float>(paths.size() - 1) * 0.5f), 0, -3.0f * state});
            instance.transform = instance.restTransform = instance.restRoot * normalization;
            instance.walking = state != 0;
            instance.running = state == 2;
            instance.walkSeconds = 0.5;
            layer.instances.push_back(instance);
            // Independently compare sampled skinning against baked displayed
            // vertices for each real rig/clip, including wrap interpolation.
            const auto* clip = viewer::zombieAnimationClip(asset, instance);
            const auto count = clip ? clip->frameCount : asset.frameCount;
            const auto offset = clip ? clip->firstFrame : 0;
            const auto duration = clip ? clip->duration : asset.duration;
            const double seconds = duration * (1.0 - 0.25 / static_cast<double>(count));
            const auto pose = viewer::sampleAnimatedPose(asset, seconds, 0, clip);
            for (std::size_t p = 0; p < asset.animation.size(); ++p) {
                const auto& primitive = asset.model.primitives[p];
                const auto& animation = asset.animation[p];
                for (std::size_t v = 0; v < animation.skinning.size(); ++v) {
                    glm::vec4 skinned(0);
                    const auto& skin = animation.skinning[v];
                    for (std::size_t influence = 0; influence < 8; ++influence)
                        skinned += pose[skin.joints[influence]] * asset.skeleton[skin.joints[influence]].inverseBind *
                            glm::vec4(primitive.vertices[v].position, 1) * skin.weights[influence];
                    const auto baked = animation.frames[(offset + count - 1) * primitive.vertices.size() + v].position * 0.25f +
                                       animation.frames[offset * primitive.vertices.size() + v].position * 0.75f;
                    if (glm::length(skinned - baked) > 2e-4f)
                        throw std::runtime_error("Authored pose and displayed vertices disagree in " + path.string());
                }
            }
        }
        if (prepared) {
            auto runtime = viewer::loadZombieLayer(path, std::vector<glm::mat4>{glm::mat4(1)});
            const auto check = [&](const viewer::AnimatedModel& model) {
                if (!model.preparedAnimation || !model.bakedBounds)
                    throw std::runtime_error("Missing prepared animation for " + path.string());
                for (const auto& primitive : model.animation)
                    if (primitive.frames.capacity()) throw std::runtime_error("Runtime rebaked prepared frames");
            };
            check(runtime.assets.front());
            for (const auto& lod : runtime.lodAssets.front()) check(lod);
            for (const auto& part : runtime.dismembermentAssets.front().meshes) check(part);
            if (std::filesystem::is_regular_file(directory.parent_path() / "paint" / (path.stem().string() + ".png")))
                checkPreparedPaint(asset, runtime);
            if (runtime.instances.front().removed || runtime.assets.front().boneFrames != asset.boneFrames ||
                runtime.assets.front().model.boundsMin != low || runtime.assets.front().model.boundsMax != high)
                throw std::runtime_error("Prepared model changed the local simulation for " + path.string());
            asset = std::move(runtime.assets.front());
            layer.lodAssets.push_back(std::move(runtime.lodAssets.front()));
        } else layer.lodAssets.push_back(viewer::loadZombieLods(path, asset));
        layer.assets.push_back(std::move(asset));
    }
    viewer::Camera camera;
    camera.setPosition({0, 12, 20});
    camera.look(0, -150);
    viewer::Model ground;
    viewer::Primitive plane;
    for (const glm::vec3 position : {glm::vec3(-18, 0, 5), glm::vec3(18, 0, 5),
                                   glm::vec3(18, 0, -12), glm::vec3(-18, 0, -12)}) {
        viewer::Vertex vertex;
        vertex.position = position;
        vertex.normal = {0, 1, 0};
        vertex.color = {0.4f, 0.45f, 0.35f, 1};
        plane.vertices.push_back(vertex);
    }
    plane.indices = {0, 1, 2, 0, 2, 3};
    ground.primitives.push_back(std::move(plane));
    ground.draws.push_back({0, glm::mat4(1), "terrain"});
    viewer::Renderer renderer(ground, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width * 2, height * 2);
    renderer.updateZombies(layer);
    renderer.render(camera, 0.5);
    viewer::Renderer::checkErrors("authored locomotion asset render");
    if (!screenshot.empty()) renderer.writeScreenshot(screenshot);
    std::cout << "Verified " << layer.assets.size() << " authored rigs in idle/walk/run\n";
    for (std::size_t asset = 0; asset < layer.assets.size(); ++asset) {
        const auto feet = glm::vec3(layer.instances[asset * 3].restRoot[3]);
        if (!viewer::test::shootToKill(layer, feet + glm::vec3(0, 0.9f, 5), {0, 0, -1}, 0.5))
            throw std::runtime_error("Authored rig must activate its physics-owned palette");
    }
    for (int frame = 0; frame < 180; ++frame) layer.update(1.0f / 60);
    renderer.updateZombies(layer);
    renderer.render(camera, 0.5);
    if (renderer.zombiePaletteStats().uploaded != layer.assets.size())
        throw std::runtime_error("Every authored ragdoll must upload its initial visible palette");
    layer.synchronizePhysics();
    renderer.updateZombies(layer);
    renderer.render(camera, 0.5);
    if (renderer.zombiePaletteStats().uploaded != 0)
        throw std::runtime_error("Authored ragdoll palettes must persist across render frames");
    if (!screenshot.empty()) {
        const auto corpses = screenshot.parent_path() / (screenshot.stem().string() + "-ragdolls.ppm");
        renderer.writeScreenshot(corpses);
    }
}

// A controlled slide and stop on a supported floor, with a second stained
// actor and loose contents. Keep the scene clock separate from effect age.
void renderBloodSurfaces(const std::filesystem::path& path, const std::filesystem::path& screenshot) {
    auto layer = viewer::loadZombieLayer(path, std::vector<glm::mat4>{
        glm::translate(glm::mat4(1), {-.9f,0,-.7f}), glm::mat4(1)});
    viewer::Model model;
    const auto quad = [&](std::array<glm::vec3,4> corners, glm::vec3 normal) {
        auto& mesh = model.primitives.emplace_back();
        for (auto v : corners) mesh.vertices.push_back({v,normal,{},glm::vec4(.42f,.41f,.39f,1)});
        mesh.indices = {0,1,2,0,2,3};
        model.draws.push_back({model.primitives.size()-1,glm::mat4(1),"room"});
    };
    quad({{{-5,0,5},{5,0,5},{5,0,-2},{-5,0,-2}}},{0,1,0});
    quad({{{-5,0,-2},{5,0,-2},{5,4,-2},{-5,4,-2}}},{0,0,1});
    viewer::CollisionWorld world(model);
    auto& actor = layer.instances[1];
    const auto& asset = layer.assets[0];
    const auto pose = viewer::sampleZombiePose(asset,actor,0);
    std::vector<glm::mat4> palette;
    for (std::size_t i=0; i<pose.size(); ++i) palette.push_back(pose[i]*asset.skeleton[i].inverseBind);
    layer.setRagdollPalette(1,palette);
    actor.bodyStains = 0xf89;
    layer.instances[0].bodyStains = 0x9c9;
    const auto flat = glm::rotate(glm::mat4(1),glm::radians(-90.f),glm::vec3(1,0,0))*actor.restTransform;
    const auto torso = glm::vec3(flat * pose.at(asset.ragdollBones[std::size_t(viewer::RagdollPart::torso)])[3]);
    layer.startBloodSpurt({1,{.2f,1,-1.2f},{0,0,1},0,{}},0,&world);
    for (int step=0; step<100; ++step) {
        actor.transform = glm::translate(glm::mat4(1),
            glm::vec3(-.6f + .115f*std::min(step,14),.15f,.34f)-torso)*flat;
        layer.updateBloodEffects(step*.125,&world);
    }
    const auto& marks = layer.bloodParticles().marks();
    for (auto kind : {viewer::BloodMarkKind::smear,viewer::BloodMarkKind::pool,viewer::BloodMarkKind::splatter})
        if (std::none_of(marks.begin(),marks.end(),[&](const auto& m){return m.length > 0 && m.kind == kind;}))
            throw std::runtime_error("Controlled slide failed to generate a surface effect");
    using Content=viewer::ZombieContentPose;
    Content rope{Content::key(0,Content::ropeSlot)};
    rope.points={{{-.07f,.011f,.762f},{-.048f,.011f,.849f},{.036f,.011f,.881f},
                  {.125f,.011f,.87f},{.173f,.011f,.946f},{.263f,.011f,.946f}}};
    layer.setReplicatedWoundContents({{Content::key(0,0),{.05f,.058f,.71f}},
        {Content::key(1,Content::brainSlot),{.19f,.04f,.78f}},rope});
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR,nullptr,&layer);
    renderer.resize(1280,900); renderer.setHaze(false); renderer.setGroundFog(false);
    renderer.setFlashlight(false);
    viewer::Camera camera; camera.setPosition({0,1.58f,2.7f}); camera.setOrientation(-90,-19);
    renderer.setBloodEffectSeconds(12.5); renderer.render(camera,0);
    if (!screenshot.empty()) renderer.writeScreenshot(screenshot);
    camera.setPosition({.13f,.29f,1.24f}); camera.setOrientation(-90,-26);
    renderer.render(camera,0);
    if (!screenshot.empty()) renderer.writeScreenshot(screenshot.parent_path() / "contents.ppm");
    viewer::Renderer::checkErrors("persistent body and surface blood");
}

void renderCombatFeedback(const std::filesystem::path& path, const std::filesystem::path& screenshot) {
    const std::vector<glm::mat4> placements{
        glm::translate(glm::mat4(1), {-2.f, 0, 0}), glm::mat4(1), glm::translate(glm::mat4(1), {2.f, 0, 0})};
    auto layer = viewer::loadZombieLayer(path, placements);
    viewer::Model ground; viewer::Primitive plane;
    for (const auto p : {glm::vec3(-12, 0, 6), {12, 0, 6}, {12, 0, -12}, {-12, 0, -12}}) {
        viewer::Vertex vertex; vertex.position = p; vertex.normal = {0, 1, 0}; vertex.color = {.4f, .45f, .35f, 1};
        plane.vertices.push_back(vertex);
    }
    plane.indices = {0, 1, 2, 0, 2, 3}; ground.primitives.push_back(plane);
    ground.draws.push_back({0, glm::mat4(1), "terrain"});
    viewer::Renderer renderer(ground, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.resize(1280, 720); renderer.setHaze(false); renderer.setGroundFog(false);
    viewer::Camera camera; camera.setPosition({0, 2.1f, 7}); camera.setOrientation(-90, -8);
    viewer::CombatCameraFeedback small, incoming; small.meleeHit(1); incoming.receivedHit({1, 0, 0}, 1);
    const std::array<viewer::Camera, 4> frames{camera, small.camera(camera, 1.012), incoming.camera(camera, 1.14),
        incoming.camera(camera, 2)};
    const std::array<const char*, 4> names{"rest", "melee", "incoming", "recovered"};
    for (std::size_t i = 0; i < frames.size(); ++i) {
        renderer.render(frames[i], .5);
        if (renderer.zombieVisibleCount() != 3) throw std::runtime_error("Camera feedback lost nearby actors");
        if (!screenshot.empty()) renderer.writeScreenshot(screenshot.parent_path() /
            (screenshot.stem().string() + "-" + names[i] + ".ppm"));
    }
    viewer::Renderer::checkErrors("combat camera feedback and roll");
}

void renderAuthoredTransitions(const std::filesystem::path& path, const std::filesystem::path& screenshot) {
    const bool directory = std::filesystem::is_directory(path);
    std::vector<glm::mat4> placements;
    if (directory) {
        for (int id = 0; id < 10; ++id)
            placements.push_back(glm::translate(glm::mat4(1), {float(id % 5 - 2) * 2, 0, -float(id / 5) * 3}));
    } else for (int column = 0; column < 3; ++column)
        placements.push_back(glm::translate(glm::mat4(1), {float(column - 1) * 2.2f, 0, 0}));
    auto layer = viewer::loadZombieLayer(path, placements);
    for (std::size_t id = 0; id < layer.instances.size(); ++id) {
        auto& instance = layer.instances[id];
        instance.walking = instance.running = true;
        instance.walkSeconds = .2 + id * .16; instance.phase = 0; instance.idleSeconds = .5;
    }
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    layer.releaseAnimationVertices();
    renderer.resize(1280, 720); renderer.setHaze(false); renderer.setGroundFog(false);
    renderer.setZombieDistanceDetail(false);
    viewer::Camera camera; camera.setPosition({0, 2.1f, 7}); camera.setOrientation(-90, -8);
    if (directory) { camera.setPosition({0, 3.5f, 8}); camera.setOrientation(-90, -14); }
    renderer.render(camera, .5);
    const auto capture = [&](const char* name) {
        if (!screenshot.empty()) renderer.writeScreenshot(screenshot.parent_path() /
            (screenshot.stem().string() + "-" + name + ".ppm"));
    };
    capture("running");
    std::vector<std::vector<glm::mat4>> before;
    for (std::size_t id = 0; id < layer.instances.size(); ++id) {
        auto& instance = layer.instances[id];
        before.push_back(viewer::sampleZombiePose(layer.assets[instance.asset], instance, .5));
        instance.walking = instance.running = false; layer.markRenderChanged(id, false);
    }
    renderer.updateZombies(layer); renderer.render(camera, .5);
    for (std::size_t id = 0; id < layer.instances.size(); ++id) {
        const auto& instance = layer.instances[id];
        if (!instance.displayedAnimationBlend ||
            viewer::sampleZombiePose(layer.assets[instance.asset], instance, .5) != before[id])
            throw std::runtime_error("An authored rig snapped when stopping pursuit");
    }
    capture("start");
    renderer.render(camera, .59); capture("middle");
    renderer.render(camera, .7); capture("idle");
    if (renderer.zombiePaletteStats().resident != 0) throw std::runtime_error("Authored blends leaked palettes");
    viewer::Renderer::checkErrors("authored zombie transitions");
}

void renderAuthoredAttacks(const std::filesystem::path& path, const std::filesystem::path& screenshot) {
    constexpr std::array<double, 5> times{0, .6, .9, 1.25, 2.3333333};
    std::vector<glm::mat4> placements;
    for (int row = 0; row < 2; ++row) for (int column = 0; column < 5; ++column)
        placements.push_back(glm::translate(glm::mat4(1), {float(column - 2) * 2.2f, 0, -float(row) * 3}));
    auto layer = viewer::loadZombieLayer(path, placements);
    const auto& asset = layer.assets[0];
    if (!asset.attackLeftClip || !asset.attackRightClip) throw std::runtime_error("Expected both authored attacks");
    for (std::size_t id = 0; id < layer.instances.size(); ++id) {
        auto& zombie = layer.instances[id];
        zombie.attackClip = id < 5 ? 1 : 2;
        zombie.attackSeconds = times[id % 5];
        zombie.phase = .73f;
    }
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR, nullptr, &layer);
    layer.releaseAnimationVertices();
    renderer.resize(1280, 720); renderer.setHaze(false); renderer.setGroundFog(false);
    renderer.setZombieDistanceDetail(false);
    viewer::Camera camera; camera.setPosition({0, 5.8f, 10}); camera.setOrientation(-90, -22);
    renderer.updateZombies(layer); renderer.render(camera, 100);
    if (renderer.zombieVisibleCount() != 10) throw std::runtime_error("Attack preview omitted actors");
    for (std::size_t id = 0; id < layer.instances.size(); ++id) {
        auto& zombie = layer.instances[id];
        const auto& clip = id < 5 ? *asset.attackLeftClip : *asset.attackRightClip;
        const auto expected = viewer::clampedAnimationFrame(clip.duration, clip.frameCount, times[id % 5]);
        if (zombie.displayedAnimationClip != (id < 5 ? 3 : 4) || std::abs(zombie.displayedAnimationFrame - expected) > .0001f)
            throw std::runtime_error("Rendered attack used the wrong clip, clock or random phase");
        const auto displayed = viewer::sampleZombiePose(asset, zombie, 100);
        const auto reference = viewer::sampleAnimatedPose(asset, times[id % 5], 0, &clip);
        for (std::size_t b = 0; b < displayed.size(); ++b)
            if (glm::distance(glm::vec3(displayed[b][3]), glm::vec3(reference[b][3])) > .0002f)
                throw std::runtime_error("Rendered attack and hit-test skeleton disagree");
    }
    if (!screenshot.empty()) renderer.writeScreenshot(screenshot);
    for (std::size_t id = 0; id < layer.instances.size(); ++id) {
        layer.instances[id].attackSeconds = 100;
        layer.markAnimationClockChanged(id);
    }
    renderer.updateZombies(layer); renderer.render(camera, 200);
    for (const auto& zombie : layer.instances) {
        const auto& clip = zombie.attackClip == 1 ? *asset.attackLeftClip : *asset.attackRightClip;
        if (zombie.displayedAnimationFrame != float(clip.frameCount - 1))
            throw std::runtime_error("Completed attack wrapped to its first frame");
    }
    viewer::Renderer::checkErrors("authored zombie attack rendering");
}

} // namespace

// Exercises the runtime path using already-prepared local assets. This does not
// generate or modify those assets.
void renderJointSeparations(const std::filesystem::path& path, const std::filesystem::path& screenshot) {
    std::vector<glm::mat4> placements;
    for (int j = 0; j < 10; ++j)
        placements.push_back(glm::translate(glm::mat4(1), {float(j % 5 - 2) * 2.6f, 0, -float(j / 5) * 4}));
    auto layer = viewer::loadZombieLayer(path, placements);
    if (layer.assets.size() != 1 || layer.dismembermentAssets[0].joints.size() != 10)
        throw std::runtime_error("Expected one prepared character with ten joint definitions");
    viewer::Model scene;
    viewer::Renderer renderer(scene, VIEWER_SHADER_DIR, nullptr, &layer);
    viewer::releaseSceneUploadMemory(scene, nullptr, &layer);
    layer.rebuildSpatialIndex();
    renderer.resize(1280, 960); renderer.setHaze(false); renderer.setGroundFog(false);
    viewer::Camera camera; camera.setPosition({0, 7, 11}); camera.setOrientation(-90, -28);
    for (std::size_t j = 0; j < 10; ++j) {
        auto& instance = layer.instances[j];
        instance.phase = 0;
        const auto& asset = layer.assets[0];
        const auto& joints = layer.dismembermentAssets[0].joints;
        const auto pose = viewer::sampleZombiePose(asset, instance, .5);
        const auto center = glm::vec3(instance.transform * viewer::zombieJointTransform(joints[j], pose) *
                                      glm::vec4(joints[j].center, 1));
        bool hit = false;
        for (int attempt = 0; attempt < 32 && !hit; ++attempt) {
            const float angle = float(attempt) * .618033989f * 6.283185307f;
            const float y = -.8f + 1.6f * float(attempt % 5) / 4;
            const auto outward = glm::normalize(glm::vec3(std::cos(angle), y, std::sin(angle)));
            const auto origin = center + outward * .4f;
            float closest = 100; std::size_t selected = joints.size();
            for (std::size_t k = 0; k < joints.size(); ++k) {
                float distance = 0;
                if (viewer::zombieJointRay(origin, -outward, instance.transform, joints[k], pose, distance) && distance < closest) {
                    closest = distance; selected = k;
                }
            }
            if (selected != j) continue;
            hit = layer.shoot(origin, -outward, .5);
        }
        if (!hit || instance.severedJoint != int(j) || !instance.physicsRagdoll || layer.damage().injury(j))
            throw std::runtime_error("Prepared joint hit did not activate the matching separation: " + joints[j].name);
    }
    renderer.updateZombies(layer); renderer.render(camera, .5);
    if (renderer.zombieVisibleCount() != 10) throw std::runtime_error("Not all severed variants rendered");
    if (!screenshot.empty()) {
        auto activation = screenshot.parent_path() / (screenshot.stem().string() + "-activation.ppm");
        renderer.writeScreenshot(activation);
    }
    for (int step = 0; step < 120; ++step) layer.update(1.0f / 120);
    renderer.updateZombies(layer); renderer.render(camera, .5);
    viewer::Renderer::checkErrors("severed joint asset rendering");
    if (!screenshot.empty()) {
        renderer.writeScreenshot(screenshot);
        camera.setPosition({-2.6f, 2.3f, 3.2f}); camera.setOrientation(-90, -20);
        renderer.render(camera, .5);
        renderer.writeScreenshot(screenshot.parent_path() / (screenshot.stem().string() + "-neck.ppm"));
        // Frame the actual settled surface even when the randomized separation
        // sends the body outside the fixed camera's close-up.
        const auto& joints = layer.dismembermentAssets[0].joints;
        for (std::size_t j = 0; j < joints.size(); ++j) if (joints[j].part == viewer::RagdollPart::torso) {
            const auto& actor = layer.instances[j];
            const auto& rig = layer.assets[0];
            const auto center = [&](viewer::RagdollPart part) {
                const int bone = rig.ragdollBones.at(std::size_t(part));
                return glm::vec3((actor.transform * actor.ragdollBones.at(bone) *
                    glm::inverse(rig.skeleton.at(bone).inverseBind))[3]);
            };
            const auto waist = center(viewer::RagdollPart::torso);
            const auto outward = glm::normalize(waist - center(viewer::RagdollPart::head));
            camera.setPosition(waist + .65f*outward + glm::vec3(0,.14f,0));
            // Keep the material legible regardless of the final roll.
            renderer.setLighting(viewer::SunLighting{outward});
            renderer.setShadows(false);
            renderer.render(camera.aimed(waist - camera.position()), .5);
            renderer.writeScreenshot(screenshot.parent_path() / (screenshot.stem().string() + "-cut.ppm"));
            break;
        }
    }
}

int main(int argc, char** argv) {
    if (!glfwInit()) {
        std::cout << "SKIP: GLFW cannot access a display\n";
        return 77;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* window = glfwCreateWindow(width, height, "Zombie rendering regression", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        std::cout << "SKIP: OpenGL 3.3 context is unavailable\n";
        return 77;
    }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        const std::string mode = argc > 1 ? argv[1] : "";
        renderDormantSlots(mode == "--interiors" && argc > 2 ? argv[2] : "");
        renderDistanceLods();
        renderOutlyingLodBounds();
        renderHalfRoundedAnimationBounds();
        renderSharedAnimationPositions();
        renderSharedTextures();
        renderAnimationFloatFallbackAndLivePalette();
        renderHealthyAndWoundedBatches();
        renderCombatStartup();
        renderFlashlightStartup();
        renderBodyStains();
        renderDistantHeadSurfaces();
        renderFrustumCulling();
        paletteVisibilityAndDeferredChanges();
        renderGroupMovementAndPoseChanges();
        renderIncrementalAndFullRefresh();
        renderHiddenLocomotionChanges();
        renderExplicitIdleClock();
        renderAnimationTransitions();
        traceLastRenderedZombiePose();
        traceLastRenderedPhysicalAttack();
        traceLastRenderedWoundMask(false);
        traceLastRenderedWoundMask(true);
        renderCameraRecordReuse();
        renderMappedCameraRecords();
        renderPosePublicationChanges();
        paletteGrowthAndReuse();
        if (mode == "--blood-effects") {
            if (argc < 3) throw std::runtime_error("--blood-effects requires a prepared character GLB");
            renderBloodSurfaces(argv[2], argc > 3 ? argv[3] : "");
        } else if (mode == "--combat-feedback") {
            if (argc < 3) throw std::runtime_error("--combat-feedback requires a prepared character GLB");
            renderCombatFeedback(argv[2], argc > 3 ? argv[3] : "");
        } else if (mode == "--transitions") {
            if (argc < 3) throw std::runtime_error("--transitions requires a prepared character GLB or model directory");
            renderAuthoredTransitions(argv[2], argc > 3 ? argv[3] : "");
        } else if (mode == "--attacks") {
            if (argc < 3) throw std::runtime_error("--attacks requires a prepared character GLB");
            renderAuthoredAttacks(argv[2], argc > 3 ? argv[3] : "");
        } else if (mode == "--dismemberment") {
            if (argc < 3) throw std::runtime_error("--dismemberment requires one prepared character GLB");
            renderJointSeparations(argv[2], argc > 3 ? argv[3] : "");
        } else if (mode == "--assets" || mode == "--prepared-assets") {
            if (argc < 3) throw std::runtime_error("--assets requires a model directory");
            renderAuthoredAssets(argv[2], argc > 3 ? argv[3] : "", mode == "--prepared-assets");
        } else if (mode != "--interiors") {
            const std::filesystem::path screenshot = argc > 2 ? argv[2] : "";
            if (mode != "--multiple-primitives") renderCrowd(1, mode == "--single-primitive" ? screenshot : "");
            if (mode != "--single-primitive") renderCrowd(2, screenshot);
        }
        std::cout << "Zombie rendering tests passed (" << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) {
        std::cerr << "Zombie rendering test failed: " << error.what() << '\n';
        result = 1;
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
