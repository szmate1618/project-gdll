#include "fps_controller.hpp"

#include "collision_world.hpp"
#include "character_step.hpp"
#include "player_equipment_load.hpp"
#include "vehicle_layer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {

constexpr int kResolutionIterations = 16;
constexpr float kContactTolerance = 0.0001F;

bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

}  // namespace

FPSController::FPSController(FPSConfig config) : config_(config) {
    const float values[] = {config.eyeHeight, config.height, config.radius, config.walkSpeed,
                            config.runSpeed, config.gravity, config.jumpVelocity,
                            config.maxSlopeDegrees, config.stepHeight, config.highStepHeight, config.groundSnap,
                            config.skin, config.fixedDt, config.terminalVelocity,
                            config.crouchHeight, config.proneHeight, config.crouchSpeed, config.proneSpeed,
                            config.proneEyeHeight, config.proneWidth, config.proneLength,
                            config.crouchTransitionSeconds, config.proneTransitionSeconds,
                            config.exertion.runningDrain, config.exertion.strainRate,
                            config.exertion.strainRecoveryPerDay, config.exertion.sleepingStrainRecoveryMultiplier,
                            config.exertion.crouchedRecoveryMultiplier,
                            config.exertion.seatedRecoveryMultiplier, config.exertion.proneRecoveryMultiplier,
                            config.exertion.loadDecaySeconds, config.exertion.loadDrainMultiplier,
                            config.exertion.directionLoad, config.exertion.jumpLoad, config.exertion.landingLoad};
    for (float value : values) {
        if (!std::isfinite(value) || value < 0.0F) {
            throw std::invalid_argument("FPS configuration must contain finite, nonnegative values");
        }
    }
    setDayLengthSeconds(config.exertion.dayLengthSeconds);
    if (config.runSpeed <= config.walkSpeed || config.radius <= 0.0F || config.height < 2.0F * config.radius ||
        config.eyeHeight <= 0.0F || config.eyeHeight > config.height ||
        config.fixedDt <= 0.0F || config.fixedDt > 0.05F ||
        config.maxSlopeDegrees >= 89.0F || config.terminalVelocity <= 0.0F ||
        config.proneHeight <= 0 || config.crouchHeight < config.proneHeight ||
        config.proneEyeHeight <= 0 || config.proneEyeHeight > config.proneHeight ||
        config.proneWidth <= 0 || config.proneLength <= 0 ||
        config.crouchTransitionSeconds <= 0 || config.proneTransitionSeconds <= 0 ||
        config.exertion.loadDecaySeconds <= 0) {
        throw std::invalid_argument("Invalid FPS capsule, timestep, slope, or speed configuration (run must exceed walk)");
    }
}

void FPSController::setDayLengthSeconds(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0 || (seconds > 0 && seconds < 1))
        throw std::invalid_argument("Day length must be zero or at least one finite simulation second");
    config_.exertion.dayLengthSeconds = seconds;
}

bool FPSController::walkable(glm::vec3 normal) const {
    return normal.y >= std::cos(glm::radians(config_.maxSlopeDegrees));
}

void FPSController::teleport(glm::vec3 feet) {
    if (!finite(feet)) {
        throw std::invalid_argument("FPS position must be finite");
    }
    lean_ = 0;
    water_ = {};
    drowningDamage_ = 0;
    feet_ = feet;
    verticalVelocity_ = 0.0F;
    horizontalVelocity_ = {0, 0};
    vehicleCarry_ = {};
    solvedVelocity_ = {};
    movementIntent_ = {0, 0};
    groundNormal_ = {0.0F, 1.0F, 0.0F};
    accumulator_ = 0.0;
    grounded_ = false;
    jumpHeld_ = false;
    jumpQueued_ = false;
    stance_ = PlayerStance::Standing;
    takeoffStance_ = PlayerStance::Standing;
    proneRequested_ = proneQueued_ = false;
    bodyYawDegrees_ = -90;
    posture_ = 0;
    traversal_ = {};
    vault_.reset();
    vaultRunUp_ = 0;
    noiseEmitter_.reset();
    noises_.clear();
}

