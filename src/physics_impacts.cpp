#include "physics_impacts.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
PhysicsImpacts::PhysicsImpacts(b3WorldId world, const std::filesystem::path& storage) : world_(world) {
    for (const auto& path : acousticConfigFiles(storage))
        if (!profiles_.emplace(acousticConfigId(path), loadAcousticConfig(path)).second)
            throw std::runtime_error("Duplicate acoustic profile: " + path.string());
    b3World_SetHitEventThreshold(world_, .1f);
    events_.reserve(64);
}
void PhysicsImpacts::track(b3BodyId body, std::string_view profile, float scale) {
    if (!b3Body_IsValid(body) || !std::isfinite(scale) || scale <= 0)
        throw std::invalid_argument("Invalid acoustic body or scale");
    const auto found = profiles_.find(profile);
    // Bare synthetic/test worlds can use the crate default without resource I/O.
    // Runtime worlds with a catalog require a named profile, catching missing sidecars.
    if (found == profiles_.end() && !profiles_.empty())
        throw std::runtime_error("Missing acoustic profile: " + std::string(profile));
    bodies_[b3StoreBodyId(body)] = {found == profiles_.end() ? AcousticConfig{} : found->second, scale, 0};
    b3Body_EnableHitEvents(body, true);
}
void PhysicsImpacts::setLiquidFill(b3BodyId body, float fraction) {
    if (!(fraction>=0 && fraction<=1)) throw std::invalid_argument("Invalid acoustic fill fraction");
    bodies_.at(b3StoreBodyId(body)).fillFraction=fraction;
}
void PhysicsImpacts::shareImpactsWith(b3BodyId panel, b3BodyId root) {
    const auto key = b3StoreBodyId(root);
    if (!bodies_.count(key)) throw std::invalid_argument("Untracked impact root");
    bodies_.at(b3StoreBodyId(panel)).impactRoot = key;
}
void PhysicsImpacts::trackZombieImpact(b3BodyId body) {
    if (!b3Body_IsValid(body)) throw std::invalid_argument("Invalid zombie impact body");
    AcousticConfig config; config.material = AcousticMaterial::soft; config.minSpeed = .8f;
    bodies_[b3StoreBodyId(body)] = {config,1,0,true};
    b3Body_EnableHitEvents(body, true);
}
void PhysicsImpacts::untrack(b3BodyId body) { bodies_.erase(b3StoreBodyId(body)); }
void PhysicsImpacts::beginSettling(b3BodyId body) {
    // A generated crate can keep bouncing for almost three seconds. Allow
    // those passive contacts, but bound the wait if a body never sleeps.
    constexpr auto maxSteps=std::uint64_t(3.f/PhysicsWorld::fixedStepSeconds+.5f);
    bodies_.at(b3StoreBodyId(body)).settlingThrough=tick_+maxSteps;
}
void PhysicsImpacts::endSettling(b3BodyId body) {
    const auto found=bodies_.find(b3StoreBodyId(body));
    if (found!=bodies_.end()) found->second.settlingThrough=0;
}
void PhysicsImpacts::capture() {
    ++tick_;
    const auto hits = b3World_GetContactEvents(world_);
    struct Candidate { b3BodyId body; b3ShapeId other; glm::vec3 position; float speed; };
    std::unordered_map<std::uint64_t, Candidate> candidates;
    for (int i = 0; i < hits.hitCount; ++i) {
        const auto& hit = hits.hitEvents[i];
        for (int side = 0; side < 2; ++side) {
            const auto shape = side ? hit.shapeIdB : hit.shapeIdA;
            const auto other = side ? hit.shapeIdA : hit.shapeIdB;
            if (!b3Shape_IsValid(shape) || !b3Shape_IsValid(other)) continue;
            const auto body = b3Shape_GetBody(shape);
            auto tracked = bodies_.find(b3StoreBodyId(body));
            if (tracked==bodies_.end()) continue;
            // Select the strongest hit anywhere on a sheet. The candidate
            // still carries the actual contacting panel, position and surface.
            if (tracked->second.impactRoot) {
                tracked = bodies_.find(tracked->second.impactRoot);
                if (tracked==bodies_.end()) continue;
            }
            const auto key=tracked->first;
            auto& state=tracked->second;
            if (state.settlingThrough>=tick_) {
                // Allow only passive placement contacts with scenery or
                // another untouched item created in this same physics step.
                // Do this before candidate selection and the sound cooldown.
                const auto obstacle=b3Shape_GetBody(other);
                if (b3Body_GetType(obstacle)==b3_staticBody) continue;
                const auto peer=bodies_.find(b3StoreBodyId(obstacle));
                if (peer!=bodies_.end() && peer->second.settlingThrough==state.settlingThrough) continue;
                state.settlingThrough=0;
            }
            if ((state.lastHit && tick_-state.lastHit < 8) || hit.approachSpeed < state.config.minSpeed) continue;
            const auto found = candidates.find(key);
            if (found == candidates.end() || found->second.speed < hit.approachSpeed)
                candidates.insert_or_assign(key, Candidate{body, other,
                    {float(hit.point.x), float(hit.point.y), float(hit.point.z)}, hit.approachSpeed});
        }
    }
    for (const auto& [key, hit] : candidates) {
        auto& body = bodies_.at(key);
        body.lastHit = tick_;
        const auto other = b3Shape_GetBody(hit.other);
        float mass = b3Body_GetMass(hit.body);
        if (b3Body_GetType(other) == b3_dynamicBody) {
            const float otherMass = b3Body_GetMass(other);
            if (otherMass > 0) mass = mass * otherMass / (mass + otherMass);
        }
        const auto categories = b3Shape_GetFilter(hit.other).categoryBits;
        const bool hard = (categories & (hardImpactCategory | doorBodyCategory | vehicleBodyCategory)) != 0;
        PhysicsImpact event{makeImpactSound(body.config, mass, hit.speed, body.scale, hard, hit.position, body.fillFraction),
                            impactNoiseDb(body.config, mass, hit.speed)};
        if (body.zombie) {
            const auto noise = zombieImpactNoise(hit.position,hit.speed);
            if (!noise) continue;
            event = {*noiseImpactSound(*noise),noise->decibels,NoiseAudience::playersOnly};
        }
        if (categories & (zombieAttackBodyCategory | zombieDoorBlockerCategory))
            event.audience = NoiseAudience::playersOnly;
        record(event);
    }
}
void PhysicsImpacts::glassBreak(glm::vec3 position) {
    // A pane releases one sharp impact regardless of the weapon or prop.
    constexpr AcousticConfig glass{AcousticMaterial::glass,.45f,1.f,.9f};
    auto sound = makeImpactSound(glass,1,6,1,true,position);
    sound.shatter = true;
    record({sound,impactNoiseDb(glass,1,6)});
}
void PhysicsImpacts::record(const PhysicsImpact& event) {
    noises_.push_back({event.sound.position,event.noiseDb,NoiseEvent::Kind::generic,event.audience});
    if (events_.size() < 64) events_.push_back(event);
    else {
        const auto weakest = std::min_element(events_.begin(), events_.end(),
            [](const auto& a, const auto& b) { return a.sound.gain < b.sound.gain; });
        if (weakest->sound.gain < event.sound.gain) *weakest = event;
    }
}
std::vector<PhysicsImpact> PhysicsImpacts::take() {
    std::vector<PhysicsImpact> result;
    result.swap(events_);
    return result;
}
std::vector<NoiseEvent> PhysicsImpacts::takeNoises() {
    std::vector<NoiseEvent> result;
    result.swap(noises_);
    return result;
}
} // namespace viewer
