#include "zombie_shooting_fixture.hpp"
#include "zombie_layer.hpp"
#include "zombie_animation.hpp"
#include "zombie_bounds.hpp"
#include "zombie_chase.hpp"
#include "physics_world.hpp"
#include "physics_prop.hpp"
#include "zombie_cavity_physics.hpp"
#include "zombie_detached_parts.hpp"
#include "floorplan_layer.hpp"
#include "door_layer.hpp"
#include "house_fixture.hpp"
#include "physics_scene.hpp"
#include "simulation_clock.hpp"

#include <box3d/box3d.h>

#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr std::size_t finger = 0, hand = 1, elbow = 6;

glm::mat4 translation(glm::vec3 position) { return glm::translate(glm::mat4(1), position); }

glm::mat4 around(glm::vec3 center, float radians) {
    return translation(center) * glm::rotate(glm::mat4(1), radians, {0, 0, 1}) * translation(-center);
}

viewer::AnimatedModel humanoid() {
    viewer::AnimatedModel asset;
    asset.duration = 1;
    asset.frameCount = 2;
    // Deliberately put unmapped children before their parents in glTF node order.
    const std::array<glm::vec3, 16> origins{{
        {-0.95f, 1.45f, 0}, {-0.85f, 1.45f, 0},
        {0, 1, 0}, {0, 1.25f, 0}, {0, 1.65f, 0},
        {-0.25f, 1.45f, 0}, {-0.55f, 1.45f, 0},
        {0.25f, 1.45f, 0}, {0.55f, 1.45f, 0},
        {-0.12f, 1, 0}, {-0.12f, 0.55f, 0},
        {0.12f, 1, 0}, {0.12f, 0.55f, 0},
        {0.85f, 1.45f, 0}, {-0.12f, 0.08f, 0}, {0.12f, 0.08f, 0}
    }};
    const std::array<int, 16> parents{{1, 6, -1, 2, 3, 3, 5, 3, 7, 2, 9, 2, 11, 8, 10, 12}};
    asset.skeleton.resize(origins.size());
    for (std::size_t bone = 0; bone < origins.size(); ++bone) {
        auto& node = asset.skeleton[bone];
        node.name = "bone_" + std::to_string(bone);
        node.parent = parents[bone];
        node.referenceWorld = translation(origins[bone]);
        node.inverseBind = glm::inverse(node.referenceWorld);
    }
    asset.skeleton[hand].name = "left_hand";
    asset.skeleton[13].name = "right_hand";
    asset.skeleton[14].name = "left_foot";
    asset.skeleton[15].name = "right_foot";
    for (std::size_t part = 0; part < viewer::ragdollPartCount; ++part)
        asset.ragdollBones[part] = static_cast<int>(part + 2);

    for (int frame = 0; frame < 2; ++frame) {
        const float amount = static_cast<float>(frame);
        const auto body = translation({0.03f * amount, -0.02f * amount, 0});
        const auto arm = around(origins[5], 0.35f + 0.3f * amount);
        const auto wrist = around(origins[hand], -0.3f - 0.2f * amount);
        const auto curl = around(origins[finger], 0.4f + 0.2f * amount);
        for (std::size_t bone = 0; bone < origins.size(); ++bone) {
            auto pose = asset.skeleton[bone].referenceWorld;
            if (bone == finger) pose = curl * pose;
            if (bone == finger || bone == hand) pose = wrist * pose;
            if (bone == finger || bone == hand || bone == 5 || bone == elbow) pose = arm * pose;
            asset.boneFrames.push_back(body * pose);
        }
    }

    viewer::Primitive primitive;
    viewer::AnimatedPrimitive animation;
    for (std::size_t bone = 0; bone < origins.size(); ++bone) {
        viewer::Vertex vertex;
        vertex.position = origins[bone] + glm::vec3(0.03f, 0.02f, 0.01f);
        primitive.vertices.push_back(vertex);
        viewer::SkinningVertex skin;
        skin.joints[0] = static_cast<std::uint32_t>(bone);
        skin.weights[0] = 1;
        animation.skinning.push_back(skin);
    }
    auto blendedVertex = primitive.vertices[hand];
    blendedVertex.position.x += 0.04f;
    primitive.vertices.push_back(blendedVertex);
    viewer::SkinningVertex blended;
    blended.joints[0] = elbow;
    blended.weights[0] = 0.35f;
    blended.joints[4] = hand;
    blended.weights[4] = 0.45f;
    blended.joints[5] = finger;
    blended.weights[5] = 0.2f;
    animation.skinning.push_back(blended);
    for (std::size_t frame = 0; frame < 2; ++frame) {
        for (std::size_t v = 0; v < primitive.vertices.size(); ++v) {
            glm::vec4 position(0);
            for (std::size_t influence = 0; influence < 8; ++influence) {
                const auto& skin = animation.skinning[v];
                const auto joint = skin.joints[influence];
                position += asset.boneFrames[frame * origins.size() + joint] * asset.skeleton[joint].inverseBind *
                    glm::vec4(primitive.vertices[v].position, 1) * skin.weights[influence];
            }
            animation.frames.push_back({position, {0, 1, 0, 0}});
        }
    }
    asset.model.primitives.push_back(std::move(primitive));
    asset.animation.push_back(std::move(animation));
    return asset;
}

glm::mat4 worldBone(const viewer::ZombieInstance& instance, const viewer::AnimatedModel& asset,
                     std::size_t bone) {
    return instance.transform * instance.ragdollBones[bone] * glm::inverse(asset.skeleton[bone].inverseBind);
}

void requireMatrixNear(const glm::mat4& actual, const glm::mat4& expected, const char* message) {
    for (int column = 0; column < 4; ++column)
        require(glm::length(actual[column] - expected[column]) < 2e-4f, message);
}

