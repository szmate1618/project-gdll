#include "crafted_swing.hpp"
#include "inventory/item.hpp"
#include "sword_melee.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
namespace {
// Relative weighting only: the object's recorded total mass stays authoritative.
double materialDensity(std::string_view material) {
    if (material == "steel") return 7800;
    if (material == "cardboard" || material == "fiber") return 150;
    if (material == "plastic" || material == "polymer") return 950;
    return 650; // Wood, including the fallback for unknown materials.
}
}

CraftedSwingProperties craftedSwingProperties(const Item& item) {
    if (item.grips().empty())
        throw std::invalid_argument("Crafted swing requires primitive parts and a saved grip");
    return craftedSwingProperties(item.inventory().model, item.grips().front());
}

CraftedSwingProperties craftedSwingProperties(const ItemModelConfig& model, const ItemGrip& grip) {
    if (model.parts.empty())
        throw std::invalid_argument("Crafted swing requires primitive parts and a saved grip");
    const auto toGrip = glm::conjugate(glm::normalize(glm::dquat(grip.rotation)));
    double weightedVolume = 0, weightedInertia = 0;
    glm::dvec3 weightedCenter(0);

    // Width/depth vary linearly through a frustum. Volume, first moments and
    // second moments have degree at most four in height, so three-point Gauss
    // integration is exact (also for boxes); no bounding-box approximation.
    const double node = std::sqrt(3.0 / 5.0) * .5;
    const std::array<double, 3> heights{{.5 - node, .5, .5 + node}};
    constexpr std::array<double, 3> weights{{5.0 / 18, 4.0 / 9, 5.0 / 18}};
    for (const auto& part : model.parts) {
        const auto rotation = toGrip * glm::normalize(glm::dquat(part.rotation));
        const auto offset = toGrip * (glm::dvec3(part.center) - glm::dvec3(grip.position));
        const auto xAxis = rotation * glm::dvec3(1, 0, 0);
        const auto zAxis = rotation * glm::dvec3(0, 0, 1);
        const auto top = part.shape == ItemModelShape::Frustum ? glm::dvec2(part.topSize) :
            glm::dvec2(part.size.x, part.size.z);
        const double density = materialDensity(part.material);
        for (std::size_t sample = 0; sample < heights.size(); ++sample) {
            const double t = heights[sample];
            const double width = glm::mix(double(part.size.x), top.x, t);
            const double depth = glm::mix(double(part.size.z), top.y, t);
            const double weight = density * width * depth * part.size.y * weights[sample];
            const auto center = offset + rotation * glm::dvec3(0, (t - .5) * part.size.y, 0);
            // The cut rotates about grip-local Z: only perpendicular X/Y
            // distances contribute. Slice size supplies its intrinsic inertia.
            const double intrinsic = (xAxis.x * xAxis.x + xAxis.y * xAxis.y) * width * width / 12 +
                (zAxis.x * zAxis.x + zAxis.y * zAxis.y) * depth * depth / 12;
            weightedVolume += weight;
            weightedCenter += weight * center;
            weightedInertia += weight * (center.x * center.x + center.y * center.y + intrinsic);
        }
    }
    if (!std::isfinite(weightedVolume) || weightedVolume <= 0 || !std::isfinite(model.massKg) || model.massKg <= 0)
        throw std::invalid_argument("Invalid crafted swing mass distribution");
    const double inertia = model.massKg * weightedInertia / weightedVolume;
    constexpr double effectiveArmInertia = .35; // kg*m^2, game tuning.
    constexpr double referenceObjectInertia = .20; // kg*m^2.
    constexpr double maxAngularImpulse = 8; // N*m*s, heavy-object strength ceiling.
    const double referenceSpeed = glm::radians(double(swordCutArcDegrees)) / swordCutSeconds;
    double speed = referenceSpeed *
        std::sqrt((effectiveArmInertia + referenceObjectInertia) / (effectiveArmInertia + inertia));
    if (inertia > 0) speed = std::min(speed, maxAngularImpulse / inertia);
    if (!std::isfinite(inertia) || inertia < 0 || !std::isfinite(speed) || speed <= 0)
        throw std::invalid_argument("Invalid crafted swing inertia");
    return {model.massKg, glm::vec3(weightedCenter / weightedVolume), static_cast<float>(inertia),
        static_cast<float>(speed), static_cast<float>(speed / referenceSpeed)};
}
} // namespace viewer
