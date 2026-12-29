#include "campaign_session.hpp"
#include "inventory_state.hpp"
#include "inventory/item_config.hpp"
#include "melee_grip.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace multiplayer {
namespace {
constexpr const char* rackNames[]={"Firearms","Ammunition","Grenades and knives"};
std::string fraction(std::size_t n,std::size_t total) {
    return std::to_string(n)+"/"+std::to_string(total);
}
}
void CampaignSession::addItem(const std::string& id,const char* directory,int quantity,glm::vec3 feet,
                              std::optional<viewer::WeaponItem> weapon) {
    auto item=viewer::loadItem(resourceRoot()/directory,id);
    if (id=="hunting_knife") item=item.withCrafting(item.inventory().model,{viewer::modelYMeleeGrip({0,-.06f,0})});
    const auto copy=++itemCounts_[id];
    if (copy>1) item=item.renamed(id+"_"+std::to_string(copy));
    if (mission_==1) {
        const auto tag="campaign_supply_"+std::to_string(supplies_.size());
        item=item.withTag(tag);
        const auto rack = id=="smg_rounds" || id=="pistol_rounds" ? 1u :
                          id=="submachine_gun" || id=="pistol" ? 0u : 2u;
        const auto name = id=="submachine_gun" ? "SMG" : id=="pistol" ? "pistol" :
            id=="smg_rounds" ? "SMG ammo" : id=="pistol_rounds" ? "pistol ammo" :
            id=="hunting_knife" ? "knife" : id=="he_grenade" ? "grenade" : "grenade stack";
        supplies_.push_back({tag,name,rack});
    }
    scene_.groundItems->add(item,item.inventory().stackable?quantity:0,weapon,feet+glm::vec3(0,.3f,0));
}
void CampaignSession::placeSupplies() {
    // Three separated rows on the shoulder. Keep the vehicle doors clear.
    for (std::size_t i=0; i<racks_.size(); ++i)
        racks_[i]=ground(config_.cache+glm::vec2((float(i)-1)*3.6f,-3.6f));
    const auto place=[&](std::size_t rack,int index) {
        const auto center=racks_[rack];
        return ground({center.x+(index%3-1)*.65f,center.z+(index/3-.5f)*.85f},.12f);
    };
    for (int i=0;i<2;++i) addItem("submachine_gun","storage/weapons",1,place(0,i),viewer::WeaponItem{1,30,0});
    for (int i=0;i<4;++i) addItem("pistol","storage/weapons",1,place(0,i+2),viewer::WeaponItem{0,12,0});
    addItem("he_grenade","storage/weapons",1,place(2,0),viewer::WeaponItem{4,1,0});
    addItem("he_grenades","storage/ammo",5,place(2,1));
    for (int i=0;i<2;++i) addItem("hunting_knife","storage/items",1,place(2,i+3));
    for (int i=0;i<4;++i) addItem("smg_rounds","storage/ammo",60,place(1,i));
    for (int i=0;i<2;++i) addItem("pistol_rounds","storage/ammo",60,place(1,i+4));
}

