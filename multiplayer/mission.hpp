#pragma once
#include "map_mark.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <glm/vec3.hpp>

namespace multiplayer {
enum class MissionAction : std::uint8_t { Ready, Start, Abandon, TakeSupplies, ArmDecoy, TriggerDecoy };
struct MissionControl {
    MissionAction action = MissionAction::Ready;
    std::uint32_t revision = 0; // Reject delayed controls from a previous briefing/attempt.
    bool ready = false;
};
struct MissionMember {
    std::uint32_t id = 0;
    std::string name;
    bool ready = false, deployed = false;
};
struct MissionStatus {
    std::uint32_t revision = 0, coordinator = 0;
    bool running = false, briefing = true, finished = false;
    std::string title, description, objective, notice;
    std::vector<MissionMember> members;
    std::vector<std::string> buildings; // Explicit mission residency, including closed starting houses.
    bool campaign = false;
    std::uint32_t completed = 0;
    std::vector<viewer::MapObjective> locations;
    std::optional<MissionAction> interaction; // One server-authorized action at the observer’s position.
    std::string hint;
    glm::vec3 extraction{0}, target{0};
};
} // namespace multiplayer
