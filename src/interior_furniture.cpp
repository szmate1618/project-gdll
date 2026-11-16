#include "interior_furniture.hpp"

#include "building_use.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "house_floorplan.hpp"
#include "house_polygon.hpp"
#include "item_model_geometry.hpp"
#include "physics_scene.hpp"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <set>

namespace viewer {
namespace {
constexpr std::size_t maximumFurniture = 24;
constexpr float floorGap = .035f, footprintMargin = .05f;

std::uint64_t buildingHash(const std::string& name) {
    std::uint64_t result = 1469598103934665603ULL;
    for (const unsigned char c : name) { result ^= c; result *= 1099511628211ULL; }
    return result;
}

float cross(glm::vec2 a, glm::vec2 b) { return a.x*b.y-a.y*b.x; }
float signedArea(const std::vector<glm::vec2>& polygon) {
    float result = 0;
    for (std::size_t i = 0; i < polygon.size(); ++i) result += cross(polygon[i],polygon[(i+1)%polygon.size()]);
    return result*.5f;
}

std::vector<glm::vec2> localPolygon(const std::vector<glm::vec2>& polygon, const CollisionBox& box) {
    std::vector<glm::vec2> result;
    result.reserve(polygon.size());
    const auto inverse = glm::conjugate(box.rotation);
    for (const auto p : polygon) {
        const auto local = inverse*glm::vec3(p.x-box.center.x,0,p.y-box.center.z);
        result.push_back({local.x,local.z});
    }
    return result;
}

bool covers(const std::vector<glm::vec2>& polygon, const CollisionBox& box) {
    const glm::vec2 half(box.halfExtents.x+footprintMargin,box.halfExtents.z+footprintMargin);
    return house_polygon::covers(localPolygon(polygon,box),-half,half);
}

// Checks a complete polygon against the footprint, including a courtyard or
// stair opening enclosed by the furniture and crossings between its corners.
bool overlaps(const std::vector<glm::vec2>& polygon, const CollisionBox& box, float margin) {
    if (polygon.empty()) return false;
    const auto local = localPolygon(polygon,box);
    const glm::vec2 half(box.halfExtents.x+margin,box.halfExtents.z+margin);
    for (const auto p : local)
        if (glm::all(glm::lessThanEqual(glm::abs(p),half))) return true;
    for (const auto corner : std::array<glm::vec2,4>{{-half,{-half.x,half.y},half,{half.x,-half.y}}})
        if (house_polygon::contains(local,corner)) return true;
    for (std::size_t i = 0; i < local.size(); ++i) {
        const auto a = local[i], delta = local[(i+1)%local.size()]-a;
        float first = 0, last = 1;
        for (int axis = 0; axis < 2 && first <= last; ++axis) {
            if (std::abs(delta[axis]) < 1e-7f) {
                if (std::abs(a[axis]) > half[axis]) last = -1;
            } else {
                auto low = (-half[axis]-a[axis])/delta[axis], high = (half[axis]-a[axis])/delta[axis];
                if (low > high) std::swap(low,high);
                first = std::max(first,low); last = std::min(last,high);
            }
        }
        if (first <= last) return true;
    }
    return false;
}

bool residential(const HouseFloorplan& plan) {
    if (plan.activity != BuildingActivity::Unknown) return false;
    Model::BuildingUse use;
    use.type = plan.osmBuildingType;
    const auto policy = buildingUsePolicy(use);
    if (policy == BuildingUsePolicy::House || policy == BuildingUsePolicy::Apartments || policy == BuildingUsePolicy::Residential) return true;
    return policy == BuildingUsePolicy::Unknown && (plan.kind == HouseFloorplan::Kind::FamilyHouse ||
        plan.kind == HouseFloorplan::Kind::PrefabApartmentBlock);
}

bool usable(const HouseRoom& room) {
    return room.storey != HouseFloorplan::basementStorey && room.polygon.size() >= 3 &&
        room.kind != HouseRoom::Kind::Anteroom && room.kind != HouseRoom::Kind::StairArea &&
        room.kind != HouseRoom::Kind::Corridor && room.kind != HouseRoom::Kind::Lobby &&
        house_polygon::area(room.polygon) >= 6;
}

struct Candidate { FurnitureKind kind; CollisionBox box; };

class Furnisher {
public:
    Furnisher(const HouseFloorplan& plan, const DoorLayer& doors, const CollisionWorld& collision,
              PhysicsScene& scene, GroundItems& items, std::uint32_t seed)
        : plan_(plan), doors_(doors), collision_(collision), scene_(scene), items_(items),
          identity_(buildingHash(plan.name)), random_(seed ^ std::uint32_t(identity_) ^ 0x9e3779b9U) {
        for (const auto& pose : items.poses()) occupied_.push_back({pose.body.center,pose.body.halfExtents,pose.body.rotation});
        doorCandidates_ = doors.colliders(plan.minimum-glm::vec3(2),plan.maximum+glm::vec3(2));
    }

