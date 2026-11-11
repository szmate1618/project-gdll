#include "blunt_damage.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <glm/gtc/quaternion.hpp>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void near(float value, float expected, const char* message) {
    require(std::abs(value - expected) < 1e-5f, message);
}
void stickContacts() {
    // Uniform 2 kg, 1 metre rod, pivoted at one end, at 6 rad/s,
    // against the calibrated 10 kg effective target.
    const float inertia = 2.f / 3;
    const auto middle = viewer::bluntImpact(inertia, {0,0,1}, {.5f,0,0}, {0,3,0}, {0,1,0});
    const auto tip = viewer::bluntImpact(inertia, {0,0,1}, {1,0,0}, {0,6,0}, {0,1,0});
    near(middle.energyJoules, 180.f / 19, "Mid-stick energy must account for the finite target response");
    near(tip.energyJoules, 11.25f, "Tip energy must use its actual higher contact speed");
    require(tip.damage > middle.damage && tip.energyJoules < 12,
        "A tip hit must hurt more while remaining within the stationary swing's 12 J budget");
    const auto heavier = viewer::bluntImpact(inertia * 2, {0,0,1}, {1,0,0}, {0,6,0}, {0,1,0});
    require(heavier.damage > tip.damage, "Greater inertia at unchanged contact speed must increase damage");
    const auto slower = viewer::bluntImpact(inertia, {0,0,1}, {1,0,0}, {0,3,0}, {0,1,0});
    near(slower.energyJoules, tip.energyJoules * .25f, "Half closing speed must give one quarter of the collision energy");
    near(slower.damage, tip.damage * .25f, "Half closing speed must give one quarter of the damage");
}
void directionAndBounds() {
    const auto straight = viewer::bluntImpact(1, {0,0,1}, {1,0,0}, {0,6,0}, {0,1,0});
    const auto glancing = viewer::bluntImpact(1, {0,0,1}, {1,0,0}, {0,6,0}, glm::normalize(glm::vec3(1,1,0)));
    require(glancing.damage < straight.damage, "A glancing strike must transfer less damaging energy");
    const auto rotation = glm::angleAxis(.7f, glm::normalize(glm::vec3(1,2,3)));
    const auto rotated = viewer::bluntImpact(1, rotation * glm::vec3(0,0,1), rotation * glm::vec3(1,0,0),
        rotation * glm::vec3(0,6,0), rotation * glm::vec3(0,1,0));
    near(rotated.damage, straight.damage, "Damage must not depend on the world coordinate frame");
    for (const auto velocity : {glm::vec3(0), glm::vec3(0,-6,0), glm::vec3(6,0,0)})
        require(viewer::bluntImpact(1,{0,0,1},{1,0,0},velocity,{0,1,0}).damage == 0,
            "Stationary, separating and purely sliding contacts must not damage");
    require(viewer::bluntImpact(1,{0,0,1},{1,0,0},{0,.01f,0},{0,1,0}).damage > 0,
        "Even a small positive collision energy must produce damage without a threshold");
    const auto hard = viewer::bluntImpact(1,{0,0,1},{1,0,0},{0,30,0},{0,1,0});
    const auto harder = viewer::bluntImpact(1,{0,0,1},{1,0,0},{0,60,0},{0,1,0});
    require(hard.damage > 1, "Large collision energies must retain damage above a full health bar");
    near(harder.damage, hard.damage * 4,
        "Doubling closing speed must quadruple damage even above a full health bar");
    require(viewer::bluntImpact(0,{0,0,1},{1,0,0},{0,6,0},{0,1,0}).damage == 0 &&
        viewer::bluntImpact(1,{0,0,1},{1,0,0},{0,6,0},{}).damage == 0 &&
        viewer::bluntImpact(1,{0,0,1},{1,0,0},{0,std::numeric_limits<float>::infinity(),0},{0,1,0}).damage == 0,
        "Invalid impact inputs must not produce damage");
}
}
int main() {
    try {
        stickContacts(); directionAndBounds();
        std::cout << "Blunt contact energy and damage checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
