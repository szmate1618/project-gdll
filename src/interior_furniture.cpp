#include "interior_furniture.hpp"
#include "interior_wall_mount.hpp"

#include "building_use.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "house_floorplan.hpp"
#include "house_polygon.hpp"
#include "house_navigation_geometry.hpp"
#include "item_model_geometry.hpp"
#include "physics_scene.hpp"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>

namespace viewer {
namespace {
constexpr std::size_t maximumFurniture = 60;
constexpr float floorGap = .035f, footprintMargin = .05f;
constexpr std::size_t noReservation = std::numeric_limits<std::size_t>::max();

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

bool covers(const std::vector<glm::vec2>& polygon, const CollisionBox& box, float margin = footprintMargin) {
    const glm::vec2 half(box.halfExtents.x+margin,box.halfExtents.z+margin);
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
    const float minimumArea = room.purpose == HouseRoom::Purpose::Bathroom ? 2.5f : 4.f;
    return room.storey != HouseFloorplan::basementStorey && room.polygon.size() >= 3 &&
        room.purpose != HouseRoom::Purpose::Hall &&
        room.kind != HouseRoom::Kind::Anteroom && room.kind != HouseRoom::Kind::StairArea &&
        room.kind != HouseRoom::Kind::Corridor && room.kind != HouseRoom::Kind::Lobby &&
        house_polygon::area(room.polygon) >= minimumArea;
}

enum class RoomRole { Living, Bedroom, Bathroom, Kitchen, Utility };

std::optional<RoomRole> labelledRole(const HouseRoom& room) {
    switch (room.purpose) {
    case HouseRoom::Purpose::Bathroom: return RoomRole::Bathroom;
    case HouseRoom::Purpose::Kitchen: return RoomRole::Kitchen;
    case HouseRoom::Purpose::Living: return RoomRole::Living;
    case HouseRoom::Purpose::Bedroom: return RoomRole::Bedroom;
    case HouseRoom::Purpose::Hall:
    case HouseRoom::Purpose::SalesFloor:
    case HouseRoom::Purpose::Stockroom:
    case HouseRoom::Purpose::StaffToilet:
    case HouseRoom::Purpose::Garage:
    case HouseRoom::Purpose::Workshop:
    case HouseRoom::Purpose::Warehouse:
    case HouseRoom::Purpose::UtilityStorage:
    case HouseRoom::Purpose::Unspecified: break;
    }
    auto label = room.label;
    for (auto& c : label) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c-'A'+'a');
    const auto includes = [&](const char* word) { return label.find(word) != std::string::npos; };
    if (includes("bath") || includes("toilet") || label == "wc" || includes("washroom") || includes("fürd") || includes("mosd"))
        return RoomRole::Bathroom;
    if (includes("laundry") || includes("utility") || includes("mosókonyha")) return RoomRole::Utility;
    if (includes("kitchen") || includes("konyha")) return RoomRole::Kitchen;
    if (includes("bed") || includes("háló")) return RoomRole::Bedroom;
    if (includes("living") || includes("dining") || includes("nappali")) return RoomRole::Living;
    return {};
}

// Procedural SmallRoom is deliberately neutral. Only infer a bathroom when
// another room remains available as a bedroom; authored labels take precedence.
std::vector<RoomRole> roomRoles(const HouseFloorplan& plan, const std::vector<std::size_t>& rooms) {
    std::vector<RoomRole> result(plan.rooms.size(), RoomRole::Living);
    std::map<std::size_t,std::vector<std::size_t>> unlabelledSmall;
    std::set<std::size_t> bathrooms, bedrooms;
    for (const auto i : rooms) {
        const auto& room = plan.rooms[i];
        if (!usable(room)) continue;
        if (const auto role = labelledRole(room)) {
            result[i] = *role;
            if (*role == RoomRole::Bathroom) bathrooms.insert(room.storey);
            if (*role == RoomRole::Bedroom) bedrooms.insert(room.storey);
        } else if (room.kind == HouseRoom::Kind::SmallRoom) {
            result[i] = RoomRole::Bedroom;
            unlabelledSmall[room.storey].push_back(i);
        }
    }
    for (const auto& [storey, rooms] : unlabelledSmall) {
        if (bathrooms.count(storey) || (rooms.size() < 2 && !bedrooms.count(storey))) continue;
        const auto smallest = *std::min_element(rooms.begin(), rooms.end(), [&](auto a, auto b) {
            return house_polygon::area(plan.rooms[a].polygon) < house_polygon::area(plan.rooms[b].polygon);
        });
        result[smallest] = RoomRole::Bathroom;
    }
    return result;
}

struct Candidate {
    FurnitureKind kind;
    CollisionBox box;
    std::size_t reservation = noReservation;
    bool mounted = false;
};

struct RoomRectangle {
    glm::quat rotation;
    glm::vec2 low, high;
};
RoomRectangle roomRectangle(const HouseRoom& room) {
    std::size_t longest = 0;
    for (std::size_t edge = 1; edge < room.polygon.size(); ++edge)
        if (glm::distance(room.polygon[edge],room.polygon[(edge+1)%room.polygon.size()]) >
            glm::distance(room.polygon[longest],room.polygon[(longest+1)%room.polygon.size()])) longest = edge;
    const auto edge = glm::normalize(room.polygon[(longest+1)%room.polygon.size()]-room.polygon[longest]);
    const auto rotation = glm::angleAxis(std::atan2(-edge.y,edge.x),glm::vec3(0,1,0));
    const auto local = localPolygon(room.polygon,{{0,0,0},{1,1,1},rotation});
    glm::vec2 low(std::numeric_limits<float>::max()), high(-low);
    for (const auto p : local) { low = glm::min(low,p); high = glm::max(high,p); }
    return {rotation,low,high};
}

class Furnisher {
public:
    Furnisher(const HouseFloorplan& plan, const DoorLayer& doors, const CollisionWorld& collision,
              PhysicsScene& scene, GroundItems& items, std::uint32_t seed, const HouseApartment* apartment = nullptr,
              const CollisionBox* clearance = nullptr)
        : plan_(plan), doors_(doors), collision_(collision), scene_(scene), items_(items),
          apartment_(apartment), clearance_(clearance), identity_(buildingHash(apartment ? apartment->id : plan.name)),
          random_(seed ^ std::uint32_t(identity_) ^ 0x9e3779b9U) {
        if (apartment) for (const auto i : apartment->rooms) {
            if (i>=plan.rooms.size()) continue;
            const auto owner=plan.rooms[i].apartment;
            if (owner && *owner<plan.apartments.size() && plan.apartments[*owner].id==apartment->id) rooms_.push_back(i);
        }
        else for (std::size_t i=0;i<plan.rooms.size();++i) if (!plan.rooms[i].apartment) rooms_.push_back(i);
        for (const auto& pose : items.poses()) {
            if (apartment && (!house_polygon::contains(apartment->polygon,{pose.body.center.x,pose.body.center.z}) ||
                pose.body.center.y < plan.floorHeight(apartment->storey)-.1f ||
                pose.body.center.y > plan.ceilingHeight(apartment->storey)+.1f)) continue;
            occupied_.push_back({pose.body.center,pose.body.halfExtents,pose.body.rotation});
        }
        if (apartment) {
            glm::vec3 low(std::numeric_limits<float>::max()), high(-low);
            for (const auto p : apartment->polygon) {
                low=glm::min(low,glm::vec3(p.x,plan.floorHeight(apartment->storey)-.1f,p.y));
                high=glm::max(high,glm::vec3(p.x,plan.ceilingHeight(apartment->storey)-.1f,p.y));
            }
            doorCandidates_=doors.colliders(low-glm::vec3(2,0,2),high+glm::vec3(2,0,2));
            reserveDoorRoutes();
        } else doorCandidates_ = doors.colliders(plan.minimum-glm::vec3(2),plan.maximum+glm::vec3(2));
    }

