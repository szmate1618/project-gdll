#include "remote_locomotion.hpp"
#include "vehicle_layer.hpp"
#include <algorithm>
#include <stdexcept>

namespace multiplayer {
RemoteLocomotion::RemoteLocomotion(const std::filesystem::path& clips)
    : gaits_(clips), seats_(viewer::loadPlayerSeatFits(clips.parent_path() / "seats.json")) {}

void RemoteLocomotion::update(const std::vector<PlayerState>& players, std::uint32_t self, double seconds,
                              const viewer::CollisionWorld& world, PlayerPoseSources sources) {
    if (players.size() > maxPlayers) throw std::invalid_argument("Remote player budget exceeded");
    const auto supported = [self, cars = sources.vehicles](const PlayerState& p) {
        if (p.id == self || p.health <= 0) return false;
        return p.vehicle == noVehicle || (cars && p.vehicle < cars->count() && (p.seat == viewer::vehicleTrunk || p.seat < cars->config(p.vehicle).seats.size()));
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
        if (const auto fixed=physicalOrSeatedPose(p,sources.vehicles,seats_)) {
            actor.palette=*fixed;
            actor.seated=true; // Reset foot plants on return to ALS.
            continue;
        }
        const auto movement=poseMovement(p,sources.vehicles);
        // An authoritative warp can arrive just as the player buffer
        // empties. A stopped clock must not leave the rig at the old root.
        const bool warp = seconds == actor.time && glm::distance(movement.feet, actor.feet) > .4f;
        const bool reset = created || actor.seated || seconds < actor.time || warp;
        const float dt = reset ? 0 : static_cast<float>(seconds - actor.time);
        if (!reset && dt == 0 && !p.grip && !(sources.firearmContacts && gripsFirearm(p))) continue;
        const viewer::PlayerGround ground(world, sources.stairs);
        if (reset) actor.motion.reset(movement, ground);
        const bool snapped = reset || (dt > 0 && !actor.motion.update(dt, movement, ground));
        if (snapped) actor.upper = {};
        actor.palette=locomotionPalette(p,actor.motion.pose(),actor.upper,ground,sources,
                                        dt,snapped,movement.feet-actor.feet);
        actor.seated = false;
        actor.feet = movement.feet;
        actor.time = seconds;
    }
}

const viewer::PlayerPalette* RemoteLocomotion::palette(std::uint32_t id) const {
    const auto it = actors_.find(id);
    return it != actors_.end() ? &it->second.palette : nullptr;
}
} // namespace multiplayer
