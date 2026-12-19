#include "interior_prop_placement.hpp"

#include "collision_box.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "house_floorplan.hpp"
#include "house_navigation.hpp"
#include "house_polygon.hpp"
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
#include <string>
#include <utility>
#include <vector>

namespace viewer {
namespace {
constexpr float floorGap = .035f;

std::uint64_t propIdentity(const std::string& building,const std::string& suffix) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char c : building + suffix) { hash ^= c; hash *= 1099511628211ULL; }
    return hash;
}
glm::vec2 horizontal(glm::vec3 p) { return {p.x,p.z}; }
glm::quat facing(glm::vec2 direction) {
    return glm::angleAxis(std::atan2(direction.x,direction.y),glm::vec3(0,1,0));
}
std::vector<glm::vec2> localPolygon(const std::vector<glm::vec2>& polygon,const CollisionBox& box) {
    std::vector<glm::vec2> result;
    for (const auto p : polygon) {
        const auto q = glm::conjugate(box.rotation)*glm::vec3(p.x-box.center.x,0,p.y-box.center.z);
        result.push_back({q.x,q.z});
    }
    return result;
}
bool covers(const std::vector<glm::vec2>& polygon,const CollisionBox& box,float margin=.035f) {
    const glm::vec2 half(box.halfExtents.x+margin,box.halfExtents.z+margin);
    return house_polygon::covers(localPolygon(polygon,box),-half,half);
}
bool overlaps(const std::vector<glm::vec2>& polygon,const CollisionBox& box,float margin) {
    if (polygon.empty()) return false;
    const auto local=localPolygon(polygon,box);
    const glm::vec2 half(box.halfExtents.x+margin,box.halfExtents.z+margin);
    for (const auto p : local) if (glm::all(glm::lessThanEqual(glm::abs(p),half))) return true;
    for (const auto p : std::array<glm::vec2,4>{{-half,{-half.x,half.y},half,{half.x,-half.y}}})
        if (house_polygon::contains(local,p)) return true;
    for (std::size_t edge=0;edge<local.size();++edge) {
        const auto a=local[edge],delta=local[(edge+1)%local.size()]-a;
        float first=0,last=1;
        for (int axis=0;axis<2 && first<=last;++axis) {
            if (std::abs(delta[axis])<1e-7f) { if (std::abs(a[axis])>half[axis]) last=-1; }
            else {
                float low=(-half[axis]-a[axis])/delta[axis],high=(half[axis]-a[axis])/delta[axis];
                if (low>high) std::swap(low,high);
                first=std::max(first,low); last=std::min(last,high);
            }
        }
        if (first<=last) return true;
    }
    return false;
}
float winding(const std::vector<glm::vec2>& polygon) {
    double area=0;
    for (std::size_t i=0;i<polygon.size();++i) {
        const auto a=polygon[i]-polygon.front(),b=polygon[(i+1)%polygon.size()]-polygon.front();
        area+=double(a.x)*b.y-double(a.y)*b.x;
    }
    return area>=0 ? 1.f : -1.f;
}
}

InteriorPropPlacement::InteriorPropPlacement(const HouseFloorplan& plan,const DoorLayer& doors,const CollisionWorld& collision,
                  PhysicsScene& scene,GroundItems& items,std::uint32_t seed,
        const std::string& suffix,std::size_t maximumItems,std::vector<std::size_t> rooms)
        : plan_(plan),collision_(collision),scene_(scene),items_(items),identity_(propIdentity(plan.name,suffix)),
          random_((seed^std::uint32_t(identity_)^0x87f0a9e5U)|1U),maximumItems_(maximumItems),rooms_(std::move(rooms)),navigation_(plan.rooms.size()) {
        std::set<std::size_t> added;
        for (const auto& door : plan.doors) if (added.insert(door.id).second) doors_.push_back(door.panel);
        for (const auto room : rooms_) {
            for (const auto id : plan.rooms[room].entrances) if (id<doors.count() && doors.present(id)) {
                exterior_.emplace(id,doors.panel(id));
                if (added.insert(id).second) doors_.push_back(doors.panel(id));
            }
        }
        for (const auto& pose : items.poses()) {
            if (pose.body.center.y<plan.basementFloor.value_or(plan.floor)-.5f || pose.body.center.y>plan.ceiling+.2f) continue;
            const auto p=horizontal(pose.body.center);
            if (p.x<plan.minimum.x-1 || p.x>plan.maximum.x+1 || p.y<plan.minimum.z-1 || p.y>plan.maximum.z+1) continue;
            occupied_.push_back({pose.body.center,pose.body.halfExtents,pose.body.rotation});
        }
        prepareRoutes(doors);
    }

