#pragma once

#include <box3d/id.h>
#include <memory>

namespace viewer {
class PhysicsWorld;

// Fixes a dynamic prop to its current world pose without changing its mass or
// collision geometry. The invisible static anchor owns the weld joint.
class PhysicsMount {
public:
    PhysicsMount(std::shared_ptr<PhysicsWorld> world, b3BodyId body);
    ~PhysicsMount();
    PhysicsMount(const PhysicsMount&) = delete;
    PhysicsMount& operator=(const PhysicsMount&) = delete;
private:
    std::shared_ptr<PhysicsWorld> world_;
    b3BodyId anchor_{};
};
}
