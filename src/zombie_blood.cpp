#include "zombie_layer.hpp"
#include "zombie_stains.hpp"

namespace viewer {
void ZombieLayer::beginBleeding(std::size_t id) {
    if (!bloodParticlesEnabled_) return;
    // A new cut can occur after the original bleeding window. Reuse an
    // active slot so a spurt and a corpse pose never create duplicate trails.
    for (auto& track : bleedingCorpses_) if (track.active && track.id == id) {
        track = {};
        track.id = id;
        track.active = true;
        return;
    }
    auto& track = bleedingCorpses_[nextCorpse_++ % bleedingCorpses_.size()];
    track = {};
    track.id = id;
    track.active = true;
}

void ZombieLayer::emitBloodParticles(const ZombieShotHit& hit, glm::vec3 point, glm::vec3 direction,
                                     double animationSeconds, const CollisionWorld* occlusion) {
    auto& instance = instances[hit.zombie];
    const auto& asset = assets.at(instance.asset);
    const int bone = hit.joint < 0 ? hit.bone :
        dismembermentAssets[instance.asset].joints[std::size_t(hit.joint)].bone;
    const auto region = hit.joint < 0 && hit.headshot ? 1u : zombieStainRegion(asset, bone);
    addZombieStain(instance.bodyStains, region, hit.joint >= 0 ? 15 : 6);
    if (hit.joint >= 0 && region != 0) addZombieStain(instance.bodyStains, 0, 7);
    markRenderChanged(hit.zombie, false);
    auto spray = -direction;
    BloodAttachment attachment;
    if (hit.joint>=0) {
        const auto frame = instance.transform*instance.ragdollBones[std::size_t(bone)]*
                           glm::inverse(asset.skeleton[std::size_t(bone)].inverseBind);
        spray = point-glm::vec3(instance.restRoot*glm::vec4(0,.9f,0,1));
        if (glm::length(spray)<.001f) spray = -direction;
        attachment = {hit.zombie,bone,glm::vec3(glm::inverse(frame)*glm::vec4(point,1)),
                      glm::inverse(glm::mat3(frame))*spray};
    }
    const BloodSpurtStart start{0,point,spray,0,attachment};
    bloodSpurts_.emit(start,animationSeconds);
    if (bloodParticlesEnabled_) startBloodSpurt(start,animationSeconds,occlusion);
}

void ZombieLayer::startBloodSpurt(const BloodSpurtStart& start, double seconds, const CollisionWorld* world) {
    BloodFloor floor;
    if (world) {
        const auto point = start.position;
        if (world->water().immersion(point) > 0) return;
        if (const auto ground = world->staticGroundAt(point.x,point.z,point.y-20,point.y+.02f);
            ground && world->water().immersion({point.x,ground->height,point.z}) == 0)
            floor = {{point.x,ground->height,point.z},ground->normal,true};
        const auto speed = glm::length(start.direction);
        if (speed > .001f && std::isfinite(speed)) {
            const auto axis = start.direction / speed;
            // Project the forward splash and shorter back spray onto the
            // first solid face on each side. Never project through a floor.
            for (float reach : {-2.4f, 1.2f})
                if (auto surface = world->staticSurface(point, point + axis * reach);
                    surface && world->water().immersion(surface->point) == 0)
                    bloodParticles_.splatter(surface->point, surface->normal, seconds);
        }
    }
    auto attachment = start.attachment;
    if (attachment.zombie>=instances.size() || attachment.bone<0 ||
        instances[attachment.zombie].asset>=assets.size() ||
        std::size_t(attachment.bone)>=assets[instances[attachment.zombie].asset].skeleton.size())
        attachment.bone = -1;
    if (attachment.bone >= 0 && instances[attachment.zombie].ragdoll)
        beginBleeding(attachment.zombie);
    bloodParticles_.hit(start.position,start.direction,seconds,floor,attachment);
}

void ZombieLayer::updateBloodEffects(double seconds, const CollisionWorld* world) {
    if (!bloodParticlesEnabled_ || !std::isfinite(seconds)) return;
    if (world) for (auto& track : bleedingCorpses_) {
        if (!track.active || seconds < track.next) continue;
        if (track.start < 0) track.start = seconds;
        track.next = seconds + .1;
        if (track.id >= instances.size() || seconds - track.start >= 12) { track.active = false; continue; }
        const auto& actor = instances[track.id];
        if (actor.removed || !actor.ragdoll || actor.asset >= assets.size()) { track.active = false; continue; }
        if (!actor.bodyStains && actor.severedJoint < 0) continue; // Reliable appearance may arrive later.
        const auto& asset = assets[actor.asset];
        const auto follow = [&](int bone, BloodTrail& trail, bool limb) {
            if (bone < 0 || std::size_t(bone) >= actor.ragdollBones.size() ||
                std::size_t(bone) >= asset.skeleton.size()) return;
            const auto frame = actor.transform * actor.ragdollBones[bone] * glm::inverse(asset.skeleton[bone].inverseBind);
            const auto p = glm::vec3(frame[3]);
            if (world->water().immersion(p) > 0) { trail = {}; return; }
            BloodFloor floor;
            if (const auto g = world->staticGroundAt(p.x, p.z, p.y - 2.5f, p.y + .055f);
                g && world->water().immersion({p.x,g->height,p.z}) == 0)
                floor = {{p.x, g->height, p.z}, g->normal, true};
            bloodParticles_.trail(trail, p, floor, seconds, limb);
        };
        follow(asset.ragdollBones[std::size_t(RagdollPart::torso)], track.body, false);
        if (actor.severedJoint >= 0 && actor.asset < dismembermentAssets.size()) {
            const auto& joints = dismembermentAssets[actor.asset].joints;
            if (std::size_t(actor.severedJoint) < joints.size())
                follow(joints[actor.severedJoint].bone, track.limb, true);
        }
    }
    for (std::size_t i=0; i<BloodParticles::emitterCapacity; ++i) {
        const auto& e = bloodParticles_.emitters()[i];
        if (e.end<=seconds) continue;
        const auto& a = e.attachment;
        if (a.zombie>=instances.size() || a.bone<0) {
            bloodParticles_.stopEmitter(i);
            continue;
        }
        if (instances[a.zombie].removed || !instances[a.zombie].ragdoll ||
            std::size_t(a.bone)>=instances[a.zombie].ragdollBones.size()) {
            // A start can beat the separate corpse-pose lane. Emit at its
            // impact until the first palette arrives; later removal stops it.
            if (e.attachmentResolved) bloodParticles_.stopEmitter(i);
            continue;
        }
        const auto& instance = instances[a.zombie];
        const auto& asset = assets[instance.asset];
        const auto frame = instance.transform*instance.ragdollBones[std::size_t(a.bone)]*
                           glm::inverse(asset.skeleton[std::size_t(a.bone)].inverseBind);
        const auto point = glm::vec3(frame*glm::vec4(a.point,1));
        if (world && world->water().immersion(point) > 0) bloodParticles_.stopEmitter(i);
        else bloodParticles_.moveEmitter(i,point,glm::mat3(frame)*a.direction);
    }
    bloodParticles_.update(seconds);
}
} // namespace viewer
