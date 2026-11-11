#pragma once

#include "sword_melee.hpp"

namespace viewer {
class Item;
class CollisionWorld;
struct ZombieLayer;
class DogLayer;

// Sweeps saved primitive volumes in the palm frame, using the item's swing
// rate and damage override or contact energy. Stops at the first solid contact.
class CraftedCombat {
public:
    void update(SwordMelee& swing,const Item& item,const Camera& camera,double seconds,
                double animationSeconds,const CollisionWorld& world,ZombieLayer* zombies,DogLayer* dogs,
                glm::vec3 playerVelocity = glm::vec3(0));
private:
    double startedAt_=-std::numeric_limits<double>::infinity();
    float sampled_=swordWindupSeconds;
    bool stopped_=false;
};
}