void checkTransition(double seconds, float phase, std::size_t first, std::size_t second, float fraction) {
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());
    const auto& asset = layer.assets[0];
    viewer::ZombieInstance instance;
    instance.restRoot = translation({13, 4, -19}) * glm::rotate(glm::mat4(1), -0.9f, {0, 1, 0});
    instance.restTransform = instance.restRoot * glm::scale(glm::mat4(1), glm::vec3(1.25f)) *
                             translation({0.2f, -0.05f, -0.15f});
    instance.transform = instance.restTransform;
    instance.phase = phase;
    layer.instances.push_back(instance);
    const auto bakedFrames = asset.animation[0].frames;
    layer.releaseAnimationVertices();
    const auto center = glm::vec3(instance.restRoot * glm::vec4(0, 0.9f, 0, 1));
    require(viewer::test::shootToKill(layer, center + glm::vec3(0, 0, 3), {0, 0, -1}, seconds), "Synthetic humanoid must be hit");
    const auto& ragdoll = layer.instances[0];
    require(ragdoll.ragdoll && ragdoll.activationPose.size() == asset.skeleton.size(),
            "Activation must capture the complete displayed skeleton");
    for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone) {
        const auto expected = asset.boneFrames[first * asset.skeleton.size() + bone] * (1 - fraction) +
                              asset.boneFrames[second * asset.skeleton.size() + bone] * fraction;
        requireMatrixNear(ragdoll.activationPose[bone], expected, "Activation must capture the requested time and phase");
    }
    const auto& vertices = asset.model.primitives[0].vertices;
    for (std::size_t v = 0; v < vertices.size(); ++v) {
        glm::vec4 skinned(0);
        const auto& skin = asset.animation[0].skinning[v];
        for (std::size_t influence = 0; influence < 8; ++influence)
            skinned += ragdoll.ragdollBones[skin.joints[influence]] * glm::vec4(vertices[v].position, 1) *
                       skin.weights[influence];
        const auto baked = bakedFrames[first * vertices.size() + v].position * (1 - fraction) +
                           bakedFrames[second * vertices.size() + v].position * fraction;
        require(glm::length(ragdoll.transform * skinned - instance.restTransform * baked) < 2e-4f,
                "Activation must not move displayed vertices, including blended and unmapped joints");
    }

    const auto capturedHand = glm::inverse(ragdoll.activationPose[elbow]) * ragdoll.activationPose[hand];
    const auto capturedFinger = glm::inverse(ragdoll.activationPose[hand]) * ragdoll.activationPose[finger];
    const auto initialElbow = worldBone(ragdoll, asset, elbow);
    for (int step = 0; step < 30; ++step) {
        layer.update(1.0f / 120);
        const auto handWorld = worldBone(ragdoll, asset, hand);
        const auto elbowWorld = worldBone(ragdoll, asset, elbow);
        const auto fingerWorld = worldBone(ragdoll, asset, finger);
        requireMatrixNear(glm::inverse(elbowWorld) * handWorld, capturedHand,
                          "Unmapped hand must follow its moving parent in the captured pose");
        requireMatrixNear(glm::inverse(handWorld) * fingerWorld, capturedFinger,
                          "Unmapped finger must preserve its captured curl through multiple ancestors");
    }
    require(glm::length(worldBone(ragdoll, asset, elbow)[3] - initialElbow[3]) > 0.01f,
            "The parent must actually move while checking inherited hand and finger poses");
}

void affineZombieBounds() {
    // Exactly representable inputs let us compare with all eight transformed
    // corners, including a reflection, shear and a collapsed axis.
    const viewer::VisibilityBounds local{{-1, -.5f, 0}, {2, 3, 4}};
    glm::mat4 m(1);
    m[0] = {-2, .5f, -1, 0};
    m[1] = {.25f, 0, 3, 0};
    m[2] = {1, -2, -.5f, 0};
    m[3] = {19.75f, -4, -160, 1};
    for (int step = 0; step < 2; ++step) {
        if (step) m[2] = glm::vec4(0);
        auto expected = viewer::emptyZombieBounds();
        for (int corner = 0; corner < 8; ++corner) {
            glm::vec4 point(1);
            for (int axis = 0; axis < 3; ++axis)
                point[axis] = (corner & (1 << axis)) ? local.maximum[axis] : local.minimum[axis];
            const auto world = glm::vec3(m * point);
            expected.minimum = glm::min(expected.minimum, world);
            expected.maximum = glm::max(expected.maximum, world);
        }
        const auto bounds = viewer::transformedZombieBounds(local, m);
        require(bounds.minimum == expected.minimum && bounds.maximum == expected.maximum,
                "Transformed zombie bounds must enclose all axes of the affine box");
    }
}

void releasedAnimationBoundsSurviveIndexRebuilds() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());
    layer.lodAssets = {{humanoid()}};
    layer.dismembermentAssets.resize(1);
    layer.dismembermentAssets[0].meshes.push_back(humanoid());
    // Only animation reaches these extremes; reference geometry cannot recover
    // the replication extent when indexes are rebuilt after releasing frames.
    layer.assets[0].animation[0].frames[0].position.x = -25;
    layer.lodAssets[0][0].animation[0].frames[0].position.z = 35;
    layer.dismembermentAssets[0].meshes[0].animation[0].frames[0].position.y = 45;
    layer.instances.emplace_back();
    layer.rebuildSpatialIndex();
    const auto before = layer.replicationBounds(0);
    const auto pose = viewer::sampleZombiePose(layer.assets[0], layer.instances[0], .25);
    layer.releaseAnimationVertices();
    layer.releaseAnimationVertices();
    for (const auto* asset : {&layer.assets[0], &layer.lodAssets[0][0], &layer.dismembermentAssets[0].meshes[0]}) {
        require(asset->animation[0].frames.capacity() == 0, "CPU animation storage must actually be freed");
        require(!asset->animation[0].skinning.empty(), "Gameplay must retain skin weights");
    }
    layer.rebuildSpatialIndex();
    const auto after = layer.replicationBounds(0);
    require(after.minimum == before.minimum && after.maximum == before.maximum &&
            after.minimum.x <= -25 && after.maximum.z >= 35 && after.maximum.y >= 45,
            "Released originals, LODs and severed meshes must preserve full replication bounds");
    require(viewer::sampleZombiePose(layer.assets[0], layer.instances[0], .25) == pose,
            "Releasing vertex frames must preserve gameplay animation poses");
    bool selected = false;
    layer.visitReplicationNear({-25, 0, 0}, 1, [&](std::size_t id) { selected = id == 0; return true; });
    require(selected, "Replication interest must still find an actor whose animated extent reaches the player");
}

