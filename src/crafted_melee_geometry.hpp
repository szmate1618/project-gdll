#pragma once

#include "inventory/item.hpp"
#include <array>
#include <vector>
#include <glm/mat4x4.hpp>

namespace viewer {
// Convert the saved model-local palm frame to the directional melee frame
// (+Y along the weapon). Rendering and collision share this contact origin
// and the palm-to-melee rotation from melee_grip.hpp.
glm::mat4 craftedItemToGrip(const Item& item);
glm::mat4 craftedItemToGrip(const ItemGrip& grip);
// Grip-local metres, in model.parts order. Only the solid stops movement.
struct CraftedMeleePart {
    std::array<glm::vec3,8> solid;
    std::vector<BladeEdge> bladeEdges;
    std::optional<glm::vec3> thrustPoint;
};
std::vector<CraftedMeleePart> craftedMeleeParts(const Item& item);
std::vector<CraftedMeleePart> craftedMeleeParts(const ItemModelConfig& model, const ItemGrip& grip);
}