    std::size_t populate() {
        std::set<std::size_t> bedroomFloors;
        for (const auto& room : plan_.rooms) if (usable(room) && room.kind == HouseRoom::Kind::SmallRoom) bedroomFloors.insert(room.storey);
        for (const auto& room : plan_.rooms) {
            if (!usable(room) || count_ == maximumFurniture) continue;
            if (room.kind == HouseRoom::Kind::SmallRoom) { bed(room); continue; }
            alongWall(room,FurnitureKind::KitchenCupboard);
            alongWall(room,FurnitureKind::Sofa);
            if (room.kind == HouseRoom::Kind::Apartment || !bedroomFloors.count(room.storey)) {
                if (bed(room)) bedroomFloors.insert(room.storey);
            }
            dining(room);
        }
        return count_;
    }

private:
    std::uint32_t pick(std::uint32_t n) {
        random_ ^= random_ << 13; random_ ^= random_ >> 17; random_ ^= random_ << 5;
        return n ? random_%n : 0;
    }

    Candidate candidate(FurnitureKind kind, glm::vec2 center, float floor, glm::quat rotation) const {
        const auto bounds = itemModelBounds(furnitureItem(kind).inventory().model);
        const auto half = (bounds.maximum-bounds.minimum)*.5f;
        return {kind,{{center.x,floor+floorGap+half.y,center.y},half,rotation}};
    }

    bool fits(Candidate& item, const HouseRoom& room, bool support = true,
              std::size_t ignored = std::numeric_limits<std::size_t>::max()) const {
        auto& box = item.box;
        if (!covers(room.polygon,box) || (!plan_.footprint.empty() && !covers(plan_.footprint,box))) return false;
        for (const auto& courtyard : plan_.courtyards) if (overlaps(courtyard,box,footprintMargin)) return false;
        if (support) {
            const float floor = plan_.roomFloor(room);
            float lowest = std::numeric_limits<float>::max(), highest = -lowest;
            for (int x = -1; x <= 1; ++x) for (int z = -1; z <= 1; ++z) {
                const auto point = box.center + box.rotation*glm::vec3(float(x)*box.halfExtents.x,0,float(z)*box.halfExtents.z);
                const auto ground = collision_.staticGroundAt(point.x,point.z,floor-.20f,floor+.12f);
                if (!ground || ground->normal.y < .98f || std::abs(ground->height-floor) > .12f) return false;
                lowest = std::min(lowest,ground->height); highest = std::max(highest,ground->height);
            }
            if (highest-lowest > .035f) return false;
            box.center.y = highest+floorGap+box.halfExtents.y;
        }
        if (box.center.y+box.halfExtents.y > plan_.ceilingHeight(room.storey)-.10f) return false;
        for (const auto& stair : plan_.stairs) {
            if (box.center.y-box.halfExtents.y > std::max(stair.bottom.y,stair.top.y)+.4f ||
                box.center.y+box.halfExtents.y < std::min(stair.bottom.y,stair.top.y)-.4f) continue;
            if (overlaps(stair.ramp,box,.45f) || overlaps(stair.opening,box,.45f)) return false;
        }
        for (const auto& collider : doorCandidates_) {
            const auto& door = doors_.panel(collider.door);
            if (box.center.y-box.halfExtents.y > door.center.y+door.halfExtents.y+.1f ||
                box.center.y+box.halfExtents.y < door.center.y-door.halfExtents.y-.1f) continue;
            const auto local = glm::conjugate(box.rotation)*(door.hinge-box.center);
            const glm::vec2 delta = glm::max(glm::abs(glm::vec2(local.x,local.z))-
                glm::vec2(box.halfExtents.x,box.halfExtents.z),glm::vec2(0));
            if (glm::length(delta) < door.halfExtents.x*2+.60f) return false;
        }
        for (std::size_t i = 0; i < occupied_.size(); ++i)
            if (i != ignored && collisionBoxContact(box,occupied_[i],.055f)) return false;
        return collision_.contacts(box,.012f).empty();
    }

