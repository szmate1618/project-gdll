#include "remote_locomotion.hpp"
#include "fps_controller.hpp"

#include <algorithm>
#include <stdexcept>

namespace multiplayer {
void RemoteLocomotion::update(const std::vector<PlayerState>& players, std::uint32_t self, double seconds,
                              const viewer::CollisionWorld& world) {
    if (players.size() > maxPlayers) throw std::invalid_argument("Remote player budget exceeded");
    const auto supported = [self](const PlayerState& p) {
        return p.id != self && p.health > 0 && p.vehicle == noVehicle && !p.melee.enabled &&
               p.movement.stance == viewer::PlayerStance::Standing && p.movement.posture == 0;
    };
    for (auto it = actors_.begin(); it != actors_.end();) {
        const auto present = std::find_if(players.begin(), players.end(), [&](const auto& p) {
            return p.id == it->first && supported(p);
        });
        if (present == players.end()) it = actors_.erase(it);
        else ++it;
    }
    for (const auto& p : players) {
        if (!supported(p)) continue;
        auto [it, created] = actors_.try_emplace(p.id, gaits_);
        auto& actor = it->second;
        if (!created && seconds == actor.time) continue;
        const auto& movement = p.movement;
        if (created || seconds < actor.time) actor.motion.reset(movement, world);
        else actor.motion.update(static_cast<float>(seconds - actor.time), movement, world);
        actor.time = seconds;
        const auto eyeHeight = viewer::FPSConfig{}.eyeHeight;
        const auto lean = viewer::playerLeanTransform(movement.feet + glm::vec3(0, eyeHeight, 0),
                                                      eyeHeight, movement.bodyYawDegrees, movement.lean);
        actor.palette = viewer::playerSkinMatrices(actor.motion.pose(), p.pitch, lean);
    }
}

const viewer::PlayerPalette* RemoteLocomotion::palette(std::uint32_t id) const {
    const auto it = actors_.find(id);
    return it != actors_.end() ? &it->second.palette : nullptr;
}
} // namespace multiplayer
