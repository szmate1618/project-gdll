#pragma once
#include "zombie_wounds.hpp"
#include "zombie_contents.hpp"
#include "prop_item_geometry.hpp"
#include <memory>

namespace viewer {
class PhysicsWorld;
class PhysicsScene;
struct HouseFloorplan;
// Owns hollow kinematic cavities and their loose grabbable contents.
// Geometry is rebuilt on damage; normal movement changes only the rigid frame.
class ZombieCavityPhysics {
public:
    explicit ZombieCavityPhysics(std::shared_ptr<PhysicsWorld> world);
    ~ZombieCavityPhysics();
    struct Saved {
        struct Piece {
            std::uint32_t key;
            glm::vec3 center;
            glm::quat rotation;
        };
        ZombieWoundRegion region;
        std::vector<Piece> objects, rope;
    };
    // Include detached contents in the owner's eviction decision, even if
    // the body itself is outside. Preserve empty regions after looting.
    bool canUnload(std::size_t id, const HouseFloorplan& plan, bool ownerInside) const;
    std::vector<Saved> capture(std::size_t id) const;
    void wound(std::size_t id, const AnimatedModel& asset, const ZombieWoundGeometry& geometry,
               const ZombieWound& wound, const glm::mat4& frame, glm::vec3 velocity, const Saved* saved = nullptr);
    void move(std::size_t id, ZombieWoundRegion region, const glm::mat4& frame, float seconds);
    bool has(std::size_t id, ZombieWoundRegion region) const;
    void prepare(PhysicsScene* scene);
    void remove(std::size_t id);
    void removeContentsBelow(float cutoffY);
    std::vector<std::pair<std::size_t,ZombieWoundRegion>> ids() const;
    std::vector<ZombieContentPose> contents() const;
    std::optional<PropItemGeometry> captureItem(const PhysicsProp&) const;
    bool eraseItem(const PhysicsProp&);
    // Gather only interested owners, in caller order, with a strict transport
    // budget. Does not enumerate unrelated world cavities or allocate them.
    std::vector<ZombieContentPose> contentsForIds(const std::vector<std::size_t>& ids,
                                       std::size_t maxCount) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
