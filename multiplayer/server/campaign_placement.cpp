#include "campaign_session.hpp"
#include "building_footprints.hpp"
#include "collision_box.hpp"
#include "house_navigation.hpp"
#include "window_layer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace multiplayer {
namespace {
glm::vec2 xz(glm::vec3 p) { return {p.x,p.z}; }
glm::mat3 roadFrame(glm::vec2 direction,glm::vec3 normal) {
    const auto right=glm::normalize(glm::cross(glm::vec3(direction.x,0,direction.y),normal));
    return {right,normal,glm::cross(right,normal)};
}
bool inside(glm::vec2 p, const CampaignBounds& b) {
    return p.x>=b[0] && p.y>=b[1] && p.x<=b[2] && p.y<=b[3];
}
struct Interior {
    std::vector<glm::vec3> doors;
    std::map<std::size_t,std::vector<glm::vec3>> rooms;
    bool window = false;
};
// Retain only the supported components linked to a usable exterior door.
// In particular, disconnected parts of a complex shell cannot hide a kill.
Interior inspect(Scene& scene, const viewer::HouseFloorplan& plan) {
    Interior result;
    const auto* graph = scene.floorplans->navigationGraph(plan.name);
    if (!graph) return result;
    std::vector<bool> reached(graph->nodes().size());
    std::vector<std::size_t> queue;
    for (std::size_t i=0; i<graph->nodes().size(); ++i) {
        const auto& node = graph->nodes()[i];
        if (!node.door || graph->edges()[i].empty()) continue;
        const auto& panel = scene.doors->panel(*node.door);
        if (panel.draw >= scene.model.draws.size()) continue;
        const auto outside = panel.center + panel.outward * 1.25f;
        const auto floor = scene.collision->groundAt(outside.x,outside.z,plan.floor-.65f,plan.floor+.45f,true);
        if (!floor || floor->normal.y < .8f ||
            !scene.collision->contacts({outside.x,floor->height+.05f,outside.z},.3f,1.8f).empty()) continue;
        reached[i] = true;
        queue.push_back(i);
        result.doors.push_back(panel.center);
    }
    if (queue.empty()) return result;
    for (std::size_t i=0; i<queue.size(); ++i)
        for (const auto& edge : graph->edges()[queue[i]]) if (!reached[edge.to]) {
            reached[edge.to] = true;
            queue.push_back(edge.to);
        }
    if (auto* windows=scene.collision->windows()) {
        for (auto id : windows->nearby(plan.minimum,plan.maximum)) {
            const auto& w = windows->opening(id);
            if (windows->building(id).name == plan.name && w.center.y - w.height*.5f < plan.floor+1.15f &&
                w.width > 1.35f && w.height > 1.f) result.window = true;
        }
    }
    for (float z=plan.minimum.z+.8f; z<plan.maximum.z-.8f; z+=.85f)
        for (float x=plan.minimum.x+.8f; x<plan.maximum.x-.8f; x+=.85f) {
            if (!plan.contains({x,z})) continue;
            const auto floor=scene.collision->groundAt(x,z,plan.floor-.15f,plan.floor+.15f);
            if (!floor || floor->normal.y<.8f) continue;
            const glm::vec3 feet{x,floor->height+.025f,z};
            const auto room = graph->roomAt(feet);
            if (!room || !reached[graph->roomCenterNode(*room)] ||
                !scene.collision->contacts(feet,.32f,1.85f).empty()) continue;
            if (std::any_of(result.doors.begin(), result.doors.end(), [&](auto door) {
                return glm::distance(xz(door),xz(feet)) < 1.8f;
            })) continue;
            result.rooms[*room].push_back(feet);
        }
    return result;
}
// On the hillside the Basilica has two pairs of stacked doors. The upper
// leaves open onto balconies several metres above the road. The lower leaves
// open onto sloping terrain under the slab, absent from the room graph.
// Flood standing clearance inward from those leaves, sampling every half metre.
Interior lowerSanctuary(Scene& scene,const viewer::HouseFloorplan& plan) {
    Interior result;
    constexpr float step=.5f;
    const auto origin=xz(plan.minimum);
    const auto extent=xz(plan.maximum)-origin;
    if (extent.x>256 || extent.y>256) throw std::runtime_error("Invalid Basilica extent");
    const int width=int(extent.x/step)+1, height=int(extent.y/step)+1;
    const auto sample=[&](glm::vec2 p) -> std::optional<glm::vec3> {
        const auto g=scene.collision->walkingGroundAt(p.x,p.y,scene.model.boundsMin.y-1,plan.floor-1.85f);
        if (!g || g->normal.y<.85f) return {};
        const glm::vec3 feet{p.x,g->height+.05f,p.y};
        if (!scene.collision->contacts(feet,.32f,1.85f).empty()) return {};
        return feet;
    };
    std::vector<bool> visited(width*height);
    std::vector<glm::vec3> queue;
    const auto visit=[&](glm::vec2 p, glm::vec3 from) {
        const auto cell=glm::ivec2(glm::round((p-origin)/step));
        if (cell.x<0 || cell.x>=width || cell.y<0 || cell.y>=height) return false;
        const auto index=cell.y*width+cell.x;
        if (visited[index]) return false;
        p=origin+glm::vec2(cell)*step;
        if (!plan.contains(p)) return false;
        const auto feet=sample(p);
        if (!feet || std::abs(feet->y-from.y)>.30f || !sample((p+xz(from))*.5f)) return false;
        visited[index]=true;
        queue.push_back(*feet);
        return true;
    };
    for (const auto& room : plan.rooms) for (auto id : room.entrances) {
        const auto& panel=scene.doors->panel(id);
        const auto outside=sample(xz(panel.center+panel.outward*.8f));
        const auto inside=sample(xz(panel.center-panel.outward*.8f));
        if (!outside || !inside || std::abs(panel.center.y-panel.halfExtents.y-outside->y)>.3f ||
            std::abs(inside->y-outside->y)>.45f) continue;
        if (visit(xz(*inside),*inside)) result.doors.push_back(panel.center);
    }
    for (std::size_t i=0; i<queue.size(); ++i) {
        const auto feet=queue[i];
        const auto p=xz(feet);
        for (auto offset : {glm::vec2(step,0),glm::vec2(-step,0),glm::vec2(0,step),glm::vec2(0,-step)})
            visit(p+offset,feet);
        if (std::any_of(result.doors.begin(),result.doors.end(),[&](auto door) {
                return glm::distance(p,xz(door))<2.5f;
            })) continue;
        // Thin to a 1 m grid, then distribute across 8 m sections of the open floor.
        const auto cell=glm::ivec2(glm::round((p-origin)/step));
        if (!(cell.x%2 || cell.y%2)) result.rooms[(cell.y/16)*width+cell.x/16].push_back(feet);
    }
    return result;
}

}

