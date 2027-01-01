#include "house_floorplan.hpp"
#include "interior_sun_mask.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void checkMask() {
    // One metre per cell. Include an oblique recess and a courtyard that
    // fits between all four corners of a single texel.
    viewer::HouseFloorplan plan;
    plan.footprint = {{0,0}, {256,0}, {256,256}, {160,256}, {128,128}, {96,256}, {0,256}};
    plan.courtyards = {{{32,32}, {80,32}, {80,80}, {32,80}},
                       {{99.1f,41.1f}, {99.3f,41.1f}, {99.3f,41.3f}, {99.1f,41.3f}}};
    const auto mask = viewer::buildInteriorSunMask(plan);
    constexpr int side = viewer::InteriorSunMask::side;
    require(mask.grid == glm::vec4(0,0,1,1) && mask.texels.size() == side * side, "Unexpected world-to-mask grid");
    const auto marked = [&](int x, int z) { return mask.texels.at(z * side + x) != 0; };
    require(marked(20,40) && marked(99,42) && marked(231,231), "Safe interior surfaces must use the mask");
    require(!marked(50,50) && !marked(31,35) && !marked(80,35), "Keep courtyards and adjoining cells exact");
    require(!marked(99,41), "A sub-texel courtyard must invalidate its entire cell");
    require(!marked(128,235) && !marked(144,194) && marked(146,194), "Check the diagonal recess conservatively");
    for (int i = 0; i < side; ++i)
        require(!marked(i,0) && !marked(i,side-1) && !marked(0,i) && !marked(side-1,i),
                "Clamping an exterior lookup must always fall back to the exact test");

    // Reverse the rings, move away from the origin and use different X/Z scales.
    const auto transform = [](auto& ring) {
        std::reverse(ring.begin(), ring.end());
        for (auto& p : ring) p = p * glm::vec2(.5f, 2.f) + glm::vec2(-300, 400);
    };
    transform(plan.footprint);
    for (auto& court : plan.courtyards) transform(court);
    const auto moved = viewer::buildInteriorSunMask(plan);
    require(moved.grid == glm::vec4(-300,400,2,.5f) && moved.texels == mask.texels,
            "Containment must follow the world X/Z transform regardless of winding");
}
} // namespace

int main() {
    try {
        checkMask();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