bool FPSController::spawn(glm::vec3 preferredEye, const CollisionWorld& world) {
    const auto position = world.findSpawn(preferredEye, config_.eyeHeight, config_.radius,
                                          config_.height, config_.maxSlopeDegrees);
    if (!position) {
        return false;
    }
    teleport(*position);
    snapToGround(world, config_.groundSnap);
    return true;
}

bool FPSController::startFalling(glm::vec3 eye, const CollisionWorld& world) {
    const glm::vec3 feet = eye - glm::vec3(0, config_.eyeHeight, 0);
    if (!finite(feet)) return false;
    for (const auto& contact : world.contacts(feet, config_.radius, config_.height, 0, 0, ContactPolicy::player)) {
        if (contact.depth > kContactTolerance) return false;
    }
    // Keep recovery for cameras outside the map or below its surface. Roofs
    // and indoor terrain count as support; vegetation never supplies ground.
    if (!world.groundAt(feet.x, feet.z, std::numeric_limits<float>::lowest(),
                        feet.y + config_.skin)) return false;
    teleport(feet);
    return true;
}

bool FPSController::resolve(const CollisionWorld& world, bool horizontal, glm::vec3 previous) {
    bool supported = false;
    for (int iteration = 0; iteration < kResolutionIterations; ++iteration) {
        const auto contacts = contactsAt(feet_, posture_, world, config_.skin);
        const Contact* deepest = nullptr;
        for (const auto& contact : contacts) {
            if (contact.depth > kContactTolerance &&
                (!deepest || contact.depth > deepest->depth)) {
                deepest = &contact;
            }
        }
        if (!deepest) {
            break;
        }

        const glm::vec3 normal = deepest->normal;
        if (horizontal && vehicleCarry_ != glm::vec2(0) && !walkable(normal)) {
            // A wall stops the inward part of a slide or jump, leaving travel along it.
            const glm::vec2 wall(normal.x, normal.z);
            const float length2 = glm::dot(wall, wall);
            if (length2 > .0001f) {
                const float inward = std::max(glm::dot(vehicleCarry_, wall), glm::dot(horizontalVelocity_, wall));
                const auto blocked = wall * (std::min(0.f, inward) / length2);
                vehicleCarry_ -= blocked;
                horizontalVelocity_ -= blocked;
            }
        }
        glm::vec3 correction = normal * deepest->depth;
        if (horizontal && normal.y > 0.0F && !walkable(normal)) {
            // Treat steep uphill contacts as walls. A full normal correction here
            // would convert horizontal input into climbing a forbidden slope.
            const float horizontalLength2 = normal.x * normal.x + normal.z * normal.z;
            if (horizontalLength2 > 0.0001F) {
                correction = glm::vec3(normal.x, 0.0F, normal.z) *
                             (deepest->depth / horizontalLength2);
            }
        }
        feet_ += correction;
        if (walkable(normal) && verticalVelocity_ <= 0.0F) {
            supported = true;
            groundNormal_ = normal;
        }
        if (!horizontal && normal.y < -0.1F && verticalVelocity_ > 0.0F) {
            verticalVelocity_ = 0.0F;
        }
    }

    // Roll back a failed move. If the old position is itself embedded,
    // ordinary horizontal and vertical resolution may both have failed.
    for (const auto& contact : contactsAt(feet_, posture_, world)) {
        if (contact.depth > config_.skin + 0.001F) {
            feet_ = previous;
            if (!horizontal) {
                verticalVelocity_ = std::min(verticalVelocity_, 0.0F);
                if (embeddedInGeometry(world) && recoverOverlap(world)) return true;
            }
            break;
        }
    }
    return supported;
}

