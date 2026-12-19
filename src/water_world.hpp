#pragma once

#include "visibility.hpp"
#include <cstdint>
#include <optional>
#include <vector>

namespace viewer {
struct Model;

// Metres in scene coordinates, current in world X/Z metres per second.
struct WaterSurface {
    float height;
    glm::vec2 current;
    float immersion(float y) const { return glm::max(0.f, height - y); }
};
struct WaterColumn {
    WaterSurface surface;
    float bed;
    float depth() const { return surface.height - bed; }
};

// Immutable after construction. Samples need no renderer, GL context or camera.
// The bed and bridge deck remain CollisionWorld geometry.
class WaterWorld {
public:
    explicit WaterWorld(const Model& model);
    bool empty() const { return faces_.empty(); }
    std::optional<WaterSurface> surface(float x, float z) const;
    float immersion(glm::vec3 point) const;
    // Hitscan abstraction: stop after two cumulative metres below the surface.
    bool stopsShot(glm::vec3 from, glm::vec3 to) const;
    bool obscures(glm::vec3 eyes, glm::vec3 target) const;
    bool overlaps(glm::vec3 minimum, glm::vec3 maximum) const;
private:
    struct Face {
        std::array<glm::vec3, 3> points;
        std::array<glm::vec2, 3> flow;
    };
    std::vector<Face> faces_;
    VisibilityIndex index_;
    // Conservative occupancy for the common dry point query. The triangle
    // index still resolves shorelines, islands and overlapping surfaces.
    static constexpr int gridSide = 512;
    glm::ivec2 cell(float x, float z) const;
    glm::vec2 origin_{0}, scale_{0};
    std::vector<std::uint8_t> occupied_;
};
}
