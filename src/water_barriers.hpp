#pragma once
#include "model.hpp"

namespace viewer {
class CollisionWorld;

bool isMappedBarrier(const DrawInstance& draw);
void fitWaterBarriers(Model& town, const CollisionWorld& banks, const Model& water,
                      Primitive removedGround, const glm::mat4& frame);
}
