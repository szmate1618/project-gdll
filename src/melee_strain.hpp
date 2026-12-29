#pragma once

#include "player_exertion.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>

namespace viewer {
// Sample once per accepted attack. The same command sequence gives the local
// punch preview and the authority the same aim error without new packets.
struct MeleeStrain {
    float speed, yaw, pitch, wristRisk;
    static float sample(std::uint32_t seed) {
        seed ^= seed >> 16;
        seed *= 0x7feb352du;
        seed ^= seed >> 15;
        seed *= 0x846ca68bu;
        seed ^= seed >> 16;
        return float(seed >> 8) / 16777216.f;
    }
    MeleeStrain(const PlayerExertion& exertion, std::uint32_t seed) {
        const float strain = std::clamp(exertion.strain, 0.f, 1.f);
        const float tired = exertion.exhaustion();
        speed = 1.f - .12f * tired - .12f * strain;
        const float spread = glm::radians(3.f * tired + 7.f * strain);
        yaw = spread * (2 * sample(seed+1) - 1);
        pitch = .5f * spread * (2 * sample(seed+2) - 1);
        wristRisk = .02f * strain * strain * (1 + .5f * tired);
    }
    glm::vec3 aim(glm::vec3 direction) const {
        if ((yaw == 0 && pitch == 0) || !(glm::length(direction) >= .0001f)) return direction;
        const auto angle = std::atan2(direction.z,direction.x)+yaw;
        const auto elevation = std::atan2(direction.y,std::hypot(direction.x,direction.z))+pitch;
        return {std::cos(angle)*std::cos(elevation),std::sin(elevation),std::sin(angle)*std::cos(elevation)};
    }
};
}
