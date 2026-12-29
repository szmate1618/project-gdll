#include "crafted_swing.hpp"
#include "blunt_damage.hpp"
#include "inventory/item.hpp"
#include "inventory/item_mass.hpp"
#include "sword_melee.hpp"
#include "melee_grip.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
CraftedSwingProperties craftedSwingProperties(const Item& item) {
    if (item.grips().empty())
        throw std::invalid_argument("Crafted swing requires primitive parts and a saved grip");
    return craftedSwingProperties(item.inventory().model, item.grips().front());
}

CraftedSwingProperties craftedSwingProperties(const ItemModelConfig& model, const ItemGrip& grip) {
    if (model.parts.empty())
        throw std::invalid_argument("Crafted swing requires primitive parts and a saved grip");
    const auto toGrip = glm::normalize(glm::dquat(modelToMeleeRotation(grip)));
    const auto masses = itemPartMasses(model);
    double totalMass = 0, inertia = 0;
    glm::dvec3 weightedCenter(0);

    // Width/depth vary linearly through a frustum. Volume, first moments and
    // second moments have degree at most four in height, so three-point Gauss
    // integration is exact (also for boxes); no bounding-box approximation.
    const double node = std::sqrt(3.0 / 5.0) * .5;
    const std::array<double, 3> heights{{.5 - node, .5, .5 + node}};
    constexpr std::array<double, 3> weights{{5.0 / 18, 4.0 / 9, 5.0 / 18}};
    for (std::size_t index = 0; index < model.parts.size(); ++index) {
        const auto& part = model.parts[index];
        const auto rotation = toGrip * glm::normalize(glm::dquat(part.rotation));
        const auto offset = toGrip * (glm::dvec3(part.center) - glm::dvec3(grip.position));
        const auto xAxis = rotation * glm::dvec3(1, 0, 0);
        const auto zAxis = rotation * glm::dvec3(0, 0, 1);
        const auto top = part.shape == ItemModelShape::Frustum ? glm::dvec2(part.topSize) :
            glm::dvec2(part.size.x, part.size.z);
        double volume = 0, partInertia = 0;
        glm::dvec3 partCenter(0);
        for (std::size_t sample = 0; sample < heights.size(); ++sample) {
            const double t = heights[sample];
            const double width = glm::mix(double(part.size.x), top.x, t);
            const double depth = glm::mix(double(part.size.z), top.y, t);
            const double weight = width * depth * part.size.y * weights[sample];
            const auto center = offset + rotation * glm::dvec3(0, (t - .5) * part.size.y, 0);
            // The cut rotates about grip-local Z: only perpendicular X/Y
            // distances contribute. Slice size supplies its intrinsic inertia.
            const double intrinsic = (xAxis.x * xAxis.x + xAxis.y * xAxis.y) * width * width / 12 +
                (zAxis.x * zAxis.x + zAxis.y * zAxis.y) * depth * depth / 12;
            volume += weight;
            partCenter += weight * center;
            partInertia += weight * (center.x * center.x + center.y * center.y + intrinsic);
        }
        totalMass += masses[index];
        weightedCenter += double(masses[index]) * partCenter / volume;
        inertia += masses[index] * partInertia / volume;
    }
    if (!std::isfinite(totalMass) || totalMass <= 0)
        throw std::invalid_argument("Invalid crafted swing mass distribution");
    // Gameplay anchors, not fitted biomechanics. The sword value comes from
    // sword.inventory.toml about the native swing origin; a catalog test guards
    // it against drift. The 2.8 kg reference axe has a .6 kg, .92 m handle and
    // a 2.2 kg head, striking square-on at .92 m. See docs/CRAFTED_SWINGS.md.
    constexpr double referenceSwordInertia = .3648740333333334; // kg*m^2.
    constexpr double referenceAxeInertia = 2.043887916666667; // kg*m^2.
    constexpr double referenceAxeLever = .92; // m.
    // For pure rotation, collision energy peaks at I^2 = I_arm * M_target * r^2.
    constexpr double effectiveArmInertia = referenceAxeInertia * referenceAxeInertia /
        (bluntTargetEffectiveMassKg * referenceAxeLever * referenceAxeLever);
    const double referenceSpeed = glm::radians(double(swordCutArcDegrees)) / swordCutSeconds;
    // A compact mass centred in the palm still moves with the arm. Give
    // the drive a minimum 20 cm load radius, but keep the measured inertia
    // for the contact calculation and for long, end-held tools.
    const double driveInertia = std::max(inertia, totalMass * .2 * .2);
    const double speed = referenceSpeed *
        std::sqrt((effectiveArmInertia + referenceSwordInertia) / (effectiveArmInertia + driveInertia));
    if (!std::isfinite(inertia) || inertia < 0 || !std::isfinite(speed) || speed <= 0)
        throw std::invalid_argument("Invalid crafted swing inertia");
    return {model.massKg, glm::vec3(weightedCenter / totalMass), static_cast<float>(inertia),
        static_cast<float>(speed), static_cast<float>(speed / referenceSpeed)};
}
} // namespace viewer
