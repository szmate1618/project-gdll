#pragma once

#include <glm/glm.hpp>
#include <vector>

namespace viewer {
class CollisionWorld;

struct BankShift {
    double start, end; // Fractions along the horizontal segment.
    double startY, endY; // Vertical displacement from the original terrain, in metres.
};

// Piecewise linear displacement along a world XZ segment. The reference contains
// the removed terrain and crossing slabs. An empty profile means no change.
std::vector<BankShift> waterBankProfile(glm::vec2 from, glm::vec2 to,
                                       const CollisionWorld& reference, const CollisionWorld& banks);
}
