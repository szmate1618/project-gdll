// Real-map server workload. See docs/BENCHMARKS.md for the fixed tick schedule.
#include "benchmark_server_tick.hpp"
#include "file_fingerprint.hpp"

#include <box3d/box3d.h>
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace multiplayer;
constexpr int warmup = 120, measured = 240;

std::size_t population(std::string_view text) {
    std::size_t count = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, count);
    if (parsed.ec != std::errc{} || parsed.ptr != end || count > maxOutdoorZombies)
        throw std::invalid_argument("Invalid ragdoll count");
    return count;
}

// Stagger one torso impulse per rig per half second. Alternate the horizontal
// direction so the bodies stay near the observers. Leave sleep and CCD enabled.
void disturb(viewer::ZombieLayer& zombies, std::size_t count, int tick) {
    constexpr int period = 30;
    for (std::size_t id = tick % period; id < count; id += period) {
        const float side = (id + tick / period) % 2 ? 1.f : -1.f;
        zombies.applyRagdollImpulse(id, viewer::RagdollPart::torso, {18 * side, 105, -12 * side});
    }
}

void run(const std::filesystem::path& map, std::size_t count, const std::filesystem::path& csv) {
    if (std::filesystem::exists(csv)) throw std::runtime_error("Choose a new CSV path");
    Options options;
    options.map = map;
    options.spawn = glm::vec2(-681, -357);
    options.zombieCount = count;
    Scene scene(options);
    World world(scene);
    benchmark::ServerPeers peers(world, scene);
    for (std::size_t id = 0; id < count; ++id) {
        if (!scene.zombies.knockDown(id, {1.5f, .25f, -1.7f}, 0))
            throw std::runtime_error("Could not activate the requested ragdolls");
    }
    const auto physics = scene.physics->id();
    const auto workers = b3World_GetWorkerCount(physics);
    std::ofstream out(csv);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << "tick,workers,awake_ragdolls,awake_bodies,input_ms,box3d_ms,simulation_ms,replication_ms,"
           "total_ms,peers_sent,poses,bytes,pose_sha256\n" << std::setprecision(9);
    std::vector<double> times;
    std::string poses;
    double sum = 0, physicsSum = 0;
    std::size_t minimumAwake = count;
    for (int tick = 1; tick <= warmup + measured; ++tick) {
        disturb(scene.zombies, count, tick - 1);
        const auto result = peers.step(world, scene);
        const auto physicsMs = b3World_GetProfile(physics).step;
        // Inspect the published poses outside the measured tick.
        std::size_t awake = 0;
        poses.clear();
        for (std::size_t id = 0; id < count; ++id) {
            const auto& rig = scene.zombies.instances.at(id);
            if (!rig.physicsRagdoll || rig.removed || rig.ragdollBones.empty())
                throw std::runtime_error("Lost a physical ragdoll during the benchmark");
            awake += !rig.ragdollSleeping;
            poses.append(reinterpret_cast<const char*>(&rig.transform), sizeof(glm::mat4));
            poses.append(reinterpret_cast<const char*>(rig.ragdollBones.data()), rig.ragdollBones.size() * sizeof(glm::mat4));
        }
        out << tick << ',' << workers << ',' << awake << ',' << b3World_GetAwakeBodyCount(physics)
            << ',' << result.inputMs << ',' << physicsMs << ',' << result.simulationMs
            << ',' << result.replicationMs << ',' << result.totalMs << ',' << result.peers << ',' << result.poses
            << ',' << result.bytes << ',' << viewer::dataSha256(poses) << '\n';
        if (tick <= warmup) continue;
        minimumAwake = std::min(minimumAwake, awake);
        times.push_back(result.totalMs);
        sum += result.totalMs;
        physicsSum += physicsMs;
    }
    out.close();
    std::sort(times.begin(), times.end());
    const auto overBudget = times.end() - std::upper_bound(times.begin(), times.end(), 1000.0 / 60);
    std::cout << "Box3D workers " << workers << ", minimum awake " << minimumAwake << '/' << count
              << ", mean " << sum / measured << " ms/tick (Box3D " << physicsSum / measured << " ms)"
              << ", p95 " << times[measured * 95 / 100 - 1] << " ms, over 60 Hz budget "
              << overBudget << '/' << measured << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 4) throw std::invalid_argument("Usage: benchmark_server_ragdolls MAP COUNT NEW_CSV");
        run(argv[1], population(argv[2]), argv[3]);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