viewer::AnimatedModel woundAsset() {
    viewer::AnimatedModel asset;
    asset.frameCount = 2; asset.duration = 1;
    asset.skeleton.resize(2);
    asset.skeleton[0].name = "spine";
    asset.skeleton[1].name = "head";
    asset.ragdollBones[std::size_t(viewer::RagdollPart::torso)] = 0;
    asset.ragdollBones[std::size_t(viewer::RagdollPart::head)] = 1;
    asset.boneFrames.assign(4, glm::mat4(1));
    auto& primitive = asset.model.primitives.emplace_back();
    auto& animation = asset.animation.emplace_back();
    for (std::uint32_t bone = 0; bone < 2; ++bone)
        for (const float x : {-.25f, .25f})
            for (const glm::vec2 offset : {glm::vec2(-.03f, -.03f), glm::vec2(.03f, -.03f), glm::vec2(0, .03f)}) {
                viewer::Vertex vertex;
                vertex.position = {x + offset.x, 1 + .7f * float(bone) + offset.y, 0};
                primitive.indices.push_back(static_cast<std::uint32_t>(primitive.vertices.size()));
                primitive.vertices.push_back(vertex);
                viewer::SkinningVertex skin;
                skin.joints[0] = bone; skin.weights[0] = 1;
                animation.skinning.push_back(skin);
            }
    for (int frame = 0; frame < 2; ++frame)
        for (const auto& vertex : primitive.vertices)
            animation.frames.push_back({glm::vec4(vertex.position, 1), {0, 0, 1, 0}});
    return asset;
}

void releasedAnimationWoundsFollowHits() {
    auto asset=woundAsset();
    const auto torso = viewer::prepareZombieWoundRegion(asset, viewer::ZombieWoundRegion::torso);
    const auto head = viewer::prepareZombieWoundRegion(asset, viewer::ZombieWoundRegion::head);
    viewer::releaseZombieAnimationVertices(asset);
    viewer::ZombieWounds wounds;
    viewer::ZombieInstance instance;
    const auto pose = viewer::sampleZombiePose(asset, instance, .25);
    require(wounds.hit(0, asset, torso, instance, pose, {-.25f, 1, 0}) &&
            wounds.find(0)->removedTriangles == std::vector<std::uint8_t>({1, 0, 0, 0}),
            "A chest wound must open only at its hit location after CPU release");
    require(wounds.hit(0, asset, torso, instance, pose, {.25f, 1, 0}) &&
            wounds.find(0)->removedTriangles == std::vector<std::uint8_t>({1, 1, 0, 0}),
            "Later chest hits must enlarge the wound independently of prepared closures");
    require(wounds.hit(1, asset, head, instance, pose, {.25f, 1.7f, 0}) &&
            wounds.find(1)->removedTriangles == std::vector<std::uint8_t>({0, 0, 0, 1}),
            "Head wounds must still follow hit locations independently of chest wounds");
    viewer::ZombieWounds replica;
    require(replica.applyMask(0, asset, torso, wounds.find(0)->vertexMask) &&
            replica.find(0)->removedTriangles == wounds.find(0)->removedTriangles,
            "Replicated hit masks must recreate the same wound without CPU vertex frames");
}

void unknownRigFollowsFallbackMotion() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());
    auto& asset = layer.assets[0];
    asset.ragdollBones.fill(-1);
    viewer::ZombieInstance instance;
    instance.restRoot = translation({5, 2, 3}) * glm::rotate(glm::mat4(1), 0.6f, {0, 1, 0});
    instance.restTransform = instance.restRoot * glm::scale(glm::mat4(1), glm::vec3(1.3f));
    instance.transform = instance.restTransform;
    layer.instances.push_back(instance);
    const auto center = glm::vec3(instance.restRoot * glm::vec4(0, 0.9f, 0, 1));
    require(viewer::test::shootToKill(layer, center + glm::vec3(0, 0, 3), {0, 0, -1}, 0.25),
            "An unmapped rig must still support fallback activation");
    const auto& ragdoll = layer.instances[0];
    constexpr std::size_t root = 2; // The fixture's root has one fully weighted vertex.
    const auto& vertices = asset.model.primitives[0].vertices;
    const glm::vec4 vertex(vertices[root].position, 1);
    const auto baked = (asset.animation[0].frames[root].position +
                        asset.animation[0].frames[vertices.size() + root].position) * 0.5f;
    const auto initial = ragdoll.transform * ragdoll.ragdollBones[root] * vertex;
    require(glm::length(initial - instance.restTransform * baked) < 2e-4f,
            "Fallback activation must preserve the displayed root-bound vertex");
    for (int step = 0; step < 30; ++step) {
        layer.update(1.0f / 120);
        const auto actual = ragdoll.transform * ragdoll.ragdollBones[root] * vertex;
        require(glm::length(actual - ragdoll.transform * baked) < 2e-4f,
                "An unmapped root must follow fallback instance motion instead of freezing in world space");
    }
    require(glm::length(ragdoll.transform * ragdoll.ragdollBones[root] * vertex - initial) > 0.01f,
            "Fallback physics must actually move the visible root-bound vertex");
}

void unmatchedRigFollowsFallbackBody() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());
    auto& asset = layer.assets[0];
    asset.ragdollBones.fill(-1);
    viewer::ZombieInstance instance;
    instance.restRoot = translation({3, 0, -7});
    instance.transform = instance.restTransform = instance.restRoot;
    instance.phase = 0.125f;
    layer.instances.push_back(instance);
    const auto expectedPose = viewer::sampleAnimatedPose(asset, 0.125, instance.phase);
    require(viewer::test::shootToKill(layer, {3, 0.9f, -4}, {0, 0, -1}, 0.125), "Unknown rig must use the fallback body");
    const auto& ragdoll = layer.instances[0];
    for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
        requireMatrixNear(worldBone(ragdoll, asset, bone), instance.transform * expectedPose[bone],
                          "Unknown rigs must also preserve their captured pose at activation");
    const auto initialBones = ragdoll.ragdollBones;
    const auto initialHand = worldBone(ragdoll, asset, hand);
    const auto initialTransform = ragdoll.transform;
    for (int step = 0; step < 30; ++step) layer.update(1.0f / 60);
    const auto motion = ragdoll.transform[3] - initialTransform[3];
    require(glm::length(motion) > 0.01f, "Fallback physics must move the character");
    for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
        requireMatrixNear(ragdoll.ragdollBones[bone], initialBones[bone],
                          "An unmatched skeleton must retain its pose relative to the moving instance");
    require(glm::length(worldBone(ragdoll, asset, hand)[3] - initialHand[3] - motion) < 2e-4f,
            "Unmapped skeleton roots must follow the body rather than freeze in world space");
}

