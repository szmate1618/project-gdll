#pragma once
#include "protocol.hpp"
#include "zombie_ragdoll.hpp"

namespace multiplayer {
// The scene steps the shared Box3D world. This owner keeps the physical bodies
// alive across player disconnects, changes of operator and mission retries.
class OperatorBodies {
public:
    void add(const std::shared_ptr<viewer::PhysicsWorld>& world,glm::vec3 feet,float yaw,glm::vec3 velocity,
             AppearanceBytes appearance);
    void clear();
    void restore(const std::shared_ptr<viewer::PhysicsWorld>& world,const std::vector<OperatorBody>& bodies);
    void prepare(viewer::PhysicsScene& scene);
    std::vector<OperatorBody> nearby(glm::vec3 feet) const;
    std::vector<OperatorBody> capture() const;
private:
    struct Body { std::size_t handle; OperatorBody bind; };
    void create(const std::shared_ptr<viewer::PhysicsWorld>& world,const OperatorBody& pose,glm::vec3 velocity);
    OperatorBody pose(const Body& body) const;
    std::unique_ptr<viewer::ZombieRagdollWorld> rigs_;
    std::vector<Body> bodies_;
    std::uint32_t nextAppearance_=firstBodyAppearance;
};
}
