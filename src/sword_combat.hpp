#pragma once
#include "sword_melee.hpp"
#include "melee_initial_overlaps.hpp"
#include "crafted_combat.hpp"
#include <set>
#include <map>
#include <cstdint>

namespace viewer {
class CollisionWorld;
struct ZombieLayer;
class DogLayer;
class Item;
// Server/standalone ownership. Tests finite swept blade segments against nearby
// posed actors; each actor takes ordinary damage and severs at most once per cut.
// Actors overlapping the initial blade are excluded for the entire cut.
class SwordCombat {
public:
    std::uint64_t hitEvents() const { return hitEvents_ + thrust_.hitEvents(); }
    void update(SwordMelee& sword, const Camera& camera, double seconds,
        double animationSeconds, const CollisionWorld& world, ZombieLayer* zombies, DogLayer* dogs,
        const Item* item = nullptr, glm::vec3 playerVelocity = glm::vec3(0));
private:
    CraftedCombat thrust_;
    std::uint64_t hitEvents_ = 0;
    double startedAt_ = -std::numeric_limits<double>::infinity();
    float sampled_ = swordWindupSeconds;
    MeleeInitialOverlaps initialOverlaps_;
    std::set<std::size_t> hitZombies_, hitDogs_;
    std::set<std::size_t> severedZombies_;
    std::map<std::size_t, std::size_t> createdCorpses_; // Actor ID -> owned ragdoll handle, only for this cut.
};
}
