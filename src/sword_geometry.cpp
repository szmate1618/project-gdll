#include "sword_geometry.hpp"
#include "sword_melee.hpp"
#include "melee_weapon_geometry.hpp"

namespace viewer {
namespace {
constexpr float hexApothem = .8660254f; // cos(30 degrees) for a unit hexagon

void column(Model& model, const char* name, float radius, float bottom, float top, glm::vec3 color) {
    const float a = radius * hexApothem, h = radius * .5f;
    meleeWeaponPrism(model, std::array<glm::vec2, 6>{{{radius, 0}, {h, a}, {-h, a},
        {-radius, 0}, {-h, -a}, {h, -a}}}, (top - bottom) * .5f, color);
    model.draws.back().name = name;
    // Rotate the prism's extrusion axis from +Z to +Y.
    for (auto& vertex : model.primitives.back().vertices) {
        const auto p = vertex.position, n = vertex.normal;
        vertex.position = {p.x, p.z + (bottom + top) * .5f, -p.y};
        vertex.normal = {n.x, n.z, -n.y};
    }
}
} // namespace

Model makeSwordModel() {
    constexpr float gripRadius = .023f, bottom = -.23f;
    Model model;
    model.materials.resize(2);
    column(model, "blade", laserBladeRadius, swordBladeBase, swordBladeTip, {.17f, .59f, 1});
    model.materials[1].unlit = true;
    model.primitives.back().material = 1;
    column(model, "handle", gripRadius, bottom, swordBladeBase, {.41f, .46f, .54f});
    model.boundsMin = {-gripRadius, bottom, -gripRadius * hexApothem};
    model.boundsMax = {gripRadius, swordBladeTip, gripRadius * hexApothem};
    return model;
}
} // namespace viewer
