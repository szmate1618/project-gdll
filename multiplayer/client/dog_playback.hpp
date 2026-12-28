#pragma once
#include "dog_state.hpp"
#include <optional>
#include <vector>
namespace viewer { struct MapLimits; }
namespace multiplayer {
class DogPlayback {
public:
    static void validate(const std::vector<DogState>& states, double receivedSeconds);
    // A reliable setup can precede the first ordinary snapshot of an attempt.
    void beginAttempt(std::uint64_t earliestTick);
    void push(std::uint64_t tick, const std::vector<DogState>& states, double receivedSeconds);
    void apply(viewer::DogLayer& dogs, double serverTick, double now, const viewer::MapLimits* limits = nullptr) const;
private:
    struct Sample { std::uint64_t tick; DogState state; };
    struct Replica { std::optional<Sample> previous, latest; double received = 0; };
    std::vector<Replica> replicas_;
    mutable std::uint64_t poseRevision_ = 0;
};
}
