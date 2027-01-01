#include "snapshots.hpp"
#include "inventory_state.hpp"
#include "vehicle_access.hpp"
#include "window_layer.hpp"
#include "ragdoll_pose_codec.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <unordered_map>
#include <stdexcept>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace multiplayer {
void Snapshots::resetConnection(Scene& scene) {
    // Setup versions and in-flight physics poses belong to one connection.
    // Publish removals before discarding the IDs used by rendering and collision.
    for (const auto id : trackedZombieIds_) forgetZombie(id);
    trackedZombieIds_.clear();
    applyZombies(scene, 0, 0);
    zombies_.clear();
    frames_.clear();
    earliestPoseTick_ = 0;
    renderTick_ = worldTick_ = propRenderTick_ = 0;
    playerPlayback_ = {};
    vehicles_ = {};
    woundContents_.clear();
    scene.zombies.setReplicatedWoundContents({});
    paint_.clear();
    pendingWindows_.clear(); resetWindows_=false;
    if (auto* windows=scene.collision->windows()) windows->reset();
    dogs_ = {};
    zombieClock_ = {};
}
Snapshots::ZombieReplica& Snapshots::zombie(std::uint32_t id) {
    if (id >= maxZombies) throw std::runtime_error("Zombie ID exceeds session capacity");
    if (zombies_.size() <= id) zombies_.resize(static_cast<std::size_t>(id) + 1);
    auto& replica = zombies_[id];
    if (!replica) replica = std::make_unique<ZombieReplica>();
    return *replica;
}
void Snapshots::forgetZombie(std::uint32_t id) {
    auto& replica = *zombies_[id];
    replica.tracked = false;
    replica.motion.reset();
    replica.poses.resetHistory();
    // Setup and complete physics poses survive display-buffer retirement.
    hiddenZombieIds_.push_back(id);
}
void Snapshots::trackZombies(const Snapshot& snapshot, double receivedSeconds) {
    std::vector<std::uint32_t> added;
    added.reserve(snapshot.zombies.size());
    for (const auto& state : snapshot.zombies) {
        auto& replica = zombie(state.id);
        if (!replica.motion.empty() && replica.motion.latestTick() >= snapshot.tick) continue;
        if (!replica.tracked) {
            replica.tracked = true;
            replica.poses.resetHistory(earliestPoseTick_);
            added.push_back(state.id);
        }
        replica.received = receivedSeconds;
        if (!state.dead) replica.lastLivingTick=snapshot.tick;
        replica.motion.push(snapshot.tick, state);
    }
    if (added.empty()) return;
    std::sort(added.begin(), added.end());
    added.erase(std::unique(added.begin(), added.end()), added.end());
    std::vector<std::uint32_t> merged;
    merged.reserve(trackedZombieIds_.size() + added.size());
    std::set_union(trackedZombieIds_.begin(), trackedZombieIds_.end(),
        added.begin(), added.end(), std::back_inserter(merged));
    if (merged.size() > maxVisibleZombies) {
        // Only membership changes require this selection. Prefer the newest
        // presence samples; ticks and stable IDs make equal-time ties explicit.
        const auto newer = [&](std::uint32_t left, std::uint32_t right) {
            const auto& a = *zombies_[left]; const auto& b = *zombies_[right];
            if (a.received != b.received) return a.received > b.received;
            if (a.motion.latestTick() != b.motion.latestTick())
                return a.motion.latestTick() > b.motion.latestTick();
            return left < right;
        };
        auto keptEnd = merged.begin() + static_cast<std::ptrdiff_t>(maxVisibleZombies);
        std::nth_element(merged.begin(), keptEnd, merged.end(), newer);
        for (auto it = keptEnd; it != merged.end(); ++it) forgetZombie(*it);
        merged.erase(keptEnd, merged.end());
        std::sort(merged.begin(), merged.end());
    }
    trackedZombieIds_ = std::move(merged);
}
bool Snapshots::push(Snapshot snapshot, double receivedSeconds, double transitSeconds) {
    if (!frames_.empty() && snapshot.tick <= frames_.back().tick) return false;
    if (!frames_.empty() && snapshot.missionRevision<frames_.back().missionRevision) return false;
    if (!std::isfinite(receivedSeconds) || !std::isfinite(transitSeconds) || transitSeconds < 0 ||
        snapshot.zombies.size() > maxZombieUpdatesPerSnapshot)
        throw std::runtime_error("Invalid zombie update batch");
    for (const auto& state : snapshot.zombies)
        if (state.id >= maxZombies || (state.updatePeriodTicks != 3 && state.updatePeriodTicks != 12 && state.updatePeriodTicks != 60))
            throw std::runtime_error("Invalid zombie motion sample");
    const bool newAttempt = !frames_.empty() && snapshot.missionAttempt != frames_.back().missionAttempt;
    // Reject malformed actor batches before retiring the current attempt or
    // advancing the vehicle clock. VehiclePlayback validates before committing.
    if (snapshot.paintOffset>(newAttempt ? 0 : paint_.strokes.size()) || snapshot.paint.size()>maxPaintUpdates ||
        !std::all_of(snapshot.paint.begin(),snapshot.paint.end(),viewer::validPaintStroke))
        throw std::runtime_error("Invalid paint update");
    DogPlayback::validate(snapshot.dogs, receivedSeconds);
    vehicles_.push(snapshot.tick, snapshot.vehicles, newAttempt);
    if (newAttempt) {
        // A reliable pose for the new attempt may arrive before its first
        // motion snapshot. Only the previous attempt's ticks are obsolete.
        earliestPoseTick_ = frames_.back().tick + 1;
        dogs_.beginAttempt(earliestPoseTick_);
        paint_.clear();
        for (const auto id:trackedZombieIds_) forgetZombie(id);
        trackedZombieIds_.clear(); frames_.clear(); zombieClock_={}; woundContents_.clear(); pendingWindows_.clear(); resetWindows_=true;
        renderTick_=propRenderTick_=static_cast<double>(snapshot.tick);
    }
    if (snapshot.sleepPlan.rate() > 1 || (!frames_.empty() &&
            (frames_.back().sleepPlan.sleeping != snapshot.sleepPlan.sleeping ||
             frames_.back().sleepPlan.rate() != snapshot.sleepPlan.rate()))) {
        // Sleep is an explicit clock discontinuity. Do not spend minutes
        // slewing a 30x world back into ordinary 1x presentation after waking.
        frames_.clear(); zombieClock_ = {}; renderTick_ = propRenderTick_ = static_cast<double>(snapshot.tick);
    }
    dogs_.push(snapshot.tick, snapshot.dogs, receivedSeconds);
    // Materialize the frame before acknowledging it. Playback may skip the
    // only snapshot carrying a final pose, or render an older frame first.
    for (const auto id : snapshot.removedWoundContents) woundContents_.erase(id);
    for (const auto& pose : snapshot.woundContents) woundContents_[pose.id]=pose;
    if (woundContents_.size()>maxTrackedContents) throw std::runtime_error("Too many retained wound contents");
    snapshot.removedWoundContents.clear();
    snapshot.woundContents.clear();
    snapshot.woundContents.reserve(woundContents_.size());
    for (const auto& item : woundContents_) snapshot.woundContents.push_back(item.second);
    for (const auto& hole:snapshot.bulletHoles) paint_.bullets.insert(hole);
    snapshot.bulletHoles.clear();
    if (!snapshot.paint.empty()) {
        const auto overlap=std::min(snapshot.paint.size(),paint_.strokes.size()-snapshot.paintOffset);
        paint_.strokes.insert(paint_.strokes.end(),snapshot.paint.begin()+overlap,snapshot.paint.end());
    }
    for (const auto& state:snapshot.windows) pendingWindows_[state.id]=state;
    trackZombies(snapshot, receivedSeconds);
    if (frames_.empty()) {
        playerPlayback_ = {};
        worldTick_ = static_cast<double>(snapshot.worldTick());
    }
    frames_.push_back(std::move(snapshot));
    if (frames_.size() > 32) frames_.pop_front();
    received_ = receivedSeconds;
    transitSeconds_ = std::min(transitSeconds, .5);
    zombieClock_.observe(frames_.back().tick, receivedSeconds, transitSeconds_);
    return true;
}
void Snapshots::pushSetups(Scene& scene, const ZombieSetups& setups) {
    if (setups.zombies.size() > maxZombieSetupsPerBatch) throw std::runtime_error("Zombie setup batch exceeds capacity");
    // Validate before changing caches, including calls from CPU-only fixtures.
    for (const auto& setup : setups.zombies) {
        if (setup.id >= scene.zombies.instances.size() || !setup.version || setup.bodyStains > 0xffffffu)
            throw std::runtime_error("Invalid zombie appearance");
        if (setup.stainsOnly) {
            if (setup.id >= zombies_.size() || !zombies_[setup.id] || !zombies_[setup.id]->setup)
                throw std::runtime_error("Zombie stain update arrived without a setup");
            continue;
        }
        if (setup.asset >= scene.zombies.assets.size() || setup.asset != scene.zombies.instances[setup.id].asset ||
            !std::isfinite(setup.phase) || setup.phase < 0 || setup.phase >= 1 || setup.woundMask.size() > 1024)
            throw std::runtime_error("Zombie setup does not match session assets");
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r)
            if (!std::isfinite(setup.normalization[c][r])) throw std::runtime_error("Nonfinite zombie normalization");
        if (setup.normalization[0][3] != 0 || setup.normalization[1][3] != 0 ||
            setup.normalization[2][3] != 0 || setup.normalization[3][3] != 1 ||
            glm::determinant(glm::dmat3(setup.normalization)) == 0)
            throw std::runtime_error("Zombie normalization is not an invertible affine map");
    }
    for (const auto& setup : setups.zombies) {
        auto& cached = zombie(setup.id).setup;
        if (cached && cached->version >= setup.version) continue;
        if (setup.stainsOnly) {
            cached->version = setup.version;
            cached->bodyStains = setup.bodyStains;
        } else cached = setup;
    }
}
void Snapshots::pushPose(const Scene& scene, const CorpsePose& pose, double receivedSeconds, double transitSeconds) {
    if (pose.id >= scene.zombies.instances.size() || pose.asset >= scene.zombies.assets.size() ||
        pose.asset != scene.zombies.instances[pose.id].asset || !pose.version)
        throw std::runtime_error("Corpse pose does not match session assets");
    std::optional<CorpsePose> expanded;
    if (pose.compact) {
        expanded = pose;
        expandRagdollPose(scene.zombies.assets[pose.asset], *expanded);
    }
    const auto& complete = expanded ? *expanded : pose;
    if (complete.bones.size() != scene.zombies.assets[pose.asset].skeleton.size())
        throw std::runtime_error("Corpse pose does not match session assets");
    if (pose.severedJoint >= 0 && (pose.activeAttackRevision || pose.asset >= scene.zombies.dismembermentAssets.size() ||
        std::size_t(pose.severedJoint) >= scene.zombies.dismembermentAssets[pose.asset].meshes.size()))
        throw std::runtime_error("Corpse separation does not match session assets");
    if (pose.tick < earliestPoseTick_) return;
    auto& replica = zombie(pose.id);
    replica.poses.push(complete, receivedSeconds, transitSeconds);
    if (!replica.tracked) replica.poses.resetHistory();
}
std::vector<viewer::GrenadeExplosion> Snapshots::explosions(double now) const {
    std::vector<viewer::GrenadeExplosion> result;
    if (frames_.empty()) return result;
    for (auto explosion : frames_.back().explosions) {
        explosion.age += static_cast<float>(std::max(0.0, now - received_));
        result.push_back(explosion);
    }
    return result;
}
std::vector<viewer::MuzzleFlashLight> Snapshots::explosionLights(double now) const {
    std::vector<viewer::MuzzleFlashLight> result;
    for (const auto& explosion : explosions(now)) {
        const auto light = viewer::grenadeExplosionLight(explosion);
        if (light.color.r > 0) result.push_back(light);
    }
    return result;
}
double Snapshots::estimatedServerSeconds(double now) const {
    if (empty()) return 0; // A graphical client may draw before the first snapshot.
    // RTT/2 estimates incoming transit for unbuffered presentation.
    return double(latest().tick) / 60 + std::max(0.0, now - received_) + transitSeconds_;
}

