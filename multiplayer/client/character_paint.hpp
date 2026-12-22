#pragma once

#include "character_mesh.hpp"
#include <optional>

namespace multiplayer {
class CharacterCanvas;

// Use the same triangle stream as the preview, in bind-pose metres.
// An opaque garment blocks the ray but cannot receive character paint.
std::optional<glm::vec3> pickCharacter(const std::vector<CharacterVertex>& model,
                                      glm::vec3 origin, glm::vec3 direction);
bool paintCharacter(CharacterCanvas& canvas, const std::vector<CharacterVertex>& model, glm::vec3 center);
} // namespace multiplayer
