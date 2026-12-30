#include "fps_controller.hpp"
#include "character_step.hpp"
#include "collision_world.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr float tolerance = .0001f;
}

CollisionBox FPSController::proneBox(glm::vec3 feet, float yawDegrees, float posture, const PlayerVault* plan) const {
    const float yaw = glm::radians(yawDegrees);
    const glm::vec3 forward(std::cos(yaw), 0, std::sin(yaw));
    const float blend = std::clamp(posture - 1, 0.f, 1.f);
    CollisionBox box;
    box.halfExtents = {proneWidth(plan) * .5f, postureHeight(posture) * .5f,
                       glm::mix(config_.radius, config_.proneLength * .5f, blend)};
    // The eye/feet anchor is near the head: 20% of the head/torso length lies
    // ahead and 80% behind it. Legs are outside this movement approximation.
    box.center = feet - forward * (config_.proneLength * .3f * blend) + glm::vec3(0, box.halfExtents.y, 0);
    box.rotation = glm::angleAxis(glm::radians(90.f - yawDegrees), glm::vec3(0, 1, 0));
    return box;
}

std::optional<CollisionBox> FPSController::collisionBox() const {
    if (posture_ <= 1) return {};
    return proneBox(feet_, bodyYawDegrees_, posture_);
}

std::vector<Contact> FPSController::contactsAt(glm::vec3 feet, float posture,
        const CollisionWorld& world, float skin) const {
    if (posture > 1) return world.contacts(proneBox(feet, bodyYawDegrees_, posture), skin, ContactPolicy::player);
    return world.contacts(feet, bodyRadius(), postureHeight(posture), skin, 0, ContactPolicy::player);
}

std::optional<std::pair<float, glm::vec3>> FPSController::proneSupport(glm::vec3 feet, float posture,
        const CollisionWorld& world, float minY, float maxY) const {
    const auto box = proneBox(feet, bodyYawDegrees_, posture);
    std::optional<std::pair<float, glm::vec3>> result;
    // A flat box can rest on either end of a slope or partly overhang a ledge.
    // Clearance against the full box still checks geometry between samples.
    for (float x : {-1.f, 0.f, 1.f}) for (float z : {-1.f, 0.f, 1.f}) {
        const auto point = box.center + box.rotation * ((box.halfExtents + glm::vec3(config_.skin)) * glm::vec3(x, -1, z));
        const auto hit = world.walkingGroundAt(point.x, point.z, minY, maxY);
        if (hit && walkable(hit->normal) && (!result || hit->height > result->first))
            result = std::pair<float, glm::vec3>{hit->height, hit->normal};
    }
    return result;
}

bool FPSController::embeddedInGeometry(const CollisionWorld& world) const {
    // Test the actual body without skin or live characters. A crowd pinning
    // the player against a clear wall must never grant a free escape.
    const auto box = collisionBox();
    const auto hits = box ? world.contacts(*box) : world.contacts(feet_, bodyRadius(), bodyHeight());
    return std::any_of(hits.begin(), hits.end(), [&](const Contact& hit) {
        return hit.depth > config_.skin + .001f;
    });
}

bool FPSController::recoverFromFall(glm::vec3 anchor, float yaw, bool crouch, bool prone, const CollisionWorld& world) {
    // Prefer a lower stance in the same place to teleporting out from under
    // cover. Actor contacts can block recovery but never justify an escape.
    const int first = prone ? 2 : crouch ? 1 : 0;
    for (const bool relocate : {false, true}) {
        for (int i = first; i <= 2; ++i) {
            FPSController candidate(*this);
            candidate.feet_ = anchor;
            candidate.bodyYawDegrees_ = yaw;
            candidate.posture_ = float(i);
            candidate.stance_ = candidate.takeoffStance_ = static_cast<PlayerStance>(i);
            candidate.traversal_ = {};
            candidate.vault_.reset();
            if (relocate && !candidate.embeddedInGeometry(world)) continue;
            if (!candidate.recoverOverlap(world, !relocate)) continue;
            candidate.grounded_ = true;
            candidate.proneRequested_ = prone;
            candidate.proneQueued_ = candidate.jumpQueued_ = false;
            candidate.noises_.clear();
            if (const auto deck = candidate.vehicleSurfaceVelocity(world))
                candidate.horizontalVelocity_ = candidate.vehicleCarry_ = {deck->x, deck->z};
            *this = std::move(candidate);
            return true;
        }
    }
    return false;
}