bool FPSController::snapToGround(const CollisionWorld& world, float distance) {
    if (posture_ > 1) {
        const auto support = proneSupport(feet_, posture_, world, feet_.y - distance - bodyHeight(),
                                          feet_.y + config_.stepHeight + config_.skin);
        if (!support) return false;
        const float target = support->first + config_.skin;
        const float difference = target - feet_.y;
        if (difference < -distance || difference > config_.stepHeight + config_.skin) return false;
        auto candidate = feet_; candidate.y = target;
        for (const auto& contact : contactsAt(candidate, posture_, world))
            if (contact.depth > config_.skin + kContactTolerance) return false;
        feet_ = candidate;
        grounded_ = true;
        verticalVelocity_ = 0;
        groundNormal_ = support->second;
        return true;
    }
    const auto ground = world.walkingGroundAt(feet_.x, feet_.z,
                                       feet_.y - distance - bodyRadius(),
                                       feet_.y + config_.stepHeight + config_.skin);
    if (!ground || !walkable(ground->normal)) {
        return false;
    }

    // The bottom of a capsule touching a sloped plane sits slightly above its
    // height at the capsule center. This avoids repeatedly penetrating slopes.
    const float target = ground->height +
                         bodyRadius() * (1.0F / ground->normal.y - 1.0F) +
                         config_.skin / ground->normal.y;
    const float difference = target - feet_.y;
    if (difference < -distance || difference > config_.stepHeight + config_.skin) {
        return false;
    }
    const glm::vec3 candidate(feet_.x, target, feet_.z);
    for (const auto& contact : world.contacts(candidate, bodyRadius(), bodyHeight(), 0, 0, ContactPolicy::player)) {
        if (contact.depth > config_.skin + kContactTolerance) {
            return false;
        }
    }
    feet_ = candidate;
    grounded_ = true;
    verticalVelocity_ = 0.0F;
    groundNormal_ = ground->normal;
    return true;
}

