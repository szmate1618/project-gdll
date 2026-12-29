#include "zombie_layer.hpp"
#include <stdexcept>

namespace viewer {
void ZombieLayer::respawnZombie(std::size_t id, const glm::mat4& placement, float health) {
    auto& instance=instances.at(id);
    if (!instance.removed || instance.hasPhysicalPose()) throw std::logic_error("Respawn requires a retired zombie slot");
    const auto normalization=glm::inverse(instance.restRoot)*instance.restTransform;
    ZombieInstance fresh;
    fresh.asset=instance.asset; fresh.phase=instance.phase;
    // Network revisions remain monotonic across lives, including delayed corpse packets.
    fresh.ragdollPoseVersion=instance.ragdollPoseVersion+1;
    fresh.attackRevision=instance.attackRevision+1;
    fresh.heardNoiseRevision=instance.heardNoiseRevision; fresh.chaseRevision=instance.chaseRevision;
    fresh.restRoot=glm::mat4(1); fresh.restTransform=normalization;
    fresh.removed=true;
    instance=std::move(fresh);
    damage_.remove(id); wounds_.remove(id);
    activateInteriorZombie(id,placement);
    if (health<1) damage_.hit(id,1-health);
}
} // namespace viewer
