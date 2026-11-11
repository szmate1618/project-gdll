#include "race_progress.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <optional>
#include <sstream>

namespace multiplayer {
namespace {
float cross(glm::vec2 a, glm::vec2 b) { return a.x * b.y - a.y * b.x; }
std::optional<float> crossing(glm::vec2 from, glm::vec2 to, const viewer::RaceGate& gate) {
    const auto edge = gate.b - gate.a;
    const float before = cross(edge, from - gate.a), after = cross(edge, to - gate.a);
    if (before > 0 || after <= 0) return std::nullopt;
    const float fraction = -before / (after - before);
    const auto point = from + (to - from) * fraction;
    const float along = glm::dot(point - gate.a, edge) / glm::dot(edge, edge);
    if (along < 0 || along > 1) return std::nullopt;
    return fraction;
}
}
RaceProgressTracker::RaceProgressTracker(const viewer::RaceScenarioConfig& race, glm::vec2 start, double now) :
    finish_(race.startFinish), checkpoints_(race.checkpoints), previous_(start), startedAt_(now) {
    viewer::validateRaceScenarioConfig(race);
    state_.totalLaps = race.laps;
    state_.checkpointCount = static_cast<std::uint32_t>(race.checkpoints.size());
}
void RaceProgressTracker::update(glm::vec2 position, double now, bool driving) {
    if (state_.finished) return;
    state_.seconds = std::max(0., now - startedAt_);
    if (!driving) { previous_ = position; return; }
    float consumed = -1;
    // A fast car can cross several gates in one fixed tick. Their intersections
    // must remain ordered on that same segment, including the finish line.
    for (std::size_t i = 0; i <= checkpoints_.size(); ++i) {
        const auto& gate = state_.nextCheckpoint < checkpoints_.size() ? checkpoints_[state_.nextCheckpoint] : finish_;
        const auto fraction = crossing(previous_, position, gate);
        if (!fraction || *fraction <= consumed) break;
        consumed = *fraction;
        if (state_.nextCheckpoint < checkpoints_.size()) ++state_.nextCheckpoint;
        else {
            ++state_.completedLaps;
            state_.nextCheckpoint = 0;
            if (state_.completedLaps == state_.totalLaps) { state_.finished = true; break; }
        }
    }
    previous_ = position;
}
std::string raceProgressLabel(const RaceProgress& progress) {
    std::ostringstream label;
    if (progress.finished) label << "FINISHED";
    else label << "LAP " << progress.completedLaps + 1 << '/' << progress.totalLaps << " / " <<
        (progress.nextCheckpoint < progress.checkpointCount ? "CHECKPOINT " + std::to_string(progress.nextCheckpoint + 1) : "FINISH LINE");
    label << " / " << std::fixed << std::setprecision(1) << progress.seconds << 's';
    return label.str();
}
} // namespace multiplayer