void FPSController::step(float dt, const FPSInput& input, const CollisionWorld& world, bool jump,
                         PlayerLanding& landing) {
    exertion_.decay(dt, config_.exertion);
    // Upright capsules are yaw invariant; prone boxes retain an independently
    // reconciled orientation so a blocked turn cannot tunnel through a wall.
    if (!vault_ && posture_ <= 1) bodyYawDegrees_ = std::remainder(input.yawDegrees, 360.f);
    if (proneQueued_) {
        proneRequested_ = !proneRequested_;
        proneQueued_ = false;
    }
    const auto surface = world.water().surface(feet_.x,feet_.z);
    const float immersed = surface ? surface->immersion(feet_.y) : 0;
    // Keep the swimmer's legs tucked. Use separate thresholds for entry and
    // beaching so that raising the feet to swim cannot trigger an immediate exit.
    water_.swimming = !vault_ && (water_.swimming ?
        immersed > config_.height * (grounded_ ? .57f : .30f) : immersed >= config_.height * .67f);
    if (water_.swimming) {
        vehicleCarry_ = {}; // Water drag now acts on the entire incoming velocity.
        proneRequested_ = false;
        grounded_ = false;
        groundNormal_ = {0,1,0};
    }
    const auto deck = vehicleSurfaceVelocity(world);
    const float wading = glm::smoothstep(.05f, .72f, immersed / config_.height);
    // Space first gets up from prone; another press can jump after standing.
    if (jump && stance_ == PlayerStance::Prone) {
        proneRequested_ = false;
        jump = false;
    }
    const auto tick = [dt](float& timer) { timer = std::max(0.f, timer - dt); };
    tick(traversal_.grabDelay);
    tick(traversal_.landingBrace);
    traversal_.stepLift = std::max(0.f, traversal_.stepLift - dt * 2.4f);
    if (vault_ || water_.swimming || proneRequested_) {
        traversal_.coyote = traversal_.jumpBuffer = 0;
        if (proneRequested_ && !vault_) jump = false;
    } else {
        if (grounded_) traversal_.coyote = TraversalState::grace;
        if (jump) traversal_.jumpBuffer = TraversalState::buffer;
        jump = traversal_.jumpBuffer > 0 && traversal_.coyote > 0;
        if (!grounded_) tick(traversal_.coyote);
        tick(traversal_.jumpBuffer);
    }
    const bool runningForward = grounded_ && wading < .5f && input.run && input.forward >= .85f && std::abs(input.right) < .2f &&
        !input.jump && !input.crouch && !proneRequested_ && posture_ == 0 && std::abs(input.lean) < .05f &&
        input.swingMovementScale >= 1;
    if (!runningForward || jump) vaultRunUp_ = 0;
    const bool bankClimb = water_.swimming && posture_ == 1 && jump && eyePosition().y >= surface->height;
    const bool catchLedge = !grounded_ && !water_.swimming && !vault_ && !jump && !traversal_.sideways &&
        !traversal_.grabDelay && !input.crouch && (input.forward >= .5f || std::abs(input.right) >= .5f) &&
        (verticalVelocity_ <= 2.f || input.forward >= .5f) && verticalVelocity_ >= -5.f;
    if (bankClimb || catchLedge || (!water_.swimming && !vault_ && (jump || vaultRunUp_ >= 1))) {
        // Ballistic height is proportional to the square of takeoff velocity.
        const float penalty = playerEquipmentPenalties(equipmentMassKg_, attributes_.lowerBodyMuscleMass()).jumpHeight;
        const float launch = config_.jumpVelocity * std::sqrt(attributes_.jumpHeightMultiplier() * (1 - penalty));
        if (!traversal_.sideways && (bankClimb || grounded_ || catchLedge))
            vault_ = planVault(input, world, launch, jump || catchLedge, catchLedge);
        if (vault_) {
            const auto travel = vault_->crossingVector();
            bodyYawDegrees_ = glm::degrees(std::atan2(travel.z, travel.x));
        }
        // A failed automatic probe must leave ordinary running untouched.
        if ((!bankClimb && jump) || vault_) {
            water_.swimming = false;
            vaultRunUp_ = 0;
            takeoffStance_ = stance_;
            verticalVelocity_ = launch * (1 - .6f*wading);
            if (vault_) {
                traversal_ = {};
                vehicleCarry_ = {};
            } else {
                // Keep reduced shoulder width until adaptToPassage finds room to turn.
                traversal_.coyote = traversal_.jumpBuffer = traversal_.landingBrace = 0;
                // The horizontal velocity already includes any grip acquired
                // before takeoff. Jumping mid-slide must not catch up to the car.
                if (deck) verticalVelocity_ += deck->y;
            }
            grounded_ = false;
            if (!catchLedge) exertion_.load += config_.exertion.jumpLoad;
        }
    }
    if (vault_ && advanceVault(dt, world, input, jump)) {
        if (grounded_) exertion_.load += config_.exertion.landingLoad;
        exertion_.advance(dt, true, 1, config_.exertion, attributes_.baseStats());
        return;
    }
    const bool duck = adaptToPassage(input, world);
    updateStance(dt, water_.swimming || input.crouch || duck, world);
    if (posture_ > 1) turnBody(input.yawDegrees, world);
    if (grounded_) takeoffStance_ = stance_;

    const bool airborne = !grounded_;
    const auto start = feet_;
    if (water_.swimming) swim(dt,input,surface->height,surface->current);
    else updateHorizontalMovement(dt, input, wading, surface ? surface->current : glm::vec2(0), deck);

    // Limit displacement in addition to timestep, including fast falls. Each
    // capsule move is much smaller than its radius, so thin walls cannot be
    // crossed between discrete collision queries at normal or running speeds.
    const float maxTravel = (glm::length(horizontalVelocity_) + std::abs(verticalVelocity_) +
                             config_.gravity * dt) * dt;
    const int subdivisions = std::max(1, static_cast<int>(std::ceil(
        maxTravel / (bodyRadius() / 3.0F))));
    const float subDt = dt / static_cast<float>(subdivisions);
    for (int substep = 0; substep < subdivisions; ++substep) {
        const bool wasGrounded = grounded_;
        const glm::vec3 movement(horizontalVelocity_.x, 0, horizontalVelocity_.y);
        glm::vec3 horizontal = movement * subDt;
        if (wasGrounded && walkable(groundNormal_)) {
            horizontal.y = -(horizontal.x * groundNormal_.x +
                             horizontal.z * groundNormal_.z) / groundNormal_.y;
        }
        glm::vec3 previous = feet_;
        feet_ += horizontal;
        const auto requested = feet_;
        // Step before edge depenetration can lift the rounded capsule off its
        // ground support. Waiting for lost horizontal travel can leave the
        // player airborne and unable to attempt the otherwise valid step.
        if (wasGrounded && verticalVelocity_ <= 0) {
            const bool highStep = posture_ == 0 && input.forward > .5f && !input.crouch &&
                !proneRequested_ && !traversal_.sideways && injuryMovement_.forwardAcceleration > .65f &&
                !water_.swimming && glm::dot(movementIntent_, horizontalVelocity_ - vehicleCarry_) > 0;
            if (tryStep(previous, requested, world, highStep)) continue;
        }
        resolve(world, true, previous);
        // Apply pushing only after selecting the movement. A successful step
        // onto a low prop should not also shove it sideways.
        if (posture_ > 1) world.pushBoxes(proneBox(requested, bodyYawDegrees_, posture_), movement, subDt);
        else world.pushBoxes(requested, bodyRadius(), bodyHeight(), movement, subDt);

        // Preserve an existing support constraint before applying gravity. If a
        // resting capsule first falls a tiny distance and is pushed out along a
        // slope normal every tick, those sideways corrections accumulate into
        // visible downhill drift even when there is no input.
        if (wasGrounded && verticalVelocity_ <= 0.0F &&
            snapToGround(world, config_.groundSnap)) {
            continue;
        }

        if (!water_.swimming)
            verticalVelocity_ = std::max(-config_.terminalVelocity, verticalVelocity_ - config_.gravity * subDt);
        // Dissipate an incoming fall over the actual submerged travel. A thin
        // layer over a hard bottom cannot arrest a long fall in a single step.
        if (verticalVelocity_ < -1.5f && surface) {
            const float wet = glm::smoothstep(0.f, .75f, surface->immersion(feet_.y));
            verticalVelocity_ /= 1 - 1.65f * wet * verticalVelocity_ * subDt;
        }
        previous = feet_;
        feet_.y += verticalVelocity_ * subDt;
        const float descent = -verticalVelocity_;
        grounded_ = resolve(world, false, previous);
        if (grounded_ && verticalVelocity_ <= 0.0F) {
            verticalVelocity_ = 0.0F;
        }
        if (verticalVelocity_ <= 0.0F) {
            // Only a previously supported player gets the longer downhill snap;
            // an airborne player must actually reach the surface to land.
            const float snap = wasGrounded ? config_.groundSnap : config_.skin * 2.0F;
            snapToGround(world, snap);
        }
        // Both actual contacts and the final skin-distance snap can land a fall.
        // Steps, slopes with maintained support and scripted vaults bypass this.
        if (!wasGrounded && grounded_ && descent > landing.speed) {
            const float yaw = glm::radians(bodyYawDegrees_);
            const glm::vec2 right(-std::sin(yaw), std::cos(yaw));
            if (descent > 4.f) traversal_.landingBrace = .28f;
            landing = {descent, glm::dot(horizontalVelocity_, right) < -.05f};
        }
    }
    if (deck && !airborne && !grounded_) verticalVelocity_ += deck->y;
    if (water_.swimming) return; // Stroke effort is charged in swim().
    if (runningForward && grounded_ && !airborne) {
        // Momentum persists against walls. Only credit actual ground travel
        // above walking speed, so a held run key cannot climb out of cover.
        const glm::vec2 distance(feet_.x - start.x, feet_.z - start.z);
        const float travel = glm::dot(distance - vehicleCarry_ * dt, movementIntent_);
        vaultRunUp_ = travel > config_.walkSpeed * dt ? std::min(1.f, vaultRunUp_ + travel) : 0;
    } else vaultRunUp_ = 0;
    if (airborne && grounded_) exertion_.load += config_.exertion.landingLoad;
    const auto movingStance = grounded_ ? stance_ : takeoffStance_;
    const bool running = input.run && movingStance == PlayerStance::Standing &&
        (input.forward != 0 || input.right != 0);
    const float recovery = grounded_ && stance_ == PlayerStance::Prone ? config_.exertion.proneRecoveryMultiplier :
        grounded_ && stance_ == PlayerStance::Crouched ? config_.exertion.crouchedRecoveryMultiplier : 1;
    auto effort = config_.exertion;
    effort.runningDrain *= 1 + wading;
    const bool pushing = wading > .4f && (input.forward != 0 || input.right != 0);
    if (pushing && !running) effort.runningDrain *= .32f;
    exertion_.advance(dt, running || pushing, recovery, effort, attributes_.baseStats());
}

