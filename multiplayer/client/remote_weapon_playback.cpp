#include "remote_weapon_playback.hpp"
#include "camera.hpp"
#include "weapons.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>

namespace multiplayer {
void RemoteWeaponPlayback::receiveShots(const std::vector<SoundEvent>& shots,
        const std::vector<PlayerState>& players, double serverSeconds) {
    if (players.size() > maxPlayers) throw std::invalid_argument("Remote weapon player budget exceeded");
    for (auto it = players_.begin(); it != players_.end();) {
        const auto player = std::find_if(players.begin(), players.end(),
            [&](const auto& p) { return p.id == it->first; });
        if (player == players.end()) it = players_.erase(it);
        else { it->second.onFoot = player->vehicle == noVehicle; ++it; }
    }
    if (!std::isfinite(serverSeconds)) return;
    for (const auto& shot : shots) {
        const double seconds = static_cast<double>(shot.tick) / 60;
        if (!shot.id || shot.kind != SoundKind::shot || shot.weapon >= 4 || seconds > serverSeconds) continue;
        const auto player = std::find_if(players.begin(), players.end(),
            [&](const auto& p) { return p.id == shot.source; });
        if (player == players.end() || player->vehicle != noVehicle) continue;
        auto& playback = players_[shot.source];
        if (shot.id <= playback.lastShot) continue;
        playback.lastShot = shot.id;
        playback.onFoot = true;
        playback.flashSlot = shot.weapon;
        playback.motion.fire(shot.weapon, seconds);
        playback.flash.fire(seconds, shot.position);
    }
}

std::optional<RemoteWeaponSample> RemoteWeaponPlayback::sample(const PlayerState& player, double seconds) const {
    if (player.physical) return {};
    if ((player.vehicle != noVehicle && player.slot >= 4) || (player.slot >= 4 && !viewer::directionalMeleeSlot(player.slot) && !viewer::spraySlot(player.slot)) || player.weaponSwitchRemaining > 0) return {};
    viewer::FPSController body;
    body.restoreMovement(player.movement);
    viewer::Camera eye;
    eye.setPosition(body.eyePosition());
    eye.setOrientation(player.yaw, player.pitch);
    eye.setRollDegrees(8.f * body.lean());
    RemoteWeaponSample result;
    result.slot = player.slot;
    result.eyeToWorld = glm::inverse(eye.view());
    if (viewer::spraySlot(player.slot)) return result;
    if (viewer::directionalMeleeSlot(player.slot)) {
        const auto pose = viewer::advanceMeleePose(player.sword, seconds - player.swordSampleSeconds, player.sword.playbackRate);
        result.motion = viewer::swordMotion(pose,viewer::meleeGuard(player.slot));
        return result;
    }
    if (player.slot < 3 && player.vehicle == noVehicle) result.motion.firearm = player.firearm;
    const auto playback = players_.find(player.id);
    if (playback != players_.end()) {
        result.motion = playback->second.motion.pose(player.slot, seconds, false, result.motion.firearm);
        if (playback->second.flashSlot == player.slot) result.flash = playback->second.flash.light(seconds);
    }
    if ((player.slot == 1 || player.slot == 2) && result.motion.firearm.raise > 0) {
        // The rig's head straddles the camera axis. Seat the stock beside
        // the cheek, pivoting at the front of the barrel to keep the muzzle
        // on the same line as the shooter's sight and flash.
        const glm::vec3 muzzle = player.slot == 1 ? glm::vec3(-.011f,.008f,-.325f) : glm::vec3(0,-.005f,-.475f);
        const float turn = (player.slot == 1 ? .18f : .13f) * result.motion.firearm.raise;
        const auto rotation = glm::rotate(glm::translate(glm::mat4(1),muzzle),turn,{0,1,0});
        result.motion.localTransform = glm::translate(rotation,-muzzle);
    }
    return result;
}

std::vector<viewer::MuzzleFlashLight> RemoteWeaponPlayback::muzzleLights(double seconds) const {
    std::vector<viewer::MuzzleFlashLight> result;
    for (const auto& [id, playback] : players_) {
        (void)id;
        if (!playback.onFoot) continue;
        const auto flash = playback.flash.light(seconds);
        if (glm::any(glm::greaterThan(flash.color, glm::vec3(0)))) result.push_back(flash);
    }
    return result;
}
} // namespace multiplayer
