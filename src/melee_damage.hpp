#pragma once

#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>

namespace viewer {
enum class MeleeSurface { Blunt, Blade, ThrustPoint };

// Normal collision energy in joules. Health is normalized to 1. The sharp
// component rewards penetration at ordinary speeds, while every surface
// retains a linear, uncapped response to extra closing energy.
inline float meleeDamageFromEnergy(double joules, MeleeSurface surface, float alignment) {
    if (!(joules > 0) || !std::isfinite(joules)) return 0;
    double damage = .006 * joules;
    const double quality = std::clamp(alignment, 0.f, 1.f);
    if (surface == MeleeSurface::Blade)
        damage += quality * joules * (.003 + .05 / (joules + 5));
    if (surface == MeleeSurface::ThrustPoint)
        damage += quality * joules * (.006 + .13 / (joules + 1.5));
    return static_cast<float>(damage);
}

// All vectors share a world frame. The axis is along the finite edge or
// points out from the centre of the piercing part. Reversing an edge's
// endpoints has no effect. A point only penetrates when driven tip first.
inline float meleeAlignment(MeleeSurface surface, glm::vec3 axis, glm::vec3 relativeVelocity,
                            glm::vec3 normalIntoTarget) {
    if (surface == MeleeSurface::Blunt) return 0;
    const float speed = glm::length(relativeVelocity), length = glm::length(axis);
    if (!(speed > 1e-6f && length > 1e-6f)) return 0;
    const auto travel = relativeVelocity / speed;
    const auto incidence = std::clamp(glm::dot(travel, normalIntoTarget), 0.f, 1.f);
    const auto axial = std::clamp(glm::dot(travel, axis / length), -1.f, 1.f);
    const float cutting = surface == MeleeSurface::Blade ? 1 - axial * axial :
        std::max(0.f, axial) * std::max(0.f, axial);
    return incidence * incidence * cutting;
}
} // namespace viewer