    std::size_t populate() {
        const auto roles = roomRoles(plan_,rooms_);
        std::set<std::size_t> bedroomFloors, kitchenFloors;
        for (const auto i : rooms_) {
            const auto& room = plan_.rooms[i];
            if (!usable(room)) continue;
            if (roles[i] == RoomRole::Bedroom) bedroomFloors.insert(room.storey);
            if (roles[i] == RoomRole::Kitchen) kitchenFloors.insert(room.storey);
        }
        for (const auto i : rooms_) {
            const auto& room = plan_.rooms[i];
            if (!usable(room) || count_ == maximumFurniture) continue;
            if (roles[i] == RoomRole::Bedroom) { bedroom(room); rug(room); alongWall(room,FurnitureKind::Radiator,true); continue; }
            if (roles[i] == RoomRole::Bathroom) { bathroom(room); alongWall(room,FurnitureKind::Radiator,true); continue; }
            if (roles[i] == RoomRole::Utility) {
                alongWall(room,FurnitureKind::WashingMachine); alongWall(room,FurnitureKind::LaundryBasket); shelving(room); continue;
            }
            if (roles[i] == RoomRole::Kitchen) { kitchen(room); dining(room); alongWall(room,FurnitureKind::WallClock,true); continue; }
            if (!kitchenFloors.count(room.storey) || (!apartment_ && room.kind == HouseRoom::Kind::Apartment)) {
                kitchen(room); kitchenFloors.insert(room.storey);
            }
            alongWall(room,FurnitureKind::Sofa);
            if ((!apartment_ && room.kind == HouseRoom::Kind::Apartment) || !bedroomFloors.count(room.storey)) {
                if (bedroom(room)) bedroomFloors.insert(room.storey);
            }
            dining(room);
            shelving(room);
            television(room);
            rug(room);
            alongWall(room,FurnitureKind::Radiator,true);
            alongWall(room,FurnitureKind::WallClock,true);
        }
        return count_;
    }

private:
    void reserveDoorRoutes() {
        for (const auto roomIndex : rooms_) {
            const auto& room=plan_.rooms[roomIndex];
            HouseNavigationRoom navigation;
            navigation.polygon=room.polygon; navigation.floor=plan_.roomFloor(room);
            std::vector<glm::vec2> anchors;
            for (const auto& collider : doorCandidates_) {
                const auto& door=doors_.panel(collider.door);
                if (std::abs(door.center.y-door.halfExtents.y-navigation.floor)>.15f) continue;
                const glm::vec2 center(door.center.x,door.center.z);
                float distance=std::numeric_limits<float>::max();
                for (std::size_t edge=0;edge<room.polygon.size();++edge) {
                    const auto a=room.polygon[edge], delta=room.polygon[(edge+1)%room.polygon.size()]-a;
                    const float lengthSquared=glm::dot(delta,delta);
                    if (lengthSquared>.00001f) distance=std::min(distance,glm::distance(center,a+delta*glm::clamp(glm::dot(center-a,delta)/lengthSquared,0.f,1.f)));
                }
                if (distance>.12f) continue;
                for (const float side : {-1.f,1.f}) {
                    const glm::vec2 anchor(center+glm::vec2(door.outward.x,door.outward.z)*(.55f*side));
                    if (navigation.walkable(anchor)) anchors.push_back(anchor);
                }
            }
            for (std::size_t target=1;target<anchors.size();++target) {
                const auto path=navigation.path(anchors.front(),anchors[target]);
                for (std::size_t i=1;i<path.size();++i) {
                    const auto delta=path[i]-path[i-1];
                    const float length=glm::length(delta);
                    if (length<.001f) continue;
                    const auto rotation=glm::angleAxis(std::atan2(delta.x,delta.z),glm::vec3(0,1,0));
                    auto center=(path[i]+path[i-1])*.5f; center.y=navigation.floor+.9f;
                    routes_[roomIndex].push_back({center,{.35f,.85f,length*.5f+.03f},rotation});
                }
            }
        }
    }

