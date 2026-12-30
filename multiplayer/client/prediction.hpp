#pragma once
#include "protocol.hpp"
#include "collision_world.hpp"
#include <deque>

namespace multiplayer {
class Prediction {
public:
    static constexpr std::size_t commandLimit = 180;
    void setDayLengthSeconds(double seconds) { controller_.setDayLengthSeconds(seconds); }
    Command advance(Command command, const viewer::CollisionWorld& collision, float craftedCost = 0);
    void reconcile(const PlayerState& authoritative, const viewer::CollisionWorld& collision);
    Commands commandsToSend() const;
    // Call before reconciling a new mission attempt. Keep the sequence bounds
    // to validate acknowledgements that first arrive with the new spawn.
    void discardPending() { pending_.clear(); }
    bool ready() const { return ready_; }
    // Reserve presentation metadata before advance stores this numbered input.
    std::uint64_t nextSequence() const { return sequence_ + 1; }
    glm::vec3 eye() const { return controller_.eyePosition(); }
    // Presentation trails one command tick. Alpha is the remaining fraction of
    // the client's fixed-step accumulator; gameplay continues to use eye().
    glm::vec3 presentedEye(float alpha) const;
    const viewer::FPSController& controller() const { return controller_; }
    std::size_t outstanding() const { return pending_.size(); }
private:
    viewer::FPSController controller_;
    glm::vec3 previousEye_{0};
    // Prediction-only cost. The server independently accepts the gesture
    // and calculates effort from the equipped item. Never send this value.
    struct Pending { Command command; float craftedCost; };
    std::deque<Pending> pending_;
    std::uint64_t sequence_ = 0, resolved_ = 0;
    bool ready_ = false, physical_ = false;
    std::uint32_t vehicle_ = noVehicle;
    void move(const Pending& input, const viewer::CollisionWorld& collision, bool emitNoise);
};
} // namespace multiplayer
