#pragma once

#include "sword_melee.hpp"
#include "melee_initial_overlaps.hpp"
#include <cstdint>

namespace viewer {
class Item;
struct ItemGrip;
class CollisionWorld;
struct ZombieLayer;
class DogLayer;

// Sweeps saved primitive volumes in the palm frame, using the item's swing
// rate and damage override or contact energy. Initial overlaps are excluded for
// this swing; the first eligible solid contact stops it.
class CraftedCombat {
public:
    std::uint64_t hitEvents() const { return hitEvents_; }
    void update(SwordMelee& swing,const Item& item,const Camera& camera,double seconds,
                double animationSeconds,const CollisionWorld& world,ZombieLayer* zombies,DogLayer* dogs,
                glm::vec3 playerVelocity = glm::vec3(0), std::uint32_t attacker = 0);
    // Sharing a sweep with a native thrust must not change its hit response.
    enum class Response { Physical, NativeThrust };
    void update(SwordMelee& swing,const Item& item,const ItemGrip& grip,const Camera& camera,double seconds,
                double animationSeconds,const CollisionWorld& world,ZombieLayer* zombies,DogLayer* dogs,
                glm::vec3 playerVelocity = glm::vec3(0), Response response = Response::Physical,
                std::uint32_t attacker = 0);
private:
    std::uint64_t hitEvents_ = 0;
    double startedAt_=-std::numeric_limits<double>::infinity();
    float sampled_=swordWindupSeconds;
    bool stopped_=false;
    MeleeInitialOverlaps initialOverlaps_;
};
}