void CampaignSession::capture(CampaignCheckpoint& state) const {
    state.deployedCount=teamAtStart_;
    state.firstActor=first_;
    state.issued=state.collected=0;
    for (auto slot:deployed_) state.issued|=1u<<slot;
    for (std::size_t i=0;i<supplies_.size();++i) if (collected_.count(supplies_[i].tag)) state.collected|=1u<<i;
    state.actors.clear();
    for (std::size_t id=0;id<scene_.zombies.instances.size();++id) {
        const auto& actor=scene_.zombies.instances[id];
        if (actor.removed || actor.ragdoll) continue;
        CampaignActor saved;
        saved.id=id;
        saved.placement=actor.restRoot;
        if (const auto* injury=scene_.zombies.damage().injury(id)) saved.health=injury->health;
        if (const auto* goal=scene_.zombies.scenarioDestination(id)) saved.destination=*goal;
        state.actors.push_back(saved);
    }
}
void CampaignSession::prepare(std::uint32_t mission,std::size_t players,const CampaignCheckpoint* prior,bool live) {
    if (mission>=campaignMissionCount || !players || players>maxPlayers) throw std::runtime_error("Invalid campaign deployment");
    mission_=mission;
    buildings_.clear();
    deployed_.clear();
    supplies_.clear();
    collected_.clear();
    itemCounts_.clear();
    search_.clear();
    garrison_=remaining_=0;
    home_=mission ? players : 0;
    team_=teamAtStart_=players;
    lull_=0;
    truckHome_=false;
    auto& zombies=scene_.zombies;
    const bool resume=prior && prior->deployedCount;
    first_=resume ? prior->firstActor : prior ? config_.missions[mission].firstActor : 0;
    if (first_+config_.missions[mission].actorSlots>config_.slots)
        throw std::runtime_error("Invalid saved campaign population");
    if (!live) {
        for (std::size_t id=0;id<zombies.instances.size();++id) {
            zombies.removeRagdoll(id);
            zombies.setInteriorSleeping(id,true);
        }
        std::vector<std::optional<glm::vec3>> goals(zombies.instances.size());
        if (prior) for (const auto& actor:prior->actors) {
            zombies.respawnZombie(actor.id,actor.placement,actor.health);
            goals.at(actor.id)=actor.destination;
        }
        zombies.setScenarioRoutes(goals);
        for (const auto& pose:scene_.groundItems->poses()) scene_.groundItems->erase(pose.entry.id);
        if (prior && !resume) applyGround(*scene_.groundItems,scene_.initialInventory,prior->ground);
    }
    if (mission==0) for (const auto& house : houses_) buildings_.push_back(house.name);
    if (mission==2) buildings_.push_back(config_.church);
    scene_.floorplans->pinBuildings(buildings_);
    scene_.floorplans->update({});
    target_=mission==0 ? extraction_ : mission==1 ? cache_ : church_;
    if (mission && (!live || !truck_)) prepareTruck();
    if (mission==1) placeSupplies();
    if (mission==2) {
        remaining_=garrison_=config_.garrison.countFor(config_.garrisonSolo,players);
        if (!resume) for (std::size_t id=0; id<garrison_; ++id)
            scene_.zombies.respawnZombie(first_+id,glm::translate(glm::mat4(1),churchPoints_.at(id)));
    }
    if (!resume) spawnGroups(players,first_+(mission==0 ? maxPlayers*config_.perHouse : garrison_));
    else {
        for (std::size_t i=0;i<maxPlayers;++i) if (prior->issued&(1u<<i)) deployed_.insert(i);
        for (std::size_t i=0;i<supplies_.size();++i) if (prior->collected&(1u<<i)) collected_.insert(supplies_[i].tag);
        applyGround(*scene_.groundItems,scene_.initialInventory,prior->ground);
        if (mission==2) updateGarrison();
    }
}
glm::vec3 CampaignSession::spawn(std::size_t slot) {
    const auto feet=mission_==0 ? houses_.at(slot).feet : spawns_.at(slot);
    if (!deployed_.insert(slot).second) return feet;
    if (mission_==0) {
        const auto& house=houses_.at(slot);
        addItem("hunting_knife","storage/items",1,house.knife);
        for (std::size_t i=0; i<house.enemies.size(); ++i)
            scene_.zombies.respawnZombie(slot*config_.perHouse+i,glm::translate(glm::mat4(1),house.enemies[i]));
    } else if (mission_==2) {
        addItem("submachine_gun","storage/weapons",1,feet+glm::vec3(0,0,.7f),viewer::WeaponItem{1,30,0});
        addItem("smg_rounds","storage/ammo",60,feet+glm::vec3(.4f,0,.7f));
        addItem("hunting_knife","storage/items",1,feet+glm::vec3(-.4f,0,.7f));
    }
    return feet;
}

