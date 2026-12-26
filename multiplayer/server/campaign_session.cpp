#include "campaign_session.hpp"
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

void CampaignSession::prepare(std::uint32_t mission,std::size_t players,bool earnedDecoy) {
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
    team_=players;
    charge_=lull_=cueTime_=0;
    ignited_=charged_=truckHome_=entered_=false;
    decoyState_=earnedDecoy && mission==2 ? Decoy::Available : Decoy::None;
    for (std::size_t id=0;id<scene_.zombies.instances.size();++id) {
        scene_.zombies.removeRagdoll(id);
        scene_.zombies.setInteriorSleeping(id,true);
    }
    for (const auto& pose:scene_.groundItems->poses()) scene_.groundItems->erase(pose.entry.id);
    if (mission==0) for (const auto& house : houses_) buildings_.push_back(house.name);
    if (mission==2) buildings_.push_back(config_.church);
    scene_.floorplans->pinBuildings(buildings_);
    scene_.floorplans->update({});
    target_=mission==0 ? extraction_ : mission==1 ? cache_ : church_;
    if (mission) prepareTruck();
    if (mission==1) placeSupplies();
    if (mission==2) {
        remaining_=garrison_=config_.garrison.forTeam(players);
        for (std::size_t id=0; id<garrison_; ++id)
            scene_.zombies.respawnZombie(id,glm::translate(glm::mat4(1),churchPoints_.at(id)));
    }
    stageGroups(players,mission==0 ? maxPlayers*config_.perHouse : garrison_);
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
std::optional<std::size_t> CampaignSession::nearbyRack(glm::vec3 feet) const {
    if (mission_!=1) return {};
    for (std::size_t i=0; i<racks_.size(); ++i)
        if (glm::distance(feet,racks_[i])<1.75f && !missing(i).empty()) return i;
    return {};
}
std::optional<MissionAction> CampaignSession::interaction(glm::vec3 feet,bool onFoot) const {
    if (onFoot && nearbyRack(feet)) return MissionAction::TakeSupplies;
    if (decoyState_==Decoy::Available && onFoot && glm::distance(feet,decoy_)<=4) return MissionAction::ArmDecoy;
    if (decoyState_==Decoy::Armed) return MissionAction::TriggerDecoy;
    return {};
}
void CampaignSession::interact(MissionAction action,glm::vec3 feet,bool onFoot,
                               viewer::PlayerInventory& inventory,viewer::Weapons& weapons) {
    if (action!=interaction(feet,onFoot)) return;
    if (action==MissionAction::ArmDecoy) decoyState_=Decoy::Armed;
    if (action==MissionAction::TriggerDecoy) decoyState_=Decoy::Diverted;
    if (action!=MissionAction::TakeSupplies) return;
    const auto rack=*nearbyRack(feet);
    for (const auto& item : scene_.groundItems->nearby(feet)) {
        const auto found=std::find_if(supplies_.begin(),supplies_.end(),[&](const auto& s) {
            return s.rack==rack && !collected_.count(s.tag) && item.item.hasTag(s.tag);
        });
        if (found!=supplies_.end() && scene_.groundItems->takeToBackpack(item.id,inventory,weapons,feet))
            collected_.insert(found->tag);
    }
}
void CampaignSession::describe(MissionStatus& result,glm::vec3 feet,bool onFoot) const {
    result.interaction=interaction(feet,onFoot);
    result.locations.push_back({extraction_,config_.checkpointLabel,config_.radius});
    const auto home=fraction(home_,team_)+" home";
    if (mission_==0) {
        result.objective="Reach the roadside checkpoint   /   "+home;
        if (atExtraction(feet)) result.hint="Wait for the other survivors in the circle.";
        else if (std::any_of(houses_.begin(),houses_.end(),[&](const auto& h) { return glm::distance(feet,h.feet)<10; }))
            result.hint="Take the knife and find a way outside. You can avoid the crowds.";
        else result.hint=std::to_string(std::lround(glm::distance(feet,extraction_)))+" m to the checkpoint. No kills required.";
    } else {
        const auto truck=scene_.vehicles->pose(*truck_).chassis.center;
        if (mission_==1) {
            result.objective=fraction(collected_.size(),supplies_.size())+" supplies   /   "+
                (truckHome_ ? "Truck home" : "Return truck")+"   /   "+home;
            result.locations.push_back({cache_,"Supply cache"});
            result.locations.push_back({truck,!ignited_ ? config_.cacheLabel : "Kei truck"});
            for (std::size_t i=0; i<racks_.size(); ++i)
                if (!missing(i).empty()) result.locations.push_back({racks_[i],rackNames[i]});
            if (const auto rack=nearbyRack(feet); rack && onFoot)
                result.hint=std::string(rackNames[*rack])+"   /   J  Take what fits   /   "+missing(*rack);
            else if (glm::distance(feet,cache_)<10.f) {
                if (onFoot && collected_.size()<supplies_.size()) result.hint="Supplies on the north shoulder. ";
                result.hint+=charged_ ? "Decoy charged for the Basilica." :
                    "Leave now or stay parked with a driver. Decoy "+
                    fraction(std::size_t(charge_),std::size_t(std::ceil(config_.chargeSeconds)))+" s";
            } else if (collected_.size()<supplies_.size())
                result.hint=collected_.empty() ? "Follow the road southwest to the truck. Collect all three racks." : "Missing "+missing();
            else if (truckHome_) result.hint="Gather everyone inside the checkpoint circle.";
            else result.hint=charged_ ? "Decoy charged for the Basilica." : "Follow the marked road back to the checkpoint.";
        } else {
            result.objective=remaining_ ? "Garrison remaining   /   "+std::to_string(remaining_) : "Get everyone home   /   "+home;
            result.locations.push_back({church_,config_.churchLabel});
            result.locations.push_back({truck,"Kei truck"});
            for (auto door : entrances_) result.locations.push_back({door,"Entrance"});
            for (auto area : search_) result.locations.push_back({area,"Last seen",6});
            if (decoyState_==Decoy::Available || decoyState_==Decoy::Armed)
                result.locations.push_back({decoy_,"Decoy clearing",4});
            if (decoyState_==Decoy::Armed) result.hint="Retreat, then press J to trigger the decoy before entry.";
            else if (result.interaction==MissionAction::ArmDecoy) result.hint="J  Arm decoy   /   You can trigger it remotely.";
            else if (decoyState_==Decoy::Available) result.hint="Optional decoy in the southwest clearing. Arm it before entering.";
            else if (!search_.empty()) result.hint="Last known areas marked on F4. Check outside too.";
            else if (decoyState_==Decoy::Diverted) result.hint="Patrol diverted. The truck is optional.";
            else if (entered_) result.hint="Watch the return road. You can bypass the patrol.";
            else result.hint="Collect your kit. Take the truck or go on foot.";
        }
    }
    if (cueTime_>0) result.hint=cue_+" "+result.hint;
}
} // namespace multiplayer
