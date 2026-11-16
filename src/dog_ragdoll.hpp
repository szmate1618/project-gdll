#pragma once

#include <glm/glm.hpp>
#include <memory>
#include <vector>
#include <cstdint>

namespace viewer {
struct AnimatedModel;
struct DogInstance;
class PhysicsWorld;
class PhysicsScene;
class DoorLayer;

// A dog-owned quadruped corpse in the shared, Y-up physics world. The captured
// animation supplies the skin and joint offsets; no humanoid anatomy is used.
class DogRagdoll {
public:
    DogRagdoll(std::shared_ptr<PhysicsWorld> world, const AnimatedModel& asset,
               const DogInstance& dog, double seconds, glm::vec3 impulse);
    ~DogRagdoll();
    void prepare(PhysicsScene& scene, DoorLayer* doors);
    bool publish(DogInstance& dog) const; // True when a new skin was published.
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Palette matrices are asset-space skinning transforms. Bounds are computed
// from the skinned mesh, and shared by authoritative and replicated corpses.
void updateDogCorpseBounds(DogInstance& dog, const AnimatedModel& asset);
} // namespace viewer
