#pragma once
#include "protocol.hpp"
#include "race_scenario_config.hpp"

namespace multiplayer {
// Progress consumes directional gate crossings in their order along a swept
// X/Z movement segment. Starting behind a finish never awards a free lap.
class RaceProgressTracker {
public:
    RaceProgressTracker(const viewer::RaceScenarioConfig& race, glm::vec2 start, double now);
    void update(glm::vec2 position, double now, bool driving = true);
    const RaceProgress& state() const { return state_; }
private:
    viewer::RaceGate finish_;
    std::vector<viewer::RaceGate> checkpoints_;
    glm::vec2 previous_;
    double startedAt_;
    RaceProgress state_;
};
std::string raceProgressLabel(const RaceProgress& progress);
} // namespace multiplayer
