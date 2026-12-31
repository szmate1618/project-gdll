#include "campaign_session.hpp"
#include "building_footprints.hpp"
#include "collision_box.hpp"
#include "doorway_guidance.hpp"
#include "fps_controller.hpp"
#include "house_navigation.hpp"
#include "item_model_geometry.hpp"
#include "vehicle_placement.hpp"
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
};
bool startingHouse(const viewer::HouseFloorplan& plan) {
    using Kind = viewer::HouseFloorplan::Kind;
    // Two of the village's mapped houses are large enough for a low-rise layout.
    return plan.kind==Kind::FamilyHouse || (plan.kind==Kind::LowRiseBuilding && plan.osmBuildingType=="house");
}
// Retain only the supported components linked to a usable exterior door.
// In particular, disconnected parts of a complex shell cannot hide a kill.
Interior inspect(Scene& scene, const viewer::HouseFloorplan& plan) {
    Interior result;
    const auto* graph = scene.floorplans->navigationGraph(plan.name);
    if (!graph) return result;
    // The street vestibule and the lower church are on different datums.
    // Keep the garrison on the lower church level, away from the gallery.
    const bool house = plan.osmBuildingType!="basilica";
    const bool hillside = !house && plan.kind==viewer::HouseFloorplan::Kind::AuthoredBuilding && !plan.upperFloors.empty();
    const float deployment = hillside ? plan.floorHeight(1) : plan.floor;
    std::vector<bool> reached(graph->nodes().size());
    std::vector<std::size_t> queue;
    for (std::size_t i=0; i<graph->nodes().size(); ++i) {
        const auto& node = graph->nodes()[i];
        if (!node.door || graph->edges()[i].empty()) continue;
        const auto& panel = scene.doors->panel(*node.door);
        if (panel.draw >= scene.model.draws.size()) continue;
        // A terrain-only sample just beyond the landing misses the side ramps
        // on raised houses. Check the street connection and the landing itself.
        if (house && (node.storey!=0 || viewer::streetDoorwayApproach(*scene.collision,
                panel.center,panel.outward,panel.center.y-panel.halfExtents.y)==viewer::DoorwayApproach::blocked)) continue;
        const auto outside = panel.center + panel.outward * (house ? .65f : 1.25f);
        const auto threshold = hillside ? node.point.y : plan.floor;
        const auto floor = house ?
            scene.collision->walkingGroundAt(outside.x,outside.z,threshold-.35f,threshold+.35f) :
            scene.collision->groundAt(outside.x,outside.z,threshold-.65f,threshold+.45f,true);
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
    for (float z=plan.minimum.z+.8f; z<plan.maximum.z-.8f; z+=.85f)
        for (float x=plan.minimum.x+.8f; x<plan.maximum.x-.8f; x+=.85f) {
            if (!plan.contains({x,z})) continue;
            const auto floor=scene.collision->groundAt(x,z,deployment-.15f,deployment+.15f);
            if (!floor || floor->normal.y<.8f) continue;
            const glm::vec3 feet{x,floor->height+.025f,z};
            const auto room = graph->roomAt(feet);
            if (!room || !reached[graph->roomCenterNode(*room)] ||
                (hillside && (plan.rooms[*room].storey!=1 || !graph->walkable(*room,{x,z}))) ||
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

bool CampaignSession::restorePosition(viewer::FPSController& controller, glm::vec3 savedFeet) const {
    const auto& world=*scene_.collision;
    const auto& cfg=controller.config();
    const glm::vec3 eye(0,cfg.eyeHeight,0);
    if (controller.startFalling(savedFeet+eye,world)) return true;

    // A seat can put the saved feet below the road. Search outwards on the
    // same level, testing every candidate against the actual player capsule.
    // Static support keeps a nearby truck roof or a movable prop out of the search.
    const float minimumNormal=std::cos(glm::radians(cfg.maxSlopeDegrees));
    for (float radius : {0.f,.5f,1.f,1.5f,2.f,3.f,4.f}) {
        const int samples=radius==0 ? 1 : 16;
        for (int i=0;i<samples;++i) {
            const float angle=glm::radians(360.f*i/samples);
            auto feet=savedFeet+radius*glm::vec3(std::cos(angle),0,std::sin(angle));
            const auto floor=world.staticGroundAt(feet.x,feet.z,savedFeet.y-1,savedFeet.y+1);
            if (!floor || floor->normal.y<minimumNormal) continue;
            feet.y=floor->height+cfg.radius*(1/floor->normal.y-1)+.01f;
            if (world.water().immersion(feet)>=.67f*cfg.height) continue;
            if (controller.startFalling(feet+eye,world)) return true;
        }
    }
    return false;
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
    escapeExit_=ground(config_.extraction);
    checkpoint_=ground(config_.checkpoint);
    cache_=ground(config_.cache);
    for (const auto& stop:config_.supplyStops)
        stops_.push_back(ground((stop.crates[0]+stop.crates[1])*.5f));
    for (std::size_t slot=0; slot<maxPlayers; ++slot) {
        const auto offset=glm::vec2(float(slot%4)*1.6f,float(slot/4)*1.7f);
        hqSpawns_.push_back(ground(config_.checkpoint+glm::vec2(-4-offset.x,-3+offset.y)));
        supplySpawns_.push_back(config_.supplyStart==config_.checkpoint ? hqSpawns_.back() :
            ground(config_.supplyStart+offset-glm::vec2(2.4f,.85f)));
    }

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
        if (name!=config_.church && (!startingHouse(plan) || !inside(xz(center),config_.houses))) continue;
        auto layout=inspect(scene_,plan);
        if (name==config_.church && layout.doors.empty() && plan.kind!=viewer::HouseFloorplan::Kind::AuthoredBuilding)
            layout=lowerSanctuary(scene_,plan); // Older maps used the terrain beneath a generated slab.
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
        if (auto house=startingLayout(name,layout.rooms,rooms,rng)) options.push_back(std::move(*house));
    }
    scene_.floorplans->pinBuildings({});
    scene_.floorplans->update({});
    // Bound the network annotation list even if a different publication adds doors.
    if (entrances_.size()>6) throw std::runtime_error("Unexpected Basilica entrance count");
    if (churchPoints_.size()<config_.garrison.cap)
        throw std::runtime_error("Missing Basilica or insufficient connected garrison positions ("+
            std::to_string(churchPoints_.size())+")");
    reserveHouses(options);
}

std::optional<CampaignSession::House> CampaignSession::startingLayout(const std::string& name,
        const std::map<std::size_t,std::vector<glm::vec3>>& positions,
        const std::vector<std::size_t>& rooms, std::mt19937& rng) const {
    // The seed changes which valid layout wins, never whether a house qualifies.
    const auto* graph=scene_.floorplans->navigationGraph(name);
    const auto* tool=scene_.initialInventory.definition(config_.houseItem);
    if (!tool || tool->inventory().model.parts.empty())
        throw std::runtime_error("Missing campaign house item model: "+config_.houseItem);
    const auto bounds=viewer::itemModelBounds(tool->inventory().model);
    const auto half=(bounds.maximum-bounds.minimum)*.5f;
    constexpr glm::vec3 up{0,1,0};
    const auto yaw=glm::radians(scene_.spawnOrientation.x);
    const glm::vec3 forward{std::cos(yaw),0,std::sin(yaw)};
    const auto right=glm::cross(forward,up);
    for (auto safe : rooms) for (auto feet : positions.at(safe)) {
        House house{name,feet,{}, {}, {}};
        for (auto room : rooms) if (room!=safe)
            for (auto p : positions.at(room))
                if (glm::distance(p,feet)>=config_.enemyDistance) house.enemies.push_back(p);
        if (house.enemies.size()<config_.perHouse) continue;
        const auto supported=[&](glm::vec3 p) {
            return graph->roomAt(p)==safe &&
                scene_.collision->staticGroundAt(p.x,p.z,feet.y-.06f,feet.y).has_value();
        };
        // Lay the shaft across the player's view, clear of their capsule.
        // Any candidate can become one of the first houses after shuffling.
        for (auto direction : {forward,right,-right,-forward}) {
            const auto along=glm::cross(up,direction);
            const auto center=feet+direction*.72f;
            house.tool={center+up*half.z,half,glm::quat_cast(glm::mat3(direction,along,up))};
            if (!supported(center) || !supported(center+along*half.y) || !supported(center-along*half.y) ||
                !scene_.collision->contacts(house.tool).empty()) continue;
            const auto can=feet+direction*.48f+along*.24f;
            if (!config_.sprayCans.empty() &&
                (!supported(can) || !scene_.collision->contacts(can,.05f,.22f).empty())) continue;
            house.spray=can+up*.1f;
            std::shuffle(house.enemies.begin(),house.enemies.end(),rng);
            house.enemies.resize(config_.perHouse);
            return house;
        }
    }
    return {};
}

void CampaignSession::reserveHouses(std::vector<House>& options) {
    std::mt19937 rng(seed("houses"));
    // Give every checked home a chance to be the solo start, including those
    // with one usable exit. Only the reserved cluster is pinned at deployment.
    std::shuffle(options.begin(),options.end(),rng);
    if (config_.housePoolSize) {
        if (options.size()<config_.housePoolSize)
            throw std::runtime_error("Need "+std::to_string(config_.housePoolSize)+" starting houses, found "+
                std::to_string(options.size())+" with safe rooms and street access");
        options.resize(config_.housePoolSize);
    }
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
    if (config_.neighborWeapons) reserveGunHouses(options);
}

void CampaignSession::reserveGunHouses(const std::vector<House>& options) {
    // Keep the start draw unchanged. Use separate, already inspected rooms
    // for the guns so neither a teammate nor a late join starts on top of one.
    std::mt19937 loot(seed("houses/weapons"));
    std::vector<const House*> available;
    for (const auto& option:options)
        if (std::none_of(houses_.begin(),houses_.end(),[&](const auto& h) { return h.name==option.name; }))
            available.push_back(&option);
    const auto distance=[&](std::size_t slot,const House& h) {
        return glm::distance(xz(houses_[slot].feet),xz(h.feet));
    };
    for (std::size_t slot=0;slot<houses_.size();++slot) {
        std::partial_sort(available.begin(),available.begin()+4,available.end(),
            [&](const House* a,const House* b) { return distance(slot,*a)<distance(slot,*b); });
        std::shuffle(available.begin(),available.begin()+4,loot);
        gunHouses_.push_back({*available[0],*available[1]});
        available.erase(available.begin(),available.begin()+2);
    }

    // Overlapping neighborhoods can leave the last arrival a long way
    // from either gun. Exchange claims only if the longer walk shrinks.
    bool changed;
    do {
        changed=false;
        for (std::size_t i=0;i<gunHouses_.size();++i)
            for (std::size_t j=0;j<i;++j)
                for (auto& a:gunHouses_[i]) for (auto& b:gunHouses_[j]) {
                    if (std::max(distance(i,b),distance(j,a))>=std::max(distance(i,a),distance(j,b))) continue;
                    std::swap(a,b);
                    changed=true;
                }
    } while (changed);
    for (std::size_t i=0;i<gunHouses_.size();++i) {
        auto& pair=gunHouses_[i];
        if (distance(i,pair[0])>distance(i,pair[1])) std::swap(pair[0],pair[1]);
    }
}

std::map<std::string,viewer::CollisionBox> CampaignSession::spawnClearance() const {
    std::map<std::string,viewer::CollisionBox> result;
    if (mission_!=0) return result;
    // Another player can trigger furnishing before the assigned survivor joins.
    // Keep a standing player's width clear to the full length of the tool.
    // The spray can sits between the player and the handle.
    const viewer::FPSConfig player;
    const glm::vec3 half{player.radius,player.height*.5f,player.radius};
    const auto protect=[&](const House& house) {
        const auto [low,high]=viewer::collisionBoxBounds(house.tool);
        const auto a=glm::min(house.feet,low), b=glm::max(house.feet,high);
        const auto center=(a+b)*.5f+glm::vec3(0,half.y,0);
        result.emplace(house.name,viewer::CollisionBox{center,half+(b-a)*.5f});
    };
    for (const auto& house:houses_) protect(house);
    for (const auto& pair:gunHouses_) for (const auto& house:pair) protect(house);
    return result;
}

void CampaignSession::prepareTruck() {
    const bool home = mission_==2;
    const auto& road = home ? config_.basilicaRoad : config_.road;
    const auto direction = road[1]-road[0];
    // A parked truck stays static until someone takes the controls. Align
    // its tyre plane to the road so both cab doors are reachable on slopes.
    const auto p = road.front();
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
    viewer::groundParkedVehicle(*scene_.vehicles, *truck_, *scene_.collision);
}
} // namespace multiplayer
