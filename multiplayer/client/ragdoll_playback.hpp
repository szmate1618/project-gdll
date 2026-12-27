#pragma once

#include "protocol.hpp"
#include <optional>
#include <vector>

namespace viewer { struct AnimatedModel; }

namespace multiplayer {
// Bufferless prediction from two timestamped authoritative poses. Receive time
// anchors the local clock; sample spacing always comes from server ticks.
// Brief world-joint corrections hide packet jumps without a playback buffer.
class RagdollPlayback {
public:
    void push(const CorpsePose& pose, double receivedSeconds, double transitSeconds = 0);
    const CorpsePose* sample(const viewer::AnimatedModel& asset, double now);
    std::uint64_t revision() const { return revision_; }
    // Keep the latest pose for re-entry only if it can belong to this attempt.
    void resetHistory(std::uint64_t earliestTick = 0);
private:
    struct Sample { CorpsePose pose; double seconds, transit; };
    static CorpsePose predict(const std::vector<Sample>& samples, const viewer::AnimatedModel& asset, double now);
    float correctionWeight(double now) const;
    std::vector<Sample> samples_, previousSamples_;
    std::optional<CorpsePose> correctionFrom_, correctionTo_;
    double correctionSeconds_ = -1;
    std::optional<CorpsePose> rendered_;
    double renderSeconds_ = -1;
    float renderedCorrectionWeight_ = -1;
    std::uint64_t revision_ = 0, sampledVersion_ = 0;
};
} // namespace multiplayer
