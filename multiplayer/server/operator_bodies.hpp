#pragma once
#include "protocol.hpp"
#include "zombie_ragdoll.hpp"

namespace viewer { class FloorplanLayer; struct HouseFloorplan; }

namespace multiplayer {
// The scene steps the shared Box3D world. This owner keeps the physical bodies
// alive across player disconnects, changes of operator and mission retries.
class OperatorBodies {
public:
    void add(const std::shared_ptr<viewer::PhysicsWorld>& world,const OperatorBody& pose,glm::vec3 velocity);
    void clear();
    void restore(const std::shared_ptr<viewer::PhysicsWorld>& world,const std::vector<OperatorBody>& bodies,
                 const viewer::FloorplanLayer& floors);
    bool release(const viewer::HouseFloorplan& plan);
    void activate(const std::shared_ptr<viewer::PhysicsWorld>& world,const viewer::FloorplanLayer& floors);
    void prepare(viewer::PhysicsScene& scene);
    std::vector<OperatorBody> nearby(glm::vec3 feet) const;
    std::vector<OperatorBody> capture() const;
private:
    // Live binds are rig-relative. While dormant they hold the saved world pose.
    struct Body { std::size_t handle; OperatorBody bind; std::string building; };
    void spawn(const std::shared_ptr<viewer::PhysicsWorld>& world,Body& body,glm::vec3 velocity);
    OperatorBody pose(const Body& body) const;
    std::unique_ptr<viewer::ZombieRagdollWorld> rigs_;
    std::vector<Body> bodies_;
    std::uint32_t nextAppearance_=firstBodyAppearance;
};
}
