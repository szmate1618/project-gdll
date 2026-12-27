// Run from the repository root with the prepared dog and zombie assets.
#include "dog_layer.hpp"
#include "zombie_animation.hpp"
#include "zombie_layer.hpp"
#include "zombie_melee_query.hpp"
#include "zombie_ragdoll.hpp"
#include "zombie_ragdoll_pose.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using Clock = std::chrono::steady_clock;

template<typename Query>
void measure(const char* label, int repetitions, Query query) {
    for (int round = -2; round < 8; ++round) {
        double checksum = 0;
        const auto start = Clock::now();
        for (int i = 0; i < repetitions; ++i) checksum += query(i);
        const auto us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        if (!std::isfinite(checksum) || checksum == 0) throw std::runtime_error(label);
        if (round >= 0)
            std::cout << "SAMPLE," << label << ',' << round << ',' << us / repetitions << ','
                      << std::setprecision(17) << checksum << '\n';
    }
}

void benchmark() {
    const std::vector<glm::mat4> placement{glm::mat4(1)};
    auto dogs = loadDogLayer("assets/undead_dog/models", placement);
    auto zombies = loadZombieLayer("assets/zombies/models", placement);
    CollisionWorld empty(Model{});
    auto& actor = zombies.instances.at(0);
    const auto& model = zombies.assets.at(actor.asset);
    const auto& dog = dogs.assets.at(0);
    std::cout << "Actor rigs " << dog.skeleton.size() << " dog bones and "
              << model.skeleton.size() << " zombie bones\n";

    // Vary both the subframe and ray height. Include triangle tests and
    // nearest-contact selection, but no asset loading or rendering.
    measure("dog-shot", 512, [&](int i) {
        dogs.instances[0].displayedAnimationFrame = float(i % dog.frameCount) + .25f;
        const auto hit = dogs.traceShot({3, .2f + .1f * (i % 6), 0}, {-1, 0, 0}, empty, 0);
        return hit ? hit->distance : 0.f;
    });
    measure("zombie-shot", 128, [&](int i) {
        const auto hit = zombies.traceShot(0, actor, {3, 1.f + .06f * (i % 12), 0}, {-1, 0, 0}, i / 60.);
        return hit ? hit->distance : 0.f;
    });

    const glm::vec3 point(0);
    const auto sweep = meleeSweep(&point, 1, glm::translate(glm::mat4(1), {1, 1.3f, 0}),
                                  glm::translate(glm::mat4(1), {-1, 1.3f, 0}));
    measure("zombie-melee", 64, [&](int i) {
        ZombieMeleeQuery query(&zombies, {0}, i / 60.);
        double sum = 0;
        for (const auto& contact : query.cast(sweep, false)) sum += 1. + contact.hit.fraction;
        return sum;
    });

    ZombieRagdollWorld world;
    actor.activationPose = sampleZombiePose(model, actor, .15);
    RagdollPose reference, current;
    if (!makeZombieRagdollPoses(actor, model, reference, current)) throw std::runtime_error("Missing rig");
    actor.ragdollHandle = world.create({}, 0, {1, 0, 0}, reference, current);
    for (int step = 0; step < 8; ++step) world.step(1.f / 60);
    // Hold the solved bodies fixed to isolate the skin update from physics.
    measure("ragdoll-skin", 4096, [&](int i) {
        updateZombieRagdollSkin(actor, model, world);
        return actor.ragdollBones[i % model.skeleton.size()][3].y;
    });
}
} // namespace

int main() {
    try {
        benchmark();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
