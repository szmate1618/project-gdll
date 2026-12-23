#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
// One stable slot per original piece. Dense physics indices can change when a
// neighbour is picked up. The rope has one identity for all five segments.
struct ZombieContentPose {
    static constexpr std::size_t torsoPieces = 6, brainSlot = 6, ropeSlot = 7, slots = 8;
    static constexpr std::size_t segments = 5;
    static constexpr glm::vec3 pieceSize{.075f,.09f,.075f};
    static constexpr float segmentLength = .09f, diameter = .02f; // Metres.

    static std::uint32_t key(std::size_t owner, std::size_t slot) {
        return static_cast<std::uint32_t>(owner*slots + slot);
    }
    std::uint32_t id = 0;
    std::size_t owner() const { return id/slots; }
    std::size_t slot() const { return id%slots; }
    bool brain() const { return slot() == brainSlot; }
    bool rope() const { return slot() == ropeSlot; }

    glm::vec3 center{0};
    glm::quat rotation{1,0,0,0};
    // Rope only. World-space free ends and shared joint centres, in order.
    std::array<glm::vec3,segments+1> points{};

    glm::mat4 pieceTransform() const;
    bool operator==(const ZombieContentPose& other) const {
        return id == other.id && (rope() ? points == other.points :
            center == other.center && rotation == other.rotation);
    }
};
} // namespace viewer