    bool clearsApartmentDoor(const CollisionBox& box, const DoorPanel& door) const {
        const CollisionBox approach{door.center,{door.halfExtents.x+.15f,door.halfExtents.y,.65f},door.rotation};
        if (collisionBoxContact(box,approach,.025f)) return false;
        // Five-degree intervals with an arc-sized margin conservatively cover
        // the actual directed110° swing, instead of a full disk through walls.
        const float padding=door.halfExtents.x*2.f*std::sin(glm::radians(2.5f))+.025f;
        for (int degrees=0;degrees<=110;degrees+=5) {
            const auto turn=glm::angleAxis(glm::radians(float(degrees))*(door.inward ? 1.f : -1.f),glm::vec3(0,1,0));
            if (collisionBoxContact(box,{door.hinge+turn*(door.center-door.hinge),door.halfExtents,turn*door.rotation},padding)) return false;
        }
        return true;
    }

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
              std::size_t ignored = noReservation) const {
        auto& box = item.box;
        const float margin = item.mounted ? .005f : footprintMargin;
        if (!covers(room.polygon,box,margin) || (!plan_.footprint.empty() && !covers(plan_.footprint,box,margin))) return false;
        for (const auto& courtyard : plan_.courtyards) if (overlaps(courtyard,box,margin)) return false;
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
            box.center.y = highest+(item.kind == FurnitureKind::Rug ? .002f : floorGap)+box.halfExtents.y;
        }
        if (box.center.y+box.halfExtents.y > plan_.ceilingHeight(room.storey)-.10f) return false;
        if (clearance_ && collisionBoxContact(box,*clearance_,footprintMargin)) return false;
        if (apartment_ && item.kind!=FurnitureKind::Rug) {
            const auto roomIndex=static_cast<std::size_t>(&room-plan_.rooms.data());
            const auto routes=routes_.find(roomIndex);
            if (routes!=routes_.end()) for (const auto& route : routes->second)
                if (collisionBoxContact(box,route,.01f)) return false;
        }
        for (const auto& stair : plan_.stairs) {
            if (box.center.y-box.halfExtents.y > std::max(stair.bottom.y,stair.top.y)+.4f ||
                box.center.y+box.halfExtents.y < std::min(stair.bottom.y,stair.top.y)-.4f) continue;
            if (overlaps(stair.ramp,box,.45f) || overlaps(stair.opening,box,.45f)) return false;
        }
        for (const auto& collider : doorCandidates_) {
            const auto& door = doors_.panel(collider.door);
            if (box.center.y-box.halfExtents.y > door.center.y+door.halfExtents.y+.1f ||
                box.center.y+box.halfExtents.y < door.center.y-door.halfExtents.y-.1f) continue;
            if (apartment_) { if (!clearsApartmentDoor(box,door)) return false; else continue; }
            const auto local = glm::conjugate(box.rotation)*(door.hinge-box.center);
            const glm::vec2 delta = glm::max(glm::abs(glm::vec2(local.x,local.z))-
                glm::vec2(box.halfExtents.x,box.halfExtents.z),glm::vec2(0));
            if (glm::length(delta) < door.halfExtents.x*2+.60f) return false;
        }
        if (item.kind != FurnitureKind::Rug) for (std::size_t i = 0; i < occupied_.size(); ++i)
            if (i != ignored && collisionBoxContact(box,occupied_[i],.055f)) return false;
        return collision_.contacts(box,item.kind == FurnitureKind::Rug ? .001f : .012f).empty();
    }

    Candidate spawn(Candidate candidate) {
        const auto& definition = furnitureItem(candidate.kind);
        auto instance = definition.renamed(definition.prototype()+"_"+std::to_string(identity_)+"_"+std::to_string(count_));
        if (candidate.mounted) instance = instance.withTag("wall_mounted");
        const auto bounds = collisionBoxBounds(candidate.box,.5f);
        scene_.ensureNear(bounds.first,bounds.second);
        items_.add(instance,0,{},candidate.box.center,{},candidate.box.rotation);
        candidate.reservation = occupied_.size();
        occupied_.push_back(candidate.box); ++count_;
        return candidate;
    }

    std::optional<Candidate> alongWall(const HouseRoom& room, FurnitureKind kind, bool mounted = false) {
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
                auto trial = candidate(kind,a+direction*along+inward*(size.z*.5f+(mounted ? .025f : .18f)),plan_.roomFloor(room),rotation);
                trial.mounted = mounted;
                if (mounted) trial.box.center.y = plan_.roomFloor(room)+(kind == FurnitureKind::Radiator ? .12f+size.y*.5f : 1.8f);
                if (!fits(trial,room,!mounted) || (mounted && !furnitureWallSupport(collision_,trial.box))) continue;
                return spawn(trial);
            }
        }
        return {};
    }

    glm::vec3 origin(const Candidate& parent) const {
        const auto bounds = itemModelBounds(furnitureItem(parent.kind).inventory().model);
        return parent.box.center-parent.box.rotation*((bounds.minimum+bounds.maximum)*.5f);
    }

    // Only the child's lowest boxes need to fit on the support. Plant foliage
    // may overhang a shelf while the pot remains fully on its board.
    ItemModelBounds supportingBase(const ItemModelConfig& model) const {
        const auto bounds = itemModelBounds(model);
        ItemModelBounds base{glm::vec3(std::numeric_limits<float>::max()),glm::vec3(-std::numeric_limits<float>::max())};
        for (const auto& part : model.parts) {
            const auto corners = collisionBoxCorners({part.center,part.size*.5f,part.rotation});
            float lowest = std::numeric_limits<float>::max();
            for (const auto p : corners) lowest = std::min(lowest,p.y);
            if (lowest > bounds.minimum.y+.005f) continue;
            for (const auto p : corners) { base.minimum = glm::min(base.minimum,p); base.maximum = glm::max(base.maximum,p); }
        }
        return base;
    }

    bool onSurface(const Candidate& parent, const char* partName, FurnitureKind kind,
                   const HouseRoom& room, glm::vec2 preferred = {0,0}) {
        if (count_ >= maximumFurniture) return false;
        // Stable household profiles vary belongings without changing native
        // models or making neighboring units consume a shared random stream.
        if (apartment_) {
            const auto profile = (identity_ >> 32)%3;
            if ((kind == FurnitureKind::TeddyBear && profile != 1) ||
                (kind == FurnitureKind::PottedPlant && profile == 0) ||
                (kind == FurnitureKind::FamilyPhotograph && profile == 2)) return false;
        }
        const auto& parentModel = furnitureItem(parent.kind).inventory().model;
        const auto part = std::find_if(parentModel.parts.begin(),parentModel.parts.end(),[&](const auto& p) { return p.name == partName; });
        if (part == parentModel.parts.end()) return false;
        const auto rotation = parent.box.rotation*part->rotation;
        if ((rotation*glm::vec3(0,1,0)).y < .999f) return false;
        const auto& model = furnitureItem(kind).inventory().model;
        const auto bounds = itemModelBounds(model), base = supportingBase(model);
        const auto half = (bounds.maximum-bounds.minimum)*.5f;
        const auto center = (bounds.minimum+bounds.maximum)*.5f;
        const auto baseCenter = (base.minimum+base.maximum)*.5f-center;
        const glm::vec2 baseHalf((base.maximum.x-base.minimum.x)*.5f,(base.maximum.z-base.minimum.z)*.5f);
        const glm::vec2 available = glm::vec2(part->size.x,part->size.z)*.5f-baseHalf-glm::vec2(.018f);
        if (available.x < 0 || available.y < 0) return false;
        const std::array<glm::vec2,7> fractions{{preferred,{-.65f,0},{.65f,0},{0,0},{0,.45f},{0,-.45f},{-.4f,.4f}}};
        const auto support = origin(parent)+parent.box.rotation*part->center;
        for (const auto fraction : fractions) {
            const auto offset = fraction*available-glm::vec2(baseCenter.x,baseCenter.z);
            Candidate trial{kind,{support+rotation*glm::vec3(offset.x,part->size.y*.5f+.025f+half.y,offset.y),half,rotation}};
            if (fits(trial,room,false,parent.reservation)) { spawn(trial); return true; }
        }
        return false;
    }

    std::optional<Candidate> beside(const Candidate& parent, FurnitureKind kind, const HouseRoom& room) {
        if (count_ >= maximumFurniture) return {};
        const auto bounds = itemModelBounds(furnitureItem(kind).inventory().model);
        const auto half = (bounds.maximum-bounds.minimum)*.5f;
        for (const float sign : {-1.f,1.f}) {
            const auto offset = glm::vec3(sign*(parent.box.halfExtents.x+half.x+.12f),0,half.z-parent.box.halfExtents.z);
            const auto center = parent.box.center+parent.box.rotation*offset;
            auto trial = candidate(kind,{center.x,center.z},plan_.roomFloor(room),parent.box.rotation);
            if (fits(trial,room)) return spawn(trial);
        }
        return alongWall(room,kind);
    }

    void kitchen(const HouseRoom& room) {
        const auto cupboard = alongWall(room,FurnitureKind::KitchenCupboard);
        if (cupboard) {
            const auto sink = beside(*cupboard,FurnitureKind::KitchenSink,room);
            beside(sink ? *sink : *cupboard,FurnitureKind::Refrigerator,room);
            beside(*cupboard,FurnitureKind::Cooker,room);
            onSurface(*cupboard,"countertop",FurnitureKind::Mug,room,{-.55f,0});
        } else {
            alongWall(room,FurnitureKind::KitchenSink);
            alongWall(room,FurnitureKind::Refrigerator);
            alongWall(room,FurnitureKind::Cooker);
        }
    }

    void bathroom(const HouseRoom& room) {
        const auto toilet = alongWall(room,FurnitureKind::Toilet);
        if (toilet) {
            beside(*toilet,FurnitureKind::Washbasin,room);
            beside(*toilet,FurnitureKind::WashingMachine,room);
        } else {
            alongWall(room,FurnitureKind::Washbasin);
            alongWall(room,FurnitureKind::WashingMachine);
        }
        alongWall(room,FurnitureKind::LaundryBasket);
    }

    void shelving(const HouseRoom& room) {
        const auto shelf = alongWall(room,FurnitureKind::ShelvingUnit);
        if (!shelf) return;
        onSurface(*shelf,"shelf_top",FurnitureKind::PottedPlant,room,{-.45f,0});
        onSurface(*shelf,"shelf_middle",FurnitureKind::FamilyPhotograph,room,{.4f,0});
        onSurface(*shelf,"shelf_lower",FurnitureKind::Mug,room,{-.4f,0});
    }

    void slippers(const Candidate& bed, const HouseRoom& room) {
        if (count_+2 > maximumFurniture) return;
        const auto bounds = itemModelBounds(furnitureItem(FurnitureKind::Slipper).inventory().model);
        const auto half = (bounds.maximum-bounds.minimum)*.5f;
        for (const float side : {-1.f,1.f}) for (const float z : {.20f,-.35f,.55f}) {
            std::array<Candidate,2> pair;
            bool clear = true;
            for (std::size_t i = 0; i < pair.size(); ++i) {
                const auto offset = glm::vec3(side*(bed.box.halfExtents.x+half.x+.14f+float(i)*(half.x*2+.08f)),0,z);
                const auto center = bed.box.center+bed.box.rotation*offset;
                pair[i] = candidate(FurnitureKind::Slipper,{center.x,center.z},plan_.roomFloor(room),bed.box.rotation);
                clear &= fits(pair[i],room);
            }
            if (!clear) continue;
            for (const auto& slipper : pair) spawn(slipper);
            return;
        }
    }

    bool bedroom(const HouseRoom& room) {
        const auto placed = bed(room);
        const auto cabinet = placed ? beside(*placed,FurnitureKind::BedsideCabinet,room) : alongWall(room,FurnitureKind::BedsideCabinet);
        if (cabinet) onSurface(*cabinet,"top",FurnitureKind::TableLamp,room);
        alongWall(room,FurnitureKind::Wardrobe);
        if (placed) {
            slippers(*placed,room);
            onSurface(*placed,"mattress",FurnitureKind::TeddyBear,room,{.55f,-.5f});
        }
        alongWall(room,FurnitureKind::LaundryBasket);
        return placed.has_value();
    }

    std::optional<Candidate> bed(const HouseRoom& room) {
        const auto placed = alongWall(room,FurnitureKind::Bed);
        if (placed) onSurface(*placed,"mattress",FurnitureKind::Pillow,room,{0,-.75f});
        return placed;
    }

    void television(const HouseRoom& room) {
        if (apartment_ && (identity_ >> 32)%3 == 0) return;
        const auto stand = alongWall(room,FurnitureKind::BedsideCabinet);
        if (stand) onSurface(*stand,"top",FurnitureKind::Television,room);
    }

    void rug(const HouseRoom& room) {
        if (count_ >= maximumFurniture) return;
        const auto rectangle = roomRectangle(room);
        constexpr std::array<float,5> fractions{{.5f,.35f,.65f,.22f,.78f}};
        for (const auto x : fractions) for (const auto z : fractions) {
            const auto point = rectangle.low+(rectangle.high-rectangle.low)*glm::vec2(x,z);
            const auto world = rectangle.rotation*glm::vec3(point.x,0,point.y);
            auto trial = candidate(FurnitureKind::Rug,{world.x,world.z},plan_.roomFloor(room),rectangle.rotation);
            if (fits(trial,room)) { spawn(trial); return; }
        }
    }

    void dining(const HouseRoom& room) {
        if (count_+3 > maximumFurniture) return;
        const auto rectangle = roomRectangle(room);
        const auto rotation = rectangle.rotation;
        constexpr std::array<float,5> fractions{{.5f,.35f,.65f,.22f,.78f}};
        for (const auto x : fractions) for (const auto z : fractions) {
            const auto point = rectangle.low+(rectangle.high-rectangle.low)*glm::vec2(x,z);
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
            const auto placed = spawn(table);
            for (const auto& chair : chairs) spawn(chair);
            onSurface(placed,"tabletop",FurnitureKind::Plate,room,{.35f,0});
            onSurface(placed,"tabletop",FurnitureKind::Mug,room,{-.55f,.3f});
            return;
        }
    }

    const HouseFloorplan& plan_;
    const DoorLayer& doors_;
    const CollisionWorld& collision_;
    PhysicsScene& scene_;
    GroundItems& items_;
    const HouseApartment* apartment_;
    const CollisionBox* clearance_;
    std::vector<std::size_t> rooms_;
    std::uint64_t identity_;
    std::uint32_t random_;
    std::size_t count_ = 0;
    std::vector<CollisionBox> occupied_;
    std::map<std::size_t,std::vector<CollisionBox>> routes_;
    std::vector<DoorCollider> doorCandidates_;
};
}

std::size_t populateInteriorFurniture(const HouseFloorplan& plan, const DoorLayer& doors,
    const CollisionWorld& collision, PhysicsScene& scene, GroundItems& items, std::uint32_t seed,
    const CollisionBox* clearance) {
    return residential(plan) && plan.apartments.empty() ?
        Furnisher(plan,doors,collision,scene,items,seed,nullptr,clearance).populate() : 0;
}
std::size_t populateApartmentFurniture(const HouseFloorplan& plan, const HouseApartment& apartment,
    const DoorLayer& doors, const CollisionWorld& collision, PhysicsScene& scene, GroundItems& items, std::uint32_t seed) {
    // A validated apartment block may also carry a ground-floor shop/service
    // tag. Its explicit residential units retain their own household contents.
    return residential(plan) || plan.kind==HouseFloorplan::Kind::PrefabApartmentBlock ?
        Furnisher(plan,doors,collision,scene,items,seed,&apartment).populate() : 0;
}
}
