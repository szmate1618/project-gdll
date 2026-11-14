#pragma once
#include "sword_melee.hpp"
#include <map>
#include <set>
#include <cstdint>

namespace viewer {
class CollisionWorld;
struct ZombieLayer;
class DogLayer;
class Item;
// Authoritative finite head/handle sweeps. Only the leading edge can sever;
// the earliest solid zombie contact stops both further damage and animation.
class AxeCombat {
public:
    std::uint64_t hitEvents() const { return hitEvents_; }
    void update(SwordMelee& axe, const Camera& camera, double seconds,
        double animationSeconds, const CollisionWorld& world, ZombieLayer* zombies, DogLayer* dogs,
        const Item* item = nullptr, glm::vec3 playerVelocity = glm::vec3(0));
private:
    std::uint64_t hitEvents_ = 0;
    bool notified_ = false;
    double startedAt_ = -std::numeric_limits<double>::infinity();
    float sampled_ = swordWindupSeconds;
    bool stopped_ = false;
    std::set<std::size_t> severed_, hitDogs_;
    std::map<std::size_t, std::size_t> createdCorpses_;
};
}