FPSState FPSController::movementState() const {
    return {feet_, groundNormal_, verticalVelocity_, accumulator_, stance_, takeoffStance_,
            grounded_, jumpHeld_, jumpQueued_, proneRequested_, proneQueued_, bodyYawDegrees_, posture_, horizontalVelocity_,
            exertion_, movementIntent_, injuryMovement_, attributes_, equipmentMassKg_, lean_, vault_, vaultRunUp_, water_, traversal_,
            vehicleCarry_};
}

void FPSController::restoreMovement(const FPSState& state) {
    const auto finiteVector = [](glm::vec3 p) {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    };
    if (!state.traversal.valid() || !state.water.valid() || (state.water.swimming && state.vault) ||
        !finiteVector(state.feet) || !finiteVector(state.groundNormal) ||
        !std::isfinite(state.verticalVelocity) || !std::isfinite(state.accumulator) ||
        (state.vault && (!state.vault->valid() || state.grounded ||
                         (state.posture > 1 && !state.vault->foldsFlat()))) ||
        !(state.vaultRunUp >= 0 && state.vaultRunUp <= 1) ||
        !std::isfinite(state.bodyYawDegrees) || !std::isfinite(state.lean) || std::abs(state.lean) > 1 ||
        !std::isfinite(state.horizontalVelocity.x) || !std::isfinite(state.horizontalVelocity.y) ||
        !std::isfinite(state.vehicleCarry.x) || !std::isfinite(state.vehicleCarry.y) ||
        ((state.water.swimming || state.vault) && state.vehicleCarry != glm::vec2(0)) ||
        !state.exertion.valid(state.attributes.baseStats()) || !state.injuryMovement.valid() ||
        !std::isfinite(state.equipmentMassKg) || state.equipmentMassKg < 0 ||
        !std::isfinite(state.movementIntent.x) || !std::isfinite(state.movementIntent.y) ||
        glm::length(state.movementIntent) > 1.001f ||
        !std::isfinite(state.posture) || state.posture < 0 || state.posture > 2 ||
        state.accumulator < 0 || state.accumulator > 1 ||
        state.stance < PlayerStance::Standing || state.stance > PlayerStance::Prone ||
        state.takeoffStance < PlayerStance::Standing || state.takeoffStance > PlayerStance::Prone)
        throw std::invalid_argument("Invalid movement state");
    feet_ = state.feet;
    groundNormal_ = state.groundNormal;
    verticalVelocity_ = state.verticalVelocity;
    horizontalVelocity_ = state.horizontalVelocity;
    vehicleCarry_ = state.vehicleCarry;
    solvedVelocity_ = {};
    exertion_ = state.exertion;
    injuryMovement_ = state.injuryMovement;
    attributes_ = state.attributes;
    equipmentMassKg_ = state.equipmentMassKg;
    movementIntent_ = state.movementIntent;
    accumulator_ = state.accumulator;
    stance_ = state.stance;
    takeoffStance_ = state.takeoffStance;
    grounded_ = state.grounded;
    jumpHeld_ = state.jumpHeld;
    jumpQueued_ = state.jumpQueued;
    proneRequested_ = state.proneRequested;
    proneQueued_ = state.proneQueued;
    bodyYawDegrees_ = std::remainder(state.bodyYawDegrees, 360.f);
    posture_ = state.posture;
    lean_ = state.lean;
    vault_ = state.vault;
    vaultRunUp_ = state.vaultRunUp;
    water_ = state.water;
    traversal_ = state.traversal;
    drowningDamage_ = 0;
    noises_.clear();
}

