#include "physics_world.hpp"
#include "water_forces.hpp"
#include "frame_stage_profile.hpp"
#include "physics_impacts.hpp"
#include "corpse_settling.hpp"
#include "vehicle_physics.hpp"

#include <box3d/box3d.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace viewer {
namespace {
// Normal impacts use Box3D contacts. Recover an escaped dynamic body even
// after a discontinuous move or a flight above the physical wall tops.
void recoverOutsideMap(b3BodyId body, const MapLimits& limits) {
    if (b3Body_GetType(body) != b3_dynamicBody) return;
    const auto box = b3Body_ComputeAABB(body);
    const auto delta = limits.correction({box.lowerBound.x, box.lowerBound.z},
                                         {box.upperBound.x, box.upperBound.z});
    if (delta == glm::vec3(0)) return;
    auto pose = b3Body_GetTransform(body);
    pose.p.x += delta.x;
    pose.p.z += delta.z;
    b3Body_SetTransform(body, pose.p, pose.q);
    const auto v = b3Body_GetLinearVelocity(body);
    auto velocity = limits.project({v.x, v.y, v.z});
    const auto correction = limits.project(delta);
    for (int i=0; i<2; ++i)
        if (std::abs(correction[i]) > 1e-5f && velocity[i] * correction[i] < 0) velocity[i] = 0;
    const auto result = limits.world(velocity, v.y);
    b3Body_SetLinearVelocity(body, {result.x, result.y, result.z});
    b3Body_SetAwake(body, true);
}

bool allowShapeContact(b3ShapeId shapeA, b3ShapeId shapeB, void* context) {
    const auto& world = *static_cast<const PhysicsWorld*>(context);
    if (world.isCraftingHeld(b3Shape_GetBody(shapeA)) || world.isCraftingHeld(b3Shape_GetBody(shapeB))) return false;
    // Filters are fixed before stepping. Negative groups identify a ragdoll
    // and suppress self-contact; its floor carries the corresponding positive
    // group so the usual group rule does not reject its owner's contacts.
    const auto a = b3Shape_GetFilter(shapeA);
    const auto b = b3Shape_GetFilter(shapeB);
    if (a.categoryBits == zombieCavityCategory)
        return a.groupIndex < 0 && b.groupIndex == -a.groupIndex && b.categoryBits == zombieContentsCategory;
    if (b.categoryBits == zombieCavityCategory)
        return b.groupIndex < 0 && a.groupIndex == -b.groupIndex && a.categoryBits == zombieContentsCategory;
    if ((a.categoryBits & ragdollFloorCategory) != 0)
        return a.groupIndex > 0 && b.groupIndex == -a.groupIndex;
    if ((b.categoryBits & ragdollFloorCategory) != 0)
        return b.groupIndex > 0 && a.groupIndex == -b.groupIndex;
    return true;
}
} // namespace

unsigned PhysicsWorld::simulationWorkers() {
    if (const char* overrideValue = std::getenv("GD_PHYSICS_WORKERS"); overrideValue && *overrideValue) {
        const std::string_view value(overrideValue);
        unsigned workers = 0;
        const auto end = value.data() + value.size();
        const auto parsed = std::from_chars(value.data(), end, workers);
        if (parsed.ec != std::errc{} || parsed.ptr != end || workers < 1 || workers > B3_MAX_WORKERS)
            throw std::invalid_argument("GD_PHYSICS_WORKERS must be an integer from 1 to " + std::to_string(B3_MAX_WORKERS));
        return workers;
    }
    // Leave room for other game threads and avoid counting every SMT sibling.
    return std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
}