bool FPSController::recoverOverlap(const CollisionWorld& world, bool inPlaceOnly) {
    // Ordinary walking calls this after resolution and rollback both failed. Keep the
    // search bounded and deterministic for the server and prediction replay.
    constexpr float limit = 2.f;
    const auto origin = feet_;
    const bool prone = posture_ > 1;
    const auto place = [&](glm::vec3 candidate, float rise, bool requirePath) {
        const auto floor = world.walkingGroundAt(candidate.x, candidate.z,
            origin.y - config_.groundSnap, origin.y + rise);
        if (!floor || !walkable(floor->normal)) return false;
        auto normal = floor->normal;
        if (prone) {
            const auto support = proneSupport(candidate, posture_, world,
                floor->height - config_.skin, floor->height + config_.stepHeight);
            if (!support) return false;
            candidate.y = support->first + config_.skin;
            normal = support->second;
        } else {
            candidate.y = floor->height + (config_.radius + config_.skin) / normal.y - config_.radius;
        }
        const auto delta = candidate - origin;
        if (glm::dot(delta,delta) > limit * limit) return false;
        if (requirePath) {
            const glm::vec3 middle(0,bodyHeight() * .5f,0);
            if (!world.lineOfSight(origin + middle, candidate + middle)) return false;
        }
        // Check the whole landing pose, including actors, even if the player
        // had temporarily turned sideways in a narrow passage.
        const auto contacts = prone ?
            world.contacts(proneBox(candidate, bodyYawDegrees_, posture_), 0, ContactPolicy::player) :
            world.contacts(candidate, config_.radius, bodyHeight(), 0, 0, ContactPolicy::player);
        for (const auto& hit : contacts) if (hit.depth > tolerance) return false;

        feet_ = candidate;
        groundNormal_ = normal;
        horizontalVelocity_ = {};
        vehicleCarry_ = {};
        verticalVelocity_ = lean_ = vaultRunUp_ = 0;
        traversal_ = {};
        return true;
    };

    // A streamed floor through the torso is usually the intended support.
    if (place(origin, inPlaceOnly ? config_.stepHeight : bodyHeight(), false)) return true;
    if (inPlaceOnly) return false;
    constexpr float diagonal = .70710678f;
    constexpr glm::vec3 directions[] = {
        {1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1},
        {diagonal,0,diagonal}, {-diagonal,0,diagonal},
        {diagonal,0,-diagonal}, {-diagonal,0,-diagonal}
    };
    // Prefer a small shift along the current floor with an unobstructed route.
    for (float distance : {.2f,.45f,.75f,1.f,1.5f,2.f})
        for (auto direction : directions)
            if (place(origin + distance * direction, config_.stepHeight, true)) return true;

    // Last resort when fully enclosed: allow a short relocation across the
    // obstruction. Never respawn elsewhere on the map or accept a blocked pose.
    if (place(origin, limit, false)) return true;
    for (float distance : {.45f,.75f,1.f,1.5f,2.f})
        for (auto direction : directions)
            if (place(origin + distance * direction, limit, false)) return true;
    return false;
}

