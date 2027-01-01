#include "sound_cues.hpp"
#include "weapon_audio.hpp"
#include <algorithm>
#include <cmath>

namespace multiplayer {
std::vector<viewer::AudioCue> RemoteSoundCues::receive(const Snapshot& snapshot, std::uint32_t self,
        std::vector<SoundEvent>* shots, double playbackSeconds) {
    if (shots) shots->clear();
    std::vector<viewer::AudioCue> cues;
    if (snapshot.tick < latestTick_) return cues;
    const auto elapsedTicks = snapshot.tick - latestTick_;
    latestTick_ = snapshot.tick;
    // Scenario retries can reuse grenade IDs. Ordinary sound IDs span the session.
    const bool newAttempt = snapshot.missionAttempt != explosionAttempt_;
    if (newAttempt) {
        explosionAttempt_ = snapshot.missionAttempt;
        lastExplosion_ = 0;
    }
    if (!initialized_) {
        initialized_ = true;
        joinedTick_ = snapshot.tick;
        for (const auto& explosion : snapshot.explosions) lastExplosion_ = std::max(lastExplosion_, explosion.id);
        return cues;
    }
    for (auto it = seen_.begin(); it != seen_.end();) {
        if (snapshot.tick > it->second && snapshot.tick - it->second > soundHistoryTicks) it = seen_.erase(it);
        else ++it;
    }
    for (const auto& event : snapshot.sounds) {
        if (event.tick <= joinedTick_ || event.tick > snapshot.tick || snapshot.tick - event.tick > 18 ||
            (playerSound(event.kind) && event.source == self)) continue;
        // Revisit the latest snapshot each frame. A not-yet-rendered shot must
        // remain unseen until both its sound and visible weapon can fire.
        if (event.kind == SoundKind::shot && double(event.tick) > playbackSeconds * 60) continue;
        if (!seen_.emplace(event.id, event.tick).second) continue;
        viewer::AudioCue cue{viewer::AudioEffect::doorLatch, event.position, .6f, 1, std::nullopt, 1};
        switch (event.kind) {
        case SoundKind::shot:
            cue.effect = firearmSound(event.weapon); cue.gain = .8f;
            if (shots) shots->push_back(event);
            break;
        case SoundKind::reload: cue.effect = reloadSound(event.weapon); cue.gain = .5f; break;
        case SoundKind::doorLatch: break;
        case SoundKind::splash: cue.effect = viewer::AudioEffect::splash; cue.gain = .7f; break;
        case SoundKind::punchAir: cue.effect = viewer::AudioEffect::punchAir; cue.gain = .6f; break;
        case SoundKind::impact:
            cue.impact = event.impact;
            cue.impact->position = event.position;
            break;
        case SoundKind::heard:
        case SoundKind::chase:
            cue.zombie = event.source;
            cue.priority = event.kind == SoundKind::chase ? 3 : 2;
            cue.effect = event.kind == SoundKind::chase ? (event.id % 2 ? viewer::AudioEffect::chase : viewer::AudioEffect::chase2) :
                (event.id % 2 ? viewer::AudioEffect::huh : viewer::AudioEffect::intrigued);
            cue.gain = event.kind == SoundKind::chase ? .8f : .7f;
            cue.pitch = .96f + .02f * (event.source % 5);
            break;
        }
        cues.push_back(cue);
    }
    for (const auto& explosion : snapshot.explosions) {
        if (explosion.id <= lastExplosion_) continue;
        // A campaign can resume the same field. Its blast ages advance with
        // server ticks through briefing, so skip blasts present at our last tick.
        if (newAttempt && snapshot.campaignTick &&
            std::round(explosion.age / tickSeconds) >= static_cast<double>(elapsedTicks)) continue;
        if (explosion.age <= .3f) cues.push_back({viewer::AudioEffect::explosion, explosion.position, 1, 1, std::nullopt, 1});
    }
    for (const auto& explosion : snapshot.explosions) lastExplosion_ = std::max(lastExplosion_, explosion.id);
    return cues;
}
} // namespace multiplayer
