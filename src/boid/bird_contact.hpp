#pragma once

#include <glm/vec3.hpp>
#include <cstdint>
#include <vector>

namespace viewer {
struct BirdContact {
    glm::vec3 point; // First world-space overlap in this sweep.
    std::uint64_t pass; // Flock and pass number, local to this session.
    bool operator==(const BirdContact& other) const { return point == other.point && pass == other.pass; }
};
using BirdContacts = std::vector<BirdContact>;
} // namespace viewer