glm::vec3 CampaignSession::ground(glm::vec2 p, float radius) const {
    const auto hit = scene_.collision->groundAt(p.x,p.y,scene_.model.boundsMin.y-1,scene_.model.boundsMax.y+1,true);
    if (hit && hit->normal.y >= .9f) {
        const glm::vec3 feet{p.x,hit->height+.04f,p.y};
        if (!scene_.floorplans->footprints().find(feet) &&
            scene_.collision->contacts(feet,radius,1.85f).empty()) return feet;
    }
    throw std::runtime_error("Obstructed campaign ground at " + std::to_string(p.x) + ", " + std::to_string(p.y));
}
void CampaignSession::validateRoad(const viewer::VehicleConfig& truck) const {
    // A pedestrian mesh alone cannot prove a truck fits through a fence.
    // Probe a padded cab and all four tyre contacts on the rendered surface.
    const auto& road=config_.road;
    const auto support = [&](glm::vec2 p) {
        return scene_.collision->groundAt(p.x,p.y,scene_.model.boundsMin.y-1,scene_.model.boundsMax.y+1,true);
    };
    for (std::size_t i=1; i<road.size(); ++i) {
        const auto delta = road[i]-road[i-1];
        const float length = glm::length(delta);
        if (length < .1f || length > 500) throw std::runtime_error("Invalid campaign road segment");
        const int steps = int(std::ceil(length/.25f));
        for (int j=0; j<=steps; ++j) {
            const auto p = road[i-1] + delta*(float(j)/steps);
            const auto hit = support(p);
            if (!hit || hit->normal.y < .90f) throw std::runtime_error("Unsupported campaign road");
            const glm::vec3 center{p.x,hit->height,p.y};
            const auto frame = roadFrame(delta,hit->normal);
            const auto half = truck.dimensions*.5f + glm::vec3(.29f,0,.32f);
            const viewer::CollisionBox box{center+hit->normal*(half.y+.12f),half,glm::quat_cast(frame)};
            for (const auto& contact : scene_.collision->contacts(box))
                if (!contact.terrain && contact.depth>0)
                    throw std::runtime_error("Obstructed truck route at " + std::to_string(p.x) + ", " + std::to_string(p.y));
            for (const auto wheel : truck.wheels) {
                const auto tyre = center + frame*glm::vec3(wheel.x,0,wheel.z);
                const auto floor = support(xz(tyre));
                if (!floor || std::abs(floor->height-tyre.y) > truck.tireRadius)
                    throw std::runtime_error("Truck route lacks wheel support");
            }
        }
    }
}
void CampaignSession::resolveMap() {
    while (truckType_<scene_.vehicles->typeCount() && scene_.vehicles->typeConfig(truckType_).id!=config_.vehicle)
        ++truckType_;
    if (truckType_==scene_.vehicles->typeCount()) throw std::runtime_error("Campaign kei truck is not installed");
    validateRoad(scene_.vehicles->typeConfig(truckType_));
    extraction_=ground(config_.checkpoint);
    cache_=ground(config_.cache);
    decoy_=ground(config_.decoy);
    for (std::size_t slot=0; slot<maxPlayers; ++slot)
        spawns_.push_back(ground(config_.checkpoint+glm::vec2(-4-float(slot%4)*1.6f,-3+float(slot/4)*1.7f)));

    std::vector<std::string> candidates;
    for (const auto& [name,use] : scene_.model.buildingUses) {
        if (name==config_.church && use.type=="basilica") candidates.push_back(name);
        if (use.type!="house" && use.type!="detached" && use.type!="residential") continue;
        const auto* rings=scene_.floorplans->footprints().rings(name);
        if (rings && !rings->empty() && std::any_of(rings->front().begin(),rings->front().end(),
                [&](auto p) { return inside(p,config_.houses); })) candidates.push_back(name);
    }
    std::sort(candidates.begin(),candidates.end());
    scene_.floorplans->pinBuildings(candidates);
    scene_.floorplans->update({});
    std::vector<House> options;
    for (const auto& name : candidates) {
        const auto found=scene_.floorplans->resident().find(name);
        if (found==scene_.floorplans->resident().end()) continue;
        const auto& plan=found->second;
        const auto center=(plan.minimum+plan.maximum)*.5f;
        if (name!=config_.church && (plan.kind!=viewer::HouseFloorplan::Kind::FamilyHouse ||
            !inside(xz(center),config_.houses))) continue;
        auto layout=inspect(scene_,plan);
        if (name==config_.church && layout.doors.empty()) layout=lowerSanctuary(scene_,plan);
        std::mt19937 rng(seed(name));
        std::vector<std::size_t> rooms;
        for (auto& [room,points] : layout.rooms) {
            std::shuffle(points.begin(),points.end(),rng);
            rooms.push_back(room);
        }
        std::shuffle(rooms.begin(),rooms.end(),rng);
        if (name==config_.church) {
            church_={center.x,plan.floor,center.z};

            entrances_=layout.doors;
            // Deal one actor to each usable room before revisiting any room.
            for (std::size_t pass=0; churchPoints_.size()<config_.garrison.cap; ++pass) {
                const auto before=churchPoints_.size();
                for (auto room : rooms) {
                    const auto& points=layout.rooms.at(room);
                    if (pass<points.size()) churchPoints_.push_back(points[pass]);
                }
                if (before==churchPoints_.size()) break;
            }
            // Keep the map landmark independent of the randomized garrison.
            float nearest=std::numeric_limits<float>::max();
            for (const auto& entry : layout.rooms) for (auto feet : entry.second) {
                const auto distance=glm::distance(xz(center),xz(feet));
                if (distance<nearest) { nearest=distance; church_=feet; }
            }
            continue;
        }
        for (auto safe : rooms) {
            const auto feet=layout.rooms.at(safe).front();
            House house{name,feet,{}, {},layout.window || layout.doors.size()>1};
            for (auto room : rooms) if (room!=safe)
                for (auto p : layout.rooms.at(room))
                    if (glm::distance(p,feet)>=config_.enemyDistance) house.enemies.push_back(p);
            if (house.enemies.size()<config_.perHouse) continue;
            std::shuffle(house.enemies.begin(),house.enemies.end(),rng);
            house.enemies.resize(config_.perHouse);
            constexpr float reach=.46f;
            for (auto offset : {glm::vec3(reach,0,0),glm::vec3(-reach,0,0),glm::vec3(0,0,reach),glm::vec3(0,0,-reach)}) {
                auto p=feet+offset;
                if (!scene_.collision->contacts(p,.09f,.55f).empty() ||
                    scene_.floorplans->navigationGraph(name)->roomAt(p)!=safe) continue;
                house.knife=p;
                options.push_back(std::move(house));
                break;
            }
            if (!options.empty() && options.back().name==name) break;
        }
    }
    scene_.floorplans->pinBuildings({});
    scene_.floorplans->update({});
    // Bound the network annotation list even if a different publication adds doors.
    if (entrances_.size()>6) throw std::runtime_error("Unexpected Basilica entrance count");
    if (churchPoints_.size()<config_.garrison.cap)
        throw std::runtime_error("Missing Basilica or insufficient connected garrison positions ("+
            std::to_string(churchPoints_.size())+")");
    std::mt19937 rng(seed("houses"));
    std::shuffle(options.begin(),options.end(),rng);
    std::stable_partition(options.begin(),options.end(),[](const auto& h) { return h.secondExit; });
    // Reserve a compact cluster for all potential late arrivals, independent of party size.
    const auto choose = [&](auto& self, std::size_t start) -> bool {
        if (houses_.size()==maxPlayers) return true;
        for (auto i=start; i<options.size() && options.size()-i>=maxPlayers-houses_.size(); ++i) {
            if (std::any_of(houses_.begin(),houses_.end(),[&](const auto& h) {
                    return glm::distance(xz(h.feet),xz(options[i].feet))>config_.separation;
                })) continue;
            houses_.push_back(options[i]);
            if (self(self,i+1)) return true;
            houses_.pop_back();
        }
        return false;
    };
    if (!choose(choose,0))
        throw std::runtime_error("Insufficient connected starting houses in cluster ("+std::to_string(options.size())+" eligible)");
}