void shotWhileWalking() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());
    auto& animated = layer.assets[0];
    animated.runClip = viewer::BakedAnimationClip{"running", 1, 2, 2, animated.boneFrames};
    for (auto& bone : animated.runClip->boneFrames.edit()) bone = translation({0, 0.1f, 0}) * bone;
    viewer::ZombieInstance instance;
    instance.restRoot = translation({0, 4, 0}) * glm::rotate(glm::mat4(1), glm::radians(90.0f), {0, 1, 0});
    instance.transform = instance.restTransform = instance.restRoot *
        glm::scale(glm::mat4(1), glm::vec3(1.25f));
    instance.phase = 0.125f;
    layer.instances.push_back(instance);
    const viewer::CollisionWorld world(viewer::Model{});
    layer.chase(2, {10, 4, 0}, world, 0.125);
    require(layer.instances[0].walking, "The fixture must be walking when shot");
    require(!layer.shoot({0, 4.9f, 3}, {0, 0, -1}, 0.125),
            "The old spawn position must no longer be hittable");
    const auto displayed = layer.instances[0];
    const auto& asset = layer.assets[0];
    const auto displayedPose = viewer::sampleZombiePose(asset, displayed, 0.125);
    require(viewer::test::shootToKill(layer, {6, 4.9f, 3}, {0, 0, -1}, 0.125),
            "The moving zombie must be hittable at its current position");
    const auto& ragdoll = layer.instances[0];
    require(ragdoll.ragdoll && !ragdoll.walking, "A shot must stop walking and start physics");
    require(!layer.behaviors.contains(0), "A shot must immediately remove the behavior object");
    for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone) {
        requireMatrixNear(ragdoll.activationPose[bone], displayedPose[bone],
                          "Capture the displayed gait instead of reverting to idle");
        requireMatrixNear(worldBone(ragdoll, asset, bone), displayed.transform * displayedPose[bone],
                          "Walking-to-ragdoll activation must preserve the world pose");
    }
    layer.chase(1, {0, 4, 0}, world);
    require(layer.instances[0].walkSeconds == displayed.walkSeconds,
            "A shot zombie must not advance its walk cycle");
    layer.update(1.0f / 60);
}

void headshotFollowsDisplayedPose(bool walking) {
    viewer::ZombieLayer layer;
    auto asset = humanoid();
    // Move the skull outside the old torso sphere and its reference position.
    // Interpolation and phase put it at x=1.53 rather than either keyframe.
    for (std::size_t frame = 0; frame < 2; ++frame) {
        asset.boneFrames[frame * asset.skeleton.size() + 4] =
            translation({static_cast<float>(frame) * 3, 0.45f, 0}) *
            asset.skeleton[4].referenceWorld;
        auto& headVertex = asset.animation[0].frames[frame * asset.model.primitives[0].vertices.size() + 4];
        headVertex.position = asset.boneFrames[frame * asset.skeleton.size() + 4] *
            asset.skeleton[4].inverseBind * glm::vec4(asset.model.primitives[0].vertices[4].position, 1);
    }
    viewer::ZombieInstance instance;
    instance.phase = 0.125f;
    instance.transform = instance.restTransform = instance.restRoot = translation({0, 3, -4});
    instance.walking = walking;
    if (walking) {
        instance.walkSeconds = 0.125;
        asset.walkClip = viewer::BakedAnimationClip{"walk", 1, 2, 2, asset.boneFrames};
        for (std::size_t frame = 0; frame < 2; ++frame)
            asset.walkClip->boneFrames[frame * asset.skeleton.size() + 4] =
                translation({0.7f, 0, 0}) * asset.walkClip->boneFrames[frame * asset.skeleton.size() + 4];
    }
    layer.assets.push_back(std::move(asset));
    layer.instances.push_back(instance);
    require(!layer.shoot({0, 5.12f, 0}, {0, 0, -1}, 0.125),
            "A shot at the old head position must miss the displayed head");
    const float skullX = walking ? 2.23f : 1.53f;
    // A second, farther target verifies selection using the actual head ray.
    auto farther = instance;
    farther.transform = farther.restTransform = farther.restRoot = translation({0, 3, -9});
    layer.instances.insert(layer.instances.begin(), farther);
    require(viewer::test::shootToKill(layer, {skullX, 5.12f, 0}, {0, 0, -2}, 0.125),
            "A headshot must follow the displayed pose, phase, and instance transform");
    require(layer.instances[1].ragdoll && !layer.instances[0].ragdoll,
            "A headshot must activate only the nearest living zombie");
    require(!layer.instances[1].walking, "A headshot must stop pursuit");
}

void layerOwnsPoseInvalidation() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());
    layer.instances.emplace_back();
    require(viewer::test::shootToKill(layer, {0, 0.9f, 3}, {0, 0, -1}), "Fixture must activate physics");
    require(layer.ragdollIds() == std::vector<std::size_t>{0} && layer.ragdollCount() == 1,
            "Shooting must publish the corpse ID immediately");
    const auto initial = layer.instances[0].ragdollPoseVersion;
    auto renderRevision = layer.renderUpdates().since(0).revision;
    layer.renderUpdates().acknowledge(renderRevision);
    layer.synchronizePhysics();
    require(layer.instances[0].ragdollPoseVersion == initial, "Unchanged physics must skip palette reconstruction");
    require(!layer.renderUpdates().since(renderRevision).ids, "Unchanged physics must not dirty renderer data");
    layer.update(1.0f / 60);
    require(layer.instances[0].ragdollPoseVersion > initial, "Moving physics must publish a new palette version");
    auto changes = layer.renderUpdates().since(renderRevision);
    require(changes.ids && *changes.ids == std::vector<std::size_t>{0} && layer.renderUpdates().boundsChanged(0),
            "Physics motion must publish exactly the changed corpse's render bounds");
    const auto before = layer.instances[0].transform;
    const auto revision = layer.instances[0].ragdollPoseVersion;
    layer.translateRagdoll(0, {7, 3, -2});
    require(glm::distance(glm::vec3(layer.instances[0].transform[3] - before[3]), {7, 3, -2}) < 1e-4f,
            "Owner translation must publish matching rendering placement");
    require(layer.instances[0].ragdollPoseVersion > revision, "Owner translation must invalidate the GPU pose");
    bool rejected = false;
    try { layer.setRagdollPalette(0, layer.instances[0].ragdollBones); }
    catch (const std::logic_error&) { rejected = true; }
    require(rejected, "External palette replacement must not bypass a physics owner");
    layer.removeRagdoll(0);
    require(layer.ragdollIds().empty() && layer.ragdollCount() == 0,
            "Removing a physics corpse must immediately remove its membership");
    layer.update(1.0f / 60);
    layer.rebuildSpatialIndex();
    require(layer.instances[0].removed && layer.ragdollCount() == 0, "Owner removal must leave a stable tombstone");
    require(!layer.shoot({7, 3.9f, 1}, {0, 0, -1}), "Removed corpses must not become living targets again");
}