void FPSController::setMovementAttributes(const PlayerAttributes& attributes) {
    attributes_ = attributes;
    // Attribute changes can reduce capacity, but never refill spent stamina.
    exertion_.stamina = std::min(exertion_.stamina, maximumStamina());
}

void FPSController::setEquipmentMassKg(float kilograms) {
    if (!std::isfinite(kilograms) || kilograms < 0)
        throw std::invalid_argument("Equipment mass must be finite and nonnegative");
    equipmentMassKg_ = kilograms;
}

void FPSController::restSeated(float dt, bool submerged) {
    horizontalVelocity_ = {};
    verticalVelocity_ = 0;
    vehicleCarry_ = {};
    solvedVelocity_ = {};
    drowningDamage_ = 0;
    water_.swimming = false;
    noises_.clear();
    if (!std::isfinite(dt) || dt <= 0) return;
    traversal_ = {};
    vault_.reset();
    vaultRunUp_ = 0;
    movementIntent_ = {0, 0};
    accumulator_ += std::min(dt, 1.f);
    while (accumulator_ + 1.0e-9 >= static_cast<double>(config_.fixedDt)) {
        exertion_.decay(config_.fixedDt, config_.exertion);
        breathe(config_.fixedDt, submerged, false);
        exertion_.advance(config_.fixedDt, false, config_.exertion.seatedRecoveryMultiplier, config_.exertion,
            attributes_.baseStats());
        accumulator_ -= config_.fixedDt;
    }
}
void FPSController::updateSeated(float dt, const FPSInput& input, const CollisionWorld& world, bool submerged) {
    restSeated(dt, submerged);
    bodyYawDegrees_ = std::remainder(input.yawDegrees, 360.f);
    lean_ = updatePlayerLean(lean_, input.lean, dt, feet_ + glm::vec3(0, eyeHeight(), 0),
        eyeHeight(), bodyYawDegrees_, world, true);
}
void FPSController::standGuard(float dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    noises_.clear();
    traversal_ = {};
    vault_.reset();
    vaultRunUp_ = 0;
    horizontalVelocity_ = {}; verticalVelocity_ = 0; movementIntent_ = {};
    vehicleCarry_ = {}; solvedVelocity_ = {};
    jumpHeld_ = jumpQueued_ = proneQueued_ = false;
    lean_ = 0;
    exertion_.decay(dt, config_.exertion);
    exertion_.advance(dt, false, 1, config_.exertion, attributes_.baseStats());
}
void FPSController::restSleeping(float dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    noises_.clear();
    traversal_ = {};
    vault_.reset();
    vaultRunUp_ = 0;
    horizontalVelocity_ = {}; verticalVelocity_ = 0; movementIntent_ = {};
    vehicleCarry_ = {}; solvedVelocity_ = {};
    jumpHeld_ = jumpQueued_ = proneQueued_ = false;
    lean_ = 0;
    exertion_.decay(dt, config_.exertion);
    exertion_.advance(dt, false, config_.exertion.proneRecoveryMultiplier, config_.exertion,
        attributes_.baseStats(), config_.exertion.sleepingStrainRecoveryMultiplier);
}

