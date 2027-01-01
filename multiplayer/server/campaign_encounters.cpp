#include "campaign_session.hpp"
#include "application_paths.hpp"
#include "compressed_map.hpp"
#include "zombie_navigation.hpp"
#include "zombie_scenario.hpp"
#include <algorithm>
#include <cmath>

namespace multiplayer {
namespace {
glm::vec2 xz(glm::vec3 p) { return {p.x,p.z}; }
}
CampaignSession::CampaignSession(Scene& scene,const CampaignRun& run)
    : scene_(scene), config_(campaignConfig()), run_(run.id) {
    scene_.groundItems->instances().resumeWorld(viewer::userDataDirectory() / "crafted_items" / run.id, run.lastItemId);
    if (scene.zombies.instances.size()!=config_.slots)
        throw std::runtime_error("Campaign population does not match the scenario");
    if (!scene.zombies.navigation()) {
        auto path=viewer::logicalMapPath(scene.mapSource.path());
        scene.zombies.enableNavigation(path.replace_extension(".navmesh"));
    }
    resolveMap();
}

std::uint32_t CampaignSession::seed(const std::string& name) const {
    // One deterministic seed per building layout or mission in this run.
    const std::string key=run_+"/"+name;
    std::seed_seq stream(key.begin(),key.end());
    std::uint32_t value;
    stream.generate(&value,&value+1);
    return value;
}

void CampaignSession::spawnGroups(std::size_t deployed,std::size_t first) {
    const auto& mission=config_.missions[mission_];
    auto population=mission.zombies;
    if (population.hordes.empty()) return;
    population.seed=seed(mission.id);
    auto& zombies=scene_.zombies;
    // Keep stationary crowds away from every reserved start, even for late
    // arrivals. The moving farm column can still pass outside the houses.
    viewer::ZombieSpawnExclusion exclusion{xz(extraction()),config_.safeDistance};
    if (mission_==0) {
        for (const auto& house : houses_) exclusion.idleCenters.push_back(xz(house.feet));
        exclusion.idleCenters.push_back(config_.checkpoint);
    }
    // Outdoor survivors of the escape are still present on the ridge.
    if (mission_<=1) exclusion.idleCenters.push_back(config_.supplyStart);
    const auto actors=viewer::generateZombieScenario(*scene_.collision,scene_.model,zombies.navigation()->mesh(),
        population,deployed,exclusion);
    for (std::size_t i=0;i<actors.placements.size();++i)
        zombies.respawnZombie(first+i,actors.placements[i]);
    zombies.setScenarioRoutes(actors.destinations,actors.continuations,first,true);
}

bool CampaignSession::atExtraction(glm::vec3 feet) const {
    return glm::distance(xz(feet),xz(extraction()))<=config_.radius &&
        std::abs(feet.y-extraction().y)<config_.height;
}
void CampaignSession::updateGarrison() {
    std::vector<glm::vec3> last;
    std::size_t alive=0;
    for (std::size_t id=0; id<garrison_; ++id) {
        const auto& actor=scene_.zombies.instances[first_+id];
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
    }
    if (mission_==2) updateGarrison();
    return home_==team_ && !remaining_ &&
        (mission_!=1 || (truckHome_ && (config_.optionalSupplies || collected_.size()==supplies_.size())));
}
} // namespace multiplayer
