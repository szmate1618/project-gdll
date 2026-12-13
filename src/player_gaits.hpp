#pragma once

#include <array>
#include <filesystem>
#include <vector>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
// Rig space faces +Z, +X is the player's left. Rotations are parent-local.
struct PlayerGaitPose {
    glm::vec2 sway{}; // Lateral and vertical offsets in metres, without root travel.
    glm::quat hips{1, 0, 0, 0}, chest{1, 0, 0, 0}, head{1, 0, 0, 0};
    struct Side {
        glm::quat arm{1, 0, 0, 0}, forearm{1, 0, 0, 0};
        float lift = 0, pitch = 0; // Swing foot clearance (m) and toe-down angle (rad).
    };
    std::array<Side, 2> sides; // Left, right.
};

// Immutable after loading. All local and remote players can use the same keys.
class PlayerGaits {
public:
    explicit PlayerGaits(const std::filesystem::path& path);
    // Phase 0 is left touchdown, .5 is right touchdown. Idle uses its own clock.
    PlayerGaitPose sample(float speed, float phase, double elapsed) const;
private:
    struct Clip {
        std::vector<PlayerGaitPose> keys;
        std::size_t rightStrike = 0;
        float duration = 0;
        PlayerGaitPose sample(float phase) const;
    };
    Clip idle_, walk_, jog_, run_;
};
} // namespace viewer
