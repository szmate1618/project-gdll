#include "punch_prediction.hpp"
#include "camera.hpp"
#include "melee_strain.hpp"
#include "collision_world.hpp"
#include "water_interaction.hpp"
#include "physics_world.hpp"
#include "player_attributes.hpp"
#include "player_body.hpp"
#include "weapons.hpp"

#include <algorithm>
#include <cmath>

namespace multiplayer {
namespace {
using namespace viewer;
void moveTo(PlayerBodyPose& pose, glm::vec3 eye) {
    if (!pose.enabled) return;
    const auto offset = glm::vec4(eye - pose.eye, 0);
    for (auto& part : pose.parts) part[3] += offset;
    pose.eye = eye;
}
} // namespace

void PunchPrediction::reconcile(const PlayerState& p, std::uint64_t tick, double now) {
    if (tick <= lastTick_ || p.resolved < resolved_) return;
    lastTick_ = tick;
    resolved_ = p.resolved;
    exertion_ = p.movement.exertion;
    punchSpeed_ = muscleSpeedMultiplier(p.attributes.upperBodyMuscleMass());
    injuries_ = p.medical ? playerInjuryArms(*p.medical) : PlayerInjuryArms{};
    const bool equipped = p.slot == punchSlot && p.vehicle == noVehicle && p.health > 0 &&
        !p.movement.vault && p.weaponSwitchRemaining <= 0 && p.melee.enabled;
    const bool reset = !equipped || !confirmed_.enabled || glm::distance(lastEye_, p.melee.eye) > 2.f;
    if (reset) {
        sequence_ = 0;
        preview_.clear();
        drag_.release();
        readyAt_ = 0;
        // Keep the command's button history. Landing or re-equipping must
        // never turn a held button into a fresh press.
    }
    previous_ = reset ? PlayerBodyPose{} : relativePose(now);
    lastEye_ = p.melee.eye;
    confirmed_ = equipped ? p.melee : PlayerBodyPose{};
    moveTo(confirmed_, {});
    received_ = now;
    blendSeconds_ = reset ? 0.f : .045f;

    if (sequence_ && p.resolved >= sequence_) {
        const bool same = p.punchSequence == sequence_ && p.punchTick && p.punchTick <= tick &&
            p.melee.nextRight != rightHand_ && p.melee.styles[rightHand_] == preview_.front().styles[rightHand_];
        const bool active = (p.melee.striking & (1u << rightHand_)) != 0;
        // Don't rewind a locally advancing arm to a late launch snapshot.
        // Early contact, rejection and a different accepted hand take priority.
        if (!same || !active) {
            blendSeconds_ = same ? .025f : .04f;
            if (!same) readyAt_ = 0;
            sequence_ = 0;
            preview_.clear();
        }
    }
    if (!sequence_ && p.weaponCoolingDown && p.punchTick && p.punchTick <= tick && readyAt_ == 0)
        readyAt_ = now + std::max(0., punchCooldown - (tick - p.punchTick) / 60.);
}

void PunchPrediction::advance(const Command& c, double now, glm::vec3 eye, const CollisionWorld& scene) {
    const bool primary = c.left && !left_;
    const bool secondary = c.right && !right_;
    left_ = c.left;
    right_ = c.right;
    if (!confirmed_.enabled || c.slot != punchSlot || c.objectHandling || c.crafting || c.cancelInteraction ||
        c.contextAction || c.reload) {
        drag_.release();
        preview_.clear();
        sequence_ = 0;
        return;
    }
    if (!c.right) drag_.release();
    if (c.guard) { drag_.release(); return; }
    if (secondary) drag_.press(!c.left && now >= readyAt_);
    if (primary) drag_.consume();
    const auto gesture = drag_.move(c.drag);
    if ((!primary && !gesture) || now < readyAt_ || !c.sequence || c.sequence <= resolved_ || c.sequence <= sequence_) return;
    const auto style = gesture.value_or(PunchStyle::straight);
    const bool right = punchRight(style, confirmed_.nextRight);
    if (!(confirmed_.ready & (1u << right))) return;

    // Solve just the brief extension, in eye-relative metres. The isolated
    // body never joins the game world. Stop at visible static obstructions.
    if (!sandbox_) sandbox_ = std::make_shared<PhysicsWorld>();
    PlayerBody arm(sandbox_, FPSConfig{}.eyeHeight, confirmed_.nextRight);
    Camera camera;
    camera.setOrientation(c.movement.yawDegrees, c.pitch);
    const auto direction = camera.direction();
    arm.follow({}, direction, true);
    const MeleeStrain fatigue(exertion_,std::uint32_t(c.sequence));
    const auto aim = fatigue.aim(direction);
    const auto target = aim * arm.estimatedPunchReach();
    const float speed = punchSpeed_ * fatigue.speed * waterExposure(scene,eye).meleeSpeed();
    if (!arm.punch(aim, &target, style, injuries_, speed)) return;
    preview_.clear();
    preview_.push_back(arm.pose());
    // A weak hand can still be extending beyond the healthy ten steps.
    while (preview_.back().striking && preview_.size() * PhysicsWorld::fixedStepSeconds < punchCooldown) {
        sandbox_->step(PhysicsWorld::fixedStepSeconds, [&](float dt) { arm.beforeStep(dt); },
                       [&](float) { arm.afterStep(); });
        if (!scene.lineOfSight(eye, eye + arm.fistPosition(right))) break;
        preview_.push_back(arm.pose());
    }
    rightHand_ = right;
    sequence_ = c.sequence;
    start_ = now;
    readyAt_ = now + punchCooldown;
}

viewer::PlayerBodyPose PunchPrediction::relativePose(double now) const {
    auto pose = confirmed_;
    if (blendSeconds_ > 0 && now < received_ + blendSeconds_)
        pose = interpolatePlayerBodyPose(previous_, confirmed_, std::clamp(float(now - received_) / blendSeconds_, 0.f, 1.f));
    if (preview_.empty()) return pose;
    const float age = std::max(0.f, float(now - start_));
    // When the server reply is late, finish even the slowest extension
    // before fading back to the last confirmed arms.
    const float lastFrame = float(preview_.size() - 1);
    const float fadeStart = std::max(.24f, lastFrame * PhysicsWorld::fixedStepSeconds);
    const float fadeEnd = fadeStart + .08f;
    if (age >= fadeEnd) return pose;
    const float frame = std::min(age / PhysicsWorld::fixedStepSeconds, lastFrame);
    const auto i = std::size_t(frame);
    auto predicted = interpolatePlayerBodyPose(preview_[i], preview_[std::min(i + 1, preview_.size() - 1)], frame - i);
    // The isolated punch solver has no medical state. Keep the opposite
    // resting arm at its confirmed height while predicting an extension.
    predicted.armInjury = pose.armInjury;
    // Keep an opposite arm's blocked return attached to its confirmed pose.
    const std::size_t other = std::size_t(rightHand_ ? PlayerBodyPart::leftUpperArm : PlayerBodyPart::rightUpperArm);
    for (int part = 0; part < 3; ++part) predicted.parts[other + part] = pose.parts[other + part];
    const float weight = 1.f - glm::smoothstep(fadeStart, fadeEnd, age);
    return interpolatePlayerBodyPose(pose, predicted, weight);
}

viewer::PlayerBodyPose PunchPrediction::sample(double now, glm::vec3 eye) const {
    auto pose = relativePose(now);
    moveTo(pose, eye);
    return pose;
}
} // namespace multiplayer