void FPSController::turnBody(float yawDegrees, const CollisionWorld& world) {
    const float target = std::remainder(yawDegrees, 360.f);
    const float delta = std::remainder(target - bodyYawDegrees_, 360.f);
    const auto body = proneBox(feet_, bodyYawDegrees_, posture_);
    const float reach = std::hypot(body.halfExtents.x,
        body.halfExtents.z + glm::length(glm::vec2(body.center.x - feet_.x, body.center.z - feet_.z)));
    // Bound the entire rotation interval with a box at its midpoint expanded
    // horizontally by the greatest corner travel. Subdivide blocked intervals
    // to approach walls without either snapping through them or moving feet.
    const auto advance = [&](const auto& self, float from, float to, int depth) -> float {
        const float middle = (from + to) * .5f;
        float eyeShift = 0;
        auto middleFeet = feet_;
        if (!grounded_) {
            const float beforeEye = postureEyeHeight(posture_, from);
            eyeShift = beforeEye - postureEyeHeight(posture_, to);
            middleFeet.y += beforeEye - postureEyeHeight(posture_, middle);
        }
        auto swept = proneBox(middleFeet, middle, posture_);
        const float margin = reach * std::abs(glm::radians(to - from)) * .5f;
        swept.halfExtents.x += margin;
        swept.halfExtents.z += margin;
        // During an airborne partial transition, compensate the slope support
        // eye correction while turning too. Bound its entire vertical sweep.
        if (!grounded_) swept.halfExtents.y += margin * glm::length(groundSlope()) * (2 - posture_);
        const auto contacts = world.contacts(swept, config_.skin);
        float lift = 0;
        if (grounded_) for (const auto& c : contacts)
            if (c.depth > tolerance && walkable(c.normal)) lift = std::max(lift, c.depth / c.normal.y);
        bool blocked = lift > config_.stepHeight;
        if (!blocked && lift > 0) {
            // Bound the upward motion too. Only supporting walkable surfaces
            // may intersect this envelope; a ceiling or side blocks the turn.
            auto rising = swept;
            rising.center.y += lift * .5f;
            rising.halfExtents.y += lift * .5f;
            for (const auto& c : world.contacts(rising, config_.skin))
                if (c.depth > tolerance && !walkable(c.normal)) blocked = true;
            swept.center.y += lift;
        }
        if (!blocked) for (const auto& c : world.contacts(swept, config_.skin))
            if (c.depth > tolerance) blocked = true;
        if (!blocked) { feet_.y += lift + eyeShift; return to; }
        if (depth == 14 || margin < tolerance) return from;
        const float first = self(self, from, middle, depth + 1);
        if (std::abs(first - middle) > .00001f) return first;
        return self(self, middle, to, depth + 1);
    };
    if (std::abs(delta) > .00001f) {
        bodyYawDegrees_ = std::remainder(advance(advance, bodyYawDegrees_, bodyYawDegrees_ + delta, 0), 360.f);
        if (grounded_) snapToGround(world, config_.groundSnap);
    }
}

bool FPSController::tryStep(glm::vec3 previous, glm::vec3 requested, const CollisionWorld& world, bool highStep) {
    if (posture_ <= 1) {
        const float rise = highStep && config_.stepHeight > 0 ?
            std::max(config_.highStepHeight,config_.stepHeight) : config_.stepHeight;
        const CharacterStepConfig stepConfig{bodyRadius(), bodyHeight(), rise,
            std::cos(glm::radians(config_.maxSlopeDegrees)), config_.skin, 0, ContactPolicy::player};
        const auto stepped = tryCharacterStep(previous, requested, world, stepConfig);
        if (!stepped) return false;
        const float lift = stepped->feet.y - previous.y;
        if (lift > .065f)
            traversal_.stepLift = std::min(.45f, traversal_.stepLift + lift);
        feet_ = stepped->feet;
        groundNormal_ = stepped->groundNormal;
    } else {
        if (config_.stepHeight <= 0) return false;
        const auto contacts = contactsAt(requested, posture_, world, config_.skin);
        if (std::none_of(contacts.begin(), contacts.end(), [](const Contact& c) { return c.depth > tolerance; }))
            return false;
        const float maximum = previous.y + config_.stepHeight + config_.skin;
        auto support = proneSupport(requested, posture_, world, previous.y + tolerance, maximum);
        const glm::vec3 offset(requested.x - previous.x, 0, requested.z - previous.z);
        const float distance = glm::length(offset);
        if (distance < .000001f) return false;
        const auto forward = offset / distance;
        for (const auto& contact : contacts) {
            const auto sample = contact.point + forward * .005f;
            const auto hit = world.walkingGroundAt(sample.x, sample.z, previous.y + tolerance, maximum);
            if (hit && walkable(hit->normal) && (!support || hit->height > support->first))
                support = std::pair<float, glm::vec3>{hit->height, hit->normal};
        }
        if (!support) return false;
        auto landing = requested;
        landing.y = support->first + config_.skin;
        if (landing.y <= previous.y + tolerance || landing.y > maximum) return false;
        const int lifts = std::max(1, int(std::ceil((landing.y - previous.y) / .02f)));
        for (int i = 1; i <= lifts; ++i) {
            auto lifted = previous;
            lifted.y += (landing.y - previous.y) * (float(i) / lifts);
            for (const auto& c : contactsAt(lifted, posture_, world, config_.skin))
                if (c.depth > tolerance && c.normal.y <= 0) return false;
        }
        for (const auto& c : contactsAt(landing, posture_, world, config_.skin))
            if (c.depth > tolerance) return false;
        feet_ = landing;
        groundNormal_ = support->second;
    }
    grounded_ = true;
    verticalVelocity_ = 0;
    return true;
}
} // namespace viewer
