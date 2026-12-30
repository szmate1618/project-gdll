#pragma once

#include "player_pose.hpp"
#include <map>

namespace multiplayer {
// The buffered snapshot clock owns playback. Rendering the same sample again
// must not advance a gait, release a foot lock or re-probe the scene.
class RemoteLocomotion {
public:
    explicit RemoteLocomotion(const std::filesystem::path& clips);
    RemoteLocomotion(const RemoteLocomotion&) = delete;
    RemoteLocomotion& operator=(const RemoteLocomotion&) = delete;
    void update(const std::vector<PlayerState>& players, std::uint32_t self, double seconds,
                const viewer::CollisionWorld& world, PlayerPoseSources sources = {});
    const viewer::PlayerPalette* palette(std::uint32_t id) const;
    void clear() { actors_.clear(); }
private:
    struct Actor {
        explicit Actor(const viewer::PlayerGaits& gaits) : motion(gaits) {}
        viewer::PlayerLocomotion motion;
        viewer::PlayerUpperBody upper;
        glm::vec3 feet{};
        viewer::PlayerPalette palette;
        double time = 0;
        bool seated = false;
    };
    viewer::PlayerGaits gaits_;
    viewer::PlayerSeatFits seats_;
    std::map<std::uint32_t, Actor> actors_;
};
} // namespace multiplayer
