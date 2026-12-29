#pragma once

#include <glm/vec3.hpp>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace viewer {
// World metres. The normal faces the incoming ray, even on an inside wall.
struct BuildingHit {
    glm::vec3 point, normal;
};
struct BulletHole {
    BuildingHit hit;
    std::uint32_t id; // Increasing within the current world, also seeds the chipped edge.
};
constexpr float bulletDistance = 60.f;

// Render-side history. Predictions last only until their input resolves.
class BulletHoles {
public:
    static constexpr std::size_t capacity=1024;
    struct Preview {
        BuildingHit hit;
        std::uint64_t command;
    };
    void insert(const BulletHole& hole);
    void acknowledge(std::uint64_t command);
    void clear();
    const std::vector<BulletHole>& marks() const { return marks_; }
    std::vector<Preview> previews;
private:
    std::vector<BulletHole> marks_;
};
} // namespace viewer
