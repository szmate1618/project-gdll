#include "melee_initial_overlaps.hpp"
#include "zombie_melee_query.hpp"
#include "dog_hit_query.hpp"
#include <utility>

namespace viewer {
void MeleeInitialOverlaps::capture(std::vector<MeleeSweep> shapes,
        const ZombieMeleeQuery& zombies, DogMeleeQuery& dogs) {
    shapes_ = std::move(shapes);
    zombies_.clear(); dogs_.clear();
    for (const auto& shape : shapes_) {
        for (const auto& hit : zombies.cast(shape, false)) zombies_.insert(hit.id);
        for (const auto& hit : dogs.cast(shape)) dogs_.insert(hit.dog);
    }
    captured_ = true;
}
bool MeleeInitialOverlaps::ignoresSolid(const MeleeCollider& solid) const {
    for (const auto& shape : shapes_)
        if (castMeleeShape(shape, solid)) return true;
    return false;
}
void MeleeInitialOverlaps::excludeDogs(DogMeleeQuery& query) const {
    query.exclude(dogs_);
}
} // namespace viewer
