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

void CampaignSession::spawnGroups(std::size_t deployed,std::size_t first) {
    const auto& mission=config_.missions[mission_];
    viewer::ZombieScenarioConfig population;
    population.seed=seed(mission.id);
    std::vector<std::uint32_t> groupSeeds;
    for (const auto& group : mission.groups) {
        auto horde=group.horde;
        horde.count=group.count.forTeam(deployed);
        groupSeeds.push_back(seed(mission.id+"/"+horde.name));
        population.hordes.push_back(std::move(horde));
    }
    auto& zombies=scene_.zombies;
    auto actors=viewer::generateZombieScenario(*scene_.collision,scene_.model,&zombies.navigation()->mesh(),population,groupSeeds);
    std::vector<std::optional<glm::vec3>> routes(config_.slots);
    for (std::size_t i=0; i<actors.placements.size(); ++i) {
        const auto id=first+i;
        const auto feet=glm::vec3(actors.placements[i][3]);
        if (glm::distance(xz(feet),config_.checkpoint)<config_.safeDistance)
            throw std::runtime_error("Encounter overlaps the checkpoint");
        zombies.respawnZombie(id,actors.placements[i]);
        routes[id]=actors.destinations[i];
    }
    zombies.setScenarioRoutes(routes);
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
        (mission_!=1 || (truckHome_ && collected_.size()==supplies_.size()));
}
} // namespace multiplayer
