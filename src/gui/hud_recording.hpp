#pragma once

#include "hud_backdrop.hpp"
#include <array>
#include <memory>
#include <vector>
#include <glm/vec2.hpp>

namespace viewer {

// Retain the resolved layout, including transient RmlUi elements, without
// running input, inventory or simulation callbacks a second time. Shared GPU
// resources and the final reference to them stay on the owning GL thread.
struct HudGeometry {
    GLuint vao = 0, vertices = 0, indices = 0;
    GLsizei count = 0;
    ~HudGeometry();
};
struct HudTexture {
    GLuint id = 0;
    ~HudTexture();
};

struct HudRecording {
    struct Map {
        bool minimap;
        glm::vec2 size, origin, extent;
        // The padded road cache can have a different center than the player.
        bool cachedRoads;
        glm::vec2 roadCenter;
    };
    struct Draw {
        std::shared_ptr<const HudGeometry> geometry;
        std::shared_ptr<const HudTexture> texture;
        glm::vec2 translation;
        std::array<int, 4> clip; // GL scissor, negative width disables clipping
        std::size_t transform;
        std::size_t map; // Only used for a draw without geometry.
    };
    int width = 0, height = 0;
    std::vector<std::array<float, 16>> transforms;
    std::vector<Map> maps;
    std::vector<Draw> draws;
    HudBackdrop::Snapshot backdrop;
};

} // namespace viewer
