#include "vehicle_placement.hpp"
#include "collision_world.hpp"
#include "vehicle_collision.hpp"
#include <algorithm>
#include <array>
#include <limits>

namespace viewer {
namespace {
using Travel = std::array<float, 4>;
constexpr glm::vec3 localUp{0, 1, 0};
// Stay near the recorded road level on maps with more than one deck.
constexpr float searchHeight = 1.f;
// Both the suspension axis and the surface must be reasonably upright, so
// their dot product stays positive even when they slope in opposite directions.
constexpr float minUpY = .8f;

// Signed travel along chassis up from the loaded wheel centers, in metres.
// Query only nearby terrain/road triangles, never another car, prop or roof.
std::optional<Travel> wheelTravel(const CollisionWorld& ground, const VehicleConfig& config,
                                  const VehicleCollision& shape, const BoxPose& body) {
    const auto up = body.rotation * localUp;
    Travel travel;
    travel.fill(-std::numeric_limits<float>::infinity());
    for (const auto& tire : shape.tires) {
        const auto local = config.wheels[tire.suspension] + glm::vec3(0, -config.tireRadius, tire.offsetZ);
        const auto p = body.center + body.rotation * local;
        const auto hit = ground.groundAt(p.x, p.z, p.y - searchHeight, p.y + searchHeight, true);
        if (!hit || hit->normal.y < minUpY) return {};
        // Intersect the suspension axis with the triangle plane. Travel on a
        // slope also moves the contact horizontally. A tandem's two tires
        // share one carrier, so the higher contact supports the pair.
        const float distance = (hit->height - p.y) * hit->normal.y / glm::dot(up, hit->normal);
        auto& offset = travel[tire.suspension];
        offset = std::max(offset, distance);
    }
    return travel;
}

// Fit y = ax + bz + c to the four travel distances in chassis space. This
// handles unequal tracks and off-center axles. Suspension takes the residual.
std::optional<glm::vec3> supportPlane(const VehicleConfig& config, const Travel& travel) {
    glm::mat3 matrix(0);
    glm::vec3 heights(0);
    for (std::size_t i = 0; i < travel.size(); ++i) {
        const auto wheel = config.wheels[i];
        const glm::vec3 row(wheel.x, wheel.z, 1);
        matrix += glm::outerProduct(row, row);
        heights += row * travel[i];
    }
    if (glm::determinant(matrix) < 1e-6f) return {};
    return glm::inverse(matrix) * heights;
}
}

void groundParkedVehicle(VehicleLayer& cars, std::size_t car, const CollisionWorld& ground) {
    if (cars.simulating(car)) return;
    const auto& config = cars.config(car);
    const auto& shape = cars.collision(car);
    auto pose = cars.pose(car);
    auto& body = pose.chassis;
    const auto initial = body.rotation;
    if ((initial * localUp).y < minUpY) return;
    const auto heading = initial * glm::vec3(0, 0, 1);
    auto pivot = body.center - initial * localUp * vehiclePivotHeight;

    // Keep the authored ground pivot's X/Z and horizontal heading. Re-sample
    // after tilting, since the tires may now lie on different triangles.
    auto travel = wheelTravel(ground, config, shape, body);
    for (int pass = 0; pass < 4 && travel; ++pass) {
        const auto plane = supportPlane(config, *travel);
        if (!plane) return;
        if (glm::length(*plane) < .00005f) break;
        const auto normal = body.rotation * glm::vec3(-plane->x, 1, -plane->y);
        const auto up = glm::normalize(normal);
        if (up.y < minUpY) return;
        // The unnormalized plane equation is dot(normal, point - pivot) = c.
        pivot.y += plane->z / normal.y;
        const auto back = glm::normalize(heading - localUp * (glm::dot(up, heading) / up.y));
        body.rotation = glm::normalize(glm::quat_cast(glm::mat3(glm::cross(up, back), up, back)));
        body.center = pivot + up * vehiclePivotHeight;
        if (const auto* limits = ground.mapLimits()) {
            const auto extent = limits->projectedHalfExtents(config.dimensions * .5f, body.rotation);
            body.center = limits->constrain(body.center, extent);
            pivot = body.center - up * vehiclePivotHeight;
        }
        travel = wheelTravel(ground, config, shape, body);
    }
    if (!travel) return;
    const auto turn = glm::mat4_cast(body.rotation * glm::conjugate(initial));
    for (std::size_t i = 0; i < travel->size(); ++i) {
        const auto offset = (*travel)[i];
        if (offset > config.suspension.compressionTravel || offset < -config.suspension.droopTravel) return;
        const auto hub = config.wheels[i] + localUp * offset;
        pose.wheels[i] = turn * pose.wheels[i];
        pose.wheels[i][3] = glm::vec4(body.center + body.rotation * hub, 1);
    }
    cars.setPose(car, pose, {});
}
} // namespace viewer
