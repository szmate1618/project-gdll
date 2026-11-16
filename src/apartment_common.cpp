#include "apartment_common.hpp"

#include "collision_box.hpp"
#include "collision_world.hpp"
#include "house_floorplan.hpp"
#include "house_navigation_geometry.hpp"
#include "house_polygon.hpp"
#include "model_merge.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>

namespace viewer {
namespace {
enum Group { StairRails, LandingRails, Mailboxes, Numbers, Cupboards, GroupCount };
constexpr std::array<const char*,GroupCount> names{{"apartment_common_stair_rails","apartment_common_landing_rails",
    "apartment_common_mailboxes","apartment_common_numbers","apartment_common_utility_cupboards"}};
const glm::vec3 steel{.29f,.34f,.33f}, paint{.49f,.54f,.51f}, ivory{.84f,.80f,.66f};
bool common(const HouseRoom& room) {
    return room.kind==HouseRoom::Kind::Lobby || room.kind==HouseRoom::Kind::Corridor || room.kind==HouseRoom::Kind::StairArea;
}
bool circulation(const HouseRoom& room) {
    // Basements can retain a single unowned Living room rather than the
    // named common-space kinds used by the repeated apartment storeys.
    return common(room) || (room.storey==HouseFloorplan::basementStorey && !room.apartment);
}
float winding(const std::vector<glm::vec2>& polygon) {
    double sum = 0;
    for (std::size_t i=0;i<polygon.size();++i) {
        const auto a=polygon[i]-polygon.front(), b=polygon[(i+1)%polygon.size()]-polygon.front();
        sum += double(a.x)*b.y-double(a.y)*b.x;
    }
    return sum>=0 ? 1.f : -1.f;
}
glm::vec2 horizontal(glm::vec3 p) { return {p.x,p.z}; }
glm::quat facing(glm::vec2 normal) {
    const glm::vec3 outward(normal.x,0,normal.y), up(0,1,0);
    return glm::quat_cast(glm::mat3(glm::cross(up,outward),up,outward));
}
bool covers(const std::vector<glm::vec2>& polygon, const CollisionBox& box) {
    std::vector<glm::vec2> local;
    for (const auto p:polygon) {
        const auto q=glm::conjugate(box.rotation)*glm::vec3(p.x-box.center.x,0,p.y-box.center.z);
        local.push_back({q.x,q.z});
    }
    const glm::vec2 half(box.halfExtents.x+.005f,box.halfExtents.z+.005f);
    return house_polygon::covers(local,-half,half);
}

class Builder {
public:
    Builder(const HouseFloorplan& plan,const std::vector<DoorPanel>& exterior):plan_(plan) {
        result_.materials.emplace_back();
        result_.materials.back().baseColor=glm::vec4(1);
        result_.boundsMin=glm::vec3(std::numeric_limits<float>::max()); result_.boundsMax=-result_.boundsMin;
        for (const auto& door:plan.doors) doors_.push_back(&door.panel);
        std::set<std::size_t> ids;
        for (const auto& room:plan.rooms) for (const auto id:room.entrances)
            if (id<exterior.size() && ids.insert(id).second) doors_.push_back(&exterior[id]);
        for (const auto& apartment:plan.apartments) units_.push_back(&apartment);
        std::sort(units_.begin(),units_.end(),[](const auto* a,const auto* b) {
            return std::tie(a->storey,a->stack,a->entryDoor)<std::tie(b->storey,b->stack,b->entryDoor);
        });
        reserveCommonRoutes(exterior);
    }
    Model build() {
        rails(); numbers(); lobbyFixtures();
        for (std::size_t i=0;i<batches_.size();++i) if (!batches_[i].indices.empty()) {
            result_.draws.push_back({result_.primitives.size(),glm::mat4(1),names[i]});
            result_.primitives.push_back(std::move(batches_[i]));
        }
        return std::move(result_);
    }
private:
    void box(Group group,glm::vec3 center,glm::vec3 size,glm::quat rotation,glm::vec3 color) {
        auto& mesh=batches_[group]; mesh.material=0;
        const auto half=size*.5f;
        constexpr std::array<glm::vec3,8> signs{{{-1,-1,-1},{1,-1,-1},{1,-1,1},{-1,-1,1},
            {-1,1,-1},{1,1,-1},{1,1,1},{-1,1,1}}};
        constexpr std::array<std::array<int,4>,6> faces{{{{0,1,2,3}},{{4,7,6,5}},{{0,4,5,1}},
            {{1,5,6,2}},{{2,6,7,3}},{{3,7,4,0}}}};
        for (const auto& face:faces) {
            const auto normal=rotation*glm::normalize(glm::cross(signs[face[1]]-signs[face[0]],signs[face[2]]-signs[face[0]]));
            const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
            for (const auto corner:face) {
                const auto p=center+rotation*(signs[corner]*half);
                mesh.vertices.push_back({p,normal,{},glm::vec4(color,1)});
                result_.boundsMin=glm::min(result_.boundsMin,p); result_.boundsMax=glm::max(result_.boundsMax,p);
            }
            for (const auto index:{0u,1u,2u,0u,2u,3u}) mesh.indices.push_back(first+index);
        }
    }
    CollisionBox bar(glm::vec3 a,glm::vec3 b,float thickness) const {
        const auto direction=glm::normalize(b-a), right=glm::normalize(glm::cross(glm::vec3(0,1,0),direction));
        const auto up=glm::cross(direction,right);
        return {(a+b)*.5f,glm::vec3(thickness,thickness,glm::distance(a,b))*.5f,
            glm::quat_cast(glm::mat3(right,up,direction))};
    }
    bool commonAt(glm::vec2 p,float floor) const {
        return std::any_of(plan_.rooms.begin(),plan_.rooms.end(),[&](const auto& room) {
            return common(room) && std::abs(plan_.roomFloor(room)-floor)<.035f && house_polygon::contains(room.polygon,p);
        });
    }
    void rail(Group group,glm::vec3 a,glm::vec3 b) {
        std::vector<CollisionBox> parts{
            bar(a+glm::vec3(0,.95f,0),b+glm::vec3(0,.95f,0),.035f),
            bar(a+glm::vec3(0,.48f,0),b+glm::vec3(0,.48f,0),.025f)};
        const int spans=std::max(1,int(std::ceil(glm::distance(horizontal(a),horizontal(b))/.85f)));
        for (int i=0;i<=spans;++i) {
            const auto foot=glm::mix(a,b,float(i)/spans);
            parts.push_back({foot+glm::vec3(0,.475f,0),{.0175f,.475f,.0175f},{1,0,0,0}});
        }
        // A basement flight can reuse the next flight's horizontal footprint.
        // Its landing edge is not a safe guard location where the other ramp
        // already carries standing players through that height.
        if (group==LandingRails && (!clearsFlights(parts) || !clearsRoutes(parts))) return;
        for (const auto& part:parts) box(group,part.center,part.halfExtents*2.f,part.rotation,steel);
    }
    bool clearsFlights(const std::vector<CollisionBox>& parts) const {
        for (const auto& stair:plan_.stairs) for (const auto& part:parts) {
            const auto bounds=collisionBoxBounds(part);
            const auto low=glm::min(stair.bottom,stair.top)-glm::vec3(.32f,0,.32f);
            const auto high=glm::max(stair.bottom,stair.top)+glm::vec3(.32f,1.81f,.32f);
            if (glm::any(glm::lessThan(bounds.second,low)) || glm::any(glm::greaterThan(bounds.first,high))) continue;
            const int samples=std::max(1,int(std::ceil(glm::distance(stair.bottom,stair.top)/.12f)));
            for (int i=0;i<=samples;++i) {
                const auto feet=glm::mix(stair.bottom,stair.top,float(i)/samples);
                if (collisionBoxCapsuleContact(part,feet+glm::vec3(0,.30f,0),feet+glm::vec3(0,1.5f,0),.30f,.01f)) return false;
            }
        }
        return true;
    }
    void reserveSegment(glm::vec3 a,glm::vec3 b) {
        const auto delta=horizontal(b-a);
        const float length=glm::length(delta), low=std::min(a.y,b.y), high=std::max(a.y,b.y);
        const auto rotation=length>.0001f ? facing(delta/length) : glm::quat(1,0,0,0);
        routes_.push_back({{(a.x+b.x)*.5f,(low+high)*.5f+.905f,(a.z+b.z)*.5f},
            {.31f,(high-low)*.5f+.91f,length*.5f+.31f},rotation});
    }
    bool clearsRoutes(const std::vector<CollisionBox>& parts) const {
        for (const auto& part:parts) {
            const auto bounds=collisionBoxBounds(part,.002f);
            for (const auto& route:routes_) {
                const auto other=collisionBoxBounds(route);
                if (glm::any(glm::lessThan(bounds.second,other.first)) || glm::any(glm::greaterThan(bounds.first,other.second))) continue;
                if (collisionBoxContact(part,route,.002f)) return false;
            }
        }
        return true;
    }
    void reserveCommonRoutes(const std::vector<DoorPanel>& exterior) {
        // Reserve the same static common-space paths used by house navigation.
        // This needs floor geometry and immutable descriptors, not a temporary
        // physics world or live DoorLayer inside the floorplan generator.
        struct Member { glm::vec3 node,anchor; bool door; };
        const auto spaces=prepareHouseNavigationSpaces(plan_);
        std::vector<HouseNavigationRoom> geometry(plan_.rooms.size());
        std::vector<std::vector<Member>> members(plan_.rooms.size());
        for (std::size_t i=0;i<plan_.rooms.size();++i) if (circulation(plan_.rooms[i])) {
            auto& room=geometry[i]; room.polygon=plan_.rooms[i].polygon;
            room.floor=plan_.roomFloor(plan_.rooms[i]); room.space=spaces[i];
            if (!room.space) for (const auto& stair:plan_.stairs) {
                if (std::abs(stair.bottom.y-room.floor)<.08f) room.blocked.push_back(stair.ramp);
                if (std::abs(stair.top.y-room.floor)<.08f) room.blocked.push_back(stair.opening);
            }
        }
        std::set<std::size_t> addedDoors;
        const auto attachDoor=[&](std::size_t id,const DoorPanel& door,std::size_t storey,float floor) {
            if (!addedDoors.insert(id).second) return;
            auto node=door.center; node.y=floor+.004f;
            for (std::size_t i=0;i<geometry.size();++i) {
                if (!circulation(plan_.rooms[i]) || plan_.rooms[i].storey!=storey || std::abs(geometry[i].floor-floor)>.08f) continue;
                std::optional<glm::vec3> anchor;
                for (const float sign:{-1.f,1.f}) {
                    auto p=node+door.outward*(sign*.45f); p.y=geometry[i].floor+.004f;
                    if (house_polygon::contains(geometry[i].polygon,horizontal(p))) anchor=p;
                }
                if (anchor) members[i].push_back({node,*anchor,true});
            }
        };
        for (const auto& door:plan_.doors) attachDoor(door.id,door.panel,door.storey,plan_.floorHeight(door.storey));
        for (const auto& room:plan_.rooms) for (const auto id:room.entrances)
            if (id<exterior.size()) attachDoor(id,exterior[id],room.storey,plan_.roomFloor(room));
        for (const auto& stair:plan_.stairs) {
            const auto along=glm::normalize(glm::vec3(stair.top.x-stair.bottom.x,0,stair.top.z-stair.bottom.z));
            for (const bool upper:{false,true}) {
                const auto node=upper ? stair.top : stair.bottom;
                auto anchor=node+along*(upper ? .45f : -.45f);
                for (std::size_t i=0;i<geometry.size();++i) {
                    if (!circulation(plan_.rooms[i]) || std::abs(geometry[i].floor-node.y)>.08f ||
                        !house_polygon::contains(geometry[i].polygon,horizontal(anchor))) continue;
                    anchor.y=geometry[i].floor+.004f; members[i].push_back({node,anchor,false});
                }
            }
        }
        const auto seam=[&](std::size_t first,std::size_t second,glm::vec2 a,glm::vec2 b) {
            if (!circulation(plan_.rooms[first]) || !circulation(plan_.rooms[second]) ||
                plan_.rooms[first].storey!=plan_.rooms[second].storey ||
                (geometry[first].space && geometry[first].space==geometry[second].space)) return;
            const auto edge=b-a; if (glm::length(edge)<.75f) return;
            const auto along=glm::normalize(edge); const glm::vec2 normal(-along.y,along.x);
            for (const float t:{.5f,.4f,.6f,.3f,.7f,.2f,.8f,.1f,.9f}) {
                const auto middle=a+edge*t;
                auto left=middle-normal*.45f,right=middle+normal*.45f;
                if (!geometry[first].walkable(left) || !geometry[second].walkable(right)) std::swap(left,right);
                if (!geometry[first].walkable(left) || !geometry[second].walkable(right)) continue;
                const float floor=geometry[first].floor+.004f;
                const glm::vec3 node(middle.x,floor,middle.y);
                members[first].push_back({node,{left.x,floor,left.y},true});
                members[second].push_back({node,{right.x,floor,right.y},true}); break;
            }
        };
        for (const auto& opening:plan_.passages)
            if (opening.firstRoom<geometry.size() && opening.secondRoom<geometry.size()) seam(opening.firstRoom,opening.secondRoom,opening.a,opening.b);
        for (std::size_t first=0;first<geometry.size();++first) for (std::size_t second=first+1;second<geometry.size();++second) {
            if (!circulation(plan_.rooms[first]) || !circulation(plan_.rooms[second]) || plan_.rooms[first].storey!=plan_.rooms[second].storey) continue;
            const auto& a=geometry[first].polygon; const auto& b=geometry[second].polygon;
            for (std::size_t i=0;i<a.size();++i) for (std::size_t j=0;j<b.size();++j) {
                const auto edge=a[(i+1)%a.size()]-a[i]; const float length=glm::length(edge);
                if (length<.75f) continue;
                const auto along=edge/length; const glm::vec2 normal(-along.y,along.x);
                const auto c=b[j]-a[i],d=b[(j+1)%b.size()]-a[i];
                if (std::abs(glm::dot(c,normal))>.005f || std::abs(glm::dot(d,normal))>.005f) continue;
                const float low=std::max(0.f,std::min(glm::dot(c,along),glm::dot(d,along)));
                const float high=std::min(length,std::max(glm::dot(c,along),glm::dot(d,along)));
                if (high-low>=.75f) seam(first,second,a[i]+along*low,a[i]+along*high);
            }
        }
        CollisionWorld support(plan_.structure);
        for (std::size_t room=0;room<geometry.size();++room) if (circulation(plan_.rooms[room])) {
            std::vector<glm::vec2> anchors;
            for (const auto& member:members[room]) anchors.push_back(horizontal(member.anchor));
            const auto center=geometry[room].center(anchors,support);
            if (!center) continue;
            members[room].push_back({*center,*center,false});
            for (std::size_t a=0;a<members[room].size();++a) for (std::size_t b=a+1;b<members[room].size();++b) {
                const auto& first=members[room][a]; const auto& second=members[room][b];
                if (first.door && second.door) continue;
                const auto path=geometry[room].path(horizontal(first.anchor),horizontal(second.anchor));
                if (path.empty()) continue;
                reserveSegment(first.node,path.front());
                for (std::size_t i=1;i<path.size();++i) reserveSegment(path[i-1],path[i]);
                reserveSegment(path.back(),second.node);
            }
        }
    }
    void rails() {
        for (const auto& stair:plan_.stairs) {
            const auto delta=horizontal(stair.top-stair.bottom);
            const float run=glm::length(delta);
            if (run<.5f || stair.ramp.size()<3) continue;
            const auto direction=delta/run, side=glm::vec2(-direction.y,direction.x);
            float halfWidth=0;
            for (const auto p:stair.ramp) halfWidth=std::max(halfWidth,std::abs(glm::dot(p-horizontal(stair.bottom),side)));
            if (halfWidth<.43f) continue;
            for (const float sign:{-1.f,1.f}) {
                const glm::vec3 offset(side.x*sign*(halfWidth+.0125f),0,side.y*sign*(halfWidth+.0125f));
                const auto a=glm::mix(stair.bottom,stair.top,.14f/run)+offset;
                const auto b=glm::mix(stair.bottom,stair.top,1-.14f/run)+offset;
                if (plan_.contains(horizontal(a)) && plan_.contains(horizontal(b))) rail(StairRails,a,b);
            }
            if (stair.opening.size()<3) continue;
            glm::vec2 center(0);
            for (const auto p:stair.opening) center+=p;
            center/=float(stair.opening.size());
            for (std::size_t edge=0;edge<stair.opening.size();++edge) {
                auto a=stair.opening[edge], b=stair.opening[(edge+1)%stair.opening.size()];
                const auto along=glm::normalize(b-a), middle=(a+b)*.5f;
                // The high end is the stair exit. The opposite transverse edge
                // is guarded only where it remains above standing headroom.
                if (std::abs(glm::dot(along,direction))<.2f) {
                    if (std::abs(glm::dot(middle-horizontal(stair.top),direction))<.10f) continue;
                    const float t=glm::clamp(glm::dot(middle-horizontal(stair.bottom),direction)/run,0.f,1.f);
                    if (stair.top.y-glm::mix(stair.bottom.y,stair.top.y,t)<1.95f) continue;
                }
                auto outward=glm::vec2(-along.y,along.x);
                if (glm::dot(outward,middle-center)<0) outward=-outward;
                // Stay within the navigation space's existing .35m opening
                // margin, including the body's radius, skin and float residue.
                a+=along*.08f+outward*.020f; b-=along*.08f-outward*.020f;
                bool supported=true;
                for (const float t:{0.f,.25f,.5f,.75f,1.f}) supported &= commonAt(glm::mix(a,b,t),stair.top.y);
                if (supported) rail(LandingRails,{a.x,stair.top.y,a.y},{b.x,stair.top.y,b.y});
            }
        }
    }
    void digits(Group group,unsigned number,glm::vec3 center,glm::quat rotation,float scale) {
        constexpr std::array<unsigned,10> masks{{0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f}};
        constexpr std::array<glm::vec2,7> positions{{{0,.043f},{.023f,.0215f},{.023f,-.0215f},
            {0,-.043f},{-.023f,-.0215f},{-.023f,.0215f},{0,0}}};
        const auto text=std::to_string(number);
        for (std::size_t digit=0;digit<text.size();++digit) for (int segment=0;segment<7;++segment) {
            if (!(masks[std::size_t(text[digit]-'0')]&(1u<<segment))) continue;
            const bool horizontalSegment=segment==0 || segment==3 || segment==6;
            const auto p=positions[std::size_t(segment)]+glm::vec2((float(digit)-float(text.size()-1)*.5f)*.062f,0);
            box(group,center+rotation*glm::vec3(p*scale,0),
                (horizontalSegment ? glm::vec3(.036f,.009f,.004f) : glm::vec3(.009f,.034f,.004f))*scale,rotation,ivory);
        }
    }
    void numbers() {
        for (std::size_t i=0;i<units_.size();++i) {
            const auto& unit=*units_[i];
            const auto found=std::find_if(plan_.doors.begin(),plan_.doors.end(),[&](const auto& door) { return door.id==unit.entryDoor; });
            if (found==plan_.doors.end() || !found->panel.inward) continue;
            const auto& door=found->panel;
            const auto right=door.rotation*glm::vec3(1,0,0), outward=door.outward;
            const auto width=.04f+.062f*std::to_string(i+1).size();
            const float floor=door.center.y-door.halfExtents.y-.03f;
            auto center=door.center+outward*.042f;
            center.y=floor+1.55f;
            bool beside=false;
            for (const float sign:{1.f,-1.f}) {
                const auto candidate=center+right*sign*(door.halfExtents.x+.07f+width*.5f);
                if (!house_polygon::contains(unit.polygon,horizontal(candidate-outward*.10f))) continue;
                CollisionBox plaque{candidate,{width*.5f,.07f,.009f},door.rotation};
                if (std::any_of(plan_.rooms.begin(),plan_.rooms.end(),[&](const auto& room) {
                    return common(room) && room.storey==unit.storey && covers(room.polygon,plaque);
                })) { center=candidate; beside=true; break; }
            }
            // Narrow jambs use the fixed lintel above the entrance. Numbers
            // never become part of a moving door or enter its inward sweep.
            if (!beside) center.y=door.center.y+door.halfExtents.y+.12f;
            if (center.y+.07f>plan_.ceilingHeight(unit.storey)-.04f) continue;
            box(Numbers,center,{width,.14f,.018f},door.rotation,{.22f,.27f,.26f});
            digits(Numbers,unsigned(i+1),center+outward*.012f,door.rotation,1);
        }
    }
    bool privateAt(glm::vec2 p,std::size_t storey) const {
        return std::any_of(units_.begin(),units_.end(),[&](const auto* unit) {
            return unit->storey==storey && house_polygon::contains(unit->polygon,p);
        });
    }
    bool clear(const CollisionBox& box) const {
        for (const auto* door:doors_) {
            if (box.center.y-box.halfExtents.y>door->center.y+door->halfExtents.y+.05f ||
                box.center.y+box.halfExtents.y<door->center.y-door->halfExtents.y-.05f) continue;
            const auto p=glm::conjugate(box.rotation)*(door->hinge-box.center);
            const auto delta=glm::max(glm::abs(glm::vec2(p.x,p.z))-glm::vec2(box.halfExtents.x,box.halfExtents.z),glm::vec2(0));
            if (glm::length(delta)<door->halfExtents.x*2+.45f) return false;
        }
        for (const auto& stair:plan_.stairs) {
            if (box.center.y-box.halfExtents.y>stair.top.y+.3f || box.center.y+box.halfExtents.y<stair.bottom.y-.3f) continue;
            std::vector<glm::vec2> local;
            for (const auto p:stair.ramp) {
                const auto q=glm::conjugate(box.rotation)*glm::vec3(p.x-box.center.x,0,p.y-box.center.z);
                local.push_back({q.x,q.z});
            }
            const auto half=glm::vec2(box.halfExtents.x,box.halfExtents.z)+glm::vec2(.35f);
            if (!house_polygon::clip(local,-half,half).empty()) return false;
            for (const auto end:{stair.bottom,stair.top}) {
                const auto p=glm::conjugate(box.rotation)*(end-box.center);
                const auto delta=glm::max(glm::abs(glm::vec2(p.x,p.z))-glm::vec2(box.halfExtents.x,box.halfExtents.z),glm::vec2(0));
                if (glm::length(delta)<1.0f) return false;
            }
        }
        for (const auto& occupied:occupied_) if (collisionBoxContact(box,occupied,.10f)) return false;
        return clearsRoutes({box});
    }
    std::optional<CollisionBox> wallLocation(const HouseRoom& room,glm::vec3 size,float height,float clearDepth) const {
        const auto& polygon=room.polygon;
        if (polygon.size()<3) return {};
        const float sign=winding(polygon);
        for (std::size_t edge=0;edge<polygon.size();++edge) {
            const auto a=polygon[edge], b=polygon[(edge+1)%polygon.size()];
            const float length=glm::distance(a,b), available=length-size.x-.36f;
            if (available<0) continue;
            const auto along=(b-a)/length, inward=glm::vec2(-along.y,along.x)*sign;
            for (const float t:{0.f,1.f,.5f,.25f,.75f}) {
                const auto wall=a+along*(size.x*.5f+.18f+available*t);
                // Only known apartment/common partitions are used, avoiding
                // facade windows and open seams between common polygons.
                if (!privateAt(wall-inward*.08f,room.storey)) continue;
                const auto p=wall+inward*(size.z*.5f+.02f);
                CollisionBox box{{p.x,plan_.roomFloor(room)+height+size.y*.5f,p.y},size*.5f,facing(inward)};
                if (!covers(polygon,box) || !clear(box)) continue;
                bool passage=true;
                for (const float offset:{-.5f,0.f,.5f})
                    passage &= house_polygon::contains(polygon,wall+along*offset*(size.x+.3f)+inward*clearDepth);
                if (passage) return box;
            }
        }
        return {};
    }
    void lobbyFixtures() {
        std::size_t assigned=0;
        for (const auto& room:plan_.rooms) {
            if (room.storey!=0 || room.kind!=HouseRoom::Kind::Lobby) continue;
            while (assigned<units_.size()) {
                const auto count=std::min<std::size_t>(32,units_.size()-assigned);
                const auto columns=std::min<std::size_t>(8,(count+3)/4), rows=(count+columns-1)/columns;
                const glm::vec3 size(float(columns)*.26f+.04f,float(rows)*.18f+.04f,.17f);
                const auto place=wallLocation(room,size,.65f,1.60f);
                if (!place) break;
                occupied_.push_back(*place);
                for (std::size_t slot=0;slot<count;++slot) {
                    const glm::vec3 p((float(slot%columns)-float(columns-1)*.5f)*.26f,
                        (float(slot/columns)-float(rows-1)*.5f)*.18f,0);
                    const auto center=place->center+place->rotation*p;
                    box(Mailboxes,center,{.238f,.158f,.12f},place->rotation,steel);
                    box(Mailboxes,center+place->rotation*glm::vec3(0,0,.066f),{.222f,.143f,.012f},place->rotation,paint);
                    box(Mailboxes,center+place->rotation*glm::vec3(0,.047f,.074f),{.12f,.009f,.004f},place->rotation,{.10f,.13f,.13f});
                    digits(Mailboxes,unsigned(assigned+slot+1),center+place->rotation*glm::vec3(0,-.025f,.074f),place->rotation,.55f);
                }
                assigned+=count;
            }
        }
        for (const auto& room:plan_.rooms) {
            if (room.storey!=0 || room.kind!=HouseRoom::Kind::Lobby || house_polygon::area(room.polygon)<10) continue;
            const auto place=wallLocation(room,{.8f,1.7f,.42f},0,2.1f);
            if (!place) continue;
            const auto part=[&](glm::vec3 p,glm::vec3 size,glm::vec3 color) { box(Cupboards,place->center+place->rotation*p,size,place->rotation,color); };
            part({0,0,0},{.76f,1.7f,.34f},{.40f,.46f,.43f});
            part({-.185f,0,.1825f},{.35f,1.53f,.025f},paint); part({.185f,0,.1825f},{.35f,1.53f,.025f},paint);
            part({-.035f,-.02f,.2075f},{.015f,.12f,.025f},steel); part({.035f,-.02f,.2075f},{.015f,.12f,.025f},steel);
            break; // One cupboard, and only where a generous lobby can retain a clear passage.
        }
    }

    const HouseFloorplan& plan_;
    Model result_;
    std::array<Primitive,GroupCount> batches_;
    std::vector<const DoorPanel*> doors_;
    std::vector<const HouseApartment*> units_;
    std::vector<CollisionBox> occupied_;
    std::vector<CollisionBox> routes_;
};
}

void appendApartmentCommonGeometry(HouseFloorplan& plan,const std::vector<DoorPanel>& exteriorDoors) {
    if (plan.kind==HouseFloorplan::Kind::PrefabApartmentBlock)
        appendStaticModel(plan.structure,Builder(plan,exteriorDoors).build());
}
}