std::uint32_t InteriorPropPlacement::pick(std::uint32_t amount) {
    random_^=random_<<13; random_^=random_>>17; random_^=random_<<5;
    return amount ? random_%amount : 0;
}
void InteriorPropPlacement::reservePath(const std::vector<glm::vec3>& path,float halfWidth) {
    for (std::size_t i=1;i<path.size();++i) {
        const auto a=path[i-1],b=path[i],delta=b-a;
        const float length=glm::length(horizontal(delta));
        if (length<.001f) continue;
        auto center=(a+b)*.5f; center.y=std::min(a.y,b.y)+.93f;
        routes_.push_back({center,{halfWidth,.90f,length*.5f+halfWidth},facing(horizontal(delta)/length)});
    }
}
void InteriorPropPlacement::prepareRoutes(const DoorLayer& doors) {
    const auto spaces=prepareHouseNavigationSpaces(plan_);
    for (const auto index : rooms_) {
        auto& navigation=navigation_[index]; const auto& room=plan_.rooms[index];
        navigation.room.polygon=room.polygon; navigation.room.floor=plan_.roomFloor(room);
        navigation.room.space=spaces[index];
        if (!navigation.room.space) for (const auto& stair : plan_.stairs) {
            if (std::abs(stair.bottom.y-navigation.room.floor)<.08f) navigation.room.blocked.push_back(stair.ramp);
            if (std::abs(stair.top.y-navigation.room.floor)<.08f) navigation.room.blocked.push_back(stair.opening);
        }
        navigation.center=navigation.room.center({},collision_);
    }
    // Complex interiors share walking spaces across logical section rooms.
    // Reserve the runtime graph itself, including its component hubs and
    // real doorway anchors, so furnishings cannot block an AI edge that a
    // separate room-center approximation happened to miss.
    const HouseNavigationGraph graph(plan_,doors,collision_,0,spaces);
    std::set<std::size_t> storeys;
    for (const auto room : rooms_) storeys.insert(plan_.rooms[room].storey);
    for (const auto& node : graph.nodes()) if (storeys.count(node.storey))
        routes_.push_back({node.point+glm::vec3(0,.93f,0),{.35f,.90f,.35f},{1,0,0,0}});
    for (std::size_t from=0;from<graph.edges().size();++from) {
        if (!storeys.count(graph.nodes()[from].storey)) continue;
        for (const auto& edge : graph.edges()[from])
            if (edge.to>from && storeys.count(graph.nodes()[edge.to].storey)) reservePath(edge.points);
    }
}
InteriorPropPlacement::Candidate InteriorPropPlacement::candidate(std::size_t room,FurnitureKind kind,glm::vec2 point,glm::quat rotation) const {
    const auto bounds=itemModelBounds(furnitureItem(kind).inventory().model);
    const auto half=(bounds.maximum-bounds.minimum)*.5f;
    return {kind,{{point.x,plan_.roomFloor(plan_.rooms[room])+floorGap+half.y,point.y},half,rotation},room};
}
bool InteriorPropPlacement::clearsDoors(const CollisionBox& box) const {
    for (const auto& door : doors_) {
        if (box.center.y-box.halfExtents.y>door.center.y+door.halfExtents.y+.05f ||
            box.center.y+box.halfExtents.y<door.center.y-door.halfExtents.y-.05f) continue;
        if (collisionBoxContact(box,{door.center,{door.halfExtents.x+.12f,door.halfExtents.y,.65f},door.rotation},.02f)) return false;
        const float padding=door.halfExtents.x*2*std::sin(glm::radians(2.5f))+.025f;
        for (int degrees=0;degrees<=110;degrees+=5) {
            const auto turn=glm::angleAxis(glm::radians(float(degrees))*(door.inward ? 1.f : -1.f),glm::vec3(0,1,0));
            if (collisionBoxContact(box,{door.hinge+turn*(door.center-door.hinge),door.halfExtents,turn*door.rotation},padding)) return false;
        }
    }
    return true;
}
bool InteriorPropPlacement::fits(Candidate& candidate,bool floorSupport,std::size_t ignored) const {
    const auto& room=plan_.rooms[candidate.room]; auto& box=candidate.box;
    if (count_>=maximumItems_ || !covers(room.polygon,box) || !covers(plan_.footprint,box)) return false;
    for (const auto& courtyard : plan_.courtyards) if (overlaps(courtyard,box,.035f)) return false;
    if (floorSupport) {
        const float floor=plan_.roomFloor(room);
        float low=std::numeric_limits<float>::max(),high=-low;
        for (const float x : {-1.f,0.f,1.f}) for (const float z : {-1.f,0.f,1.f}) {
            const auto point=box.center+box.rotation*glm::vec3(box.halfExtents.x*x,0,box.halfExtents.z*z);
            const auto hit=collision_.staticGroundAt(point.x,point.z,floor-.20f,floor+.12f);
            if (!hit || hit->normal.y<.98f || std::abs(hit->height-floor)>.12f) return false;
            low=std::min(low,hit->height); high=std::max(high,hit->height);
        }
        if (high-low>.035f) return false;
        box.center.y=high+floorGap+box.halfExtents.y;
    }
    if (box.center.y+box.halfExtents.y>plan_.ceilingHeight(room.storey)-.10f || !clearsDoors(box)) return false;
    // Connected wings can share a storey while retaining different roof
    // heights. The whole-building ceiling is not their local headroom.
    if (!plan_.volumes.empty()) for (const float x : {-1.f,0.f,1.f}) for (const float z : {-1.f,0.f,1.f}) {
        const auto top=box.center+box.rotation*glm::vec3(box.halfExtents.x*x,box.halfExtents.y,box.halfExtents.z*z);
        if (!plan_.containsInterior(top+glm::vec3(0,.10f,0))) return false;
    }
    for (const auto& stair : plan_.stairs) if (box.center.y-box.halfExtents.y<std::max(stair.bottom.y,stair.top.y)+.3f &&
        box.center.y+box.halfExtents.y>std::min(stair.bottom.y,stair.top.y)-.3f &&
        (overlaps(stair.ramp,box,.40f) || overlaps(stair.opening,box,.40f))) return false;
    for (const auto& route : routes_) if (collisionBoxContact(box,route,.008f)) return false;
    for (std::size_t i=0;i<occupied_.size();++i) if (i!=ignored && collisionBoxContact(box,occupied_[i],.025f)) return false;
    return collision_.contacts(box,.008f).empty();
}
InteriorPropPlacement::Candidate InteriorPropPlacement::spawn(Candidate candidate) {
    const auto& definition=furnitureItem(candidate.kind);
    auto item=definition.renamed(definition.prototype()+"_"+std::to_string(identity_)+"_"+std::to_string(count_));
    const auto bounds=collisionBoxBounds(candidate.box,.5f);
    scene_.ensureNear(bounds.first,bounds.second);
    items_.add(item,0,{},candidate.box.center,{},candidate.box.rotation);
    candidate.reservation=occupied_.size(); occupied_.push_back(candidate.box); ++count_;
    return candidate;
}
CollisionBox InteriorPropPlacement::aisle(const Candidate& candidate,glm::vec2 direction,float width) const {
    const bool side=std::abs(direction.x)>.5f;
    const float half=side ? candidate.box.halfExtents.x : candidate.box.halfExtents.z;
    auto center=candidate.box.center+candidate.box.rotation*glm::vec3(direction.x*(half+width*.5f+.025f),0,direction.y*(half+width*.5f+.025f));
    center.y=plan_.roomFloor(plan_.rooms[candidate.room])+.93f;
    return {center,side ? glm::vec3(width*.5f,.9f,candidate.box.halfExtents.z+.04f) :
        glm::vec3(candidate.box.halfExtents.x+.04f,.9f,width*.5f),candidate.box.rotation};
}
bool InteriorPropPlacement::clearAisle(const CollisionBox& box,std::size_t room) const {
    if (!covers(plan_.rooms[room].polygon,box,.005f) || !covers(plan_.footprint,box,.005f)) return false;
    for (const auto& occupied : occupied_) if (collisionBoxContact(box,occupied,.01f)) return false;
    return collision_.contacts(box,.004f).empty();
}
std::optional<std::vector<std::vector<glm::vec3>>> InteriorPropPlacement::counterRoutes(const Candidate& candidate) const {
    const auto& room=navigation_[candidate.room];
    if (!room.center) return {};
    auto navigation=room.room;
    std::vector<glm::vec2> outline;
    for (const auto p : std::array<glm::vec2,4>{{{-1,-1},{1,-1},{1,1},{-1,1}}})
        outline.push_back(horizontal(candidate.box.center+candidate.box.rotation*glm::vec3(p.x*candidate.box.halfExtents.x,0,p.y*candidate.box.halfExtents.z)));
    navigation.blocked.push_back(std::move(outline));
    std::vector<std::vector<glm::vec3>> result;
    for (const float side : {-1.f,1.f}) {
        const auto p=candidate.box.center+candidate.box.rotation*glm::vec3(0,0,side*(candidate.box.halfExtents.z+(side<0 ? .40f : .60f)));
        const auto path=navigation.path(horizontal(*room.center),horizontal(p));
        if (path.empty()) return {};
        result.push_back(path);
    }
    return result;
}
std::optional<InteriorPropPlacement::Candidate> InteriorPropPlacement::alongWall(std::size_t roomIndex,FurnitureKind kind,float gap,float frontAisle,bool checkout) {
    if (count_>=maximumItems_) return {};
    const auto& room=plan_.rooms[roomIndex];
    const auto bounds=itemModelBounds(furnitureItem(kind).inventory().model);
    const auto size=bounds.maximum-bounds.minimum;
    const float sign=winding(room.polygon);
    struct Option { Candidate item; float score; };
    std::vector<Option> options;
    const auto start=pick(static_cast<std::uint32_t>(room.polygon.size()));
    glm::vec2 entrance(0);
    if (!room.entrances.empty() && exterior_.count(room.entrances.front())) entrance=horizontal(exterior_.at(room.entrances.front()).center);
    else if (navigation_[roomIndex].center) entrance=horizontal(*navigation_[roomIndex].center);
    for (std::size_t edge=0;edge<room.polygon.size();++edge) {
        const auto a=room.polygon[(start+edge)%room.polygon.size()],b=room.polygon[(start+edge+1)%room.polygon.size()];
        const float length=glm::distance(a,b),available=length-size.x-.16f;
        if (available<0) continue;
        const auto along=(b-a)/length,inward=glm::vec2(-along.y,along.x)*sign;
        for (const float fraction : {.1f,.9f,.5f,.25f,.75f,0.f,1.f}) {
            const auto p=a+along*(size.x*.5f+.08f+available*fraction)+inward*(size.z*.5f+gap);
            options.push_back({candidate(roomIndex,kind,p,facing(inward)),checkout ? glm::distance(p,entrance) : float(options.size())});
        }
    }
    if (checkout) std::stable_sort(options.begin(),options.end(),[](const auto& a,const auto& b) { return a.score<b.score; });
    for (auto& option : options) {
        if (!fits(option.item)) continue;
        const auto walk=aisle(option.item,{0,1},frontAisle);
        if (frontAisle>0 && !clearAisle(walk,roomIndex)) continue;
        std::optional<std::vector<std::vector<glm::vec3>>> access;
        if (checkout) {
            if (!clearAisle(aisle(option.item,{0,-1},.78f),roomIndex)) continue;
            access=counterRoutes(option.item); if (!access) continue;
        }
        const auto placed=spawn(option.item);
        if (frontAisle>0) routes_.push_back(walk);
        if (access) for (const auto& path : *access) reservePath(path);
        return placed;
    }
    return {};
}
std::vector<InteriorPropPlacement::Candidate> InteriorPropPlacement::grid(std::size_t roomIndex,FurnitureKind kind,std::size_t target,float aisleWidth) {
    if (!target) return {};
    const auto& room=plan_.rooms[roomIndex];
    std::size_t longest=0;
    for (std::size_t edge=1;edge<room.polygon.size();++edge)
        if (glm::distance(room.polygon[edge],room.polygon[(edge+1)%room.polygon.size()])>
            glm::distance(room.polygon[longest],room.polygon[(longest+1)%room.polygon.size()])) longest=edge;
    const auto along=glm::normalize(room.polygon[(longest+1)%room.polygon.size()]-room.polygon[longest]);
    const auto rotation=glm::angleAxis(std::atan2(-along.y,along.x),glm::vec3(0,1,0));
    const CollisionBox frame{{0,0,0},{1,1,1},rotation};
    const auto polygon=localPolygon(room.polygon,frame);
    glm::vec2 low(std::numeric_limits<float>::max()),high(-low);
    for (const auto p : polygon) { low=glm::min(low,p); high=glm::max(high,p); }
    const auto bounds=itemModelBounds(furnitureItem(kind).inventory().model);
    const auto size=bounds.maximum-bounds.minimum;
    std::vector<glm::vec2> positions;
    for (float x=low.x+size.x*.5f+aisleWidth;x<=high.x-size.x*.5f-aisleWidth+.001f;x+=size.x+aisleWidth)
        for (float z=low.y+size.z*.5f+aisleWidth;z<=high.y-size.z*.5f-aisleWidth+.001f;z+=size.z+aisleWidth) positions.push_back({x,z});
    if (positions.empty()) return {};
    const auto first=pick(static_cast<std::uint32_t>(positions.size()));
    std::vector<Candidate> placed;
    for (std::size_t i=0;i<positions.size() && placed.size()<target;++i) {
        const auto p=rotation*glm::vec3(positions[(first+i)%positions.size()].x,0,positions[(first+i)%positions.size()].y);
        auto item=candidate(roomIndex,kind,horizontal(p),rotation);
        if (!fits(item)) continue;
        const std::array<CollisionBox,4> lanes{{aisle(item,{0,1},aisleWidth),aisle(item,{0,-1},aisleWidth),aisle(item,{1,0},aisleWidth),aisle(item,{-1,0},aisleWidth)}};
        if (!std::all_of(lanes.begin(),lanes.end(),[&](const auto& lane) { return clearAisle(lane,roomIndex); })) continue;
        placed.push_back(spawn(item));
        routes_.insert(routes_.end(),lanes.begin(),lanes.end());
    }
    return placed;
}
bool InteriorPropPlacement::onSurface(const Candidate& parent,const char* name,FurnitureKind kind,glm::vec2 fraction,bool reverse) {
    if (count_>=maximumItems_) return false;
    const auto& model=furnitureItem(parent.kind).inventory().model;
    const auto part=std::find_if(model.parts.begin(),model.parts.end(),[&](const auto& p) { return p.name==name; });
    if (part==model.parts.end()) return false;
    const auto supportRotation=parent.box.rotation*part->rotation;
    if ((supportRotation*glm::vec3(0,1,0)).y<.999f) return false;
    const auto parentBounds=itemModelBounds(model),bounds=itemModelBounds(furnitureItem(kind).inventory().model);
    const auto half=(bounds.maximum-bounds.minimum)*.5f;
    glm::vec2 available=glm::vec2(part->size.x,part->size.z)*.5f-glm::vec2(half.x,half.z)-glm::vec2(.02f);
    const bool spansBoards=available.x<0 || available.y<0;
    // Pallets have several physical deck boards with small gaps. A broad
    // crate can bridge them, provided its corners and middle are supported
    // by coplanar boards. Ordinary single-board placement stays unchanged.
    std::vector<const ItemModelPart*> boards;
    if (spansBoards) {
        const float top=part->center.y+part->size.y*.5f;
        glm::vec2 low=glm::vec2(part->center.x,part->center.z)-glm::vec2(part->size.x,part->size.z)*.5f;
        glm::vec2 high=low+glm::vec2(part->size.x,part->size.z);
        for (const auto& board : model.parts) {
            if (std::abs(glm::dot(board.rotation,glm::quat(1,0,0,0)))<.99999f ||
                    std::abs(board.center.y+board.size.y*.5f-top)>.001f) continue;
            boards.push_back(&board);
            low=glm::min(low,glm::vec2(board.center.x,board.center.z)-glm::vec2(board.size.x,board.size.z)*.5f);
            high=glm::max(high,glm::vec2(board.center.x,board.center.z)+glm::vec2(board.size.x,board.size.z)*.5f);
        }
        // This path is needed by the unrotated native pallet deck only.
        if (std::abs(glm::dot(part->rotation,glm::quat(1,0,0,0)))<.99999f || boards.empty()) return false;
        available=glm::min(glm::vec2(part->center.x,part->center.z)-low,high-glm::vec2(part->center.x,part->center.z))-
            glm::vec2(half.x,half.z)-glm::vec2(.02f);
        if (available.x<0 || available.y<0) return false;
    }
    const auto origin=parent.box.center-parent.box.rotation*((parentBounds.minimum+parentBounds.maximum)*.5f);
    const auto support=origin+parent.box.rotation*part->center;
    for (const auto trial : std::array<glm::vec2,3>{{fraction,{0,0},{-.6f,0}}}) {
        const auto offset=trial*available;
        if (spansBoards) {
            bool supported=true;
            for (const float x : {-1.f,0.f,1.f}) for (const float z : {-1.f,0.f,1.f}) {
                const glm::vec2 point(part->center.x+offset.x+x*half.x,part->center.z+offset.y+z*half.z);
                supported&=std::any_of(boards.begin(),boards.end(),[&](const auto* board) {
                    return glm::all(glm::lessThanEqual(glm::abs(point-glm::vec2(board->center.x,board->center.z)),
                        glm::vec2(board->size.x,board->size.z)*.5f-glm::vec2(.005f)));
                });
            }
            if (!supported) continue;
        }
        Candidate item{kind,{support+supportRotation*glm::vec3(offset.x,part->size.y*.5f+.018f+half.y,offset.y),half,
            supportRotation*(reverse ? glm::angleAxis(glm::pi<float>(),glm::vec3(0,1,0)) : glm::quat(1,0,0,0))},parent.room};
        if (fits(item,false,parent.reservation)) { spawn(item); return true; }
    }
    return false;
}

}
