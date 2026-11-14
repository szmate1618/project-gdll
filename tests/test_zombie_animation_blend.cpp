#include "zombie_animation.hpp"
#include "zombie_animation_blend.hpp"
#include "zombie_layer.hpp"
#include "zombie_hit.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void hierarchyAndRotations() {
    viewer::AnimatedModel asset;
    asset.skeleton.resize(2);
    asset.skeleton[0].parent = 1; // Child precedes its parent in glTF joint order.
    const auto a = glm::rotate(glm::mat4(1), glm::radians(-60.f), {0, 0, 1});
    const auto b = glm::rotate(glm::mat4(1), glm::radians(60.f), {0, 0, 1});
    const auto offset = glm::translate(glm::mat4(1), {1, 0, 0});
    const std::vector<glm::mat4> from{a * offset, a}, to{b * offset, b};
    require(viewer::blendZombiePose(asset, from, to, 0) == from, "Blend must retain its exact source endpoint");
    require(viewer::blendZombiePose(asset, from, to, 1) == to, "Blend must retain its exact target endpoint");
    for (const float weight : {.1f, .5f, .9f}) {
        const auto pose = viewer::blendZombiePose(asset, from, to, weight);
        require(std::abs(glm::length(glm::vec3(pose[0][3] - pose[1][3])) - 1) < 1e-5f,
            "A blend must preserve limb length while a parent rotates");
        require(std::abs(glm::determinant(pose[0]) - 1) < 1e-5f,
            "A rotating blend must not shrink its skinned geometry");
    }
    const auto middle = viewer::blendZombiePose(asset, from, to, .5f);
    require(glm::distance(glm::vec3(middle[0][3]), {1, 0, 0}) < 1e-5f,
        "Rotations must follow the shortest local arc");
    glm::mat4 affine(1); affine[0][0] = -2; affine[1][0] = .3f; affine[1][1] = 3;
    const auto scaled = viewer::blendZombiePose(asset, {affine * from[0], affine * from[1]},
        {affine * from[0], affine * from[1]}, .5f);
    for (int column = 0; column < 4; ++column)
        require(glm::length(scaled[0][column] - affine * from[0][column]) < 1e-4f,
            "A blend must retain imported scale, reflection and shear");
}
void displayedSampling() {
    viewer::AnimatedModel asset; asset.skeleton.resize(1); asset.duration = 1; asset.frameCount = 2;
    asset.boneFrames.assign(2, glm::translate(glm::mat4(1), {0, 2, 0}));
    viewer::ZombieInstance instance; instance.displayedAnimationFrame = 0;
    auto blend = std::make_shared<viewer::ZombieAnimationBlend>();
    blend->fromPose = {glm::mat4(1)}; blend->elapsed = .09f;
    instance.displayedAnimationBlend = blend;
    const auto current = viewer::sampleZombiePose(asset, instance, 0);
    require(std::abs(current[0][3].y - 1) < 1e-5f, "Hits must sample the displayed blended pose");
    require(viewer::sampleZombiePose(asset, instance, 0, -.09f) == blend->fromPose,
        "Ragdoll motion samples must follow the transition back to its source");
    require(viewer::sampleZombiePose(asset, instance, 0, .09f)[0] == asset.boneFrames[0],
        "A completed blend must sample its destination pose");
}
void curvedContactBounds() {
    viewer::AnimatedModel asset; asset.skeleton.resize(1); asset.ragdollBones.fill(-1);
    asset.duration = 1; asset.frameCount = 2;
    const auto from = glm::rotate(glm::mat4(1), glm::radians(-60.f), {0, 0, 1});
    const auto to = glm::rotate(glm::mat4(1), glm::radians(60.f), {0, 0, 1});
    asset.boneFrames = {from, to};
    viewer::ZombieBoneCapsule capsule; capsule.bone = 0; capsule.a = capsule.b = {2, 0, 0}; capsule.radius = .05f;
    const auto geometry = viewer::prepareZombieHitGeometry(asset, {}, {capsule});
    viewer::ZombieInstance instance;
    const glm::vec3 origin(2, 0, 3), direction(0, 0, -1);
    require(!viewer::zombieRayIntersectsBounds(origin, direction, viewer::zombieShotBounds(instance, geometry)),
        "The fixture's midpoint must lie outside the baked clip envelope");
    auto blend = std::make_shared<viewer::ZombieAnimationBlend>();
    blend->fromPose = {from}; blend->pose = viewer::blendZombiePose(asset, {from}, {to}, .5f);
    instance.displayedAnimationBlend = blend;
    require(viewer::zombieRayIntersectsBounds(origin, direction, viewer::zombieShotBounds(instance, geometry)),
        "A curved blend must remain hittable outside the baked clip envelope");
    instance.displayedAnimationBlend.reset();
    // Put the root just across a spatial-cell boundary, beyond the old ray padding.
    instance.transform = instance.restTransform = instance.restRoot = glm::translate(glm::mat4(1), {-.01f, 0, 0});
    viewer::ZombieLayer layer; layer.assets.push_back(asset); layer.instances.push_back(instance);
    layer.capsuleAssets.resize(1); layer.capsuleAssets[0].capsules.push_back(capsule);
    layer.rebuildSpatialIndex();
    layer.instances[0].displayedAnimationFrame = 0;
    layer.publishAnimationBlend(0, blend);
    require(layer.shoot(origin - glm::vec3(.01f, 0, 0), direction, 0),
        "Standalone shots must include blends beyond cached spatial bounds");
}
}
int main() {
    try { hierarchyAndRotations(); displayedSampling(); curvedContactBounds();
        std::cout << "Zombie animation blend tests passed\n"; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
