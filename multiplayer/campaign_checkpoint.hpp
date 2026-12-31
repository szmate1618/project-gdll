#pragma once
#include "protocol.hpp"
#include <map>


namespace multiplayer {
// The truck cache has 16 supplies. The six other crates each have two.
inline constexpr std::size_t campaignSupplyCount = 16 + 6*2;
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
struct CampaignPosition {
    glm::vec3 feet{0}; // Kept even for a seat in case another survivor takes the truck.
    std::uint32_t vehicle = noVehicle;
    std::uint8_t seat = noVehicleSeat;
    bool driving = false;
};
struct CampaignCheckpoint {
    // Elapsed 60 Hz field simulation ticks across sessions, including sleep.
    std::uint64_t elapsedTicks = 0;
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
    std::map<std::string,CampaignPosition> positions;
    std::string fingerprint;
};
inline constexpr std::uint32_t checkpointVersion = 8;
inline constexpr std::size_t checkpointLimit = 15*1024*1024;
std::vector<std::uint8_t> encodeCheckpoint(const CampaignCheckpoint& checkpoint);
CampaignCheckpoint decodeCheckpoint(const std::vector<std::uint8_t>& encoded);
}