bool Snapshots::applyOwnerInventory(Scene& scene, const PlayerState& owner, viewer::PlayerInventory& inventory,
                                    viewer::Weapons& weapons, bool localIdle, bool& layoutChanged) const {
    layoutChanged = false;
    const bool full = localIdle && !owner.inventoryDragging && owner.inventoryState;
    if (full) {
        if (!applyInventory(inventory, scene.initialInventory, *owner.inventoryState, &layoutChanged))
            throw std::runtime_error("Invalid authoritative inventory");
        applyCarriedWeapons(weapons, inventory, owner);
    } else applyInventoryQuantities(inventory, owner);

    // A hand preview already has a world body while its original slot is reserved.
    // Do not overwrite predicted ground transfers still awaiting acknowledgement.
    if (full || (localIdle && owner.handInventoryActive))
        applyGround(*scene.groundItems, scene.initialInventory, latest().groundItems);
    return full;
}

void Snapshots::apply(Scene& scene, double now) {
    if (frames_.empty()) return;
    if (resetWindows_ || !pendingWindows_.empty()) {
        auto* windows=scene.collision->windows();
        if (resetWindows_ && windows) windows->reset();
        resetWindows_=false;
        for (const auto& [id,state]:pendingWindows_) {
            if (!windows || !windows->present(id)) throw std::runtime_error("Server supplied unknown window ID");
            windows->apply(state);
        }
        pendingWindows_.clear();
    }
    const double latestTick = static_cast<double>(frames_.back().tick);
    const double estimatedServerTick = estimatedServerSeconds(now) * 60;
    const auto* limits = scene.collision->mapLimits();
    dogs_.apply(scene.dogs,estimatedServerTick,now,limits);
    // Render six ticks behind incoming state; freeze at the latest state on starvation.
    renderTick_ = std::max(renderTick_, std::clamp(latestTick + (now - received_) * 60 - 6,
        static_cast<double>(frames_.front().tick), latestTick));
    playerPlayback_.sample(frames_, renderTick_, now);
    // Keep an extra player sample for smoothing. Other objects still use
    // exactly the same world interval and clock as before.
    const double keep = std::min(renderTick_, playerPlayback_.keepFrom());
    while (frames_.size() > 2 && frames_[1].tick <= keep) frames_.pop_front();
    std::size_t world = 0;
    while (world + 2 < frames_.size() && frames_[world+1].tick <= renderTick_) ++world;
    const auto& a = frames_[world];
    const auto& b = frames_.size() > 1 ? frames_[world+1] : a;
    const double fraction = b.tick == a.tick ? 1. : std::clamp(
        (renderTick_ - static_cast<double>(a.tick)) / static_cast<double>(b.tick - a.tick), 0.0, 1.0);
    // Equal samples hold the calendar in briefing. A reset is a jump, never
    // a backwards sweep through the intervening days.
    const double from = static_cast<double>(a.worldTick()), to = static_cast<double>(b.worldTick());
    worldTick_ = to < from ? to : from + (to - from) * fraction;
    const float t = static_cast<float>(fraction);
    // Binding sections are exact world-space cuts from the newest snapshot.
    // Present their moving surfaces at that same tick while a preview is live;
    // blending only the surfaces leaves the lines floating off their geometry.
    // Keep prop time monotonic when the preview ends: hold its last pose until
    // the ordinary presentation clock catches up, then resume interpolation.
    propRenderTick_ = std::max(propRenderTick_, frames_.back().bindingLines.empty() ? renderTick_ : latestTick);
    const Snapshot* oldProps = &a;
    const Snapshot* props = &frames_.back();
    for (std::size_t index=world+1; index<frames_.size(); ++index) {
        oldProps = &frames_[index-1]; props = &frames_[index];
        if (static_cast<double>(props->tick) >= propRenderTick_) break;
    }
    const float propBlend = props->tick == oldProps->tick ? 1.f : static_cast<float>(std::clamp(
        (propRenderTick_ - static_cast<double>(oldProps->tick)) / static_cast<double>(props->tick - oldProps->tick), 0.0, 1.0));
    grenades_ = b.grenades;
    for (auto& grenade : grenades_) for (const auto& previous : a.grenades) if (previous.id == grenade.id) {
        grenade.center = glm::mix(previous.center, grenade.center, t);
        grenade.rotation = glm::slerp(previous.rotation, grenade.rotation, t);
        break;
    }
    // Explosion lights use the latest confirmed event. Remove its body on the
    // same frame even if pose interpolation is still behind the detonation.
    const auto& explosions = frames_.back().explosions;
    grenades_.erase(std::remove_if(grenades_.begin(), grenades_.end(), [&](const auto& grenade) {
        return std::any_of(explosions.begin(), explosions.end(), [&](const auto& e) { return e.id == grenade.id; }) ||
            std::any_of(frames_.back().molotovImpacts.begin(),frames_.back().molotovImpacts.end(),
                [&](const auto& impact) { return impact.id==grenade.id; });
    }), grenades_.end());
    // All chassis, wheels and seat cameras share unbuffered predicted poses.
    vehicles_.apply(*scene.vehicles, estimatedServerTick, limits);
    for (const auto& player : frames_.back().players) if (player.vehicle != noVehicle)
        (void)viewer::vehicleSeat(*scene.vehicles, player.vehicle, player.seat);
    std::unordered_map<std::uint32_t, float> oldAngles;
    for (const auto& d : oldProps->doors) oldAngles.emplace(d.id, d.angle);
    for (const auto& d : props->doors) {
        if (d.id >= scene.doors->count()) throw std::runtime_error("Server supplied unknown door ID");
        scene.doors->setRestraint(d.id, {d.maxFlexMeters, d.restraintBroken});
        if (!scene.doors->present(d.id)) continue; // Geometry streams locally; distant door state needs no body.
        float angle = d.angle;
        const auto before = oldAngles.find(d.id);
        if (before != oldAngles.end()) angle = glm::mix(before->second, angle, propBlend);
        scene.doors->setAngle(d.id, angle);
    }
    // Box IDs are dense and never recycled during a session, including late joins.
    std::array<const BoxState*, maxBoxes> oldBoxes{};
    for (const auto& box : oldProps->boxes) oldBoxes.at(box.id) = &box;
    for (const auto& box : props->boxes) {
        if (box.id > scene.boxes->count()) throw std::runtime_error("Server supplied non-dense box IDs");
        if (box.id == scene.boxes->count())
            scene.boxes->addInactive({box.id,box.center,box.halfExtents,box.rotation});
        if (box.removed) { scene.boxes->retire(box.id); continue; }
        // The authority can make a dormant interior slot visible again.
        if (!scene.boxes->active(box.id)) scene.boxes->reactivate(box.id);
        auto center = box.center; auto rotation = box.rotation;
        if (const auto* before = oldBoxes.at(box.id); before && !before->removed) {
            center = glm::mix(before->center, center, propBlend); rotation = glm::slerp(before->rotation, rotation, propBlend);
        }
        scene.boxes->setPose(box.id, center, rotation);
    }
    scene.groundItems->setBindingLines(frames_.back().bindingLines);
    scene.zombies.setReplicatedWoundContents(b.woundContents);
    scene.zombies.setReplicatedBloodMist(b.bloodMist,double(b.tick)/60);
    applyZombies(scene, now, zombieClock_.tick(now));
    blood_.apply(b.bloodSpurts,double(b.tick)/60,animationSeconds(),now,scene.zombies,*scene.collision);
    fire_.receive(b.molotovImpacts,double(b.tick)/60,animationSeconds(),now,
        {*scene.collision,scene.physics,&scene.zombies,&scene.dogs,scene.doors.get(),animationSeconds()});
}
void Snapshots::applyZombies(Scene& scene, double now, double estimatedServerTick) {
    const auto* limits = scene.collision->mapLimits();
    auto kept = trackedZombieIds_.begin();
    for (const auto id : trackedZombieIds_) {
        if (now - zombies_[id]->received >= zombieTimeoutSeconds) forgetZombie(id);
        else *kept++ = id;
    }
    trackedZombieIds_.erase(kept, trackedZombieIds_.end());
    std::sort(hiddenZombieIds_.begin(), hiddenZombieIds_.end());
    hiddenZombieIds_.erase(std::unique(hiddenZombieIds_.begin(), hiddenZombieIds_.end()), hiddenZombieIds_.end());
    auto& changed = publishZombieIds_;
    changed.clear();
    changed.reserve(trackedZombieIds_.size() + hiddenZombieIds_.size());
    std::set_union(trackedZombieIds_.begin(), trackedZombieIds_.end(),
        hiddenZombieIds_.begin(), hiddenZombieIds_.end(), std::back_inserter(changed));
    hiddenZombieIds_.clear();
    for (const auto id : changed) {
        if (id >= scene.zombies.instances.size()) throw std::runtime_error("Unknown zombie ID");
        auto& replica = *zombies_[id];
        auto& instance = scene.zombies.instances[id];
        if (!replica.tracked || !replica.setup) {
            if (!instance.removed) { instance.removed = true; scene.zombies.markRenderChanged(id); }
            if (scene.zombieCollisions) scene.zombieCollisions->publishReplicaBody(id);
            continue;
        }
        const auto& setup = *replica.setup;
        if (setup.asset != instance.asset || setup.asset >= scene.zombies.assets.size()) throw std::runtime_error("Zombie asset mismatch");
        const auto& z = replica.motion.latest();
        if (!z.dead && instance.ragdoll) {
            // A new life can reuse a corpse's ID and acknowledged setup. Retire
            // the old physical pose before publishing the living animation.
            scene.zombies.removeRagdoll(id);
            replica.appliedSetupVersion = 0;
            replica.appliedPoseRevision = 0;
        }
        const bool setupChanged = replica.appliedSetupVersion != setup.version;
        if (setupChanged) {
            instance.bodyStains = setup.bodyStains;
            if (!setup.woundMask.empty() || scene.zombies.wounds().find(id))
                scene.zombies.setWoundMask(id, setup.woundMask);
            replica.appliedSetupVersion = setup.version;
        }
        // A stationary replica can advance its presentation clock between
        // packets. Setup, lifecycle, clip and physical changes need staging.
        const bool sameAnimation = !setupChanged && !instance.removed && !instance.hasPhysicalPose() &&
            !z.dead && !z.activeAttackRevision && instance.phase == setup.phase &&
            instance.walking == z.walking && instance.running == z.running && instance.attackClip == z.attackClip;
        instance.removed = false;
        instance.restRoot = z.root;
        instance.phase = setup.phase; instance.walkSeconds = z.walkSeconds;
        instance.walking = z.walking; instance.running = z.running; instance.ragdoll = z.dead;
        instance.activeRagdoll = false;
        instance.attackRevision = z.activeAttackRevision;
        instance.fallPhase = z.fallPhase;
        instance.attackClip = z.dead ? 0 : z.attackClip;
        instance.attackSeconds = z.attackSeconds;
        if (instance.attackClip) {
            const auto& asset = scene.zombies.assets[setup.asset];
            const auto& clip = instance.attackClip == 1 ? asset.attackLeftClip : asset.attackRightClip;
            if (!clip) throw std::runtime_error("Server selected an unavailable attack animation");
            instance.attackSeconds = std::min(double(clip->duration), double(z.attackSeconds) +
                std::max(0.0, (estimatedServerTick - double(replica.motion.latestTick())) / 60));
        }
        instance.idleSeconds = -1;
        instance.displayedAnimationFrame = -1;
        if (!z.dead) {
            const auto predicted = replica.motion.sample(estimatedServerTick, now);
            instance.restRoot = predicted.root;
            if (limits) instance.restRoot[3] = glm::vec4(limits->constrain(
                glm::vec3(predicted.root[3]), viewer::ZombieCrowd::bodyRadius), 1);
            instance.walkSeconds = predicted.walkSeconds;
            instance.idleSeconds = predicted.idleSeconds;
        }
        instance.restTransform = instance.restRoot * setup.normalization;
        const bool clockOnly = sameAnimation && instance.restTransform == instance.transform;
        instance.transform = instance.restTransform;
        if (z.dead || z.activeAttackRevision) {
            const auto* pose = replica.poses.sample(scene.zombies.assets[setup.asset], now);
            // Roots and palettes share one playback time. Joint-world rigid
            // motion is interpolated while fixed affine bind geometry survives.
            const bool matches = pose && (z.dead ? pose->activeAttackRevision == 0 && pose->tick>=replica.lastLivingTick :
                pose->activeAttackRevision == z.activeAttackRevision);
            if (!matches) { if (z.dead) instance.removed = true; }
            else {
                instance.activeRagdoll = !z.dead;
                instance.transform = pose->transform; instance.restRoot = pose->root;
                if (replica.appliedPoseRevision != replica.poses.revision()) {
                    instance.severedJoint = pose->severedJoint;
                    scene.zombies.setRagdollPalette(id, pose->bones, !z.dead);
                    replica.appliedPoseRevision = replica.poses.revision();
                }
            }
        }
        if (clockOnly) scene.zombies.markAnimationClockChanged(id);
        else if (sameAnimation) scene.zombies.markTransformChanged(id);
        else scene.zombies.markRenderChanged(id);
        if (scene.zombieCollisions) scene.zombieCollisions->publishReplicaBody(id);
    }
}
} // namespace multiplayer
