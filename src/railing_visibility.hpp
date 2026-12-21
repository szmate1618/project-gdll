#pragma once

#include "model.hpp"
#include "opengl.hpp"

namespace viewer {

// Maximum world-space span in metres of a texel at the first mip where
// this and all coarser levels fail the alpha test. Zero keeps the normal draw.
std::vector<float> railingMaskSpans(const Model& scene, const std::vector<Primitive>& cells,
                                    const std::vector<GLuint>& textures);

// Upper bound on pixels per metre multiplied by distance from the eye.
// Expanded scenery captures keep the live pixel density but widen the lens.
float railingProjectionScale(int width, int height, const glm::mat4& projection, const glm::mat4& lens);

} // namespace viewer
