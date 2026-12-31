#pragma once

#include <cstddef>
#include <memory>

namespace viewer {
class PhysicsWorld;
class DoorLayer;
class BoxLayer;
class CollisionWorld;
struct ZombieLayer;

// Sparse upright contacts around activated doors and moving props.
// Feet remain authoritative in ZombieLayer; doors react through shared Box3D
// contacts. Prepare after door activation and before each shared physics step.
class ZombieDoorCollision {
public:
    explicit ZombieDoorCollision(std::shared_ptr<PhysicsWorld> world);
    ~ZombieDoorCollision();
    ZombieDoorCollision(const ZombieDoorCollision&) = delete;
    ZombieDoorCollision& operator=(const ZombieDoorCollision&) = delete;
    void prepare(DoorLayer& doors, ZombieLayer& zombies, const CollisionWorld& scene,
                 const BoxLayer* boxes = nullptr, const BoxLayer* items = nullptr);
    void resolve(ZombieLayer& zombies, double animationSeconds);
    std::size_t count() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
