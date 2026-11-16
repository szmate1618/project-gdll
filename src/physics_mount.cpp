#include "physics_mount.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <stdexcept>
#include <utility>

namespace viewer {
PhysicsMount::PhysicsMount(std::shared_ptr<PhysicsWorld> world, b3BodyId body)
    : world_(std::move(world)) {
    if (!world_ || !b3Body_IsValid(body)) throw std::invalid_argument("Mount requires a live prop");
    const auto pose = b3Body_GetTransform(body);
    auto anchor = b3DefaultBodyDef();
    anchor.position = pose.p; anchor.rotation = pose.q;
    anchor_ = b3CreateBody(world_->id(), &anchor);
    try {
        auto weld = b3DefaultWeldJointDef();
        weld.base.bodyIdA = anchor_; weld.base.bodyIdB = body;
        weld.linearHertz = weld.angularHertz = 0;
        if (!b3Joint_IsValid(b3CreateWeldJoint(world_->id(), &weld)))
            throw std::runtime_error("Cannot mount prop");
    } catch (...) {
        if (b3Body_IsValid(anchor_)) b3DestroyBody(anchor_);
        throw;
    }
}
PhysicsMount::~PhysicsMount() {
    if (b3Body_IsValid(anchor_)) b3DestroyBody(anchor_);
}
}
