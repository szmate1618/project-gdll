#include "campaign_session.hpp"
#include "inventory_state.hpp"
#include "melee_grip.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace multiplayer {
namespace {
std::string fraction(std::size_t n,std::size_t total) {
    return std::to_string(n)+"/"+std::to_string(total);
}
void placeHouseGun(viewer::GroundItems& items,const viewer::Item& gun,const viewer::CollisionBox& tool,
                   glm::vec3 center) {
    // A gun on its side has its long Z axis along the checked axe shaft
    // and its thin X axis up. The pistol uses the clear standing spot.
    const auto axes=glm::mat3_cast(tool.rotation);
    const auto rotation=glm::quat_cast(glm::mat3(axes[2],axes[0],axes[1]));
    const viewer::WeaponItem loaded{viewer::nativeWeaponSlot(gun).value(),gun.gameplay().magazineCapacity,0};
    items.add(gun,0,loaded,center,{},rotation);
}
}
viewer::Item CampaignSession::makeItem(const std::string& prototype) {
    const auto* definition=scene_.initialInventory.definition(prototype);
    if (!definition) throw std::runtime_error("Missing campaign item: "+prototype);
    auto item=*definition;
    if (prototype=="hunting_knife") item=item.withCrafting(item.inventory().model,{viewer::modelYMeleeGrip({0,-.06f,0})});
    if (prototype=="reference_axe") item=item.withCrafting(item.inventory().model,{viewer::modelYMeleeGrip()});
    if (lastItemId_==std::numeric_limits<std::uint64_t>::max())
        throw std::runtime_error("Campaign item IDs exhausted");
    return item.renamed(std::to_string(++lastItemId_));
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
    search_.clear();
    garrison_=remaining_=0;
    home_=mission==2 || (mission==1 && config_.supplyStart==config_.checkpoint) ? players : 0;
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
    if (mission==0) {
        for (const auto& house : houses_) buildings_.push_back(house.name);
        for (const auto& pair:gunHouses_) for (const auto& house:pair) buildings_.push_back(house.name);
    }
    if (mission==2) buildings_.push_back(config_.church);
    scene_.floorplans->pinBuildings(buildings_);
    scene_.floorplans->update({});
    target_=mission==0 ? escapeExit_ : mission==1 ? cache_ : church_;
    if (mission && (!live || !truck_)) prepareTruck();
    if (resume) applyGround(*scene_.groundItems,scene_.initialInventory,prior->ground);
    if (mission==1) placeSupplies(resume ? prior : nullptr);
    if (mission==2) {
        remaining_=garrison_=config_.garrison.countFor(config_.garrisonSolo,players);
        if (!resume) for (std::size_t id=0; id<garrison_; ++id)
            scene_.zombies.respawnZombie(first_+id,glm::translate(glm::mat4(1),churchPoints_.at(id)));
    }
    if (!resume) spawnGroups(players,first_+(mission==0 ? maxPlayers*config_.perHouse : garrison_));
    else {
        for (std::size_t i=0;i<maxPlayers;++i) if (prior->issued&(1u<<i)) deployed_.insert(i);
        for (std::size_t i=0;i<supplies_.size();++i) if (prior->collected&(1u<<i)) collected_.insert(supplies_[i].tag);
        if (mission==2) updateGarrison();
    }
}
CampaignSpawn CampaignSession::spawn(std::size_t slot,bool newOperator,const std::function<void()>& beforeIssue) {
    const auto feet=mission_==0 ? houses_.at(slot).feet :
        mission_==1 ? supplySpawns_.at(slot) : hqSpawns_.at(slot);
    CampaignSpawn result{feet,{}};
    // A replacement operator can inherit a previously looted house.
    if (mission_==0 && newOperator && !config_.equippedItem.empty())
        result.equipped=makeItem(config_.equippedItem);
    if (deployed_.count(slot)) {
        if (result.equipped && beforeIssue) beforeIssue();
        return result;
    }
    if (mission_==0) {
        const auto& house=houses_.at(slot);
        const auto tool=makeItem(config_.houseItem);
        std::optional<viewer::Item> spray;
        if (slot<config_.sprayCans.size()) spray=makeItem(config_.sprayCans[slot]);
        std::optional<std::array<viewer::Item,3>> guns;
        if (config_.neighborWeapons)
            guns=std::array{makeItem("pistol"),makeItem("pistol"),makeItem("shotgun")};
        if (beforeIssue) beforeIssue();
        scene_.groundItems->add(tool,0,{},house.tool.center,{},house.tool.rotation);
        if (spray) scene_.groundItems->add(*spray,0,{},house.spray);
        if (guns) {
            const auto& pair=gunHouses_.at(slot);
            for (std::size_t i=0;i<pair.size();++i)
                placeHouseGun(*scene_.groundItems,(*guns)[i],pair[i].tool,pair[i].feet+glm::vec3(0,.025f,0));
            placeHouseGun(*scene_.groundItems,(*guns)[2],pair[0].tool,pair[0].tool.center);
        }
        for (std::size_t i=0; i<house.enemies.size(); ++i)
            scene_.zombies.respawnZombie(slot*config_.perHouse+i,glm::translate(glm::mat4(1),house.enemies[i]));
    } else if (mission_==2) {
        const auto gun=makeItem("submachine_gun"), rounds=makeItem("smg_rounds"), knife=makeItem("hunting_knife");
        if (beforeIssue) beforeIssue();
        scene_.groundItems->add(gun,0,viewer::WeaponItem{1,30,0},feet+glm::vec3(0,.3f,.7f));
        scene_.groundItems->add(rounds,60,{},feet+glm::vec3(.4f,.3f,.7f));
        scene_.groundItems->add(knife,0,{},feet+glm::vec3(-.4f,.3f,.7f));
    }
    deployed_.insert(slot);
    return result;
}