void escapedRagdollsReleaseTheirOwners() {
    auto simulation=std::make_shared<viewer::PhysicsWorld>();
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());
    layer.instances.resize(4);
    layer.attachPhysics(simulation);
    // A map whose lowest surface is -20 m permits legitimate below-zero corpses.
    layer.setRagdollCleanupHeight(-30);
    for (std::size_t id=0;id<layer.instances.size();++id) {
        auto& instance=layer.instances[id];
        instance.restRoot=instance.restTransform=instance.transform=translation({0,-20,float(id)*10});
        require(layer.knockDown(id,id ? glm::vec3(300,0,0) : glm::vec3(0),0), "Escape fixture must activate");
    }
    for (int frame=0;frame<600 && layer.ragdollCount()>1;++frame) layer.update(1.f/60);
    require(layer.ragdollIds()==std::vector<std::size_t>{0} && !layer.instances[0].removed,
            "Cleanup must retain the supported corpse and process every swapped escaped owner");
    for (std::size_t id=1;id<layer.instances.size();++id)
        require(layer.instances[id].removed && !layer.instances[id].physicsRagdoll && layer.instances[id].ragdollBones.empty(),
                "Escaped corpse must leave a stable tombstone without a live skin palette");
    const auto counters=b3World_GetCounters(simulation->id());
    require(counters.bodyCount==12 && counters.jointCount==10,
            "Escaped owners must release every body, floor and joint");
}

void detachedEscapeRetiresOwnerAbovePlane() {
    auto simulation=std::make_shared<viewer::PhysicsWorld>();
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());layer.instances.emplace_back();
    layer.attachPhysics(simulation);layer.setRagdollCleanupHeight(-10);
    viewer::ZombieJointCollider joint;
    joint.bone=layer.assets[0].ragdollBones[std::size_t(viewer::RagdollPart::head)];
    joint.part=viewer::RagdollPart::head;joint.radius=.1f;
    layer.dismembermentAssets.resize(1);layer.dismembermentAssets[0].joints.push_back(joint);
    const auto pose=viewer::sampleZombiePose(layer.assets[0],layer.instances[0],0);
    const auto head=glm::vec3(pose[std::size_t(joint.bone)][3]);
    require(layer.shoot(head+glm::vec3(0,0,3),{0,0,-1}) && layer.instances[0].severedJoint==0,
            "Fixture must sever the head");
    layer.applyRagdollImpulse(0,viewer::RagdollPart::head,{150,0,0});
    for (int frame=0;frame<600 && !layer.instances[0].removed;++frame) layer.update(1.f/60);
    require(layer.instances[0].removed && layer.ragdollCount()==0 && layer.instances[0].transform[3].y>-2,
            "A detached part below the plane must retire its owner even while its torso stays above");
    const auto counters=b3World_GetCounters(simulation->id());
    require(counters.bodyCount==0 && counters.jointCount==0,"Detached escape cleanup must release the complete owner");
}

struct CorpseRoom {
    std::shared_ptr<viewer::PhysicsWorld> simulation=std::make_shared<viewer::PhysicsWorld>();
    viewer::Model model=house_fixture::house();
    viewer::DoorLayer doors{viewer::prepareDoorPanels(model),simulation};
    viewer::CollisionWorld collision{model,{},&doors};
    viewer::FloorplanLayer floors{model,doors,collision};
    viewer::PhysicsScene scene{simulation,collision,model.boundsMin,model.boundsMax};
    viewer::ZombieLayer zombies;
    const glm::vec3 upstairs{3,3.2f,-4};
    explicit CorpseRoom(viewer::AnimatedModel asset) {
        floors.loadRequired({upstairs});
        zombies.attachPhysics(simulation);
        zombies.assets.push_back(std::move(asset));
        auto& actor=zombies.instances.emplace_back();
        actor.restRoot=actor.restTransform=actor.transform=translation(upstairs);
    }
    void step() {
        auto& clock=viewer::SimulationClock::instance();
        clock.advance(1.f/60);
        simulation->step(1.f/60,[&](float dt) {
            zombies.prepareScenePhysics(scene);
            zombies.prepareWoundPhysics(dt,clock.seconds(),&scene);
        });
        zombies.synchronizePhysics();
    }
    bool release() {
        floors.update({},zombies.physicsSupportPositions(),[&](const auto& plan) { return zombies.releaseInterior(plan); });
        return !floors.residentCount();
    }
    void reload() {
        floors.loadRequired({upstairs});
        zombies.activateInteriors(floors);
    }
};

void streamSeveredCorpse() {
    CorpseRoom room(humanoid());
    auto& layer=room.zombies;
    auto& actor=layer.instances[0];
    viewer::ZombieJointCollider cut;
    cut.part=viewer::RagdollPart::lowerArmLeft;
    cut.bone=elbow; cut.radius=.1f;
    layer.dismembermentAssets.emplace_back().joints.push_back(cut);
    require(layer.knockDown(0,{},0) && layer.severJoint(0,0,room.upstairs,{0,-1,0},0,room.collision),
            "Could not detach the arm in the upstairs fixture");
    std::vector<viewer::DetachedZombiePart> parts;
    layer.detachedParts()->queryNear(room.upstairs,4,1,parts);
    require(parts.size()==1,"The detached arm must be available to carry");
    const auto arm=parts.front().body;
    auto grip=layer.detachedParts()->carry(arm,room.upstairs+glm::vec3(-1,.35f,0));
    require(grip && !room.release() && b3Body_IsValid(arm),"Eviction released a carried arm");
    grip.reset();
    for (int i=0;i<600 && !actor.ragdollSleeping;++i) room.step();
    require(actor.ragdollSleeping,"The severed rig never settled");
    const auto palette=actor.ragdollBones;
    const auto root=actor.transform;
    const auto position=layer.detachedParts()->availablePosition(arm);
    const auto counts=b3World_GetCounters(room.simulation->id());
    require(!layer.releaseInterior(room.floors.resident().begin()->second,[]{return false;}) &&
            actor.physicsRagdoll && b3Body_IsValid(arm),"Another owner's veto must keep the entire rig");
    require(position && room.release() && !b3Body_IsValid(arm) && !layer.detachedParts()->availablePosition(arm) &&
            b3World_GetCounters(room.simulation->id()).bodyCount<=counts.bodyCount-int(viewer::ragdollPartCount),
            "Settled corpse must release every physical part and the detached registration");
    room.reload();
    layer.detachedParts()->queryNear(*position,.001f,1,parts);
    require(parts.size()==1 && parts[0].part==cut.part && actor.severedJoint==0 && actor.ragdollSleeping &&
            palette.size()==actor.ragdollBones.size(),"Reactivation lost the cut or moved the detached arm");
    requireMatrixNear(actor.transform,root,"Corpse root moved on reentry");
    for (std::size_t i=0;i<palette.size();++i)
        requireMatrixNear(actor.ragdollBones[i],palette[i],"A restored joint changed its skinning pose");
    layer.applyRagdollImpulse(0,cut.part,{0,1,0});
    require(!room.release(),"A newly moving arm lost its floor");
    for (int i=0;i<600 && room.floors.residentCount();++i) { room.step(); room.release(); }
    require(actor.removed && actor.ragdoll,"A reactivated corpse could not unload twice");
    layer.removeRagdoll(0);
    room.reload();
    require(!actor.ragdoll && actor.removed && !layer.ragdollCount(),"A reset revived a dormant corpse");
}

