#include "campaign_session.hpp"
#include "building_footprints.hpp"
#include "inventory/item_config.hpp"
#include "melee_grip.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
namespace {
bool atExtraction(glm::vec3 feet,glm::vec3 extraction) {
    return glm::length(glm::vec2(feet.x-extraction.x,feet.z-extraction.z))<=15 && std::abs(feet.y-extraction.y)<5;
}
}
CampaignSession::CampaignSession(Scene& scene) : scene_(scene) {
    std::vector<std::string> candidates;
    for (const auto& [name,use]:scene.model.buildingUses) {
        if (use.type=="house" || use.type=="detached" || use.type=="residential") candidates.push_back(name);
        if (use.type=="basilica") church_=name;
    }
    if (church_.empty()) throw std::runtime_error("Máriabesnyő campaign requires the Basilica building metadata");
    candidates.push_back(church_);
    scene.floorplans->pinBuildings(candidates); scene.floorplans->update({});
    for (const auto& name:candidates) {
        const auto found=scene.floorplans->resident().find(name);
        if (found==scene.floorplans->resident().end()) continue;
        auto points=indoorPoints(found->second);
        if (name==church_) churchPoints_=std::move(points);
        else if (found->second.kind==viewer::HouseFloorplan::Kind::FamilyHouse && points.size()>=21) {
            houses_.push_back(name); housePoints_.push_back(std::move(points));
        }
    }
    if (houses_.empty() || churchPoints_.size()<20) throw std::runtime_error("Campaign map has insufficient safe house/church spawn positions");
    const auto low=scene.model.boundsMin, high=scene.model.boundsMax;
    extraction_=outdoorPoint({high.x-22,(low.z+high.z)*.5f},3);
    scene.floorplans->pinBuildings({}); scene.floorplans->update({});
}
std::vector<glm::vec3> CampaignSession::indoorPoints(const viewer::HouseFloorplan& plan) const {
    std::vector<glm::vec3> result;
    // A separated ground-floor grid avoids partitions, door leaves and stairs.
    for (float z=plan.minimum.z+.8f;z<plan.maximum.z-.8f;z+=.85f)
        for (float x=plan.minimum.x+.8f;x<plan.maximum.x-.8f;x+=.85f) {
            glm::vec3 feet{x,plan.floor+.03f,z};
            if (!plan.contains({x,z})) continue;
            const auto ground=scene_.collision->groundAt(x,z,plan.floor-.15f,plan.floor+.15f);
            if (!ground || ground->normal.y<.8f) continue;
            feet.y=ground->height+.025f;
            if (!scene_.collision->contacts(feet,.32f,1.85f).empty()) continue;
            result.push_back(feet);
        }
    return result;
}
glm::vec3 CampaignSession::outdoorPoint(glm::vec2 point,float clearance) const {
    // Bound the search to the requested neighborhood; never silently spawn on a roof.
    for (float radius=0;radius<=30;radius+=2)
        for (int step=0;step<(radius==0?1:24);++step) {
            const float angle=float(step)*6.2831853f/24;
            const glm::vec2 p=point+glm::vec2(std::cos(angle),std::sin(angle))*radius;
            if (p.x<scene_.model.boundsMin.x+3 || p.x>scene_.model.boundsMax.x-3 ||
                p.y<scene_.model.boundsMin.z+3 || p.y>scene_.model.boundsMax.z-3) continue;
            const auto ground=scene_.collision->groundAt(p.x,p.y,scene_.model.boundsMin.y-1,scene_.model.boundsMax.y+1,true);
            if (!ground || ground->normal.y<.9f) continue;
            const glm::vec3 feet{p.x,ground->height+.03f,p.y};
            if (scene_.floorplans->footprints().find(feet) || !scene_.collision->contacts(feet,clearance,2.5f).empty()) continue;
            return feet;
        }
    throw std::runtime_error("No clear outdoor campaign location near the requested point");
}
void CampaignSession::addItem(const std::string& id,const char* directory,int quantity,glm::vec3 feet,
                              std::optional<viewer::WeaponItem> weapon,bool supply) {
    auto item=viewer::loadItem(resourceRoot()/directory,id);
    if (id=="hunting_knife") item=item.withCrafting(item.inventory().model,{viewer::modelYMeleeGrip({0,-.06f,0})});
    // Keep each physical copy addressable even when one survivor collects
    // the whole cache or picks up another survivor's starting kit.
    const auto copy = ++itemCounts_[id];
    if (copy > 1) item = item.renamed(id + "_" + std::to_string(copy));
    if (supply) {
        const auto tag="campaign_supply_"+std::to_string(supplyTags_.size());
        item=item.withTag(tag); supplyTags_.push_back(tag);
    }
    scene_.groundItems->add(item,item.inventory().stackable?quantity:0,weapon,feet+glm::vec3(0,.3f,0));
}
void CampaignSession::prepare(std::uint32_t mission,std::size_t players) {
    if (mission>=campaignMissionCount || !players || players>maxPlayers) throw std::runtime_error("Invalid campaign deployment");
    mission_=mission; spawns_.clear(); buildings_.clear(); garrison_.clear(); supplyTags_.clear(); collected_.clear();
    itemCounts_.clear();
    startingHousePoints_.clear();
    remaining_=0;
    // Fixed slots survive every retry. Retire physics before starting a new life.
    for (std::size_t id=0;id<scene_.zombies.instances.size();++id) {
        scene_.zombies.removeRagdoll(id); scene_.zombies.setInteriorSleeping(id,true);
    }
    for (const auto& pose:scene_.groundItems->poses()) scene_.groundItems->erase(pose.entry.id);
    for (std::size_t car=0;car<vehicleStarts_.size();++car) {
        scene_.vehicles->setDriven(car,false); scene_.vehicles->setPose(car,vehicleStarts_[car],{});
    }
    if (truck_ && mission!=1) {
        // Network vehicle IDs remain stable. Other mission setups have no truck;
        // park its dormant replica below the world instead of recycling the ID.
        auto pose=vehicleStarts_.at(*truck_);
        const glm::vec3 delta{0,scene_.model.boundsMin.y-1000-pose.chassis.center.y,0};
        pose.chassis.center+=delta;
        for (auto& wheel:pose.wheels) wheel[3]+=glm::vec4(delta,0);
        scene_.vehicles->setPose(*truck_,pose,{});
    }
    if (mission==0) {
        if (houses_.size()<players) throw std::runtime_error("Not enough separate family houses for this team");
        std::vector<std::size_t> order(houses_.size());
        for (std::size_t i=0;i<order.size();++i) order[i]=i;
        std::shuffle(order.begin(),order.end(),random_);
        for (std::size_t slot=0;slot<players;++slot) buildings_.push_back(houses_[order[slot]]);
        scene_.floorplans->pinBuildings(buildings_); scene_.floorplans->update({});
        for (std::size_t slot=0;slot<players;++slot) {
            auto points=housePoints_[order[slot]];
            std::shuffle(points.begin(),points.end(),random_);
            spawns_.push_back(points.back()); points.pop_back();
            startingHousePoints_.push_back(std::move(points));
        }
        target_=extraction_;
    } else {
        for (std::size_t slot=0;slot<players;++slot)
            spawns_.push_back(outdoorPoint({extraction_.x-4-float(slot%4)*1.4f,extraction_.z-3+float(slot/4)*1.4f}));
        if (mission==1) {
            glm::vec3 cache{}; bool found=false;
            std::uniform_real_distribution<float> x(scene_.model.boundsMin.x+80,scene_.model.boundsMax.x-80);
            std::uniform_real_distribution<float> z(scene_.model.boundsMin.z+80,scene_.model.boundsMax.z-80);
            for (int attempt=0;attempt<200 && !found;++attempt) try {
                cache=outdoorPoint({x(random_),z(random_)},4);
                found=glm::distance(cache,extraction_)>150;
            } catch (const std::runtime_error&) {}
            if (!found) throw std::runtime_error("Cannot find a safe campaign supply cache");
            target_=cache;
            std::size_t type=0;
            while (type<scene_.vehicles->typeCount() && scene_.vehicles->typeConfig(type).id!="japanese_kei_truck_1990s") ++type;
            if (type==scene_.vehicles->typeCount()) throw std::runtime_error("Campaign kei truck is not installed");
            if (!truck_) {
                truck_=scene_.vehicles->add(cache+glm::vec3(0,scene_.vehicles->typeConfig(type).dimensions.y*.5f+.3f,0),0,type);
                vehicleStarts_.push_back(scene_.vehicles->pose(*truck_));
            }
            auto pose=vehicleStarts_.at(*truck_);
            const auto delta=cache+glm::vec3(0,scene_.vehicles->typeConfig(type).dimensions.y*.5f+.3f,0)-pose.chassis.center;
            pose.chassis.center+=delta;
            for (auto& wheel:pose.wheels) wheel[3]+=glm::vec4(delta,0);
            scene_.vehicles->setPose(*truck_,pose,{}); vehicleStarts_[*truck_]=pose;
            std::size_t n=0;
            const auto place=[&] { const auto i=n++; return outdoorPoint({cache.x+5+float(i%5)*.6f,cache.z-2+float(i/5)*.7f},.2f); };
            for (int i=0;i<2;++i) addItem("submachine_gun","storage/weapons",1,place(),viewer::WeaponItem{1,30,0},true);
            for (int i=0;i<4;++i) addItem("pistol","storage/weapons",1,place(),viewer::WeaponItem{0,12,0},true);
            addItem("he_grenade","storage/weapons",1,place(),viewer::WeaponItem{4,1,0},true);
            addItem("he_grenades","storage/ammo",5,place(),{},true);
            for (int i=0;i<2;++i) addItem("hunting_knife","storage/items",1,place(),{},true);
            for (int i=0;i<4;++i) addItem("smg_rounds","storage/ammo",60,place(),{},true);
            for (int i=0;i<2;++i) addItem("pistol_rounds","storage/ammo",60,place(),{},true);
        } else {
            buildings_.push_back(church_); scene_.floorplans->pinBuildings(buildings_); scene_.floorplans->update({});
            auto points=churchPoints_; std::shuffle(points.begin(),points.end(),random_);
            const auto count=std::min<std::size_t>(40,points.size());
            for (std::size_t id=0;id<count;++id) {
                scene_.zombies.respawnZombie(id,glm::translate(glm::mat4(1),points[id])); garrison_.push_back(id);
            }
            remaining_=count; target_=points.front();
        }
    }
    scene_.floorplans->pinBuildings(buildings_);
}
glm::vec3 CampaignSession::spawn(std::size_t slot) {
    const auto feet=spawns_.at(slot);
    if (mission_==0) {
        // The knife is already solid when deployment checks the player's capsule.
        const float reach = viewer::FPSConfig{}.radius + .10f;
        auto knife = feet + glm::vec3(reach,0,0);
        for (const auto offset : {glm::vec3(reach,0,0), glm::vec3(-reach,0,0),
                                  glm::vec3(0,0,reach), glm::vec3(0,0,-reach)}) {
            if (!scene_.collision->contacts(feet+offset,.08f,.55f).empty()) continue;
            knife = feet + offset;
            break;
        }
        addItem("hunting_knife","storage/items",1,knife);
        for (std::size_t n=0;n<20;++n) {
            const auto id=slot*20+n;
            scene_.zombies.removeRagdoll(id); scene_.zombies.setInteriorSleeping(id,true);
            scene_.zombies.respawnZombie(id,glm::translate(glm::mat4(1),startingHousePoints_.at(slot)[n]));
        }
    } else if (mission_==2) {
        addItem("submachine_gun","storage/weapons",1,feet+glm::vec3(0,0,.7f),viewer::WeaponItem{1,30,0});
        addItem("smg_rounds","storage/ammo",60,feet+glm::vec3(.4f,0,.7f));
        addItem("hunting_knife","storage/items",1,feet+glm::vec3(-.4f,0,.7f));
    }
    return feet;
}
bool CampaignSession::update(const std::vector<CampaignParticipant>& players) {
    if (players.empty()) return false;
    if (mission_==1) {
        for (const auto& tag:supplyTags_) for (const auto& player:players) {
            if (player.inventory->hasTag(tag) || (player.weapons->craftedItem() && player.weapons->craftedItem()->hasTag(tag))) collected_.insert(tag);
        }
        if (collected_.size()!=supplyTags_.size() || !truck_ || !atExtraction(scene_.vehicles->pose(*truck_).chassis.center,extraction_)) return false;
    }
    if (mission_==2) {
        remaining_=0;
        for (const auto id:garrison_) {
            const auto& actor=scene_.zombies.instances[id];
            if (!actor.ragdoll && !actor.removed) ++remaining_;
        }
        if (remaining_) return false;
    }
    return std::all_of(players.begin(),players.end(),[&](const auto& player) { return player.alive && atExtraction(player.feet,extraction_); });
}
std::string CampaignSession::objective() const {
    if (mission_==1) return "Supplies gathered: "+std::to_string(collected_.size())+" / "+std::to_string(supplyTags_.size())+". Return the kei truck and every survivor to eastern extraction.";
    if (mission_==2 && remaining_) return "Basilica garrison: "+std::to_string(remaining_)+" zombies remaining. Then return to eastern extraction.";
    return "Bring every survivor to eastern extraction (15 m radius).";
}
} // namespace multiplayer
