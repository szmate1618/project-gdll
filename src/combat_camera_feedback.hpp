#pragma once

#include "camera.hpp"
#include <array>
#include <cstdint>

namespace viewer {
// Authoritative, monotonic contact notifications. Direction is world-space
// travel into the victim, rather than a vector pointing toward the attacker.
struct CombatFeedbackState {
    std::uint64_t meleeHits = 0, receivedHits = 0;
    glm::vec3 receivedDirection{0};
    std::uint64_t deflections = 0;
};

// Presentation only: absolute-time pulses applied to a camera copy. Input,
// movement and the resting aim never accumulate the visual displacement.
class CombatCameraFeedback {
public:
    void meleeHit(double seconds);
    void deflection(double seconds);
    void receivedHit(glm::vec3 direction, double seconds);
    // The first snapshot establishes a baseline. Repeated/older counters never
    // replay effects; coalesced contacts produce one bounded pulse on arrival.
    void reconcile(const CombatFeedbackState& state, double seconds);
    Camera camera(const Camera& input, double seconds) const;
private:
    struct Impact { double seconds = -1; glm::vec3 direction{0}; bool incoming = false, deflected = false; };
    std::array<Impact, 16> impacts_{};
    std::size_t next_ = 0;
    std::uint64_t meleeHits_ = 0, receivedHits_ = 0, deflections_ = 0;
    bool ready_ = false;
};
} // namespace viewer