void streamWoundedCorpse() {
    CorpseRoom room(woundAsset());
    auto& layer=room.zombies;
    viewer::ZombieHitClaim hit;
    hit.zombie=0; hit.bone=0; hit.woundRegion=viewer::ZombieWoundRegion::torso;
    hit.point={-.25f,1,0};
    require(layer.applyReportedShot(hit,room.upstairs+glm::vec3(0,2,0),{0,-1,0},0,room.collision,
            viewer::ShotCaliber::high,0,1.f) && layer.ragdollCount()==1 && layer.woundContents().size()==7,
            "A torso wound must create the cavity, loose pieces and rope");
    const auto mask=layer.wounds().find(0)->vertexMask;
    const auto piece=layer.woundContents().front();
    const auto prop=viewer::raycastPhysicsProp(room.simulation,piece.center+glm::vec3(0,0,.2f),{0,0,-1},.4f);
    require(prop && layer.erasePropItem(prop->prop),"Could not loot a loose piece before eviction");
    std::vector<viewer::ZombieContentPose> saved;
    for (int i=0;i<900 && room.floors.residentCount();++i) {
        room.step();
        saved=layer.woundContents();
        room.release();
    }
    require(!room.floors.residentCount() && saved.size()==6 && layer.woundContents().empty(),
            "Wounded corpse and loose contents did not unload");
    room.reload();
    const auto restored=layer.woundContents();
    require(layer.wounds().find(0) && layer.wounds().find(0)->vertexMask==mask && restored==saved &&
            restored.back().rope(),"Reentry changed a wound, regenerated loot or moved the rope");
    require(room.release(),"Recreating settled contents woke the whole building");
}

void escapedCavityContents() {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::ZombieCavityPhysics cavities(physics);
    viewer::AnimatedModel asset; viewer::ZombieWoundGeometry geometry;
    geometry.region = viewer::ZombieWoundRegion::head;
    viewer::ZombieWound wound; wound.revision = 1;
    cavities.wound(0,asset,geometry,wound,translation({0,2,0}),{});
    geometry.region = viewer::ZombieWoundRegion::torso;
    cavities.wound(1,asset,geometry,wound,translation({5,2,0}),{});
    const auto contents = cavities.contents();
    require(contents.size() == 8, "Cavity fixture must create head and torso contents and one rope");
    const auto rope=cavities.contentsForIds({1},7).back();
    const auto bodies=b3World_GetCounters(physics->id());
    require(rope.rope() && rope.owner()==1 && bodies.jointCount==4 && bodies.bodyCount==14,
            "The loose rope must add five dynamic bodies and four joints");
    for (std::size_t i=0;i<5;++i)
        require(std::abs(glm::length(rope.points[i+1]-rope.points[i])-.09f)<1e-5f &&
                std::abs(rope.points[i].y-1.84f)<1e-5f,
                "Rope segments must start folded and connected below the other torso pieces");
    const auto hit = viewer::raycastPhysicsProp(physics,{0,2,1},{0,0,-1},2);
    require(bool(hit), "Head contents must be independently grabbable");
    auto filter = b3DefaultQueryFilter(); filter.maskBits = viewer::zombieContentsCategory;
    const auto raw = b3World_CastRayClosest(physics->id(),{0,2,1},{0,0,-2},filter);
    require(raw.hit, "Contents body must be in the shared physics broadphase");
    const auto body = b3Shape_GetBody(raw.shapeId);
    b3Body_SetTransform(body,{0,-32,0},b3Quat_identity);
    const auto before = b3World_GetCounters(physics->id());
    cavities.removeContentsBelow(-30);
    require(!hit->prop.valid() && cavities.contents().size() == 7 &&
            b3World_GetCounters(physics->id()).bodyCount == before.bodyCount - 1,
            "Escaped loose contents must be destroyed independently of their owner");
    require(cavities.has(0,viewer::ZombieWoundRegion::head) && cavities.has(1,viewer::ZombieWoundRegion::torso),
            "Loose contents cleanup must preserve both owner cavities");
    geometry.region = viewer::ZombieWoundRegion::head; ++wound.revision;
    cavities.wound(0,asset,geometry,wound,translation({0,2,0}),{});
    require(cavities.contents().size() == 7, "Later wounds must not respawn cleaned-up contents");

    const auto tail=viewer::raycastPhysicsProp(physics,{5,1.84f,1},{0,0,-1},2);
    const auto link=b3World_CastRayClosest(physics->id(),{5,1.84f,1},{0,0,-2},filter);
    require(tail && link.hit && !cavities.captureItem(tail->prop),
            "The rope must be grabbable without acquiring one isolated link");
    const auto segment=b3Shape_GetBody(link.shapeId);
    b3JointId joint{};
    require(b3Body_GetJoints(segment,&joint,1)==1 && b3Joint_GetType(joint)==b3_sphericalJoint,
            "Rope contacts must use spherical joints");
    tail->prop.applyImpulse({.03f,0,.03f},tail->prop.center());
    for (int i=0;i<12;++i) physics->step(1.f/60);
    const auto moving=cavities.contentsForIds({1},7).back();
    require(glm::distance(moving.points.back(),rope.points.back())>.05f,
            "A free rope should move under gravity and impulses");
    for (std::size_t i=0;i<5;++i)
        require(std::abs(glm::length(moving.points[i+1]-moving.points[i])-.09f)<.005f,
                "A moving link separated from its neighbour");
    b3Body_SetTransform(segment,{5,-32,0},b3Quat_identity);
    cavities.removeContentsBelow(-30);
    require(!tail->prop.valid() && cavities.contents().size()==6 &&
            b3World_GetCounters(physics->id()).jointCount==0,
            "A lost link must retire the entire rope and all four joints");
    geometry.region=viewer::ZombieWoundRegion::torso; ++wound.revision;
    cavities.wound(1,asset,geometry,wound,translation({5,2,0}),{});
    require(cavities.contents().size()==6,"Opening another wound must not replace a lost rope");
}
void cleanupConfigurationChecksExistingCorpses() {
    auto simulation=std::make_shared<viewer::PhysicsWorld>();
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());layer.instances.emplace_back();layer.attachPhysics(simulation);
    auto& instance=layer.instances[0];
    instance.restRoot=instance.restTransform=instance.transform=translation({0,-50,0});
    require(layer.knockDown(0,{},0),"Configuration fixture must activate");
    layer.update(1.f/60);
    require(!instance.removed,"Unconfigured fixtures must retain their existing behavior");
    layer.setRagdollCleanupHeight(-60);
    require(!instance.removed,"A safe existing corpse must survive enabling cleanup");
    bool rejected=false;
    try { layer.setRagdollCleanupHeight(std::numeric_limits<float>::quiet_NaN()); }
    catch (const std::invalid_argument&) { rejected=true; }
    require(rejected,"Cleanup height must reject nonfinite configuration");
    layer.setRagdollCleanupHeight(-40);
    require(instance.removed && b3World_GetCounters(simulation->id()).bodyCount==0,
            "Changing cleanup height must also retire an already-published corpse");
}

