#pragma once

#include <glm/vec3.hpp>
#include <cstdint>
#include <vector>

namespace viewer {
// World metres. The normal faces the incoming ray, even on an inside wall.
struct BuildingHit {
    glm::vec3 point, normal;
};
struct BulletHole {
    BuildingHit hit;
    std::uint32_t id; // Unique within the current world, also seeds the chipped edge.
    std::uint64_t tick; // Original impact, including on late join.
};
constexpr std::uint64_t bulletLifetimeTicks = 120 * 60;
constexpr float bulletDistance = 60.f;

// Render-side history. Predictions last only until their input resolves.
class BulletHoles {
public:
    struct Preview {
        BuildingHit hit;
        std::uint64_t command;
    };
    void insert(const BulletHole& hole);
    void advance(std::uint64_t tick);
    void acknowledge(std::uint64_t command);
    void clear();
    const std::vector<BulletHole>& marks() const { return marks_; }
    std::vector<Preview> previews;
private:
    std::vector<BulletHole> marks_;
};
} // namespace viewer