std::string CampaignSession::missing(std::optional<std::size_t> stop) const {
    std::map<std::string,int> names;
    for (const auto& supply : supplies_)
        if ((!stop || *stop==supply.stop) && !collected_.count(supply.tag)) ++names[supply.name];
    std::string result;
    for (const auto& [name,n] : names) {
        if (!result.empty()) result+=", ";
        if (n>1) result+=std::to_string(n)+"x ";
        result+=name;
    }
    return result;
}
void CampaignSession::describe(MissionStatus& result,glm::vec3 feet,bool onFoot) const {
    result.locations.push_back({extraction(),mission_==0 ? "Extraction" : config_.checkpointLabel,config_.radius});
    const auto home=fraction(home_,team_)+" home";
    if (mission_==0) {
        result.objective="Reach extraction   /   "+home;
        if (atExtraction(feet)) result.hint="Wait for the other survivors in the circle.";
        else if (std::any_of(houses_.begin(),houses_.end(),[&](const auto& h) { return glm::distance(feet,h.feet)<10; }))
            result.hint=config_.equippedItem.empty() ? "Take the knife and find a way outside. You can avoid the crowds." :
                "Aim at the axe and press H to equip it, or head outside with your knife.";
        else result.hint=std::to_string(std::lround(glm::distance(feet,escapeExit_)))+
            (config_.extraction==config_.checkpoint ? " m to extraction. No kills required." :
             " m to the rail bridge. Stay south of the tracks.");
    } else {
        const auto truck=scene_.vehicles->pose(*truck_).chassis.center;
        if (mission_==1) {
            result.objective=std::string(truckHome_ ? "Truck home" : "Return truck")+"   /   "+home+
                "   /   "+fraction(collected_.size(),supplies_.size())+(config_.optionalSupplies ? " optional supplies" : " supplies");
            result.locations.push_back({cache_,config_.cacheLabel});
            result.locations.push_back({truck,"Kei truck"});
            for (std::size_t i=0;i<stops_.size();++i)
                result.locations.push_back({stops_[i],config_.supplyStops[i].label});
            if (truckHome_ && (config_.optionalSupplies || collected_.size()==supplies_.size())) {
                result.hint="Gather everyone inside the field HQ circle.";
            } else if (!stops_.empty() && glm::distance(feet,stops_.back())<105.f && !missing(stops_.size()).empty()) {
                result.hint=onFoot ? "The yard crates are uphill from the southeast gate." :
                    "Park by the southeast gate. Collect the fenced yard supplies on foot.";
            } else if (glm::distance(feet,cache_)<10.f && !missing(0).empty()) {
                result.hint="Check the crates north of the track. F4 shows the return route.";
            } else if (!config_.optionalSupplies && collected_.size()<supplies_.size()) {
                result.hint=collected_.empty() ? "Find the agents' truck on the northwest ridge." : "Missing "+missing();
            } else if (onFoot && glm::distance(feet,truck)>12.f) {
                result.hint="Find the kei truck on F4 and bring it back to field HQ.";
            } else result.hint="Follow the marked route back to field HQ.";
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
