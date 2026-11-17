#pragma once
#include "sword_melee.hpp"
#include "melee_initial_overlaps.hpp"
#include "crafted_combat.hpp"
#include <map>
#include <set>
#include <cstdint>

namespace viewer {
class CollisionWorld;
struct ZombieLayer;
class DogLayer;
class Item;
// Authoritative finite head/handle sweeps. Only the leading edge can sever;
// the earliest eligible solid zombie contact stops damage and animation.
// Actors overlapping the initial head, handle or edge are excluded this swing.
class AxeCombat {
public:
    std::uint64_t hitEvents() const { return hitEvents_ + thrust_.hitEvents(); }
    void update(SwordMelee& axe, const Camera& camera, double seconds,
        double animationSeconds, const CollisionWorld& world, ZombieLayer* zombies, DogLayer* dogs,
        const Item* item = nullptr, glm::vec3 playerVelocity = glm::vec3(0));
private:
    CraftedCombat thrust_;
    std::uint64_t hitEvents_ = 0;
    bool notified_ = false;
    double startedAt_ = -std::numeric_limits<double>::infinity();
    float sampled_ = swordWindupSeconds;
    bool stopped_ = false;
    MeleeInitialOverlaps initialOverlaps_;
    std::set<std::size_t> severed_, hitDogs_;
    std::map<std::size_t, std::size_t> createdCorpses_;
};
}