void renderChangesFollowBehavior() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());
    layer.instances.emplace_back();
    layer.rebuildSpatialIndex();
    auto revision = layer.renderUpdates().since(0).revision;
    layer.renderUpdates().acknowledge(revision);
    viewer::CollisionWorld world(viewer::Model{});
    layer.chase(.1f, {0, 0, 10}, world);
    auto changes = layer.renderUpdates().since(revision);
    require(changes.ids && *changes.ids == std::vector<std::size_t>{0} && layer.renderUpdates().boundsChanged(0),
            "Locomotion must notify the renderer automatically");
    layer.chase(5, {0, 0, 10}, world);
    changes = layer.renderUpdates().since(revision);
    revision = changes.revision;
    layer.renderUpdates().acknowledge(revision);
    require(!layer.instances[0].walking, "Fixture must reach attack range and stop");
    layer.chase(.1f, {0, 0, 10}, world);
    changes = layer.renderUpdates().since(revision);
    require(changes.ids && *changes.ids == std::vector<std::size_t>{0} && layer.renderUpdates().boundsChanged(0),
            "Physical attack wind-up must publish its changed root and bounds");
    layer.chase(1.f, {0, 0, 10}, world); // Complete this cycle; the cooldown retains a stationary idle pose.
    revision = layer.renderUpdates().since(revision).revision;
    layer.renderUpdates().acknowledge(revision);
    layer.chase(.01f, {0, 0, 10}, world);
    require(!layer.renderUpdates().since(revision).ids,
            "A stationary attack cooldown must not dirty renderer data every behavior step");
}

void corpseMembership() {
    viewer::ZombieLayer layer;
    layer.assets.push_back(humanoid());
    layer.instances.resize(100000);
    layer.attachPhysics(std::make_shared<viewer::PhysicsWorld>());
    const auto palette = std::vector<glm::mat4>(layer.assets[0].skeleton.size(), glm::mat4(1));
    const auto check = [](const viewer::ZombieLayer& crowd, std::vector<std::size_t> expected) {
        auto actual = crowd.ragdollIds();
        std::sort(actual.begin(), actual.end());
        std::sort(expected.begin(), expected.end());
        require(actual == expected && crowd.ragdollCount() == expected.size(),
                "Corpse membership must contain precisely the live corpse IDs without duplicates");
        for (const auto id : actual)
            require(crowd.instances[id].ragdoll && !crowd.instances[id].removed, "Corpse IDs must reference live corpses");
    };
    check(layer, {});
    layer.setRagdollPalette(70000, palette);
    layer.setRagdollPalette(7, palette);
    layer.setRagdollPalette(99999, palette);
    layer.setRagdollPalette(7, palette); // Pose updates must not duplicate an ID.
    check(layer, {7, 70000, 99999});
    bool rejected = false;
    try { layer.setRagdollPalette(123, {}); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "Malformed palettes must not create corpse membership");
    check(layer, {7, 70000, 99999});
    const auto version = layer.instances[7].ragdollPoseVersion;
    layer.synchronizePhysics(); // Externally driven corpses have no physics body.
    require(layer.instances[7].ragdollPoseVersion == version, "Physics synchronization must preserve external palettes");
    layer.removeRagdoll(7); // Swap-removes the middle member.
    layer.removeRagdoll(99999); // Removes the member moved into its slot.
    layer.removeRagdoll(7); // Repeated removal is harmless.
    layer.removeRagdoll(123); // Living zombies stay living.
    check(layer, {70000});
    require(layer.instances.size() == 100000 && layer.instances[7].removed && layer.instances[99999].removed &&
            !layer.instances[123].removed && !layer.instances[123].ragdoll,
            "Corpse list compaction must preserve population IDs and living instances");
    layer.setRagdollPalette(60000, palette);
    auto moved = std::move(layer);
    check(moved, {60000, 70000});
    viewer::ZombieLayer assigned;
    assigned = std::move(moved);
    assigned.removeRagdoll(70000);
    check(assigned, {60000});
    assigned.rebuildSpatialIndex();
    check(assigned, {60000});
    // Initial/bulk fixtures can edit flags, then explicitly rebuild all indices.
    assigned.instances[123].ragdoll = true;
    assigned.instances[123].ragdollBones = palette;
    assigned.instances[60000].removed = true;
    assigned.rebuildSpatialIndex();
    check(assigned, {123});
    assigned.removeRagdoll(123);
    check(assigned, {});
    rejected = false;
    try { assigned.setRagdollPalette(7, palette); }
    catch (const std::logic_error&) { rejected = true; }
    require(rejected && assigned.ragdollCount() == 0, "Removed corpse IDs must remain tombstones");
}

