#pragma once

#include "collision_box.hpp"
#include "door_geometry.hpp"
#include "furniture.hpp"
#include "house_navigation.hpp"
#include <limits>
#include <map>
#include <string>

namespace viewer {
class PhysicsScene;
class GroundItems;

// Shared physical fitting for the two nonresidential furnishing profiles.
// Room polygons and native model bounds use runtime Y-up metres. The context
// owns placement reservations only; GroundItems owns every spawned body.
class InteriorPropPlacement {
public:
    static constexpr std::size_t none=std::numeric_limits<std::size_t>::max();
    struct Candidate {
        FurnitureKind kind;
        CollisionBox box;
        std::size_t room,reservation=none;
    };
    InteriorPropPlacement(const HouseFloorplan&,const DoorLayer&,const CollisionWorld&,
        PhysicsScene&,GroundItems&,std::uint32_t seed,const std::string& identitySuffix,
        std::size_t maximumItems,std::vector<std::size_t> rooms);
    std::size_t count() const { return count_; }
    void reserve(const CollisionBox& area) { routes_.push_back(area); }
    std::optional<Candidate> alongWall(std::size_t room,FurnitureKind,float gap,
        float frontAisle=0,bool checkout=false);
    std::vector<Candidate> grid(std::size_t room,FurnitureKind,std::size_t target,float aisleWidth);
    bool onSurface(const Candidate& parent,const char* part,FurnitureKind,glm::vec2 fraction,bool reverse=false);

private:
    struct Navigation { HouseNavigationRoom room; std::optional<glm::vec3> center; };
    std::uint32_t pick(std::uint32_t amount);
    void reservePath(const std::vector<glm::vec3>& path,float halfWidth=.35f);
    void prepareRoutes(const DoorLayer&);
    Candidate candidate(std::size_t room,FurnitureKind,glm::vec2 point,glm::quat rotation) const;
    bool clearsDoors(const CollisionBox&) const;
    bool fits(Candidate&,bool floorSupport=true,std::size_t ignored=none) const;
    Candidate spawn(Candidate);
    CollisionBox aisle(const Candidate&,glm::vec2 direction,float width) const;
    bool clearAisle(const CollisionBox&,std::size_t room) const;
    std::optional<std::vector<std::vector<glm::vec3>>> counterRoutes(const Candidate&) const;
    const HouseFloorplan& plan_;
    const CollisionWorld& collision_;
    PhysicsScene& scene_;
    GroundItems& items_;
    std::uint64_t identity_;
    std::uint32_t random_;
    std::size_t maximumItems_,count_=0;
    std::vector<std::size_t> rooms_;
    std::vector<DoorPanel> doors_;
    std::map<std::size_t,DoorPanel> exterior_;
    std::vector<CollisionBox> occupied_,routes_;
    std::vector<Navigation> navigation_;
};
}
