#pragma once

#include "model.hpp"

namespace viewer {
// Shared, unlit alpha-mask billboard: two perpendicular upright cards and one
// horizontal card at quarter height. Atlas halves are side (left), top (right).
// Native visible size is 4 x 1 x 4 metres, with the base at the origin;
// placement scales uniformly to the selected height.
inline constexpr glm::vec3 forestShrubMin{-2,0,-2}, forestShrubMax{2,1,2};
Model forestShrubModel(ImageData atlas);
Model forestShrubModel(ImageData atlas, Primitive mesh);
} // namespace viewer