std::string CampaignSession::missing(std::optional<std::size_t> rack) const {
    std::map<std::string,int> names;
    for (const auto& supply : supplies_)
        if ((!rack || *rack==supply.rack) && !collected_.count(supply.tag)) ++names[supply.name];
    std::string result;
    for (const auto& [name,n] : names) {
        if (!result.empty()) result+=", ";
        if (n>1) result+=std::to_string(n)+"x ";
        result+=name;
    }
    return result;
}
std::optional<std::size_t> CampaignSession::nearbyRack(glm::vec3 feet,bool onFoot) const {
    if (mission_!=1 || !onFoot) return {};
    for (std::size_t i=0; i<racks_.size(); ++i)
        if (glm::distance(feet,racks_[i])<1.75f && !missing(i).empty()) return i;
    return {};
}
void CampaignSession::interact(MissionAction action,glm::vec3 feet,bool onFoot,
                               viewer::PlayerInventory& inventory,viewer::Weapons& weapons) {
    if (action!=MissionAction::TakeSupplies) return;
    const auto rack=nearbyRack(feet,onFoot);
    if (!rack) return;
    for (const auto& item : scene_.groundItems->nearby(feet)) {
        const auto found=std::find_if(supplies_.begin(),supplies_.end(),[&](const auto& s) {
            return s.rack==*rack && !collected_.count(s.tag) && item.item.hasTag(s.tag);
        });
        if (found!=supplies_.end() && scene_.groundItems->takeToBackpack(item.id,inventory,weapons,feet))
            collected_.insert(found->tag);
    }
}
void CampaignSession::describe(MissionStatus& result,glm::vec3 feet,bool onFoot) const {
    result.interaction.reset();
    result.locations.push_back({extraction_,mission_==0 ? "Extraction" : config_.checkpointLabel,config_.radius});
    const auto home=fraction(home_,team_)+" home";
    if (mission_==0) {
        result.objective="Reach extraction   /   "+home;
        if (atExtraction(feet)) result.hint="Wait for the other survivors in the circle.";
        else if (std::any_of(houses_.begin(),houses_.end(),[&](const auto& h) { return glm::distance(feet,h.feet)<10; }))
            result.hint="Take the knife and find a way outside. You can avoid the crowds.";
        else result.hint=std::to_string(std::lround(glm::distance(feet,extraction_)))+" m to the western clearing. No kills required.";
    } else {
        const auto truck=scene_.vehicles->pose(*truck_).chassis.center;
        if (mission_==1) {
            result.objective=fraction(collected_.size(),supplies_.size())+" supplies   /   "+
                (truckHome_ ? "Truck home" : "Return truck")+"   /   "+home;
            result.locations.push_back({cache_,config_.cacheLabel});
            result.locations.push_back({truck,"Kei truck"});
            for (std::size_t i=0; i<racks_.size(); ++i)
                if (!missing(i).empty()) result.locations.push_back({racks_[i],rackNames[i]});
            if (const auto rack=nearbyRack(feet,onFoot)) {
                result.interaction=MissionAction::TakeSupplies;
                result.hint=std::string(rackNames[*rack])+"   /   J  Take what fits   /   "+missing(*rack);
            } else if (collected_.size()<supplies_.size()) {
                if (glm::distance(feet,cache_)<10.f)
                    result.hint=onFoot ? "Collect supplies from the three racks on the north shoulder." :
                        "Get out to collect the remaining supplies on the north shoulder.";
                else result.hint=collected_.empty() ? "Find the agents' truck on the northwest ridge. F4 shows the driving route." : "Missing "+missing();
            }
            else if (truckHome_) result.hint="Gather everyone inside the field HQ circle.";
            else result.hint="Follow the marked route back to field HQ.";
        } else {
            result.objective=remaining_ ? "Garrison remaining   /   "+std::to_string(remaining_) : "Get everyone home   /   "+home;
            result.locations.push_back({church_,config_.churchLabel});
            result.locations.push_back({truck,"Kei truck"});
            for (auto door : entrances_) result.locations.push_back({door,"Entrance"});
            for (auto area : search_) result.locations.push_back({area,"Last seen",6});
            if (!search_.empty()) result.hint="Last known areas marked on F4. Check outside too.";
            else if (!remaining_) result.hint="Return to field HQ. You can bypass the patrol.";
            else if (atExtraction(feet)) result.hint="Collect your kit. Take the truck or go on foot.";
            else result.hint="Clear the Basilica garrison. The road patrol is optional.";
        }
    }
}
} // namespace multiplayer
