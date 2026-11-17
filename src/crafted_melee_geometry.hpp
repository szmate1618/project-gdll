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
// Closed primitive point clouds in the same melee frame used for drawing.
std::vector<std::array<glm::vec3,8>> craftedMeleeParts(const Item& item);
std::vector<std::array<glm::vec3,8>> craftedMeleeParts(const ItemModelConfig& model, const ItemGrip& grip);
}