void animationMotionOnDeath(int clip, bool published, int death, bool loopStart = false, bool stationary = false) {
    viewer::ZombieLayer layer;
    auto asset = humanoid();
    const auto frames = [&](float factor) {
        std::vector<glm::mat4> result;
        for (int frame = 0; frame < 2; ++frame)
            for (std::size_t bone = 0; bone < asset.skeleton.size(); ++bone)
                result.push_back(translation({0, 0, stationary ? 0 : frame * factor * .05f * (bone + 1)}) *
                                 asset.skeleton[bone].referenceWorld);
        return result;
    };
    asset.boneFrames = frames(1);
    asset.walkClip = viewer::BakedAnimationClip{"walk", 1, 2, 2, frames(2)};
    asset.runClip = viewer::BakedAnimationClip{"run", 1, 2, 4, frames(3)};
    layer.assets.push_back(std::move(asset));
    layer.instances.emplace_back();
    auto& instance = layer.instances[0];
    glm::vec3 feet(700, 3, -2600);
    instance.restRoot = translation(feet) * glm::rotate(glm::mat4(1), glm::radians(90.f), {0, 1, 0});
    instance.restTransform = instance.transform = instance.restRoot * glm::scale(glm::mat4(1), glm::vec3(1.25f));
    instance.chaseNormalization = glm::inverse(instance.restRoot) * instance.restTransform;
    const viewer::CollisionWorld collision(viewer::Model{});
    const float travelSpeed = clip == 0 ? 0 : clip == 1 ? 1.2f : 3.f;
    viewer::moveZombieToward(instance, layer.assets[0], feet + glm::vec3(10, 0, 0), travelSpeed, .1f, collision, 0);
    feet = glm::vec3(instance.restRoot[3]);
    instance.walking = clip != 0;
    instance.running = clip == 2;
    instance.walkSeconds = loopStart ? 0 : .25;
    if (published) {
        instance.displayedAnimationFrame = loopStart ? 0 : .5f;
        instance.displayedAnimationClip = clip;
        // A displayed locomotion clip must win over a newer simulation state.
        instance.walking = false;
        instance.walkSeconds = .8;
    }
    auto simulation = std::make_shared<viewer::PhysicsWorld>();
    layer.attachPhysics(simulation);
    if (death == 0)
        require(viewer::test::shootToKill(layer, feet + glm::vec3(0, .9f, 3), {0, 0, -1}, loopStart ? 0 : .25),
                "Motion fixture must die from ordinary health damage");
    else if (death == 1)
        require(layer.explode(feet + glm::vec3(0, .9f, 2), 8, loopStart ? 0 : .25, collision) == 1,
                "Motion fixture must die from a blast");
    else {
        viewer::ZombieJointCollider joint;
        joint.bone = layer.assets[0].ragdollBones[std::size_t(viewer::RagdollPart::head)];
        joint.part = viewer::RagdollPart::head;
        joint.radius = .1f;
        layer.dismembermentAssets.resize(1);
        layer.dismembermentAssets[0].joints.push_back(joint);
        const auto pose = viewer::sampleZombiePose(layer.assets[0], instance, loopStart ? 0 : .25);
        const auto center = glm::vec3(instance.restTransform * pose[std::size_t(joint.bone)][3]);
        require(layer.shoot(center + glm::vec3(0, 0, 3), {0, 0, -1}, loopStart ? 0 : .25) && instance.severedJoint == 0,
                "Motion fixture must die from dismemberment");
    }
    require(instance.blastRagdoll == (death == 1),
            "Only explosion deaths must request the faster ragdoll replication cadence");
    std::vector<float> velocities;
    b3World_OverlapAABB(simulation->id(), {{690, -10, -2610}, {710, 20, -2590}}, b3DefaultQueryFilter(),
        [](b3ShapeId shape, void* context) {
            const auto body = b3Shape_GetBody(shape);
            if (b3Body_GetType(body) == b3_dynamicBody)
                static_cast<std::vector<float>*>(context)->push_back(b3Body_GetLinearVelocity(body).x);
            return true;
        }, &velocities);
    std::vector<float> expected;
    for (const auto bone : layer.assets[0].ragdollBones)
        expected.push_back(travelSpeed + (stationary ? 0 : (loopStart ? -1 : 1) * 1.25f * (clip + 1) * .1f * (bone + 1)));
    std::sort(expected.begin(), expected.end());
    std::sort(velocities.begin(), velocities.end());
    require(velocities.size() == expected.size(), "Every body must receive its own animation motion estimate");
    for (std::size_t part = 0; part < expected.size(); ++part)
        require(std::abs(velocities[part] - expected[part]) < .02f,
                "Death must inherit per-body animation velocity in world meters, independently of the shot/blast");
}

} // namespace

int main() {
    try {
        affineZombieBounds();
        releasedAnimationBoundsSurviveIndexRebuilds();
        releasedAnimationWoundsFollowHits();
        checkTransition(0.125, 0.125f, 0, 1, 0.5f);
        checkTransition(0.625, 0.25f, 1, 0, 0.75f);
        checkTransition(1e12 + 0.125, 0.125f, 0, 1, 0.5f);
        unmatchedRigFollowsFallbackBody();
        unknownRigFollowsFallbackMotion();
        shotWhileWalking();
        layerOwnsPoseInvalidation();
        escapedRagdollsReleaseTheirOwners();
        detachedEscapeRetiresOwnerAbovePlane();
        streamSeveredCorpse();
        streamWoundedCorpse();
        escapedCavityContents(); cleanupConfigurationChecksExistingCorpses();
        renderChangesFollowBehavior();
        corpseMembership();
        headshotFollowsDisplayedPose(false);
        headshotFollowsDisplayedPose(true);
        for (int clip = 0; clip < 3; ++clip)
            for (const bool published : {false, true})
                for (int death = 0; death < 3; ++death)
                    animationMotionOnDeath(clip, published, death);
        animationMotionOnDeath(1, true, 0, true);
        animationMotionOnDeath(0, false, 0, false, true);
        std::cout << "Zombie activation transition tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Zombie transition test failed: " << error.what() << '\n';
        return 1;
    }
}