PhysicsWorld::PhysicsWorld(const std::filesystem::path& acousticStorage, unsigned workers) {
    if (workers < 1 || workers > B3_MAX_WORKERS) throw std::invalid_argument("Invalid Box3D worker count");
    auto definition = b3DefaultWorldDef();
    // Box3D selects the scheduler at creation. Its worker count includes the caller.
    definition.workerCount = workers;
    definition.gravity = {0, -9.8f, 0};
    definition.enableSleep = true;
    definition.enableContinuous = true;
    world_ = b3CreateWorld(&definition);
    if (!b3World_IsValid(world_)) throw std::runtime_error("Unable to create Box3D world");
    b3World_SetCustomFilterCallback(world_, allowShapeContact, this);
    b3World_SetPreSolveCallback(world_, vehicleSwipeContact, nullptr);
    try {
        waterForces_ = std::make_unique<WaterForces>();
        impacts_ = std::make_unique<PhysicsImpacts>(world_, acousticStorage);
        corpseSettling_ = std::make_unique<CorpseSettling>(*this);
    }
    catch (...) { b3DestroyWorld(world_); throw; }
}
PhysicsWorld::~PhysicsWorld() { b3DestroyWorld(world_); }
void PhysicsWorld::step(float seconds, const std::function<void(float)>& before,
                        const std::function<void(float)>& after) {
    if (!std::isfinite(seconds) || seconds <= 0) return;
    accumulator_ = std::min(accumulator_ + seconds, 0.2f);
    int steps = 0;
    while (accumulator_ >= fixedStepSeconds && steps++ < 8) {
        if (before) before(fixedStepSeconds);
        for (const auto& callbacks : stepCallbacks_) callbacks.second.prepare();
        corpseSettling_->prepare();
        {
            frame_stage_profile::Timer timer(frame_stage_profile::Stage::physics);
            b3World_Step(world_, fixedStepSeconds, subStepCount);
        }
        corpseSettling_->finish();
        const auto events = b3World_GetBodyEvents(world_);
        for (int i = 0; i < events.moveCount; ++i) {
            const auto& move = events.moveEvents[i];
            const auto p = move.transform.p;
            if (mapLimits_ && !mapLimits_->contains({p.x, p.y, p.z}))
                recoverOutsideMap(move.bodyId, *mapLimits_);
            if (move.fellAsleep) impacts_->endSettling(move.bodyId);
            const auto found = motionOwners_.find(b3StoreBodyId(move.bodyId));
            if (found != motionOwners_.end()) ++*found->second;
        }
        impacts_->capture();
        for (const auto& callbacks : stepCallbacks_) callbacks.second.finish();
        if (after) after(fixedStepSeconds);
        accumulator_ -= fixedStepSeconds;
    }
}
float PhysicsWorld::interpolationAlpha() const {
    return std::clamp(accumulator_ / fixedStepSeconds, 0.f, 1.f);
}
void PhysicsWorld::trackBodyMotion(b3BodyId body, std::uint64_t& ownerRevision) {
    if (!b3Body_IsValid(body)) throw std::invalid_argument("Cannot track an invalid physics body");
    const auto result = motionOwners_.emplace(b3StoreBodyId(body), &ownerRevision);
    if (!result.second) throw std::logic_error("Physics body already has a motion owner");
}
void PhysicsWorld::untrackBodyMotion(b3BodyId body) {
    waterForces_->remove(body);
    motionOwners_.erase(b3StoreBodyId(body));
    // Body owners call this before destruction, while its generation is valid.
    parkedProps_.erase(b3StoreBodyId(body));
    craftingHolds_.erase(b3StoreBodyId(body));
}
void PhysicsWorld::registerStepCallbacks(const void* owner, std::function<void()> prepare, std::function<void()> finish) {
    if (!owner || !prepare || !finish) throw std::invalid_argument("Physics step callbacks require an owner and two callbacks");
    if (!stepCallbacks_.emplace(owner, StepCallbacks{std::move(prepare), std::move(finish)}).second)
        throw std::logic_error("Physics step callbacks already registered");
}
void PhysicsWorld::unregisterStepCallbacks(const void* owner) {
    stepCallbacks_.erase(owner);
}
bool PhysicsWorld::isGrabbed(b3BodyId body) const { return grabCounts_.count(b3StoreBodyId(body)) != 0; }
bool PhysicsWorld::isCraftingHeld(b3BodyId body) const { return craftingHolds_.count(b3StoreBodyId(body)) != 0; }
void PhysicsWorld::beginCraftingHold(b3BodyId body) {
    if (!b3Body_IsValid(body)) throw std::invalid_argument("Cannot hold an invalid crafting prop");
    impacts_->endSettling(body);
    auto [found, inserted] = craftingHolds_.try_emplace(b3StoreBodyId(body),
        CraftingHold{0, b3Body_GetType(body), b3Body_GetGravityScale(body)});
    ++found->second.count;
    if (!inserted) return;
    b3Body_SetType(body, b3_kinematicBody);
    b3Body_SetGravityScale(body, 0);
    b3Body_SetLinearVelocity(body, b3Vec3_zero);
    b3Body_SetAngularVelocity(body, b3Vec3_zero);
}
void PhysicsWorld::endCraftingHold(b3BodyId body) {
    const auto found = craftingHolds_.find(b3StoreBodyId(body));
    if (found == craftingHolds_.end() || --found->second.count != 0) return;
    const auto saved = found->second;
    craftingHolds_.erase(found);
    if (!b3Body_IsValid(body)) return;
    b3Body_SetType(body, saved.type);
    b3Body_SetGravityScale(body, saved.gravity);
    b3Body_SetAwake(body, true);
}
void PhysicsWorld::parkCraftingProp(b3BodyId body) {
    if (parkedProps_.insert(b3StoreBodyId(body)).second) beginCraftingHold(body);
}
void PhysicsWorld::resumeCraftingProp(b3BodyId body) {
    if (parkedProps_.erase(b3StoreBodyId(body))) endCraftingHold(body);
}
void PhysicsWorld::beginGrab(b3BodyId body, bool crafting) {
    impacts_->endSettling(body);
    for (const auto& callback : grabCallbacks_) callback.second(body,crafting);
    ++grabCounts_[b3StoreBodyId(body)];
    corpseSettling_->invalidate(body);
}
void PhysicsWorld::registerGrabCallback(const void* owner, GrabCallback callback) {
    if (!owner || !callback || !grabCallbacks_.emplace(owner, std::move(callback)).second)
        throw std::logic_error("Invalid or duplicate grab callback");
}
void PhysicsWorld::unregisterGrabCallback(const void* owner) { grabCallbacks_.erase(owner); }
void PhysicsWorld::endGrab(b3BodyId body) {
    const auto found = grabCounts_.find(b3StoreBodyId(body));
    if (found != grabCounts_.end() && --found->second == 0) grabCounts_.erase(found);
    corpseSettling_->invalidate(body);
}
int PhysicsWorld::allocateCollisionGroup() {
    if (nextCollisionGroup_ == std::numeric_limits<int>::min())
        throw std::runtime_error("Physics collision groups exhausted");
    return nextCollisionGroup_--;
}
} // namespace viewer
