#include "campaign_session.hpp"
#include "compressed_map.hpp"
#include "zombie_navigation.hpp"
#include "zombie_scenario.hpp"
#include <algorithm>
#include <cmath>

namespace multiplayer {
namespace {
glm::vec2 xz(glm::vec3 p) { return {p.x,p.z}; }
}
CampaignSession::CampaignSession(Scene& scene,const std::string& run)
    : scene_(scene), config_(campaignConfig()), run_(run) {
    if (scene.zombies.instances.size()!=config_.slots)
        throw std::runtime_error("Campaign population does not match the scenario");
    if (!scene.zombies.navigation()) {
        auto path=viewer::logicalMapPath(scene.mapSource.path());
        scene.zombies.enableNavigation(path.replace_extension(".navmesh"));
    }
    resolveMap();
}

std::uint32_t CampaignSession::seed(const std::string& name) const {
    // Separate deterministic streams for each layout and named outdoor group.
    const std::string key=run_+"/"+name;
    std::seed_seq stream(key.begin(),key.end());
    std::uint32_t value;
    stream.generate(&value,&value+1);
    return value;
}

void CampaignSession::stageGroups(std::size_t deployed,std::size_t first) {
    const auto& mission=config_.missions[mission_];
    groups_.clear();
    viewer::ZombieScenarioConfig population;
    population.seed=seed(mission.id);
    std::vector<viewer::ZombieGroupPlan> plans;
    std::size_t next=first;
    for (const auto& group : mission.groups) {
        auto horde=group.horde;
        horde.count=group.count.forTeam(deployed);
        groups_.push_back({&group,next,next+horde.count,group.event==CampaignEvent::Deploy});
        next+=horde.count;
        plans.push_back({seed(mission.id+"/"+horde.name),group.diversion});
        population.hordes.push_back(std::move(horde));
    }
    auto& zombies=scene_.zombies;
    auto actors=viewer::generateZombieScenario(*scene_.collision,scene_.model,&zombies.navigation()->mesh(),population,plans);
    std::vector<std::optional<glm::vec3>> routes(config_.slots);
    diversions_.assign(config_.slots,std::nullopt);
    for (std::size_t i=0; i<actors.placements.size(); ++i) {
        const auto id=first+i;
        const auto feet=glm::vec3(actors.placements[i][3]);
        if (glm::distance(xz(feet),config_.checkpoint)<config_.safeDistance)
            throw std::runtime_error("Encounter overlaps the checkpoint");
        zombies.respawnZombie(id,actors.placements[i]);
        routes[id]=actors.destinations[i];
        diversions_[id]=actors.diversions[i];
    }
    zombies.setScenarioRoutes(routes,true);
}
void CampaignSession::release(StagedGroup& pending,bool divert) {
    if (pending.released) return;
    pending.released=true;
    bool moved=false;
    for (std::size_t id=pending.first; id<pending.end; ++id)
        moved |= scene_.zombies.releaseScenarioRoute(id,divert ? diversions_[id] : std::nullopt);
    if (moved) {
        cue_=divert ? "Decoy sounding in the southwest clearing." : pending.group->cue;
        cueTime_=5;
    }
}

bool CampaignSession::driver(std::uint32_t vehicle,std::uint8_t seat) const {
    return truck_ && vehicle==*truck_ && seat==0;
}
bool CampaignSession::atExtraction(glm::vec3 feet) const {
    return glm::distance(xz(feet),config_.checkpoint)<=config_.radius &&
        std::abs(feet.y-extraction_.y)<config_.height;
}
void CampaignSession::updateGarrison() {
    std::vector<glm::vec3> last;
    std::size_t alive=0;
    for (std::size_t id=0; id<garrison_; ++id) {
        const auto& actor=scene_.zombies.instances[id];
        if (actor.ragdoll || actor.removed) continue;
        if (++alive<=config_.searchThreshold) {
            // Coarse 8 m cells, refreshed only on another lull.
            auto p=glm::vec3(actor.restRoot[3]);
            p.x=std::round(p.x/8)*8;
            p.z=std::round(p.z/8)*8;
            last.push_back(p);
        }
    }
    if (alive!=remaining_) { search_.clear(); lull_=0; }
    remaining_=alive;
    if (alive && alive<=config_.searchThreshold) {
        lull_+=tickSeconds;
        if (lull_>=config_.searchDelay) { search_=std::move(last); lull_=0; }
    }
}
bool CampaignSession::update(const std::vector<CampaignParticipant>& players) {
    if (players.empty()) return false;
    team_=players.size();
    home_=std::count_if(players.begin(),players.end(),[&](const auto& p) {
        return p.alive && atExtraction(p.feet);
    });
    cueTime_-=tickSeconds;
    if (mission_==1) {
        for (const auto& supply : supplies_) {
            if (collected_.count(supply.tag)) continue;
            for (const auto& player : players)
                if (player.inventory->hasTag(supply.tag) ||
                    (player.weapons->craftedItem() && player.weapons->craftedItem()->hasTag(supply.tag))) {
                    collected_.insert(supply.tag);
                    break;
                }
        }
        const auto truck=scene_.vehicles->pose(*truck_).chassis.center;
        truckHome_=atExtraction(truck);
        const bool driving=std::any_of(players.begin(),players.end(),[](const auto& p) { return p.driving && p.alive; });
        ignited_ |= driving;
        if (!charged_ && driving && glm::distance(truck,cache_)<=8.f && glm::length(scene_.vehicles->velocity(*truck_))<.35f) {
            charge_+=tickSeconds;
            charged_=charge_>=config_.chargeSeconds;
        }
    }
    if (mission_==2) {
        const auto& plan=scene_.floorplans->resident().at(config_.church);
        if (!entered_ && std::any_of(players.begin(),players.end(),[&](const auto& p) {
                return p.alive && p.feet.y<plan.ceiling && plan.contains(xz(p.feet));
            })) {
            entered_=true;
            if (decoyState_!=Decoy::Diverted) decoyState_=Decoy::Missed;
        }
        updateGarrison();
    }
    for (auto& pending : groups_) {
        if (pending.released) continue;
        const auto& g=*pending.group;
        switch (g.event) {
        case CampaignEvent::Approach:
            if (std::any_of(players.begin(),players.end(),[&](const auto& p) {
                    return p.alive && glm::distance(xz(p.feet),g.center)<=g.radius;
                })) release(pending,false);
            break;
        case CampaignEvent::Ignition:
            if (ignited_) release(pending,false);
            break;
        case CampaignEvent::Reserve:
            if (entered_ || decoyState_==Decoy::Diverted) release(pending,decoyState_==Decoy::Diverted);
            break;
        case CampaignEvent::Deploy: break;
        }
    }
    return home_==team_ && !remaining_ &&
        (mission_!=1 || (truckHome_ && collected_.size()==supplies_.size()));
}
} // namespace multiplayer
