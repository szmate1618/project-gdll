#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <optional>

namespace viewer {
enum class ZombieFallPhase : std::uint8_t { upright, falling, down, rising };

struct ZombieImpact {
    glm::vec3 impulse{0}; // Total world impulse in N s, including any delivered by the solver.
    glm::vec3 point{0};   // World contact point in meters.
    glm::vec3 solvedImpulse{0};
    std::optional<std::uint32_t> attacker{};
    // A sustained contact estimates the whole transfer each step. Never
    // accumulate the same estimate as a sequence of distinct blows.
    bool sustained = false;
};

// Balance integrates nearby blows as vectors. Only a new impulse is applied
// to the actual bodies. Stored momentum is for deciding loss of balance.
struct ZombieMomentum {
    glm::vec2 linear{0}, angular{0};
    void add(glm::vec3 feet, const ZombieImpact& impact);
    void decay(float seconds);
    float severity() const;
    float resistance() const;
};
} // namespace viewer
