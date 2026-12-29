#pragma once
#include "map_mark.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <glm/vec3.hpp>

namespace multiplayer {
// 4 and 5 are retired wire values. Abandon remains exclusive to non-campaign games.
enum class MissionAction : std::uint8_t {
    Ready, Start, Abandon, TakeSupplies, Retreat = 6, AcceptVictory, KeepPlaying,
    Recall, CancelRecall, Reset, ChooseOperator, RetrySave, ReturnToField
};
struct MissionControl {
    MissionAction action = MissionAction::Ready;
    std::uint32_t revision = 0; // Reject delayed controls from a previous briefing/attempt.
    bool ready = false;
    std::string operatorId{}, name{}; // ChooseOperator only. Never a path.
};
struct MissionMember {
    std::uint32_t id = 0;
    std::string name;
    bool ready = false, deployed = false;
    bool dead = false;
};
struct OperatorCondition {
    std::string id;
    float health = 1;
    bool injured = false;
};
struct MissionStatus {
    std::uint32_t revision = 0, coordinator = 0;
    bool running = false, briefing = true, finished = false;
    std::string title, description, objective, notice;
    std::vector<MissionMember> members;
    std::vector<std::string> buildings; // Explicit mission residency, including closed starting houses.
    bool campaign = false;
    std::uint32_t completed = 0;
    std::uint32_t owner = 0; // Embedded host, independent of briefing leadership.
    bool onHold = false, victory = false, choosingVictory = false, canReturn = false, savePending = false;
    bool race = false, rejoining = false;
    std::uint32_t recallSeconds = 0, operatorRevision = 0;
    std::string operatorId, missionName, progress;
    std::vector<OperatorCondition> operators; // Observer's run records only.
    std::vector<viewer::MapObjective> locations;
    std::optional<MissionAction> interaction; // One server-authorized action at the observer’s position.
    std::string hint; // Field guidance during play, shared failure debriefing while on hold.
    glm::vec3 extraction{0}, target{0};
};
} // namespace multiplayer
