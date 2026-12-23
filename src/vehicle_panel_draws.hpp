#pragma once
#include "vehicle_panels.hpp"

namespace viewer {
// Only modified cars need these passes. They all reference the original
// draw ranges, including any triangles that cross multiple painted panes.
struct VehiclePanelDraws {
    struct Pass {
        glm::mat4 transform;
        float id, minY;
    };
    VehiclePanels state;
    std::vector<glm::vec4> cuts;
    std::vector<Pass> passes;
    bool inside = false;
    void update(const VehiclePanelLayout& layout,const VehiclePanels& next,bool fromInside = false);
};
}
