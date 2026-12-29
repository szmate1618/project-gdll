#pragma once
#include "protocol.hpp"
#include <map>


namespace multiplayer {
// These records are host-only. Each saved character belongs to one local library.
struct CampaignOperator {
    viewer::PlayerHealth health;
    std::uint64_t damageEvents = 0;
    InventoryState inventory;
    std::optional<viewer::CraftedItemData> inHand;
};
struct CampaignActor {
    std::uint32_t id = 0;
    glm::mat4 placement{1};
    float health = 1;
    std::optional<glm::vec3> destination;
};
struct CampaignCheckpoint {
    std::map<std::string,CampaignOperator> operators;
    std::vector<GroundItemState> ground;
    std::vector<VehicleState> vehicles;
    std::vector<viewer::WindowState> windows;
    std::vector<DoorState> doors;
    std::vector<BoxState> boxes;
    std::vector<std::string> furnishedBuildings, furnishedApartments;
    // A held mission reuses its original scaling, issued kits and objective IDs.
    // A completed mission carries equipment and environmental changes forward.
    std::uint32_t deployedCount = 0, firstActor = 0, issued = 0, collected = 0;
    std::vector<CampaignActor> actors;
    std::vector<OperatorBody> fallen;
    std::map<std::string,glm::vec3> positions;
    std::string fingerprint;
};
std::string encodeCheckpoint(const CampaignCheckpoint& checkpoint);
CampaignCheckpoint decodeCheckpoint(const std::string& encoded);
}