    void spawn(const Candidate& candidate) {
        const auto& definition = furnitureItem(candidate.kind);
        const auto instance = definition.renamed(definition.prototype()+"_"+std::to_string(identity_)+"_"+std::to_string(count_));
        const auto bounds = collisionBoxBounds(candidate.box,.5f);
        scene_.ensureNear(bounds.first,bounds.second);
        items_.add(instance,0,{},candidate.box.center,{},candidate.box.rotation);
        occupied_.push_back(candidate.box); ++count_;
    }

    std::optional<Candidate> alongWall(const HouseRoom& room, FurnitureKind kind) {
        if (count_ >= maximumFurniture) return {};
        const auto model = itemModelBounds(furnitureItem(kind).inventory().model);
        const auto size = model.maximum-model.minimum;
        const auto first = pick(static_cast<std::uint32_t>(room.polygon.size()));
        const float winding = signedArea(room.polygon) > 0 ? 1.f : -1.f;
        constexpr std::array<float,5> fractions{{.5f,.25f,.75f,.1f,.9f}};
        const auto offset = pick(static_cast<std::uint32_t>(fractions.size()));
        for (std::size_t edge = 0; edge < room.polygon.size(); ++edge) {
            const auto a = room.polygon[(first+edge)%room.polygon.size()];
            const auto b = room.polygon[(first+edge+1)%room.polygon.size()];
            const float length = glm::distance(a,b), available = length-size.x-.36f;
            if (available < 0) continue;
            const auto direction = (b-a)/length;
            const auto inward = glm::vec2(-direction.y,direction.x)*winding;
            const auto rotation = glm::angleAxis(std::atan2(inward.x,inward.y),glm::vec3(0,1,0));
            for (std::size_t i = 0; i < fractions.size(); ++i) {
                const float along = size.x*.5f+.18f+available*fractions[(offset+i)%fractions.size()];
                auto trial = candidate(kind,a+direction*along+inward*(size.z*.5f+.18f),plan_.roomFloor(room),rotation);
                if (!fits(trial,room)) continue;
                spawn(trial); return trial;
            }
        }
        return {};
    }