std::optional<glm::vec3> FPSController::vehicleSurfaceVelocity(const CollisionWorld& world) const {
    const auto* cars = world.vehicles();
    if (!grounded_ || !cars || !cars->count() || !walkable(groundNormal_)) return {};
    const float base = feet_.y + bodyRadius() - (bodyRadius() + config_.skin) / groundNormal_.y;
    std::size_t car = 0;
    // Allow a little suspension travel between the vehicle and player steps.
    const auto floor = cars->groundAt(feet_.x, feet_.z, base - .04f, base + .04f, &car);
    if (!floor || !walkable(floor->normal)) return {};
    return cars->pointVelocity(car, feet_);
}

PlayerLanding FPSController::update(float dt, const FPSInput& input, const CollisionWorld& world, bool emitNoise) {
    PlayerLanding landing;
    drowningDamage_ = 0;
    noises_.clear();
    if (!std::isfinite(dt) || dt <= 0.0F || !std::isfinite(input.forward) ||
        !std::isfinite(input.right) || !std::isfinite(input.yawDegrees) || !std::isfinite(input.pitchDegrees)) {
        return {};
    }
    if (input.jump && !jumpHeld_ && (!vault_ || vault_->hanging())) {
        jumpQueued_ = true;
    }
    jumpHeld_ = input.jump;
    if (input.toggleProne) proneQueued_ = !proneQueued_;
    const auto start = feet_;

    // One second already covers unusually stalled interactive frames. Dropping
    // excess time after a debugger pause avoids an unbounded catch-up loop.
    accumulator_ += std::min(dt, 1.0F);
    const double accumulated = accumulator_;
    while (accumulator_ + 1.0e-9 >= static_cast<double>(config_.fixedDt)) {
        PlayerNoiseMotion before{feet_, grounded_, water_.swimming};
        const bool vaulting = vault_.has_value();
        // Audio follows each touchdown. Damage uses the strongest in the update.
        PlayerLanding impact;
        step(config_.fixedDt, input, world, jumpQueued_, impact);
        if (impact.speed > landing.speed) landing = impact;
        lean_ = posture_ > 1 || vault_ ? 0 : updatePlayerLean(lean_, input.lean, config_.fixedDt,
            feet_ + glm::vec3(0, eyeHeight(), 0), eyeHeight(), bodyYawDegrees_, world);
        const bool effort = input.run && (input.forward || input.right || input.jump || input.crouch);
        breathe(config_.fixedDt, mouthSubmerged(world), effort);
        if (emitNoise) {
            // Passive motion on a roof or deck is not a footstep.
            if (before.grounded && grounded_)
                before.feet += glm::vec3(vehicleCarry_.x, 0, vehicleCarry_.y) * config_.fixedDt;
            const bool quiet = stance_ != PlayerStance::Standing;
            const bool vaultLanding = vaulting && grounded_ && impact.speed == 0;
            const auto emitted = noiseEmitter_.update(config_.fixedDt, before,
                {feet_, grounded_, water_.swimming, quiet, bodyYawDegrees_, impact.speed, vaultLanding},
                input.run && (water_.swimming || !quiet), world.water().immersion(feet_),
                input.forward || input.right || input.jump || input.crouch);
            noises_.insert(noises_.end(), emitted.begin(), emitted.end());
        }
        jumpQueued_ = false;
        accumulator_ -= config_.fixedDt;
    }
    // A render frame can be shorter than a physics step. Keep the last
    // solved velocity until another step actually runs.
    const float elapsed = static_cast<float>(accumulated - accumulator_);
    if (elapsed <= 0) return landing;
    solvedVelocity_ = (feet_ - start) / elapsed;
    const float horizontal = glm::length(glm::vec2(solvedVelocity_.x, solvedVelocity_.z));
    const float speed = glm::length(horizontalVelocity_);
    if (horizontal > speed) solvedVelocity_ *= speed / horizontal;
    solvedVelocity_.y = verticalVelocity_; // Tucking the legs can move the feet without accelerating the body.
    if (const auto deck = vehicleSurfaceVelocity(world)) solvedVelocity_.y = deck->y;
    return landing;
}

}  // namespace viewer
