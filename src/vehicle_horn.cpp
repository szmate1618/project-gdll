#include "vehicle_layer.hpp"
#include <algorithm>

namespace viewer {
namespace {
HornSource horn(const VehicleLayer& cars, std::size_t car) {
    const auto& config = cars.config(car);
    const auto chassis = cars.pose(car).chassis;
    const auto position = chassis.center + chassis.rotation * glm::vec3(0, .1f, -.42f * config.dimensions.z);
    if (config.id == "ural_4320") return {car, HornType::ural, position, 1, .9f};
    if (config.id == "japanese_kei_truck_1990s") return {car, HornType::kei, position, 1, .64f};

    // Short, light cars sound a little brighter. Keep a model's tuning stable
    // across presses and machines, including for custom vehicle definitions.
    const float size = std::clamp(.45f * (config.dimensions.z - 4.2f) +
                                  (config.weightKg - 1250.f) / 1600.f, -1.f, 1.f);
    return {car, HornType::car, position, 1.f - .15f * size, .7f + .08f * size};
}
}

std::optional<NoiseEvent> VehicleLayer::pressHorn(std::size_t car) {
    // A quick tap must span several snapshots. Once held, release promptly
    // even if the driver leaves, stops sending commands or goes to sleep.
    if (const auto it = horns_.find(car); it != horns_.end()) {
        it->second = std::max(it->second, .06f);
        return {};
    }
    const auto source = horn(*this, car);
    horns_.emplace(car, .16f);
    // At the game's 20 dB hearing threshold these reach roughly 160 m and 100 m.
    return NoiseEvent{source.position, source.type == HornType::ural ? 64.f : 60.f};
}

void VehicleLayer::advanceHorns(float seconds) {
    for (auto it = horns_.begin(); it != horns_.end();) {
        it->second -= seconds;
        if (it->second <= 0) it = horns_.erase(it);
        else ++it;
    }
}

void VehicleLayer::setReplicatedHorn(std::size_t car, bool on) {
    // Replicas do not step vehicle physics. The authority sends both edges.
    if (on) {
        (void)config(car); // Reject absent vehicles before publishing their sound.
        horns_.try_emplace(car, 0.f);
    }
    else horns_.erase(car);
}

HornMix VehicleLayer::hornMix(glm::vec3 listener) const {
    HornMix result{};
    for (const auto& active : horns_) {
        auto source = horn(*this, active.first);
        const float distance = glm::distance(listener, source.position);
        if (distance >= 60) continue;
        source.gain *= 1.f - glm::smoothstep(45.f, 60.f, distance);
        for (auto& slot : result) {
            if (!slot.gain || glm::distance(listener, source.position) < glm::distance(listener, slot.position))
                std::swap(slot, source);
            if (!source.gain) break;
        }
    }
    return result;
}
} // namespace viewer