    bool bed(const HouseRoom& room) {
        const auto placed = alongWall(room,FurnitureKind::Bed);
        if (!placed) return false;
        if (count_ >= maximumFurniture) return true;
        const auto& model = furnitureItem(FurnitureKind::Bed).inventory().model;
        const auto mattress = std::find_if(model.parts.begin(),model.parts.end(),[](const auto& part) { return part.name == "mattress"; });
        if (mattress == model.parts.end()) return true;
        const auto bounds = itemModelBounds(model);
        const auto origin = placed->box.center-placed->box.rotation*((bounds.minimum+bounds.maximum)*.5f);
        const auto pillowBounds = itemModelBounds(furnitureItem(FurnitureKind::Pillow).inventory().model);
        const auto pillowCenter = (pillowBounds.minimum+pillowBounds.maximum)*.5f;
        const auto position = glm::vec3(mattress->center.x,mattress->center.y+mattress->size.y*.5f+.025f,
            mattress->center.z-mattress->size.z*.5f+.35f);
        Candidate pillow{FurnitureKind::Pillow,{origin+placed->box.rotation*(position+pillowCenter),
            (pillowBounds.maximum-pillowBounds.minimum)*.5f,placed->box.rotation}};
        if (fits(pillow,room,false,occupied_.size()-1)) spawn(pillow);
        return true;
    }

    void dining(const HouseRoom& room) {
        if (count_+3 > maximumFurniture) return;
        std::size_t longest = 0;
        for (std::size_t edge = 1; edge < room.polygon.size(); ++edge)
            if (glm::distance(room.polygon[edge],room.polygon[(edge+1)%room.polygon.size()]) >
                glm::distance(room.polygon[longest],room.polygon[(longest+1)%room.polygon.size()])) longest = edge;
        const auto edge = glm::normalize(room.polygon[(longest+1)%room.polygon.size()]-room.polygon[longest]);
        const auto rotation = glm::angleAxis(std::atan2(-edge.y,edge.x),glm::vec3(0,1,0));
        CollisionBox axes{{0,0,0},{1,1,1},rotation};
        const auto local = localPolygon(room.polygon,axes);
        glm::vec2 low(std::numeric_limits<float>::max()), high(-low);
        for (const auto p : local) { low = glm::min(low,p); high = glm::max(high,p); }
        constexpr std::array<float,5> fractions{{.5f,.35f,.65f,.22f,.78f}};
        for (const auto x : fractions) for (const auto z : fractions) {
            const auto point = low+(high-low)*glm::vec2(x,z);
            const auto world = rotation*glm::vec3(point.x,0,point.y);
            auto table = candidate(FurnitureKind::DiningTable,{world.x,world.z},plan_.roomFloor(room),rotation);
            if (!fits(table,room)) continue;
            const auto chairBounds = itemModelBounds(furnitureItem(FurnitureKind::Chair).inventory().model);
            const float offset = table.box.halfExtents.z+(chairBounds.maximum.z-chairBounds.minimum.z)*.5f+.15f;
            std::array<Candidate,2> chairs;
            bool clear = true;
            for (std::size_t side = 0; side < chairs.size(); ++side) {
                const float sign = side ? -1.f : 1.f;
                const auto center = table.box.center+rotation*glm::vec3(0,0,sign*offset);
                const auto facing = rotation*glm::angleAxis(side ? 0.f : glm::pi<float>(),glm::vec3(0,1,0));
                chairs[side] = candidate(FurnitureKind::Chair,{center.x,center.z},plan_.roomFloor(room),facing);
                clear &= fits(chairs[side],room);
            }
            if (!clear) continue;
            spawn(table); for (const auto& chair : chairs) spawn(chair);
            return;
        }
    }

    const HouseFloorplan& plan_;
    const DoorLayer& doors_;
    const CollisionWorld& collision_;
    PhysicsScene& scene_;
    GroundItems& items_;
    std::uint64_t identity_;
    std::uint32_t random_;
    std::size_t count_ = 0;
    std::vector<CollisionBox> occupied_;
    std::vector<DoorCollider> doorCandidates_;
};
}

std::size_t populateInteriorFurniture(const HouseFloorplan& plan, const DoorLayer& doors,
    const CollisionWorld& collision, PhysicsScene& scene, GroundItems& items, std::uint32_t seed) {
    return residential(plan) ? Furnisher(plan,doors,collision,scene,items,seed).populate() : 0;
}
}