void CampaignSession::prepareTruck() {
    const bool home = mission_==2;
    const auto& road = config_.road;
    const auto direction = home ? road[road.size()-2]-road.back() : road[1]-road[0];
    // A parked truck stays static until someone takes the controls. Align
    // its tyre plane to the road so both cab doors are reachable on slopes.
    const auto p = home ? config_.checkpoint : config_.cache;
    const auto hit = scene_.collision->groundAt(p.x,p.y,scene_.model.boundsMin.y-1,scene_.model.boundsMax.y+1,true);
    if (!hit || hit->normal.y < .9f) throw std::runtime_error("Unsupported campaign truck spawn");
    const auto rotation = glm::quat_cast(roadFrame(direction,hit->normal));
    const auto center = glm::vec3(p.x,hit->height,p.y) + hit->normal*viewer::vehiclePivotHeight;
    if (!truck_) {
        truck_ = scene_.vehicles->add(center,rotation,truckType_);
        initialTruck_ = scene_.vehicles->pose(*truck_);
    }
    auto pose = initialTruck_;
    const auto change = glm::translate(glm::mat4(1),center) *
        glm::mat4_cast(rotation * glm::inverse(pose.chassis.rotation)) *
        glm::translate(glm::mat4(1),-pose.chassis.center);
    for (auto& wheel : pose.wheels) wheel = change * wheel;
    pose.chassis.center = center;
    pose.chassis.rotation = rotation;
    scene_.vehicles->resetParked(*truck_,pose);
}
} // namespace multiplayer
